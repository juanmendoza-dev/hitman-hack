#include "Recoil.h"

#include <Windows.h>
#include <MinHook.h>

#include <atomic>
#include <bit>
#include <cstring>
#include <type_traits>

#include <Logging.h>

namespace Recoil {
    namespace {
        using Clock = std::chrono::steady_clock;

        // HITMAN3.exe 3.300.1.0, read from the disassembly (docs/reviews/recoil-impl.md has where each comes from).
        constexpr uintptr_t c_WeaponOwner = 0x358;       // ZEntityRef
        constexpr uintptr_t c_WeaponBulletSpeed = 0x780; // m/s, copied to the projectile at 0x7093ab
        constexpr uintptr_t c_WeaponRecoil = 0x808;      // 9 floats, RecoilConfig
        constexpr uintptr_t c_WeaponToFire = 0x938;      // uint32
        constexpr uintptr_t c_WeaponFired = 0x940;       // uint32

        constexpr uintptr_t c_ControllerDelay = 0x18;
        constexpr uintptr_t c_ControllerRecoverySeconds = 0x24;
        constexpr uintptr_t c_ControllerKickSeconds = 0x28;
        constexpr uintptr_t c_ControllerRecoveryFraction = 0x2C;
        constexpr uintptr_t c_ControllerMax = 0x30;
        constexpr uintptr_t c_ControllerKick = 0x48;        // x, y
        constexpr uintptr_t c_ControllerAccumulated = 0x50; // x, y

        constexpr uintptr_t c_TriggerFlags = 0x18; // one byte per hand, 4 apart
        constexpr uintptr_t c_TriggerAiming = 0x60; // uint8
        constexpr uintptr_t c_TriggerRaise = 0x6E;  // 2 bytes: the gun is being raised to fire, the gun is up
        constexpr int32_t c_Hands = 2;

        // The gun's recoil numbers, as the game keeps them.
        struct RecoilConfig {
            float m_Right;
            float m_Up;
            float m_RandomUp;
            float m_RandomRight;
            float m_Delay;
            float m_RecoverySeconds;
            float m_RecoveryFraction;
            float m_KickSeconds;
            float m_Max;
        };

        static_assert(sizeof(RecoilConfig) == 0x24);

        // float4* (weapon, out, start, target, precision): the only source of 47's bullet direction (0x7091f3).
        using DirectionFn = float* (*)(uintptr_t, float*, const float*, const float*, float);
        // (control, hands, hand): fires 47's trigger for one hand (0x6ea8b6, 0x6ea8c7).
        using TriggerFn = uint64_t (*)(uintptr_t, const uintptr_t*, int32_t);
        // (weapon, unused, seconds): the bullets of a burst or full auto after the first (0x7080b9).
        using PendingFn = uint64_t (*)(uintptr_t, uint64_t, float);

        constexpr uint8_t c_DirectionBytes[] = {
            0x48, 0x8B, 0xC4, 0x56, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x8C, 0x24
        };
        constexpr uint8_t c_TriggerBytes[] = {
            0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x48, 0x83, 0xEC, 0x60, 0x49
        };
        constexpr uint8_t c_PendingBytes[] = {
            0x48, 0x89, 0x5C, 0x24, 0x18, 0x56, 0x48, 0x83, 0xEC, 0x40, 0x83, 0xB9, 0x68, 0x09, 0x00, 0x00
        };
        constexpr uintptr_t c_DirectionRva = 0x7077E0;
        constexpr uintptr_t c_TriggerRva = 0x6EB710;
        constexpr uintptr_t c_PendingRva = 0x708440;

        DirectionFn g_OrigDirection = nullptr;
        TriggerFn g_OrigTrigger = nullptr;
        PendingFn g_OrigPending = nullptr;

        struct HookEntry {
            const char* m_Name;
            uintptr_t m_Rva;
            const uint8_t* m_Bytes;
            size_t m_Size;
            void* m_Detour;
            void** m_Original;
        };

        // A small value one thread writes and any thread reads, without a lock. A reader that keeps meeting a write
        // gives up and reports nothing.
        template <typename T>
        class Published {
            static_assert(std::is_trivially_copyable_v<T> && sizeof(T) % sizeof(uint32_t) == 0);
            using Words = std::array<uint32_t, sizeof(T) / sizeof(uint32_t)>;

        public:
            void Store(const T& p_Value) {
                const auto s_Words = std::bit_cast<Words>(p_Value);
                const uint32_t s_Sequence = m_Sequence.load(std::memory_order_relaxed);

                m_Sequence.store(s_Sequence + 1, std::memory_order_relaxed);
                std::atomic_thread_fence(std::memory_order_release);

                for (size_t i = 0; i < s_Words.size(); ++i) {
                    m_Words[i].store(s_Words[i], std::memory_order_relaxed);
                }

                m_Sequence.store(s_Sequence + 2, std::memory_order_release);
            }

            bool Load(T& p_Value) const {
                for (int s_Try = 0; s_Try < 4; ++s_Try) {
                    const uint32_t s_Before = m_Sequence.load(std::memory_order_acquire);
                    Words s_Words;

                    for (size_t i = 0; i < s_Words.size(); ++i) {
                        s_Words[i] = m_Words[i].load(std::memory_order_relaxed);
                    }

                    std::atomic_thread_fence(std::memory_order_acquire);

                    if (s_Before % 2 == 0 && s_Before == m_Sequence.load(std::memory_order_relaxed)) {
                        p_Value = std::bit_cast<T>(s_Words);
                        return true;
                    }
                }

                return false;
            }

        private:
            std::atomic<uint32_t> m_Sequence { 0 };
            std::array<std::atomic<uint32_t>, std::tuple_size_v<Words>> m_Words {};
        };

        struct LockWords {
            float m_Head[3];
            float m_Velocity[3];
            uint64_t m_Player;
            uint32_t m_OnHead;
            uint32_t m_Unused;
        };

        // One shot's kick, before and after the slider, for the log.
        struct KickRecord {
            RecoilConfig m_Config;
            float m_BulletSpeed;
            float m_Before[2];
            float m_After[2];
            int32_t m_Slider;
            uint32_t m_OffsetsFit;
        };

        constexpr auto c_LockMaxAge = std::chrono::milliseconds(100);
        constexpr float c_MaxSettleSeconds = 1.6f;

        std::atomic<int> g_Slider { c_NormalSlider };
        std::atomic<Mode> g_Mode { Mode::AlwaysHit };

        Published<LockWords> g_Lock;
        std::atomic<int64_t> g_LockTicks { 0 }; // of g_Lock, 0 = no lock

        std::atomic<int64_t> g_ShotTicks { 0 };
        std::atomic<int64_t> g_KickEndTicks { 0 };
        std::atomic<int64_t> g_SettledTicks { 0 };
        std::atomic<float> g_ShotDegrees { 0.f };

        Published<KickRecord> g_LastKick;
        std::atomic<bool> g_OffsetsWrong { false };

        std::atomic<uint32_t> g_KickCount { 0 };
        std::atomic<uint32_t> g_DirectionCount { 0 };
        std::atomic<uint32_t> g_SteeredCount { 0 };
        std::atomic<uint32_t> g_HoldFrames { 0 };
        std::atomic<uint32_t> g_CancelCount { 0 };
        std::atomic<DWORD> g_DirectionThread { 0 };
        std::atomic<DWORD> g_TriggerThread { 0 };

        TriggerHold g_Trigger[c_Hands]; // the trigger detour only, which the game runs for 47 alone

        // Hook state: Init, engine start and unload only.
        uintptr_t g_Base = 0;
        bool g_Created = false;
        std::atomic<bool> g_RightBuild { false };
        std::atomic<bool> g_Enabled { false };

        template <typename T>
        T ReadAt(uintptr_t p_Address) {
            T s_Value;
            std::memcpy(&s_Value, reinterpret_cast<const void*>(p_Address), sizeof(T));
            return s_Value;
        }

        template <typename T>
        void WriteAt(uintptr_t p_Address, const T& p_Value) {
            std::memcpy(reinterpret_cast<void*>(p_Address), &p_Value, sizeof(T));
        }

        int64_t NowTicks() {
            return Clock::now().time_since_epoch().count();
        }

        bool ReadLock(LockWords& p_Lock, int64_t p_Now) {
            const int64_t s_Ticks = g_LockTicks.load(std::memory_order_acquire);
            return s_Ticks != 0 && p_Now - s_Ticks <= Clock::duration(c_LockMaxAge).count() && g_Lock.Load(p_Lock);
        }

        // Wait mode with a lock. p_Ready: the aim is on the head and no kick is still on its way to the view.
        bool ReadWaiting(LockWords& p_Lock, int64_t p_Now, bool& p_Ready) {
            if (g_Mode.load(std::memory_order_relaxed) != Mode::Wait || !ReadLock(p_Lock, p_Now)) {
                return false;
            }

            p_Ready = p_Lock.m_OnHead != 0 && p_Now >= g_KickEndTicks.load(std::memory_order_relaxed);
            return true;
        }

        // Every bullet of 47's, and maybe others': the owner is checked. The original's random cone is skipped, so there
        // is no spread; the projectile then flies as always, and a wall in the way still stops it.
        float* DirectionDetour(
            uintptr_t p_Weapon, float* p_Out, const float* p_Start, const float* p_Target, float p_Precision
        ) {
            LockWords s_Lock;
            g_DirectionCount.fetch_add(1, std::memory_order_relaxed);
            g_DirectionThread.store(GetCurrentThreadId(), std::memory_order_relaxed);

            if (ReadLock(s_Lock, NowTicks()) && ReadAt<uint64_t>(p_Weapon + c_WeaponOwner) == s_Lock.m_Player) {
                Vec3 s_Direction;

                if (AimAtHead(
                    { p_Start[0], p_Start[1], p_Start[2] }, { s_Lock.m_Head[0], s_Lock.m_Head[1], s_Lock.m_Head[2] },
                    { s_Lock.m_Velocity[0], s_Lock.m_Velocity[1], s_Lock.m_Velocity[2] },
                    ReadAt<float>(p_Weapon + c_WeaponBulletSpeed), s_Direction
                )) {
                    p_Out[0] = s_Direction[0];
                    p_Out[1] = s_Direction[1];
                    p_Out[2] = s_Direction[2];
                    p_Out[3] = 0.f;
                    g_SteeredCount.fetch_add(1, std::memory_order_relaxed);
                    return p_Out;
                }
            }

            return g_OrigDirection(p_Weapon, p_Out, p_Start, p_Target, p_Precision);
        }

        // As the game forgets a click when 47 may no longer shoot (0x6ea950). Its button-up code starts the timer that
        // lowers a gun raised to fire, but skips that while a click is pending, so the raise is dropped here too. Not while
        // aiming: the game would raise the gun again.
        void ForgetClick(uintptr_t p_Control, uintptr_t p_FlagsAt) {
            WriteAt<uint8_t>(p_FlagsAt, ReadAt<uint8_t>(p_FlagsAt) & static_cast<uint8_t>(~c_TriggerPending));

            const auto s_Flags = ReadAt<uint8_t>(p_Control + c_TriggerFlags) | ReadAt<uint8_t>(p_Control + c_TriggerFlags + 4);

            if ((s_Flags & c_TriggerHeld) == 0 && ReadAt<uint8_t>(p_Control + c_TriggerAiming) == 0) {
                WriteAt<uint16_t>(p_Control + c_TriggerRaise, 0);
            }
        }

        uint64_t TriggerDetour(uintptr_t p_Control, const uintptr_t* p_Hands, int32_t p_Hand) {
            if (p_Hand < 0 || p_Hand >= c_Hands) {
                return g_OrigTrigger(p_Control, p_Hands, p_Hand);
            }

            const int64_t s_Now = NowTicks();
            const uintptr_t s_FlagsAt = p_Control + c_TriggerFlags + 4 * static_cast<uintptr_t>(p_Hand);
            LockWords s_Lock;
            TriggerInput s_Input;
            s_Input.m_Flags = ReadAt<uint8_t>(s_FlagsAt);
            s_Input.m_Waiting = ReadWaiting(s_Lock, s_Now, s_Input.m_AimReady);
            s_Input.m_Weapon = p_Hands[2 * p_Hand];
            s_Input.m_Seconds = std::chrono::duration<double>(Clock::duration(s_Now)).count();
            g_TriggerThread.store(GetCurrentThreadId(), std::memory_order_relaxed);

            switch (g_Trigger[p_Hand].Step(s_Input)) {
                case TriggerAction::Hold:
                    g_HoldFrames.fetch_add(1, std::memory_order_relaxed);
                    return 0;
                case TriggerAction::Cancel:
                    ForgetClick(p_Control, s_FlagsAt);
                    g_CancelCount.fetch_add(1, std::memory_order_relaxed);
                    break;
                case TriggerAction::Pass:
                    break;
            }

            return g_OrigTrigger(p_Control, p_Hands, p_Hand);
        }

        // Every firing weapon in the level, once per frame. Letting the button go stops the burst elsewhere (0x6eb385
        // to 0x705890, which sets to-fire = fired), so a hold here can't keep a gun firing.
        uint64_t PendingDetour(uintptr_t p_Weapon, uint64_t p_Unused, float p_Seconds) {
            LockWords s_Lock;
            bool s_Ready = false;

            if (ReadWaiting(s_Lock, NowTicks(), s_Ready) && !s_Ready &&
                ReadAt<uint64_t>(p_Weapon + c_WeaponOwner) == s_Lock.m_Player) {
                const auto s_Fired = ReadAt<uint32_t>(p_Weapon + c_WeaponFired);

                if (s_Fired > 0 && s_Fired < ReadAt<uint32_t>(p_Weapon + c_WeaponToFire)) {
                    g_HoldFrames.fetch_add(1, std::memory_order_relaxed);
                    return 0;
                }
            }

            return g_OrigPending(p_Weapon, p_Unused, p_Seconds);
        }

        const HookEntry c_Hooks[] = {
            { "bullet direction", c_DirectionRva, c_DirectionBytes, sizeof(c_DirectionBytes),
              reinterpret_cast<void*>(&DirectionDetour), reinterpret_cast<void**>(&g_OrigDirection) },
            { "trigger", c_TriggerRva, c_TriggerBytes, sizeof(c_TriggerBytes), reinterpret_cast<void*>(&TriggerDetour),
              reinterpret_cast<void**>(&g_OrigTrigger) },
            { "burst", c_PendingRva, c_PendingBytes, sizeof(c_PendingBytes), reinterpret_cast<void*>(&PendingDetour),
              reinterpret_cast<void**>(&g_OrigPending) },
        };

        void* TargetOf(const HookEntry& p_Hook) {
            return reinterpret_cast<void*>(g_Base + p_Hook.m_Rva);
        }

        bool PinSelf() {
            HMODULE s_Self = nullptr;
            return GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&g_LockTicks), &s_Self
            ) != 0;
        }

        // All three or none.
        bool CreateHooks() {
            for (const HookEntry& s_Hook : c_Hooks) {
                if (std::memcmp(TargetOf(s_Hook), s_Hook.m_Bytes, s_Hook.m_Size) != 0) {
                    Logger::Error("[Recoil] {}: unexpected code at RVA 0x{:X}, no hook installed", s_Hook.m_Name, s_Hook.m_Rva);
                    return false;
                }
            }

            const MH_STATUS s_Init = MH_Initialize();

            if ((s_Init != MH_OK && s_Init != MH_ERROR_ALREADY_INITIALIZED) || !PinSelf()) {
                Logger::Error("[Recoil] MinHook or the DLL pin failed: {}", MH_StatusToString(s_Init));
                return false;
            }

            for (size_t i = 0; i < std::size(c_Hooks); ++i) {
                const MH_STATUS s_Result = MH_CreateHook(TargetOf(c_Hooks[i]), c_Hooks[i].m_Detour, c_Hooks[i].m_Original);

                if (s_Result != MH_OK) {
                    Logger::Error("[Recoil] MH_CreateHook ({}) failed: {}", c_Hooks[i].m_Name, MH_StatusToString(s_Result));

                    while (i > 0) {
                        MH_RemoveHook(TargetOf(c_Hooks[--i]));
                    }

                    return false;
                }
            }

            return true;
        }

        void DisableHooks() {
            for (const HookEntry& s_Hook : c_Hooks) {
                MH_DisableHook(TargetOf(s_Hook));
            }
        }
    }

    void CreateHooksEarly(uintptr_t p_ModuleBase, bool p_RightBuild) {
        g_RightBuild.store(p_RightBuild);

        // Already created: the mod was unloaded and loaded again, and the pin kept this DLL and its hooks.
        if (!p_RightBuild || g_Created) {
            return;
        }

        g_Base = p_ModuleBase;
        g_Created = CreateHooks();
    }

    void Start() {
        ClearLock();

        if (!g_RightBuild.load()) {
            Logger::Info("[Recoil] off: made for HITMAN 3 3.300.1.0 only");
            return;
        }

        if (!g_Created && !(g_Created = CreateHooks())) {
            return;
        }

        for (const HookEntry& s_Hook : c_Hooks) {
            const MH_STATUS s_Result = MH_EnableHook(TargetOf(s_Hook));

            if (s_Result != MH_OK && s_Result != MH_ERROR_ENABLED) {
                Logger::Error("[Recoil] MH_EnableHook ({}) failed: {}", s_Hook.m_Name, MH_StatusToString(s_Result));
                DisableHooks();
                return;
            }
        }

        g_Enabled.store(true);
        Logger::Info("[Recoil] hooks on: bullet direction, trigger, burst");
    }

    void Stop() {
        ClearLock();

        if (g_Enabled.exchange(false)) {
            DisableHooks();
        }
    }

    void SetSlider(int p_Slider) {
        g_Slider.store(std::clamp(p_Slider, c_MinSlider, c_MaxSlider), std::memory_order_relaxed);
    }

    void SetMode(Mode p_Mode) {
        g_Mode.store(p_Mode, std::memory_order_relaxed);
    }

    void PublishLock(const Lock& p_Lock) {
        if (!p_Lock.m_Locked || p_Lock.m_Player == 0) {
            ClearLock();
            return;
        }

        g_Lock.Store({
            { p_Lock.m_Head[0], p_Lock.m_Head[1], p_Lock.m_Head[2] },
            { p_Lock.m_Velocity[0], p_Lock.m_Velocity[1], p_Lock.m_Velocity[2] },
            p_Lock.m_Player, p_Lock.m_OnHead ? 1u : 0u, 0u
        });
        g_LockTicks.store(NowTicks(), std::memory_order_release);
    }

    void ClearLock() {
        g_LockTicks.store(0, std::memory_order_release);
    }

    // The game calls RecoilWeapon from 47's item-fired handler only (0x2fba92), so this is never an NPC's gun. It sets
    // every field written here again on the next shot, so nothing stays changed.
    void OnKick(ZHM5WeaponRecoilController* p_Controller, uintptr_t p_Weapon) {
        if (!g_RightBuild.load(std::memory_order_relaxed) || !p_Controller || !p_Weapon) {
            return;
        }

        const auto s_At = reinterpret_cast<uintptr_t>(p_Controller);
        KickRecord s_Record {};
        s_Record.m_Config = ReadAt<RecoilConfig>(p_Weapon + c_WeaponRecoil);
        s_Record.m_BulletSpeed = ReadAt<float>(p_Weapon + c_WeaponBulletSpeed);
        s_Record.m_Slider = g_Slider.load(std::memory_order_relaxed);

        Kick s_Kick;
        s_Kick.m_X = ReadAt<float>(s_At + c_ControllerKick);
        s_Kick.m_Y = ReadAt<float>(s_At + c_ControllerKick + 4);
        s_Kick.m_AccumulatedX = ReadAt<float>(s_At + c_ControllerAccumulated);
        s_Kick.m_AccumulatedY = ReadAt<float>(s_At + c_ControllerAccumulated + 4);
        s_Kick.m_Max = ReadAt<float>(s_At + c_ControllerMax);
        s_Kick.m_KickSeconds = ReadAt<float>(s_At + c_ControllerKickSeconds);
        s_Kick.m_RecoverySeconds = ReadAt<float>(s_At + c_ControllerRecoverySeconds);
        s_Kick.m_RecoveryFraction = ReadAt<float>(s_At + c_ControllerRecoveryFraction);
        s_Record.m_Before[0] = s_Kick.m_X;
        s_Record.m_Before[1] = s_Kick.m_Y;

        // The original has just copied these from the gun's numbers. If they don't match, an offset is wrong: hands off.
        const bool s_Fits = s_Kick.m_Max == s_Record.m_Config.m_Max &&
            s_Kick.m_KickSeconds == s_Record.m_Config.m_KickSeconds &&
            s_Kick.m_RecoverySeconds == s_Record.m_Config.m_RecoverySeconds;
        s_Record.m_OffsetsFit = s_Fits ? 1u : 0u;
        g_OffsetsWrong.store(!s_Fits, std::memory_order_relaxed);

        if (s_Fits && ApplySlider(s_Record.m_Slider, s_Kick)) {
            WriteAt(s_At + c_ControllerKick, s_Kick.m_X);
            WriteAt(s_At + c_ControllerKick + 4, s_Kick.m_Y);
            WriteAt(s_At + c_ControllerKickSeconds, s_Kick.m_KickSeconds);
            WriteAt(s_At + c_ControllerRecoverySeconds, s_Kick.m_RecoverySeconds);
            WriteAt(s_At + c_ControllerRecoveryFraction, s_Kick.m_RecoveryFraction);
        }

        s_Record.m_After[0] = s_Kick.m_X;
        s_Record.m_After[1] = s_Kick.m_Y;
        g_LastKick.Store(s_Record);

        const auto s_Ticks = [](float p_Seconds) {
            const float s_Safe = p_Seconds > 0.f ? std::min(p_Seconds, c_MaxSettleSeconds) : 0.f;
            return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(s_Safe)).count();
        };
        const int64_t s_Now = NowTicks();
        const float s_KickSeconds = ReadAt<float>(s_At + c_ControllerDelay) + s_Kick.m_KickSeconds;
        const float s_Degrees = std::hypot(s_Kick.m_X, s_Kick.m_Y);

        g_KickEndTicks.store(s_Degrees > 0.f ? s_Now + s_Ticks(s_KickSeconds) : 0, std::memory_order_relaxed);
        g_SettledTicks.store(s_Now + s_Ticks(s_KickSeconds + s_Kick.m_RecoverySeconds), std::memory_order_relaxed);
        g_ShotDegrees.store(std::isfinite(s_Degrees) ? s_Degrees : 0.f, std::memory_order_relaxed);
        g_ShotTicks.store(s_Now, std::memory_order_release);
        g_KickCount.fetch_add(1, std::memory_order_release);
    }

    Shot LastShot() {
        const int64_t s_Ticks = g_ShotTicks.load(std::memory_order_acquire);

        if (s_Ticks == 0) {
            return {};
        }

        return {
            Clock::time_point(Clock::duration(s_Ticks)),
            Clock::time_point(Clock::duration(g_SettledTicks.load(std::memory_order_relaxed))),
            g_ShotDegrees.load(std::memory_order_relaxed)
        };
    }

    void LogFrame(bool p_InPress) {
        // The game thread's own state between frames.
        static uint32_t s_LoggedKicks = 0;
        static RecoilConfig s_LoggedConfig {};
        static int32_t s_LoggedSlider = -1;
        static uint32_t s_LoggedActivity = 0;
        static uint32_t s_LastActivity = 0;
        static Clock::time_point s_LastActivityTime {};

        const uint32_t s_Kicks = g_KickCount.load(std::memory_order_acquire);
        KickRecord s_Kick;

        if (s_Kicks != s_LoggedKicks && g_LastKick.Load(s_Kick)) {
            s_LoggedKicks = s_Kicks;

            // Once per gun type and slider value, not per shot.
            if (std::memcmp(&s_Kick.m_Config, &s_LoggedConfig, sizeof(s_LoggedConfig)) != 0 ||
                s_Kick.m_Slider != s_LoggedSlider) {
                s_LoggedConfig = s_Kick.m_Config;
                s_LoggedSlider = s_Kick.m_Slider;
                const RecoilConfig& s_Gun = s_Kick.m_Config;
                Logger::Info(
                    "[Recoil] gun: right {:.3f} up {:.3f} random {:.3f}/{:.3f} delay {:.3f} recovery {:.3f} x {:.3f} "
                    "kick {:.3f} s max {:.1f}, bullet {:.0f} m/s; slider {}: kick {:.2f}/{:.2f} -> {:.2f}/{:.2f} deg{}",
                    s_Gun.m_Right, s_Gun.m_Up, s_Gun.m_RandomRight, s_Gun.m_RandomUp, s_Gun.m_Delay,
                    s_Gun.m_RecoverySeconds, s_Gun.m_RecoveryFraction, s_Gun.m_KickSeconds, s_Gun.m_Max,
                    s_Kick.m_BulletSpeed, s_Kick.m_Slider, s_Kick.m_Before[0], s_Kick.m_Before[1], s_Kick.m_After[0],
                    s_Kick.m_After[1], s_Kick.m_OffsetsFit ? "" : " (OFFSETS DON'T FIT, not changed)"
                );
            }
        }

        // The totals, a second after the shooting stops.
        const uint32_t s_Shots = g_DirectionCount.load(std::memory_order_relaxed);
        const uint32_t s_Holds = g_HoldFrames.load(std::memory_order_relaxed);
        const uint32_t s_Activity = s_Shots + s_Holds;
        const auto s_Now = Clock::now();

        if (s_Activity != s_LastActivity) {
            s_LastActivity = s_Activity;
            s_LastActivityTime = s_Now;
        }

        if (!p_InPress && s_Activity != s_LoggedActivity && s_Now - s_LastActivityTime > std::chrono::seconds(1)) {
            s_LoggedActivity = s_Activity;
            Logger::Debug(
                "[Recoil] so far: {} bullet directions, {} sent to a head, {} kicks, {} frames held, {} clicks forgotten "
                "(threads: game {}, direction {}, trigger {})",
                s_Shots, g_SteeredCount.load(std::memory_order_relaxed), s_Kicks, s_Holds,
                g_CancelCount.load(std::memory_order_relaxed), GetCurrentThreadId(),
                g_DirectionThread.load(std::memory_order_relaxed), g_TriggerThread.load(std::memory_order_relaxed)
            );
        }
    }

    const char* SliderProblem() {
        if (!g_RightBuild.load()) {
            return "unavailable: made for HITMAN 3 3.300.1.0 only";
        }

        return g_OffsetsWrong.load(std::memory_order_relaxed) ? "not applied: this gun's recoil data looks wrong (see the log)"
                                                              : "";
    }

    const char* ModeProblem() {
        return !g_RightBuild.load() || g_Enabled.load() ? "" : "unavailable: the weapon hooks failed (see the log)";
    }
}
