#include "Spin.h"

#include <Windows.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <numbers>

#include <Globals.h>
#include <IModSDK.h>
#include <Logging.h>

#include <Glacier/SGameUpdateEvent.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZScene.h>

#include "SpinPose.h"

namespace Spin {
    namespace {
        // Raw offsets for HITMAN3.exe 3.300.1.0 (docs/specs/spin.md, docs/specs/spin-part-c.md). The spin probe's log
        // from 2026-12-21 shows them holding for 47.
        constexpr uintptr_t c_JobEntity = 0x00;       // SSkinningJobData: ZLinkedEntity*
        constexpr uintptr_t c_PoseTransforms = 0x08;  // count + 1 transforms, then the tail
        constexpr uintptr_t c_PoseCount = 0x10;       // uint32
        constexpr uintptr_t c_PoseHasTail = 0x18;     // uint8
        constexpr size_t c_PoseHeaderBytes = 0x20;    // the game reads nothing of the header past +0x18 (0xe72ee0)
        constexpr uintptr_t c_RigParentBegin = 0x78;  // int32 per bone
        constexpr uintptr_t c_RigParentEnd = 0x80;
        constexpr uintptr_t c_PlayerLinked = 0xC0;    // ZHitman5: its ZLinkedEntity*, inside the SDK's PAD

        // Both checked offline: one match each in .text of the 3.300.1.0 exe (docs/reviews/spin-probe-impl.md).
        constexpr uint8_t c_OuterPattern[] = {
            0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x70, 0x48,
            0x8B, 0xF1, 0x48, 0x8B, 0x09, 0x48, 0x8B, 0x01, 0xFF, 0x90, 0x58, 0x03
        };
        constexpr uint8_t c_InnerPattern[] = {
            0x48, 0x8B, 0xC4, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x78, 0x4C,
            0x8B, 0x94, 0x24, 0xB0, 0x00, 0x00, 0x00, 0x4D, 0x8B, 0xD9, 0x45, 0x8B
        };
        constexpr uintptr_t c_OuterRva = 0x11CF7D0;
        constexpr uintptr_t c_InnerRva = 0xE72EE0;

        // ZLinkedEntity::BuildSkinningMatricesJob(SSkinningJobData*). Returns whatever rax holds, passed through.
        using OuterFn = uint64_t (*)(void*);
        // BuildSkinningMatrices: seven slots. The callers write slots 5 (pPose, [rsp+0x20]) and 7 (pTransformBlock,
        // [rsp+0x30]) and never slot 6; the callee reads [rsp+0xb0] and [rsp+0xc0] after an 0x88-byte prologue, i.e.
        // slots 5 and 7. All seven are forwarded as they came.
        using InnerFn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

        // Written under g_HookMutex before the hooks are first enabled; MH_ApplyQueued's thread freeze orders them.
        OuterFn g_OrigOuter = nullptr;
        InnerFn g_OrigInner = nullptr;
        void* g_OuterTarget = nullptr;
        void* g_InnerTarget = nullptr;

        // The player's linked entity, written on the game thread, compared on the render side, never dereferenced.
        std::atomic<uintptr_t> g_TargetEntity { 0 };
        std::atomic<uint32_t> g_InFlight { 0 }; // 47 jobs inside the outer detour right now

        // This frame's and last frame's angle in radians, always published together.
        struct Angles {
            float m_Current;
            float m_Previous;
        };

        static_assert(sizeof(Angles) == sizeof(uint64_t));
        std::atomic<uint64_t> g_Angles { 0 };

        std::atomic<float> g_SpeedDeg { c_DefaultSpeed };

        // Why 47's latest pose was passed through unturned, for the text under the checkbox.
        enum class PoseResult : uint32_t {
            None, // no pose of 47's seen since the tick
            Turned,
            NoPose,
            BadBoneCount,
            BadParentTable,
            NotOneRoot,
            Fault,
        };

        std::atomic<PoseResult> g_PoseResult { PoseResult::None };

        // Trivially initialised, so no dynamic TLS init on the hot path.
        thread_local bool t_InPlayerJob = false;
        thread_local uint32_t t_CallIndex = 0;
        thread_local Angles t_Angles;
        alignas(16) thread_local uint8_t t_Header[c_PoseHeaderBytes];
        alignas(16) thread_local uint8_t t_Pose[PoseBytes(c_MaxBones, true)];

        struct JobScope {
            JobScope() {
                g_InFlight.fetch_add(1, std::memory_order_acquire);
                // Read once, so both calls of a job use one frame's pair.
                t_Angles = std::bit_cast<Angles>(g_Angles.load(std::memory_order_relaxed));
                t_CallIndex = 0;
                t_InPlayerJob = true;
            }

            ~JobScope() {
                t_InPlayerJob = false;
                g_InFlight.fetch_sub(1, std::memory_order_release);
            }

            JobScope(const JobScope&) = delete;
            JobScope& operator=(const JobScope&) = delete;
        };

        template <class T>
        T ReadAt(uintptr_t p_Address) {
            return *reinterpret_cast<const T*>(p_Address);
        }

        // Fills this thread's t_Header and t_Pose with a turned copy of 47's pose. Only reads game memory, and nothing
        // is used unless every check passes. The header is copied as raw bytes, never as an SDK object.
        PoseResult CopyTurnedPose(uintptr_t p_Pose, uintptr_t p_Rig, uint32_t p_BoneCount, HalfYaw p_Yaw) {
            __try {
                if (p_Pose == 0 || p_Rig == 0) {
                    return PoseResult::NoPose;
                }

                const auto s_Transforms = ReadAt<uintptr_t>(p_Pose + c_PoseTransforms);
                const auto s_Count = ReadAt<uint32_t>(p_Pose + c_PoseCount);
                const bool s_HasTail = ReadAt<uint8_t>(p_Pose + c_PoseHasTail) != 0;

                if (s_Transforms == 0) {
                    return PoseResult::NoPose;
                }

                if (s_Count == 0 || s_Count > c_MaxBones || s_Count != p_BoneCount) {
                    return PoseResult::BadBoneCount;
                }

                // At least one entry per bone; whether the table is exactly that long isn't known, and only the first
                // s_Count are read.
                const auto s_ParentBegin = ReadAt<uintptr_t>(p_Rig + c_RigParentBegin);
                const auto s_ParentEnd = ReadAt<uintptr_t>(p_Rig + c_RigParentEnd);

                if (s_ParentBegin == 0 || s_ParentEnd < s_ParentBegin ||
                    (s_ParentEnd - s_ParentBegin) / sizeof(int32_t) < s_Count) {
                    return PoseResult::BadParentTable;
                }

                const auto* s_Parents = reinterpret_cast<const int32_t*>(s_ParentBegin);

                if (!HasSingleRoot(s_Parents, s_Count)) {
                    return PoseResult::NotOneRoot;
                }

                std::memcpy(t_Header, reinterpret_cast<const void*>(p_Pose), sizeof(t_Header));
                std::memcpy(t_Pose, reinterpret_cast<const void*>(s_Transforms), PoseBytes(s_Count, s_HasTail));

                uint8_t* s_Copy = t_Pose;
                std::memcpy(t_Header + c_PoseTransforms, &s_Copy, sizeof(s_Copy));
                TurnPose(reinterpret_cast<float*>(t_Pose), s_Parents, s_Count, p_Yaw);
                return PoseResult::Turned;
            }
            __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                         : EXCEPTION_CONTINUE_SEARCH) {
                return PoseResult::Fault;
            }
        }

        // 47's job only. Kept out of OuterDetour so the other entities' path has no frame to unwind and ends in a
        // tail jump to the original.
        __declspec(noinline) uint64_t RunPlayerJob(void* p_Job) {
            JobScope s_Scope;
            return g_OrigOuter(p_Job);
        }

        // Every skinned entity, every frame. Not 47's: straight to the original.
        uint64_t OuterDetour(void* p_Job) {
            const uintptr_t s_Target = g_TargetEntity.load(std::memory_order_acquire);

            if (p_Job != nullptr && s_Target != 0 &&
                *reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(p_Job) + c_JobEntity) == s_Target) {
                return RunPlayerJob(p_Job);
            }

            return g_OrigOuter(p_Job);
        }

        // 47's job only. The pose to hand to the original: this thread's turned copy, or the game's own. Call 0 is the
        // current pose, call 1 the previous one (motion blur; never seen in the probe's log).
        __declspec(noinline) uint64_t PickPose(uint64_t p_Pose, uint64_t p_Rig, uint64_t p_BoneCount) {
            const float s_Angle = t_CallIndex++ == 0 ? t_Angles.m_Current : t_Angles.m_Previous;
            const PoseResult s_Result =
                CopyTurnedPose(p_Pose, p_Rig, static_cast<uint32_t>(p_BoneCount), MakeHalfYaw(s_Angle));

            g_PoseResult.store(s_Result, std::memory_order_relaxed);
            return s_Result == PoseResult::Turned ? reinterpret_cast<uint64_t>(&t_Header[0]) : p_Pose;
        }

        // Called only from the outer function (0x11cf827 and 0x11cf99f), so for every skinned entity, every frame. No
        // allocation, lock or log call on any path.
        uint64_t InnerDetour(
            uint64_t p_A1, uint64_t p_A2, uint64_t p_A3, uint64_t p_A4, uint64_t p_A5, uint64_t p_A6, uint64_t p_A7
        ) {
            if (!t_InPlayerJob) {
                return g_OrigInner(p_A1, p_A2, p_A3, p_A4, p_A5, p_A6, p_A7);
            }

            return g_OrigInner(p_A1, p_A2, p_A3, p_A4, PickPose(p_A5, p_A4, p_A3), p_A6, p_A7);
        }

        enum class Status : uint8_t {
            NotStarted,
            WrongBuild,
            Off,
            On,
            PatternMissing,
            PatternAmbiguous,
            HookFailed,
        };

        // MinHook calls and the hook state below happen only under this mutex, from the UI's tick handler and from
        // Stop. The detours never take it.
        std::mutex g_HookMutex;
        uintptr_t g_Base = 0;
        bool g_RightBuild = false;
        bool g_Created = false;
        bool g_Stopped = true;
        std::atomic<Status> g_Status { Status::NotStarted };
        std::atomic<bool> g_Enabled { false };

        // Number of exact matches of p_Pattern in the main module's .text; p_First gets the first.
        size_t CountMatches(const uint8_t* p_Pattern, size_t p_Size, uintptr_t& p_First) {
            const auto* s_Dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_Base);
            const auto* s_Nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_Base + s_Dos->e_lfanew);
            const IMAGE_SECTION_HEADER* s_Section = IMAGE_FIRST_SECTION(s_Nt);
            size_t s_Count = 0;
            p_First = 0;

            for (WORD i = 0; i < s_Nt->FileHeader.NumberOfSections; ++i, ++s_Section) {
                if (std::memcmp(s_Section->Name, ".text", 6) != 0 || s_Section->Misc.VirtualSize < p_Size) {
                    continue;
                }

                const auto* s_Begin = reinterpret_cast<const uint8_t*>(g_Base + s_Section->VirtualAddress);
                const size_t s_Last = s_Section->Misc.VirtualSize - p_Size;

                for (size_t s_At = 0; s_At <= s_Last; ++s_At) {
                    if (s_Begin[s_At] == p_Pattern[0] && std::memcmp(s_Begin + s_At, p_Pattern, p_Size) == 0) {
                        if (s_Count++ == 0) {
                            p_First = reinterpret_cast<uintptr_t>(s_Begin + s_At);
                        }
                    }
                }
            }

            return s_Count;
        }

        // Under g_HookMutex. Finds both targets, creates both hooks (disabled) and pins this DLL, or creates nothing.
        bool CreateHooks() {
            uintptr_t s_Outer = 0;
            uintptr_t s_Inner = 0;
            const size_t s_OuterCount = CountMatches(c_OuterPattern, sizeof(c_OuterPattern), s_Outer);
            const size_t s_InnerCount = CountMatches(c_InnerPattern, sizeof(c_InnerPattern), s_Inner);

            Logger::Info(
                "[Spin] pattern BuildSkinningMatricesJob: {} match(es), first at RVA 0x{:X} (expected 0x{:X})",
                s_OuterCount, s_Outer ? s_Outer - g_Base : 0, c_OuterRva
            );
            Logger::Info(
                "[Spin] pattern BuildSkinningMatrices: {} match(es), first at RVA 0x{:X} (expected 0x{:X})",
                s_InnerCount, s_Inner ? s_Inner - g_Base : 0, c_InnerRva
            );

            if (s_OuterCount == 0 || s_InnerCount == 0) {
                g_Status.store(Status::PatternMissing);
                Logger::Error("[Spin] a pattern was not found; no hook installed");
                return false;
            }

            if (s_OuterCount != 1 || s_InnerCount != 1) {
                g_Status.store(Status::PatternAmbiguous);
                Logger::Error("[Spin] a pattern matched more than once; no hook installed");
                return false;
            }

            // MinHook is linked statically into this DLL (vcpkg triplet x64-windows-zhm), so this is our own copy:
            // MH_OK here, but "already initialised" is fine too. It is never uninitialised.
            const MH_STATUS s_Init = MH_Initialize();

            if (s_Init != MH_OK && s_Init != MH_ERROR_ALREADY_INITIALIZED) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[Spin] MH_Initialize failed: {}", static_cast<int>(s_Init));
                return false;
            }

            // Pin first: once a detour has run, a thread may be inside this DLL's code at any time, so FreeLibrary
            // must never unmap it. With the pin, unloading AimAssist leaves this DLL mapped and the hooks disabled.
            HMODULE s_Self = nullptr;

            if (!GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&g_TargetEntity), &s_Self
            )) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[Spin] could not pin AimAssist.dll ({}); no hook installed", GetLastError());
                return false;
            }

            void* s_OrigOuter = nullptr;
            void* s_OrigInner = nullptr;
            const MH_STATUS s_OuterResult = MH_CreateHook(
                reinterpret_cast<void*>(s_Outer), reinterpret_cast<void*>(&OuterDetour), &s_OrigOuter
            );

            if (s_OuterResult != MH_OK) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[Spin] MH_CreateHook (outer) failed: {}", static_cast<int>(s_OuterResult));
                return false;
            }

            // The outer hook stays created but disabled if this fails; it is never enabled alone.
            const MH_STATUS s_InnerResult = MH_CreateHook(
                reinterpret_cast<void*>(s_Inner), reinterpret_cast<void*>(&InnerDetour), &s_OrigInner
            );

            if (s_InnerResult != MH_OK) {
                g_Status.store(Status::HookFailed);
                Logger::Error("[Spin] MH_CreateHook (inner) failed: {}", static_cast<int>(s_InnerResult));
                return false;
            }

            g_OrigOuter = reinterpret_cast<OuterFn>(s_OrigOuter);
            g_OrigInner = reinterpret_cast<InnerFn>(s_OrigInner);
            g_OuterTarget = reinterpret_cast<void*>(s_Outer);
            g_InnerTarget = reinterpret_cast<void*>(s_Inner);
            g_Created = true;
            Logger::Info("[Spin] hooks created (disabled), AimAssist.dll pinned");
            return true;
        }

        // Under g_HookMutex. Both hooks flip in one MH_ApplyQueued (one thread freeze).
        bool ApplyHooks(bool p_Enable) {
            const auto s_Queue = p_Enable ? MH_QueueEnableHook : MH_QueueDisableHook;
            MH_STATUS s_Result = s_Queue(g_OuterTarget);

            if (s_Result == MH_OK) {
                s_Result = s_Queue(g_InnerTarget);
            }

            if (s_Result == MH_OK) {
                s_Result = MH_ApplyQueued();
            }

            if (s_Result != MH_OK) {
                Logger::Error("[Spin] {} hooks failed: {}", p_Enable ? "enabling" : "disabling", static_cast<int>(s_Result));
                return false;
            }

            return true;
        }

        // UI tick handler. Creates the hooks on the first tick, enables them while ticked, disables on untick.
        void SetEnabled(bool p_Enable) {
            std::scoped_lock s_Lock(g_HookMutex);

            if (g_Stopped || !g_RightBuild || p_Enable == g_Enabled.load()) {
                return;
            }

            if (p_Enable) {
                g_PoseResult.store(PoseResult::None);
            }

            if (p_Enable && !g_Created) {
                // One-off, on the thread that ticked the box: two scans of .text and creating the hooks.
                const auto s_SetupStart = std::chrono::steady_clock::now();
                const bool s_Created = CreateHooks();
                Logger::Info(
                    "[Spin] setup took {:.1f} ms (one time, first tick only)",
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s_SetupStart).count()
                );

                if (!s_Created) {
                    return;
                }
            }

            if (!g_Created) {
                return;
            }

            if (!ApplyHooks(p_Enable)) {
                // Leave both hooks as MinHook reports them: try to disable on any failure.
                if (p_Enable) {
                    ApplyHooks(false);
                }

                g_Status.store(Status::HookFailed);
                g_Enabled.store(false);
                return;
            }

            g_Enabled.store(p_Enable);
            g_Status.store(p_Enable ? Status::On : Status::Off);

            if (!p_Enable) {
                g_TargetEntity.store(0);
            }

            Logger::Info("[Spin] hooks {}", p_Enable ? "enabled" : "disabled");
        }

        // Game thread. 47's linked entity while a scene plays, else 0. The player is looked up only then, so nothing is
        // queried mid-load.
        uintptr_t FindPlayerEntity() {
            if (!Globals::Hitman5Module || !Globals::Hitman5Module->m_pEntitySceneContext ||
                Globals::Hitman5Module->m_pEntitySceneContext->m_LoadingStage !=
                    ESceneLoadingStage::eLoading_ScenePlaying) {
                return 0;
            }

            const TEntityRef<ZHitman5> s_Player = SDK()->GetLocalPlayer();

            return s_Player ? ReadAt<uintptr_t>(reinterpret_cast<uintptr_t>(s_Player.m_pInterfaceRef) + c_PlayerLinked)
                            : 0;
        }

        const char* PoseResultText(PoseResult p_Result) {
            switch (p_Result) {
                case PoseResult::None:
                    return "on, waiting for 47 to be drawn";
                case PoseResult::Turned:
                    return "";
                case PoseResult::NoPose:
                    return "on, but not spinning: no pose";
                case PoseResult::BadBoneCount:
                    return "on, but not spinning: unexpected bone count";
                case PoseResult::BadParentTable:
                    return "on, but not spinning: unexpected bone table";
                case PoseResult::NotOneRoot:
                    return "on, but not spinning: unexpected skeleton root";
                case PoseResult::Fault:
                    return "on, but not spinning: the pose couldn't be read";
            }

            return "";
        }

        // Why Spin can't be used or isn't working, "" when it's fine.
        const char* ProblemText(Status p_Status) {
            switch (p_Status) {
                case Status::NotStarted:
                    return "not started yet (engine not initialised)";
                case Status::WrongBuild:
                    return "unavailable: made for HITMAN 3 3.300.1.0 only";
                case Status::Off:
                    return "";
                case Status::On:
                    return PoseResultText(g_PoseResult.load(std::memory_order_relaxed));
                case Status::PatternMissing:
                    return "unavailable: a skinning function was not found (see the log)";
                case Status::PatternAmbiguous:
                    return "unavailable: a skinning pattern matched more than once (see the log)";
                case Status::HookFailed:
                    return "unavailable: MinHook failed (see the log)";
            }

            return "";
        }

        class FrameHook {
        public:
            void OnFrameUpdate(const SGameUpdateEvent& p_Event);

        private:
            uintptr_t m_LastEntity = 0;
            float m_Angle = 0.f; // radians, 0 to 2 pi
        };

        FrameHook g_FrameHook;

        // Game thread, every frame (eUpdateAlways, so the entity is dropped in menus and while loading too).
        void FrameHook::OnFrameUpdate(const SGameUpdateEvent& p_Event) {
            const uintptr_t s_Entity = g_Enabled.load(std::memory_order_relaxed) ? FindPlayerEntity() : 0;

            if (s_Entity == 0) {
                g_TargetEntity.store(0);
                m_LastEntity = 0;
                return;
            }

            constexpr float c_FullTurn = 2.f * std::numbers::pi_v<float>;
            const float s_Seconds = std::max(static_cast<float>(p_Event.m_GameTimeDelta.ToSeconds()), 0.f);
            const float s_Step = g_SpeedDeg.load(std::memory_order_relaxed) * (c_FullTurn / 360.f) * s_Seconds;
            const float s_Next = std::fmod(m_Angle + s_Step, c_FullTurn);
            // The first frame on this entity has no turned pose before it to blur from.
            const float s_Previous = s_Entity == m_LastEntity ? m_Angle : s_Next;

            m_Angle = s_Next;
            m_LastEntity = s_Entity;
            g_Angles.store(std::bit_cast<uint64_t>(Angles { s_Next, s_Previous }), std::memory_order_relaxed);
            // After the angles, so a job that sees the entity sees them too.
            g_TargetEntity.store(s_Entity);
        }
    }

    void SetSpeed(float p_DegreesPerSecond) {
        g_SpeedDeg.store(p_DegreesPerSecond, std::memory_order_relaxed);
    }

    void Start(uintptr_t p_ModuleBase, bool p_RightBuild) {
        {
            std::scoped_lock s_Lock(g_HookMutex);

            g_Base = p_ModuleBase;
            g_RightBuild = p_RightBuild;
            g_Stopped = false;
            g_Status.store(p_RightBuild ? Status::Off : Status::WrongBuild);
        }

        // A reload after a pinned unload keeps these statics.
        g_FrameHook = FrameHook {};

        const ZMemberDelegate<FrameHook, void(const SGameUpdateEvent&)> s_Delegate(
            &g_FrameHook, &FrameHook::OnFrameUpdate
        );
        Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);
    }

    void Stop() {
        const ZMemberDelegate<FrameHook, void(const SGameUpdateEvent&)> s_Delegate(
            &g_FrameHook, &FrameHook::OnFrameUpdate
        );
        Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdateAlways);

        {
            std::scoped_lock s_Lock(g_HookMutex);

            g_Stopped = true;

            if (g_Created && g_Enabled.load()) {
                ApplyHooks(false);
            }

            g_Enabled.store(false);
            g_TargetEntity.store(0);
            g_Status.store(Status::NotStarted);
        }

        // The DLL is pinned once hooks exist, so this wait is for tidiness, not safety: up to a second for a 47 job
        // already inside the outer detour to leave it.
        for (int i = 0; i < 1000 && g_InFlight.load(std::memory_order_acquire) != 0; ++i) {
            Sleep(1);
        }

        Logger::Info("[Spin] stopped: hooks {}, {} job(s) still inside", g_Created ? "disabled" : "never created",
            g_InFlight.load());
    }

    // Render thread. The box is not saved: off on every launch.
    bool DrawCheckbox() {
        const Status s_Status = g_Status.load();
        const bool s_Usable = s_Status == Status::Off || s_Status == Status::On;
        bool s_Ticked = g_Enabled.load();

        ImGui::BeginDisabled(!s_Usable);

        if (ImGui::Checkbox("Spin", &s_Ticked)) {
            SetEnabled(s_Ticked);
        }

        ImGui::SetItemTooltip("47's body turns in place, only on screen.");
        ImGui::EndDisabled();

        if (const char* s_Problem = ProblemText(s_Status); *s_Problem) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", s_Problem);
        }

        return g_Enabled.load();
    }
}
