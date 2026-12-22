// What the spin and look down hooks add to one skinned entity, on the game's own skinning function. Same set-up as
// tools/spin/spin_hook_test.cpp: the outer function's original is a stand-in, the inner one is the game's.
// Usage: spin_bench.exe <path to HITMAN3.exe copy>
#include "../spin/game_image.h"

#include "Spin.cpp"

#include <algorithm>

namespace {
    uint8_t* g_Image = nullptr;
    std::vector<float> g_Out(c_Bones * 12);

    struct Job { void* m_Entity; SkinArgs* m_Args; };

    uint64_t FakeOuter(void* p_Job) {
        SkinArgs* a = static_cast<Job*>(p_Job)->m_Args;
        return reinterpret_cast<SkinFn>(g_Image + 0xe72ee0)(0, reinterpret_cast<uint64_t>(g_Out.data()), c_Bones,
            reinterpret_cast<uint64_t>(a->b.data()), reinterpret_cast<uint64_t>(a->h.data()), 0, 0);
    }

    template <class F>
    double BestNs(F p_Call) {
        double s_Best = 1e9;
        for (int r = 0; r < 200; ++r) {
            const auto s_Start = std::chrono::steady_clock::now();
            for (int i = 0; i < 500; ++i) p_Call();
            s_Best = std::min(s_Best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - s_Start).count() / 500);
        }
        return s_Best;
    }

    void Frame() { Spin::g_FrameHook.OnFrameUpdate(SGameUpdateEvent { { 0.1 } }); }
}

int main(int argc, char** argv) {
    g_Image = argc > 1 ? MapImage(argv[1]) : nullptr;
    if (!g_Image) return 2;

    ZEntitySceneContext s_Scene;
    ZHitman5Module s_Module { &s_Scene };
    ZHitman5 s_Player;
    int s_Entity47 = 0, s_EntityNpc = 0;
    void* s_Linked = &s_Entity47;
    std::memcpy(s_Player.m_Bytes + 0xC0, &s_Linked, 8);
    Globals::Hitman5Module = &s_Module;
    SDK()->m_Player = &s_Player;

    Rig f = MakeFigureRig();
    Pose g = MakeFigurePose();
    const BoneMap s_Map = MakeBoneMap(FigureIds());
    SkinArgs a = MakeSkinArgs(g, f);
    const void* s_Vtable = g_Image + 0x1F12268;
    std::memcpy(a.b.data(), &s_Vtable, 8);
    std::memcpy(a.b.data() + 0x128, s_Map.m_Header.data(), s_Map.m_Header.size());
    Job s_47 { &s_Entity47, &a }, s_Npc { &s_EntityNpc, &a };

    Spin::Start(reinterpret_cast<uintptr_t>(g_Image), true);
    const double s_Plain = BestNs([&] { FakeOuter(&s_Npc); });
    Spin::SetTicked(Spin::g_SpinTicked, true);
    if (Spin::g_Status.load() != Spin::Status::On) return 3;
    Spin::g_OrigOuter = &FakeOuter;
    Frame(); Frame();
    const double s_NpcHooked = BestNs([&] { Spin::OuterDetour(&s_Npc); });
    const double s_Spun = BestNs([&] { Spin::OuterDetour(&s_47); });
    Spin::SetLookDownAngle(60.f);
    Spin::SetTicked(Spin::g_LookDownTicked, true);
    Frame();
    const double s_Both = BestNs([&] { Spin::OuterDetour(&s_47); });
    const bool s_Bent = Spin::g_PitchResult.load() == Spin::PitchResult::Bent;
    printf("RESULT %d bones, game's skinning alone %.0f ns. Added: any NPC %.0f ns, 47 spinning %.0f ns, 47 spin + look down %.0f ns%s\n",
        static_cast<int>(c_Bones), s_Plain, s_NpcHooked - s_Plain, s_Spun - s_Plain, s_Both - s_Plain, s_Bent ? "" : " (NOT BENT)");
    Spin::Stop();
    return s_Bent ? 0 : 4;
}
