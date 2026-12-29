// Off-game test of the real Mods/AimAssist/Src/Spin.cpp: its pattern scan, its MinHook hooks and its detours, on a copy
// of HITMAN3.exe mapped into memory. The inner function (0xe72ee0) is the game's own code. The outer one (0x11cf7d0) is
// hooked too, but its original is replaced by a stand-in, because it needs live game objects.
// Usage: spin_hook_test.exe <path to HITMAN3.exe copy>

#include "game_image.h"

#include "Spin.cpp"

#include <thread>

namespace {
    constexpr float c_Full = 6.2831853f;

    struct Job {
        void* m_Entity;
        std::vector<SkinArgs*> m_Calls;
        std::vector<std::vector<float>> m_Out;
        uint32_t m_BoneCount = c_Bones;
    };

    uint8_t* g_Image = nullptr;

    // Calls the hooked inner function as the game's outer one does, once per pose.
    uint64_t FakeOuter(void* p_Job) {
        Job& j = *static_cast<Job*>(p_Job);
        for (SkinArgs* a : j.m_Calls) {
            auto& m = j.m_Out.emplace_back(c_Bones * 12, -777.f);
            reinterpret_cast<SkinFn>(g_Image + 0xe72ee0)(0, reinterpret_cast<uint64_t>(m.data()), j.m_BoneCount,
                reinterpret_cast<uint64_t>(a->b.data()), reinterpret_cast<uint64_t>(a->h.data()), 0, 0);
        }
        return 0x1234;
    }

    void Frame(double p_Seconds) { Spin::g_FrameHook.OnFrameUpdate(SGameUpdateEvent { { p_Seconds } }); }

    Spin::Angles Now() { return std::bit_cast<Spin::Angles>(Spin::g_Angles.load()); }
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

    Rig r = MakeRig();
    Pose p = MakePose(true);
    Pose p2 = MakePose(true);
    const Pose s_Before = p;
    SkinArgs a = MakeSkinArgs(p, r), a2 = MakeSkinArgs(p2, r);
    const auto s_Plain = Skin(g_Image, p, r), s_Plain2 = Skin(g_Image, p2, r);

    Spin::Start(reinterpret_cast<uintptr_t>(g_Image), true);
    Spin::SetTicked(Spin::g_SpinTicked, true);
    Check(Spin::g_Status.load() == Spin::Status::On && Spin::g_OuterTarget == g_Image + 0x11cf7d0 &&
        Spin::g_InnerTarget == g_Image + 0xe72ee0, "both patterns found once at the expected RVAs, hooks on");
    Check(g_Image[0x11cf7d0] == 0xE9 && g_Image[0xe72ee0] == 0xE9, "both prologues patched");
    Spin::g_OrigOuter = &FakeOuter;

    const auto Run = [](Job& j) { return Spin::OuterDetour(&j); };

    {
        Job j { &s_Entity47, { &a } };
        Run(j);
        Check(j.m_Out[0] == s_Plain, "before the first game frame: 47 unturned");
    }

    Frame(0.1);
    Check(std::fabs(Now().m_Current - 72.f / 360.f * c_Full) < 1e-4f && Now().m_Previous == Now().m_Current,
        "first frame: 0.1 s at 720 deg/s = 72 deg, previous = current");
    Frame(0.05);
    Check(std::fabs(Now().m_Current - 108.f / 360.f * c_Full) < 1e-4f &&
        std::fabs(Now().m_Previous - 72.f / 360.f * c_Full) < 1e-4f, "second frame: previous = last frame's current");

    {
        Job j { &s_Entity47, { &a, &a2 } };
        const uint64_t s_Rax = Run(j);
        const float e0 = SkinError(s_Plain, j.m_Out[0], Now().m_Current);
        const float e1 = SkinError(s_Plain2, j.m_Out[1], Now().m_Previous);
        Check(e0 < c_Tolerance, "47, call 0: original then the current angle", e0);
        Check(e1 < c_Tolerance, "47, call 1: original then the previous angle", e1);
        Check(s_Rax == 0x1234, "the outer return value is passed through");
        Check(p.m_Data == s_Before.m_Data && a.h == MakeSkinArgs(p, r).h, "the game's pose and header weren't written");
        Check(Spin::g_InFlight.load() == 0 && !Spin::t_InPlayerJob, "job state cleared afterwards");
    }
    {
        Job j { &s_EntityNpc, { &a } };
        Run(j);
        Check(j.m_Out[0] == s_Plain, "another entity: bit-identical to unhooked");
    }

    const auto Falls = [&](const char* p_What, SkinArgs& p_Args, Spin::PoseResult p_Result, const std::vector<float>& p_Want) {
        Job j { &s_Entity47, { &p_Args } };
        Run(j);
        Check(j.m_Out[0] == p_Want && Spin::g_PoseResult.load() == p_Result, p_What);
    };
    {
        Rig s_Two = r;
        s_Two.m_Parents[9] = -1;
        SkinArgs s_Args = MakeSkinArgs(p, s_Two);
        Falls("second root: passed through unturned", s_Args, Spin::PoseResult::NotOneRoot, Skin(g_Image, p, s_Two));

        SkinArgs s_Short = MakeSkinArgs(p, r);
        const void* s_End = r.m_Parents.data() + c_Bones - 1;
        std::memcpy(s_Short.b.data() + 0x80, &s_End, 8);
        Falls("short parent table: passed through unturned", s_Short, Spin::PoseResult::BadParentTable, s_Plain);

        SkinArgs s_Empty = MakeSkinArgs(p, r);
        std::memset(s_Empty.h.data() + 0x10, 0, 4);
        Falls("empty pose: the game's own early return", s_Empty, Spin::PoseResult::BadBoneCount,
            std::vector<float>(c_Bones * 12, -777.f));

        Job j { &s_Entity47, { &a } };
        j.m_BoneCount = c_Bones - 1;
        Run(j);
        Check(Spin::g_PoseResult.load() == Spin::PoseResult::BadBoneCount, "count differs from nBoneCount: passed through");

        // Straight at the copy: the game itself would crash on this pose.
        Check(Spin::CopyTurnedPose(0x10, reinterpret_cast<uintptr_t>(a.b.data()), c_Bones, { 0, 1 }) ==
            Spin::PoseResult::Fault, "unreadable pose: caught, not a crash");
    }
    {
        // Workers skin 47 while this thread, as the game thread, keeps turning him. Every result has to be a clean yaw
        // of the original by some angle, and the pair of calls in one job a frame apart.
        std::atomic<bool> s_Stop { false };
        std::atomic<int> s_Bad { 0 }, s_Jobs { 0 };
        std::vector<std::thread> s_Threads;
        for (int t = 0; t < 8; ++t) {
            s_Threads.emplace_back([&] {
                while (!s_Stop) {
                    Job j { &s_Entity47, { &a, &a2 } };
                    Run(j);
                    const auto Angle = [](const std::vector<float>& f, const std::vector<float>& g) {
                        return std::atan2(f[12] * g[16] - f[16] * g[12], f[12] * g[12] + f[16] * g[16]);
                    };
                    const float x = Angle(s_Plain, j.m_Out[0]), y = Angle(s_Plain2, j.m_Out[1]);
                    const float s_Gap = std::remainder(x - y - 0.01f * 720.f / 360.f * c_Full, c_Full);
                    s_Bad += SkinError(s_Plain, j.m_Out[0], x) > 1e-3f || SkinError(s_Plain2, j.m_Out[1], y) > 1e-3f ||
                        std::fabs(s_Gap) > 1e-3f;
                    ++s_Jobs;
                }
            });
        }
        Frame(0.01);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        s_Bad = 0; // jobs that began before the 0.01 s frames
        for (int n = 0; n < 200000 || s_Jobs <= 1000; ++n) Frame(0.01);
        s_Stop = true;
        for (auto& t : s_Threads) t.join();
        std::printf("  8 threads, %d jobs, %d bad\n", s_Jobs.load(), s_Bad.load());
        Check(s_Bad == 0 && s_Jobs > 1000, "worker threads against a moving angle");
    }

    s_Scene.m_LoadingStage = ESceneLoadingStage::eLoading_None;
    Frame(0.1);
    {
        Job j { &s_Entity47, { &a } };
        Run(j);
        Check(j.m_Out[0] == s_Plain && Spin::g_TargetEntity.load() == 0, "scene not playing: unturned");
    }
    s_Scene.m_LoadingStage = ESceneLoadingStage::eLoading_ScenePlaying;
    Frame(0.1);
    Check(Now().m_Previous == Now().m_Current, "back in play: previous = current again");
    SDK()->m_Player = nullptr;
    Frame(0.1);
    Check(Spin::g_TargetEntity.load() == 0, "no player: no target");
    SDK()->m_Player = &s_Player;
    Frame(0.1);

    Spin::SetTicked(Spin::g_SpinTicked, false);
    Check(g_Image[0x11cf7d0] == 0x40 && g_Image[0xe72ee0] == 0x48 && Skin(g_Image, p, r) == s_Plain,
        "untick: the game's own bytes are back");
    Spin::SetTicked(Spin::g_SpinTicked, true);
    Frame(0.1);
    {
        Job j { &s_Entity47, { &a } };
        Run(j);
        const float e = SkinError(s_Plain, j.m_Out[0], Now().m_Current);
        Check(e < c_Tolerance, "tick again: spins again", e);
    }

    std::printf("\nlook down\n");
    const auto Tick = [](std::atomic<bool>& p_Box, bool p_On) { Spin::SetTicked(p_Box, p_On); };
    const auto Patched = [] { return g_Image[0x11cf7d0] == 0xE9 && g_Image[0xe72ee0] == 0xE9; };
    Tick(Spin::g_SpinTicked, false);

    Rig f = MakeFigureRig();
    Pose g = MakeFigurePose();
    const Pose s_FigureBefore = g;
    const BoneMap s_Map = MakeBoneMap(FigureIds());
    // The real rig object: its vtable first, its bone map at +0x128.
    const auto MakeFigureArgs = [&](const BoneMap& p_Map) {
        SkinArgs s_Args = MakeSkinArgs(g, f);
        const void* s_Vtable = g_Image + 0x1F12268;
        std::memcpy(s_Args.b.data(), &s_Vtable, 8);
        std::memcpy(s_Args.b.data() + 0x128, p_Map.m_Header.data(), p_Map.m_Header.size());
        return s_Args;
    };
    SkinArgs s_Figure = MakeFigureArgs(s_Map);
    const auto s_FigurePlain = Skin(g_Image, g, f);
    const auto s_FigureModel = Model(g_Image, g, f);
    float s_AxisRaw[3] = {};
    Spin::LeftAxis(g.m_Data.data(), f.m_Parents.data(), c_Bones, c_LeftThigh, c_RightThigh, s_AxisRaw);
    const Vec s_Axis { s_AxisRaw[0], s_AxisRaw[1], s_AxisRaw[2] };

    const auto Draw = [&](SkinArgs& p_Args) {
        Job j { &s_Entity47, { &p_Args } };
        Run(j);
        return j.m_Out[0];
    };
    const auto Error = [&](const std::vector<float>& p_Drawn, float p_PitchDeg, float p_Yaw) {
        return LookDownError(s_FigurePlain, p_Drawn, s_FigureModel, f, c_Neck, c_Head, s_Axis, p_PitchDeg / 360.f * c_Full, p_Yaw);
    };

    Spin::SetLookDownAngle(60.f);
    Tick(Spin::g_LookDownTicked, true);
    Check(Patched() && !Spin::g_SpinTicked.load(), "Look down alone turns the hooks on, Spin stays off");
    Check(Draw(s_Figure) == s_FigurePlain, "before the next game frame: untouched");
    Frame(0.1);
    float e = Error(Draw(s_Figure), 60.f, 0.f);
    Check(e < c_Tolerance && Spin::g_PitchResult.load() == Spin::PitchResult::Bent, "Look down alone: bent, no yaw", e);
    Check(g.m_Data == s_FigureBefore.m_Data, "the game's pose wasn't written");
    {
        Job j { &s_Entity47, { &s_Figure, &s_Figure } };
        Run(j);
        Check(j.m_Out[0] == j.m_Out[1], "both calls of a job bend the same");
        Job n { &s_EntityNpc, { &s_Figure } };
        Run(n);
        Check(n.m_Out[0] == s_FigurePlain, "another entity: untouched");
    }
    Spin::SetLookDownAngle(30.f);
    e = Error(Draw(s_Figure), 30.f, 0.f);
    Check(e < c_Tolerance, "the slider applies at once", e);

    Tick(Spin::g_SpinTicked, true);
    Frame(0.1);
    Check(Now().m_Current != 0.f && Now().m_Previous == Now().m_Current, "Spin ticked second: first frame previous = current");
    Frame(0.1);
    e = Error(Draw(s_Figure), 30.f, Now().m_Current);
    Check(e < c_Tolerance, "both: bent, then turned", e);

    Tick(Spin::g_SpinTicked, false);
    Frame(0.1);
    e = Error(Draw(s_Figure), 30.f, 0.f);
    Check(Patched() && e < c_Tolerance, "untick Spin first: still bent, faces the normal way", e);
    Tick(Spin::g_SpinTicked, true);
    Frame(0.1);
    Tick(Spin::g_LookDownTicked, false);
    Frame(0.1);
    const auto s_SpinOnly = Draw(s_Figure);
    e = SkinError(s_FigurePlain, s_SpinOnly, Now().m_Current);
    Check(Patched() && e < c_Tolerance, "untick Look down first: still spinning, head normal", e);

    // The same frame's angle from here on, so spin-only can be compared bit for bit.
    Tick(Spin::g_LookDownTicked, true);
    Spin::SetLookDownAngle(0.f);
    Check(Draw(s_Figure) == s_SpinOnly, "angle 0: today's spin, bit for bit");
    Spin::SetLookDownAngle(60.f);
    Check(Draw(s_Figure) != s_SpinOnly, "control: 60 is not");

    const auto SpinsOnly = [&](SkinArgs& p_Args, Spin::PitchResult p_Why, const char* p_What) {
        Check(Draw(p_Args) == s_SpinOnly && Spin::g_PitchResult.load() == p_Why &&
            Spin::g_PoseResult.load() == Spin::PoseResult::Turned, p_What);
    };
    {
        auto s_Ids = FigureIds();
        std::erase_if(s_Ids, [](const auto& x) { return x.first == 7; });
        const BoneMap s_NoHead = MakeBoneMap(s_Ids);
        SkinArgs s_Args = MakeFigureArgs(s_NoHead);
        SpinsOnly(s_Args, Spin::PitchResult::NoBone, "no head ID: spin only");
        Check(!std::strcmp(Spin::ReadBox(Spin::Box::LookDown).m_Note, "on, but not looking down: neck, head or hips not found") &&
            !*Spin::ReadBox(Spin::Box::Spin).m_Note, "the look down box says why, the spin box has nothing to say");

        BoneMap s_Wild = MakeBoneMap(FigureIds());
        const uintptr_t s_Bad = 0x10;
        std::memcpy(s_Wild.m_Header.data() + 0x10, &s_Bad, 8);
        s_Args = MakeFigureArgs(s_Wild);
        SpinsOnly(s_Args, Spin::PitchResult::Fault, "wild map pointer: caught, spin only");

        s_Args = MakeFigureArgs(s_Map);
        std::memset(s_Args.b.data(), 0, 8);
        SpinsOnly(s_Args, Spin::PitchResult::NoMap, "not a bone data object: spin only");
    }

    Tick(Spin::g_SpinTicked, false);
    Tick(Spin::g_LookDownTicked, false);
    Check(!Patched() && Spin::g_TargetEntity.load() == 0 && Skin(g_Image, g, f) == s_FigurePlain,
        "both unticked: the game's own bytes are back");
    Tick(Spin::g_LookDownTicked, true);
    Check(Spin::g_PitchResult.load() == Spin::PitchResult::None, "ticking again clears the old reason");
    Frame(0.1);
    e = Error(Draw(s_Figure), 60.f, 0.f);
    Check(e < c_Tolerance, "Look down again, after a spin: no leftover yaw", e);
    Tick(Spin::g_SpinTicked, true);

    Spin::Stop();
    Check(!Spin::g_SpinTicked.load() && !Spin::g_LookDownTicked.load(), "Stop: both boxes off");
    Check(g_Image[0xe72ee0] == 0x48 && Spin::g_InFlight.load() == 0, "Stop: hooks off");

    std::printf("\n%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    return g_Failed != 0;
}
