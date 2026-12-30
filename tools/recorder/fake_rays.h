// The game's closest-hit ray in a made-up level. It sits at the game's own address in the stand-in exe, so RayCaster's checks,
// its input and output offsets and its release after a frame are tested as compiled. Whether those offsets are the game's can
// only show in the game. Included after the stand-in SDK.
#pragma once

namespace {
    struct Solid {
        V m_Low, m_High;
        uint32_t m_Collidable;
        uintptr_t m_Entity;
    };

    std::vector<Solid> g_Solids;
    std::vector<Solid> SolidPeople(); // the test's own: a box around everybody

    alignas(16) uint8_t g_Collision[0x1000];
    ZCollisionManager* g_CollisionPointer = reinterpret_cast<ZCollisionManager*>(g_Collision);
    int g_Rays = 0, g_ZeroRays = 0, g_Held = 0, g_BadInputs = 0;
    double g_RayTime = 0.; // microseconds in here, which aren't the game's
    uint32_t* LayerMasks() { return reinterpret_cast<uint32_t*>(g_Collision + 0x1E0); }

    // Slab test; the fraction of the way where the ray enters the box, 2 when it misses.
    float Enter(const Solid& s, const float* a, const float* b) {
        const float s_Low[] = { s.m_Low.x, s.m_Low.y, s.m_Low.z }, s_High[] = { s.m_High.x, s.m_High.y, s.m_High.z };
        float s_In = 0.f, s_Out = 1.f;
        for (int i = 0; i < 3; ++i) {
            const float d = b[i] - a[i];
            if (std::fabs(d) < 1e-9f) { if (a[i] < s_Low[i] || a[i] > s_High[i]) return 2.f; continue; }
            const float u = (s_Low[i] - a[i]) / d, v = (s_High[i] - a[i]) / d;
            s_In = std::max(s_In, std::min(u, v));
            s_Out = std::min(s_Out, std::max(u, v));
        }
        return s_In <= s_Out ? s_In : 2.f;
    }

    bool CastFakeRay(void* p_Manager, const uint8_t* p_Input, uint8_t* p_Output) {
        const auto* a = reinterpret_cast<const float*>(p_Input);
        const auto* b = a + 4;
        const auto s_Layer = *reinterpret_cast<const uint32_t*>(p_Input + 0x20);
        const bool s_IsPlain = std::all_of(p_Input + 0x24, p_Input + 0x60, [](uint8_t c) { return c == 0; });
        const bool s_IsAligned = (reinterpret_cast<uintptr_t>(p_Input) | reinterpret_cast<uintptr_t>(p_Output)) % 16 == 0;
        g_BadInputs += !s_IsPlain || !s_IsAligned || p_Manager != g_Collision || s_Layer >= 26;

        // First the game empties the output, and with it drops the reference the last hit took.
        g_BadInputs += *reinterpret_cast<int32_t*>(p_Output + 0x24) != -1 || *reinterpret_cast<int32_t*>(p_Output + 0x50) != -1;
        auto& s_Reference = *reinterpret_cast<uint64_t*>(p_Output + 0x38);
        g_Held -= s_Reference != 0;
        s_Reference = 0;
        p_Output[0x2E] = 0;
        *reinterpret_cast<float*>(p_Output + 0x20) = 1.f;
        *reinterpret_cast<uintptr_t*>(p_Output + 0x30) = 0;
        *reinterpret_cast<uint32_t*>(p_Output + 0x58) = 0;

        if (std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) < 0.000244f) { ++g_ZeroRays; return false; }
        ++g_Rays;
        std::vector<Solid> s_Solids = g_Solids, s_People = SolidPeople();
        s_Solids.insert(s_Solids.end(), s_People.begin(), s_People.end());
        const Solid* s_Best = nullptr;
        float s_Nearest = 1.f;
        for (const Solid& s_Solid : s_Solids) {
            if ((LayerMasks()[s_Layer] >> s_Solid.m_Collidable & 1) == 0) continue;
            if (const float t = Enter(s_Solid, a, b); t <= s_Nearest) { s_Nearest = t; s_Best = &s_Solid; }
        }
        if (!s_Best) return false;
        p_Output[0x2E] = 1;
        *reinterpret_cast<float*>(p_Output + 0x20) = s_Nearest;
        *reinterpret_cast<uintptr_t*>(p_Output + 0x30) = s_Best->m_Entity;
        *reinterpret_cast<uint32_t*>(p_Output + 0x58) = s_Best->m_Collidable;
        s_Reference = 1;
        ++g_Held;
        return true;
    }

    bool FakeRay(void* p_Manager, const uint8_t* p_Input, uint8_t* p_Output) {
        const double s_Start = Now();
        const bool s_IsHit = CastFakeRay(p_Manager, p_Input, p_Output);
        g_RayTime += Now() - s_Start;
        return s_IsHit;
    }

    void MakeCollision() {
        auto* s_Base = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
        uint8_t* s_Function = s_Base + 0x10FB100;
        uint8_t s_Jump[14] = { 0xFF, 0x25, 0, 0, 0, 0 }; // jmp [next 8 bytes]
        const auto s_Target = reinterpret_cast<uintptr_t>(&FakeRay);
        std::memcpy(s_Jump + 6, &s_Target, sizeof(s_Target));
        DWORD s_Old;
        VirtualProtect(s_Function, sizeof(s_Jump), PAGE_EXECUTE_READWRITE, &s_Old);
        std::memcpy(s_Function, s_Jump, sizeof(s_Jump));
        auto** s_Table = reinterpret_cast<uint8_t**>(s_Base + 0x1F55810);
        s_Table[20] = s_Function;
        *reinterpret_cast<void**>(g_Collision) = s_Table;
        LayerMasks()[13] = 0xda020c4f;
        LayerMasks()[5] = 0xca604c7f;
        LayerMasks()[3] = 0xce632fff;
        Globals::CollisionManager = &g_CollisionPointer;
    }
}
