// Off-game test of the real Mods/AimAssist/Src/Recoil.cpp and RecoilMath.h, on a copy of HITMAN3.exe mapped into memory.
// The game's own RecoilWeapon (0x6ecb90), its per-frame update (0x6ec9b0) and its bullet direction (0x7077e0) run for
// real on stand-in objects. The trigger and burst functions need live game objects, so their originals are stand-ins.
// Usage: recoil_test.exe <path to HITMAN3.exe copy>

#include "../spin/game_image.h"

#include "Recoil.cpp"

#include <deque>
#include <thread>

namespace {
    uint8_t* g_Image = nullptr;
    float g_Spread = 0.f;

    uintptr_t Addr(const void* p) { return reinterpret_cast<uintptr_t>(p); }

    // A weapon with the fields and the two virtual calls the game's functions use.
    struct FakeWeapon {
        alignas(16) uint8_t m_Bytes[0xA00] {};
        void* m_Vtable[0x300 / 8] {};

        FakeWeapon(uint64_t p_Owner, const Recoil::RecoilConfig& p_Config, float p_Speed) {
            m_Vtable[0x90 / 8] = reinterpret_cast<void*>(+[](uintptr_t f) { return f + 0x300; });
            m_Vtable[0x270 / 8] = reinterpret_cast<void*>(+[](uintptr_t) { return g_Spread; });
            Set(0x508, static_cast<void*>(m_Vtable));
            Set(0x358, p_Owner);
            Set(0x808, p_Config);
            Set(0x780, p_Speed);
        }
        template <class T> void Set(size_t p_At, T p_Value) { std::memcpy(m_Bytes + p_At, &p_Value, sizeof(T)); }
        FakeWeapon(const FakeWeapon&) = delete;
    };

    // 47's recoil controller as its constructor leaves it (0x2fd8a6), with a straight ease curve.
    struct FakeController {
        alignas(16) uint8_t m_Bytes[0xA0] {};
        static inline void* g_Curve[2] = { nullptr, reinterpret_cast<void*>(+[](void*, float t) { return t; }) };

        FakeController() {
            for (size_t a : { 0x20, 0x24, 0x28, 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44 }) Set(a, 1.f);
            Set(0x60, static_cast<void*>(g_Curve));
            Set(0x78, static_cast<void*>(g_Curve));
        }
        template <class T> void Set(size_t p_At, T p_Value) { std::memcpy(m_Bytes + p_At, &p_Value, sizeof(T)); }
        float Get(size_t p_At) const { float v; std::memcpy(&v, m_Bytes + p_At, 4); return v; }

        // One shot through the game's function, then ours, as the SDK detour does.
        void Shoot(FakeWeapon& p_Weapon) {
            const uintptr_t s_Ref[2] = { 0, Addr(p_Weapon.m_Bytes) };
            reinterpret_cast<void (*)(void*, const void*)>(g_Image + 0x6ecb90)(m_Bytes, s_Ref);
            Recoil::OnKick(reinterpret_cast<ZHM5WeaponRecoilController*>(m_Bytes), Addr(p_Weapon.m_Bytes));
        }
        void Update(float p_Seconds) {
            int64_t s_Event[4] = { 0, 0, 0, static_cast<int64_t>(p_Seconds * 1048576.f) };
            reinterpret_cast<void (*)(void*, const void*)>(g_Image + 0x6ec9b0)(m_Bytes, s_Event);
        }
    };

    // right, up, random up, random right, delay, recovery, fraction, kick time, max (chunk0patch4 repository)
    constexpr Recoil::RecoilConfig c_Silverballer { 0.05f, 0.75f, 0.1f, 0.1f, 0.01f, 0.4f, 0.f, 0.055f, 4.f };
    constexpr Recoil::RecoilConfig c_Smg { 0.05f, 0.17f, 0.05f, 0.17f, 0.01f, 0.5f, 1.f, 0.08f, 2.5f };
    constexpr Recoil::RecoilConfig c_Magnum { 1.f, 5.f, 0.05f, 0.f, 0.01f, 0.7f, 0.6f, 0.03f, 40.f };
    constexpr Recoil::RecoilConfig c_Shotgun { 0.f, 8.f, 0.2f, 0.4f, 0.01f, 0.3f, 0.4f, 0.05f, 20.f };
    constexpr Recoil::RecoilConfig c_NoMax { 0.05f, 1.f, 0.1f, 0.1f, 0.01f, 1.f, 0.f, 0.055f, 0.f };

    struct Curve { float m_PeakUp = 0.f, m_Right = 0.f, m_EndUp = 0.f; };

    Curve OneShot(int p_Slider, const Recoil::RecoilConfig& p_Config) {
        Recoil::SetSlider(p_Slider);
        FakeWeapon w(1, p_Config, 10000.f);
        FakeController c;
        c.Shoot(w);
        Curve r;
        for (int i = 0; i < 200; ++i) {
            c.Update(0.01f);
            if (-c.Get(0x54) > r.m_PeakUp) r = { -c.Get(0x54), c.Get(0x50), 0.f };
            if (i == 72) r.m_EndUp = -c.Get(0x54);
        }
        return r;
    }

    void Lock(bool p_OnHead, Recoil::Vec3 p_Head, Recoil::Vec3 p_Velocity = {}) {
        Recoil::PublishLock({ true, p_OnHead, p_Head, p_Velocity, 47 });
    }

    void KickTests() {
        std::printf("\nslider, the game's own recoil code\n");
        for (const auto& s_Gun : { c_Silverballer, c_Smg, c_Magnum, c_Shotgun, c_NoMax }) {
            FakeWeapon w(1, s_Gun, 10000.f);
            FakeController a, b;
            const uintptr_t s_Ref[2] = { 0, Addr(w.m_Bytes) };
            auto* s_Seed = reinterpret_cast<uint32_t*>(g_Image + 0x29abbdc);
            *s_Seed = 47;
            reinterpret_cast<void (*)(void*, const void*)>(g_Image + 0x6ecb90)(a.m_Bytes, s_Ref);
            *s_Seed = 47;
            Recoil::SetSlider(50);
            b.Shoot(w);
            if (std::memcmp(a.m_Bytes, b.m_Bytes, sizeof(a.m_Bytes)) != 0) { Check(false, "50 changes a byte"); return; }
        }
        Check(true, "50: every byte of the controller as the game left it, 5 guns");

        const Curve s_Zero = OneShot(0, c_Magnum), s_Half = OneShot(25, c_Magnum), s_Real = OneShot(50, c_Magnum);
        Check(s_Zero.m_PeakUp == 0.f && s_Zero.m_Right == 0.f, "0: the view doesn't move, magnum");
        Check(std::fabs(s_Real.m_PeakUp - 5.f) < 0.1f, "50: the magnum's own 5 deg", std::fabs(s_Real.m_PeakUp - 5.f));
        Check(std::fabs(s_Half.m_PeakUp - s_Real.m_PeakUp / 2) < 0.05f, "25: half of it");
        for (const auto& s_Gun : { c_Silverballer, c_Smg, c_NoMax }) {
            const Curve s_Full = OneShot(100, s_Gun);
            const float e = std::max({ std::fabs(s_Full.m_PeakUp - s_Real.m_PeakUp), std::fabs(s_Full.m_Right - s_Real.m_Right),
                std::fabs(s_Full.m_EndUp - s_Real.m_EndUp) });
            Check(e < 0.06f, "100: a weak gun kicks, drifts right and recovers like the magnum", e);
        }
        const Curve s_Up = OneShot(75, c_Silverballer);
        Check(s_Up.m_PeakUp > 2.7f && s_Up.m_PeakUp < 3.1f, "75: halfway between its own and the magnum's");
        Check(std::fabs(OneShot(100, c_Shotgun).m_PeakUp - 8.f) < 0.15f, "100: a gun that kicks harder keeps its own kick");

        // Full auto with nothing pulling back: 900 rounds a minute for 10 s.
        for (int s_Slider : { 50, 75, 100 }) {
            Recoil::SetSlider(s_Slider);
            FakeWeapon w(1, c_Smg, 10000.f);
            FakeController c;
            float s_Most = 0.f;
            for (int i = 0; i < 1000; ++i) {
                if (i % 7 == 0) c.Shoot(w);
                c.Update(0.01f);
                s_Most = std::max(s_Most, std::hypot(c.Get(0x50), c.Get(0x54)));
            }
            Check(s_Most <= std::lerp(2.5f, 40.f, (s_Slider - 50) / 50.f) + 0.3f, "full auto stays under the limit, reached", s_Most);
        }

        Recoil::SetSlider(100);
        FakeWeapon w(1, c_Silverballer, 10000.f);
        FakeController c;
        const uintptr_t s_Ref[2] = { 0, Addr(w.m_Bytes) };
        reinterpret_cast<void (*)(void*, const void*)>(g_Image + 0x6ecb90)(c.m_Bytes, s_Ref);
        c.Set(0x30, 9.f);
        const FakeController s_Before = c;
        Recoil::OnKick(reinterpret_cast<ZHM5WeaponRecoilController*>(c.m_Bytes), Addr(w.m_Bytes));
        Check(std::memcmp(c.m_Bytes, s_Before.m_Bytes, sizeof(c.m_Bytes)) == 0 && *Recoil::SliderProblem(),
            "controller and gun disagree (a wrong offset): nothing written, the menu says so");
        c.Set(0x30, 4.f);
        c.Set(0x48, std::nanf(""));
        const FakeController s_Nan = c;
        Recoil::OnKick(reinterpret_cast<ZHM5WeaponRecoilController*>(c.m_Bytes), Addr(w.m_Bytes));
        Check(std::memcmp(c.m_Bytes, s_Nan.m_Bytes, sizeof(c.m_Bytes)) == 0, "NaN kick: nothing written");
        Recoil::SetSlider(50);
    }

    void DirectionTests() {
        std::printf("\nbullet direction, through the hook\n");
        const auto s_Fire = [](FakeWeapon& w, Recoil::Vec3 p_Start, float* p_Out) {
            alignas(16) const float s_Start[4] = { p_Start[0], p_Start[1], p_Start[2], 1.f };
            alignas(16) const float s_Target[4] = { 0.f, 1500.f, 0.f, 1.f }; // the crosshair, straight along +y
            return reinterpret_cast<Recoil::DirectionFn>(g_Image + 0x7077e0)(Addr(w.m_Bytes), p_Out, s_Start, s_Target, 0.5f);
        };
        alignas(16) float s_Out[4];
        FakeWeapon w(47, c_Silverballer, 10000.f), s_Npc(48, c_Silverballer, 10000.f);
        g_Spread = 0.f;

        Recoil::ClearLock();
        Check(s_Fire(w, {}, s_Out) == s_Out && s_Out[1] > 0.9999f, "no lock: the game's own direction, out returned");
        g_Spread = 6.f;
        float s_Widest = 0.f;
        for (int i = 0; i < 500; ++i) { s_Fire(w, {}, s_Out); s_Widest = std::max(s_Widest, std::acos(std::min(s_Out[1], 1.f)) * 57.2958f); }
        Check(s_Widest > 4.f && s_Widest < 6.1f, "no lock: the game's spread is there (6 deg asked), widest deg", s_Widest);

        float s_Worst = 0.f;
        for (int i = 0; i < 500; ++i) {
            const Recoil::Vec3 s_Head { Rand(-20, 20), Rand(5, 60), Rand(-5, 5) }, s_Start { Rand(-1, 1), Rand(-1, 1), Rand(-1, 1) };
            Lock(false, s_Head);
            const bool s_Same = s_Fire(w, s_Start, s_Out) == s_Out;
            float s_Distance = 0.f, s_Miss = 0.f;
            for (int a = 0; a < 3; ++a) s_Distance += (s_Head[a] - s_Start[a]) * (s_Head[a] - s_Start[a]);
            s_Distance = std::sqrt(s_Distance);
            for (int a = 0; a < 3; ++a) s_Miss += std::pow(s_Start[a] + s_Out[a] * s_Distance - s_Head[a], 2.f);
            s_Worst = std::max(s_Worst, s_Same && s_Out[3] == 0.f ? std::sqrt(s_Miss) : 99.f);
        }
        Check(s_Worst < 1e-3f, "locked, 6 deg spread, any start: through the head, worst miss m", s_Worst);

        FakeWeapon s_Slow(47, c_Shotgun, 500.f);
        Lock(false, { 0, 50, 0 }, { 4, 0, 0 });
        s_Fire(s_Slow, {}, s_Out);
        Check(std::fabs(s_Out[0] / s_Out[1] * 50.f - 0.4f) < 0.01f, "500 m/s at a runner 50 m off: 0.4 m ahead");

        const auto s_IsGames = [&](FakeWeapon& p_Weapon) { g_Spread = 0.f; s_Fire(p_Weapon, {}, s_Out); return s_Out[1] > 0.9999f; };
        Lock(true, { 30, 30, 0 });
        Check(s_IsGames(s_Npc), "locked, someone else's gun: the game's direction");
        Lock(true, { std::nanf(""), 30, 0 });
        Check(s_IsGames(w), "NaN head: the game's direction");
        Lock(true, { 0.1f, 0, 0 });
        Check(s_IsGames(w), "head on top of the muzzle: the game's direction");
        Lock(true, { 30, 30, 0 }, { std::numeric_limits<float>::infinity(), 0, 0 });
        s_Slow.Set(0x780, std::nanf(""));
        Check(s_IsGames(w), "infinite velocity: the game's direction");
        Lock(true, { 30, 30, 0 });
        Sleep(130);
        Check(s_IsGames(w), "lock older than 100 ms (pause, menu, loading): the game's direction");
        Lock(true, { 30, 30, 0 });
        Recoil::ClearLock();
        Check(s_IsGames(w), "lock cleared: the game's direction at once");

        // One thread publishes heads on x = y, others shoot: a torn head would leave that line.
        std::atomic<bool> s_Stop { false };
        std::atomic<int> s_Torn { 0 }, s_Shots { 0 };
        std::vector<std::thread> s_Threads;
        for (int t = 0; t < 4; ++t) s_Threads.emplace_back([&] {
            alignas(16) const float s_Start[4] = { 0, 0, 0, 1 }, s_Target[4] = { 0, 1500, 0, 1 };
            alignas(16) float o[4];
            while (!s_Stop) {
                Recoil::DirectionDetour(Addr(w.m_Bytes), o, s_Start, s_Target, 0.f);
                ++s_Shots;
                if (std::fabs(o[0] - o[1]) > 1e-5f && o[1] < 0.9999f) ++s_Torn;
            }
        });
        for (int i = 0; i < 300000 || s_Shots <= 1000; ++i) { const float v = 5.f + i % 97; Lock(true, { v, v, 0 }); }
        s_Stop = true;
        for (auto& t : s_Threads) t.join();
        Check(s_Torn == 0 && s_Shots > 1000, "4 threads shooting while the head is published: never half a head");
    }

    // The game's trigger: a click makes a pending bit, the pending bit fires.
    int g_Fired = 0;
    uint64_t FakeTrigger(uintptr_t p_Control, const uintptr_t*, int32_t p_Hand) {
        auto& f = *reinterpret_cast<uint8_t*>(p_Control + 0x18 + 4 * p_Hand);
        if (f & 9) { ++g_Fired; f &= ~8; }
        return 7;
    }

    void TriggerTests() {
        std::printf("\nWait mode, through the hooks\n");
        Recoil::g_OrigTrigger = &FakeTrigger;
        Recoil::g_KickEndTicks = 0;
        alignas(8) uint8_t s_Control[0x100] {};
        uintptr_t s_Hands[4] = { 100, 0, 0, 0 };
        uint8_t& f = s_Control[0x18];
        const auto s_Frame = [&] { return Recoil::TriggerDetour(Addr(s_Control), s_Hands, 0); };
        const auto s_Click = [&] { f |= 8 | 4; };
        const auto s_Reset = [&] { f = 0; g_Fired = 0; Recoil::ClearLock(); s_Frame(); };

        Recoil::SetMode(Recoil::Mode::AlwaysHit);
        s_Reset(); Lock(false, { 0, 9, 0 }); s_Click();
        Check(s_Frame() == 7 && g_Fired == 1, "Always hit, aim off the head: fires at once");

        Recoil::SetMode(Recoil::Mode::Wait);
        s_Reset(); s_Click(); s_Frame();
        Check(g_Fired == 1, "Wait, no lock: fires at once");
        s_Reset(); Lock(true, { 0, 9, 0 }); s_Click(); s_Frame();
        Check(g_Fired == 1, "Wait, on the head: fires at once");
        s_Reset(); s_Click();
        for (int i = 0; i < 10; ++i) { Lock(false, { 0, 9, 0 }); s_Frame(); f &= ~4; }
        Check(g_Fired == 0 && (f & 8), "Wait, off the head: held, the click is kept");
        Lock(true, { 0, 9, 0 }); s_Frame();
        Check(g_Fired == 1 && !(f & 8), "aim back: fires once");
        for (int i = 0; i < 5; ++i) { Lock(true, { 0, 9, 0 }); s_Frame(); }
        Check(g_Fired == 1, "and not again");

        s_Reset(); Lock(true, { 0, 9, 0 });
        Recoil::g_KickEndTicks = Recoil::NowTicks() + 20'000'000; s_Click(); s_Frame();
        Check(g_Fired == 0, "on the head but the last kick hasn't reached the view yet: held");
        Sleep(25); Lock(true, { 0, 9, 0 }); f &= ~4; s_Frame();
        Check(g_Fired == 1, "kick over: fires");

        s_Reset(); Lock(false, { 0, 9, 0 }); s_Click(); s_Frame(); f &= ~4;
        Recoil::ClearLock(); s_Frame();
        Check(g_Fired == 0 && f == 0, "lock ends with the button up: the click is forgotten, other bits kept");
        const auto s_ForgetWith = [&](uint8_t p_OtherHand, uint8_t p_Aiming) {
            s_Reset(); Lock(false, { 0, 9, 0 }); s_Click(); s_Frame(); f &= ~4;
            s_Control[0x1c] = p_OtherHand; s_Control[0x60] = p_Aiming; s_Control[0x6e] = s_Control[0x6f] = 1;
            s_Control[0x6d] = s_Control[0x70] = 0xAA;
            Recoil::ClearLock(); s_Frame();
            const int s_Raise = s_Control[0x6e] + s_Control[0x6f];
            const bool s_Ok = f == 0 && g_Fired == 0 && s_Control[0x1c] == p_OtherHand && s_Control[0x6d] == 0xAA && s_Control[0x70] == 0xAA;
            s_Control[0x1c] = s_Control[0x60] = 0;
            return s_Ok ? s_Raise : -1;
        };
        Check(s_ForgetWith(0, 0) == 0, "click forgotten, not aiming: the raised gun is let down, nothing around it touched");
        Check(s_ForgetWith(1, 0) == 2, "click forgotten, other hand's button down: the gun stays up");
        Check(s_ForgetWith(0, 1) == 2, "click forgotten while aiming: the gun stays up");
        s_Reset(); Lock(false, { 0, 9, 0 }); s_Click(); f |= 1; s_Frame(); f &= ~4;
        Recoil::ClearLock(); s_Frame();
        Check(g_Fired == 1, "lock ends with the button down: normal shooting");
        s_Reset(); Lock(false, { 0, 9, 0 }); s_Click(); s_Frame(); f &= ~4;
        s_Hands[0] = 200; Lock(true, { 0, 9, 0 }); s_Frame();
        Check(g_Fired == 0 && f == 0, "gun changed: the click is forgotten");
        s_Reset(); Lock(false, { 0, 9, 0 }); s_Click(); s_Frame(); f &= ~4;
        Sleep(150); Lock(true, { 0, 9, 0 }); s_Frame();
        Check(g_Fired == 0 && f == 0, "pause in between: the click is forgotten");
        s_Reset(); s_Click();
        for (int i = 0; i < 70; ++i) { Lock(false, { 0, 9, 0 }); s_Frame(); f &= ~4; Sleep(16); }
        Check(g_Fired == 0 && f == 0, "aim never comes back: forgotten after a second");
        s_Click(); Lock(true, { 0, 9, 0 }); s_Frame();
        Check(g_Fired == 1, "the next click works");

        static int s_Bursts; static float s_Seconds;
        s_Bursts = 0;
        Recoil::g_OrigPending = +[](uintptr_t, uint64_t, float s) -> uint64_t { ++s_Bursts; s_Seconds = s; return 0; };
        FakeWeapon w(47, c_Smg, 10000.f), n(48, c_Smg, 10000.f);
        const auto s_Burst = [&](FakeWeapon& p_Weapon, uint32_t p_Fired, uint32_t p_ToFire) {
            p_Weapon.Set(0x940, p_Fired); p_Weapon.Set(0x938, p_ToFire);
            const int s_Before = s_Bursts;
            reinterpret_cast<Recoil::PendingFn>(g_Image + 0x708440)(Addr(p_Weapon.m_Bytes), 0, 0.016f);
            return s_Bursts != s_Before;
        };
        Lock(false, { 0, 9, 0 });
        Check(!s_Burst(w, 3, 30), "full auto, aim off: next bullet held");
        Check(s_Burst(w, 30, 30) && s_Burst(w, 0, 30), "nothing left to fire, or the first bullet: not held");
        Check(s_Burst(n, 3, 30) && s_Seconds == 0.016f, "someone else's gun: never held, frame time passed on");
        Lock(true, { 0, 9, 0 });
        Check(s_Burst(w, 3, 30), "aim back: goes on");
        Recoil::ClearLock();
        Check(s_Burst(w, 3, 30), "no lock: goes on");
        Recoil::SetMode(Recoil::Mode::AlwaysHit);
        Lock(false, { 0, 9, 0 });
        Check(s_Burst(w, 3, 30), "Always hit: never held");
        Recoil::ClearLock();
    }

    // The aimbot's tracking law (AimAssist.cpp StepTracking: v = k (e - g c), 2 frames of lag, strength 0.4) against the
    // game's recoil at slider 100. A model of our loop, not its code.
    struct Fight { float m_WorstError = 0.f, m_LongestWait = 0.f; int m_Shots = 0; };

    Fight Model(float p_Fps, float p_ShotGap, float p_Distance, bool p_Wait, bool p_SoftStart, float p_Share) {
        Recoil::SetSlider(100);
        FakeWeapon w(1, c_Smg, 10000.f);
        FakeController c;
        const float dt = 1.f / p_Fps;
        float x = 0.f, y = 0.f; // the camera without the recoil offset, the head at 0
        std::deque<std::pair<float, float>> s_Queue(2, { 0.f, 0.f });
        std::pair<float, float> s_Sent { 0.f, 0.f };
        Fight r;
        float s_Next = 0.2f, s_KickEnd = 0.f, s_WaitSince = 0.f;
        for (float t = 0.f; t < 6.f; t += dt) {
            const auto s_In = s_Queue.front();
            s_Queue.pop_front();
            c.Update(dt);
            x += s_In.first; y += s_In.second;
            if (std::fabs(s_In.first) > 1e-4f) { x += c.Get(0x50); y += c.Get(0x54); c.Set(0x50, 0.f); c.Set(0x54, 0.f); }
            const float ex = -(x + c.Get(0x50)), ey = -(y + c.Get(0x54)), e = std::hypot(ex, ey);
            r.m_WorstError = std::max(r.m_WorstError, e);
            const float s_Cap = std::min(p_SoftStart ? 1.f + p_Share * 5.1f : 1e9f, 720.f * std::min(dt, 1.f / 30.f));
            float vx = 0.4f * (ex - s_Sent.first), vy = 0.4f * (ey - s_Sent.second);
            const float v = std::hypot(vx, vy);
            if (v > s_Cap) { vx *= s_Cap / v; vy *= s_Cap / v; }
            s_Sent = { vx, vy };
            s_Queue.push_back(s_Sent);
            if (t >= s_Next) {
                if (!p_Wait || (t >= s_KickEnd && Recoil::IsOnHead(e, p_Distance))) {
                    if (r.m_Shots > 0) r.m_LongestWait = std::max(r.m_LongestWait, t - s_WaitSince);
                    c.Shoot(w);
                    ++r.m_Shots;
                    s_KickEnd = t + 0.01f + 0.03f;
                    s_WaitSince = s_Next = t + p_ShotGap;
                }
            }
        }
        return r;
    }

    void FightTests() {
        std::printf("\nmodel: the lock against a Desert Eagle kick on every bullet of a 900 rpm gun\n");
        for (float s_Fps : { 60.f, 165.f }) {
            const Fight s_Old = Model(s_Fps, 0.066f, 10.f, false, true, 0.f);
            const Fight s_Soft = Model(s_Fps, 0.066f, 10.f, false, true, 0.5f), s_Full = Model(s_Fps, 0.066f, 10.f, false, false, 0.f);
            std::printf("  %3.0f fps, Always hit: worst error %.1f deg soft start (%.1f without the raise), %.1f deg after it\n",
                s_Fps, s_Soft.m_WorstError, s_Old.m_WorstError, s_Full.m_WorstError);
            Check(std::max(s_Soft.m_WorstError, s_Full.m_WorstError) < 4.f + 4.f * 5.f, "stays inside the smallest cone (4 deg) plus the allowance");
            for (float s_Distance : { 5.f, 10.f, 30.f, 50.f }) {
                const Fight s_Wait = Model(s_Fps, 0.066f, s_Distance, true, false, 0.f);
                std::printf("  %3.0f fps, Wait, %2.0f m: %d shots in 6 s, longest wait %.2f s\n", s_Fps, s_Distance, s_Wait.m_Shots, s_Wait.m_LongestWait);
                Check(s_Wait.m_Shots > 5 && s_Wait.m_LongestWait < 1.f, "every held click fires within the second");
            }
        }
        Recoil::SetSlider(50);
    }
}

int main(int argc, char** argv) {
    g_Image = argc > 1 ? MapImage(argv[1]) : nullptr;
    if (!g_Image) return 2;

    g_Image[0x708440] ^= 1;
    Recoil::CreateHooksEarly(Addr(g_Image), true);
    Check(!Recoil::g_Created && g_Image[0x7077e0] == 0x48, "unexpected code at one address: no hook at all");
    g_Image[0x708440] ^= 1;
    Recoil::CreateHooksEarly(Addr(g_Image), false);
    Check(!Recoil::g_Created && *Recoil::SliderProblem(), "wrong build: no hook, the menu says so");
    Recoil::CreateHooksEarly(Addr(g_Image), true);
    Check(Recoil::g_Created && g_Image[0x7077e0] == 0x48, "hooks created, disabled");
    Recoil::Start();
    Check(g_Image[0x7077e0] == 0xE9 && g_Image[0x6eb710] == 0xE9 && g_Image[0x708440] == 0xE9 && !*Recoil::ModeProblem(), "hooks on");

    KickTests();
    DirectionTests();
    TriggerTests();
    FightTests();
    Recoil::LogFrame(false);
    Sleep(1050);
    Recoil::LogFrame(false);

    Recoil::Stop();
    Check(g_Image[0x7077e0] == 0x48 && g_Image[0x6eb710] == 0x48 && g_Image[0x708440] == 0x48, "stopped: the game's code is back");
    std::printf("\n%s\n", g_Failed ? "FAILED" : "all passed");
    return g_Failed != 0;
}
