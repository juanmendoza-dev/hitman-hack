#pragma once

// The made-up scenes that are drawn and compared with the saved pictures, see pictures.py. Part of scenarios.cpp.
//   bench.exe <AimAssist.dll> picture                 their names
//   bench.exe <AimAssist.dll> picture <name> <file>   writes that scene's shot (shot.h)
#include "shot.h"

namespace PictureScenes {
    struct View {
        SVector3 m_Position = c_CameraPosition;
        float m_Yaw = 0.f, m_Pitch = 0.f, m_Fov = 60.f; // degrees, FOV top to bottom
    };

    // ---- People ----

    // Where the joints are, in metres from the feet: x ahead, y to their left. In this order, as bone IDs of the headbone test's rig.
    constexpr std::array<int, 16> c_JointIds { 1, 4, 5, 7, 25, 29, 33, 50, 54, 58, 8, 12, 13, 16, 20, 21 };
    using Pose = std::array<V, 16>;
    constexpr Pose c_Standing { {
        { 0.f, 0.f, 0.97f }, { 0.02f, 0.f, 1.32f }, { 0.02f, 0.f, 1.5f }, { 0.05f, 0.f, 1.62f },
        { 0.f, 0.19f, 1.45f }, { -0.02f, 0.25f, 1.17f }, { 0.08f, 0.27f, 0.92f }, { 0.f, -0.19f, 1.45f }, { -0.02f, -0.25f, 1.17f }, { 0.08f, -0.27f, 0.92f },
        { 0.f, 0.1f, 0.93f }, { 0.03f, 0.12f, 0.5f }, { -0.02f, 0.13f, 0.08f }, { 0.f, -0.1f, 0.93f }, { 0.03f, -0.12f, 0.5f }, { -0.02f, -0.13f, 0.08f },
    } };
    constexpr Pose c_Walking { {
        { 0.f, 0.f, 0.94f }, { 0.04f, 0.f, 1.29f }, { 0.05f, 0.f, 1.47f }, { 0.09f, 0.f, 1.59f },
        { 0.02f, 0.19f, 1.42f }, { -0.12f, 0.24f, 1.18f }, { -0.14f, 0.26f, 0.92f }, { 0.04f, -0.19f, 1.42f }, { 0.1f, -0.24f, 1.15f }, { 0.32f, -0.22f, 1.02f },
        { 0.f, 0.1f, 0.91f }, { 0.22f, 0.1f, 0.54f }, { 0.36f, 0.1f, 0.12f }, { 0.f, -0.1f, 0.91f }, { -0.08f, -0.1f, 0.49f }, { -0.36f, -0.1f, 0.18f },
    } };
    constexpr Pose c_Aiming { {
        { 0.f, 0.f, 0.95f }, { 0.02f, 0.f, 1.3f }, { 0.04f, 0.f, 1.48f }, { 0.08f, -0.02f, 1.6f },
        { 0.03f, 0.19f, 1.43f }, { 0.26f, 0.22f, 1.29f }, { 0.5f, 0.04f, 1.42f }, { 0.f, -0.19f, 1.43f }, { 0.2f, -0.26f, 1.27f }, { 0.44f, -0.06f, 1.43f },
        { 0.02f, 0.1f, 0.91f }, { 0.14f, 0.18f, 0.5f }, { 0.16f, 0.24f, 0.08f }, { -0.02f, -0.1f, 0.91f }, { -0.06f, -0.17f, 0.5f }, { -0.18f, -0.22f, 0.08f },
    } };
    constexpr Pose c_Seated { {
        { 0.f, 0.f, 0.5f }, { 0.03f, 0.f, 0.85f }, { 0.05f, 0.f, 1.03f }, { 0.1f, 0.f, 1.15f },
        { 0.02f, 0.19f, 0.98f }, { 0.04f, 0.26f, 0.7f }, { 0.28f, 0.17f, 0.6f }, { 0.02f, -0.19f, 0.98f }, { 0.04f, -0.26f, 0.7f }, { 0.28f, -0.17f, 0.6f },
        { 0.02f, 0.1f, 0.48f }, { 0.45f, 0.14f, 0.48f }, { 0.43f, 0.14f, 0.08f }, { 0.02f, -0.1f, 0.48f }, { 0.45f, -0.14f, 0.48f }, { 0.43f, -0.14f, 0.08f },
    } };
    constexpr Pose c_Lying { {
        { 0.f, 0.f, 0.12f }, { 0.35f, 0.02f, 0.14f }, { 0.53f, 0.03f, 0.14f }, { 0.66f, 0.05f, 0.14f },
        { 0.47f, 0.21f, 0.12f }, { 0.4f, 0.5f, 0.06f }, { 0.62f, 0.64f, 0.05f }, { 0.46f, -0.17f, 0.12f }, { 0.2f, -0.31f, 0.06f }, { -0.04f, -0.36f, 0.05f },
        { -0.04f, 0.1f, 0.11f }, { -0.46f, 0.18f, 0.12f }, { -0.88f, 0.16f, 0.08f }, { -0.04f, -0.1f, 0.11f }, { -0.42f, -0.24f, 0.2f }, { -0.78f, -0.08f, 0.08f },
    } };

    // Puts every joint in its place and leaves the bones' own rotations as they are, so the mod still has to work through them.
    void SetPose(Npc& p_Npc, const Pose& p_Pose) {
        for (size_t i = 0; i < p_Pose.size(); ++i) {
            const int s_Bone = p_Npc.RigOf(c_JointIds[i]);
            std::vector<int> s_Above;
            for (int b = p_Npc.Parents()[s_Bone]; b > 0; b = p_Npc.Parents()[b]) s_Above.push_back(b);
            V s_Local = p_Pose[i];
            for (auto b = s_Above.rbegin(); b != s_Above.rend(); ++b) {
                const auto& [s_Rotation, s_Position] = p_Npc.Pose()[*b];
                s_Local = Rotate({ s_Rotation[0], s_Rotation[1], s_Rotation[2], s_Rotation[3] },
                    { s_Local.x - s_Position[0], s_Local.y - s_Position[1], s_Local.z - s_Position[2] });
            }
            float* s_Position = p_Npc.Pose()[s_Bone].m_Pos;
            s_Position[0] = s_Local.x, s_Position[1] = s_Local.y, s_Position[2] = s_Local.z;
        }
        p_Npc.m_ExpectedModel = p_Npc.ModelOf(p_Npc.m_HeadIdx);
        for (size_t i = 0; i < p_Pose.size(); ++i)
            if (const V m = p_Npc.ModelOf(p_Npc.RigOf(c_JointIds[i])); Dist({ m.x, m.y, m.z }, p_Pose[i]) > 0.001f) Expect(false, "joint %zu is in its place", i);
    }

    // p_Side degrees to the left of straight ahead, facing p_Yaw: 0 is away from the camera, 90 to the left, 180 towards it.
    Npc& Person(float p_Side, float p_Distance, const Pose& p_Pose = c_Standing, float p_Yaw = 180.f) {
        Npc& s_Npc = Add(Spot(p_Side, p_Distance));
        if (!VirtualLock(s_Npc.m_Mem, 0x10000)) Expect(false, "the NPC's memory stays in place"); // or a read fails now and then
        const float c = std::cos(p_Yaw * 3.14159265f / 180.f), s = std::sin(p_Yaw * 3.14159265f / 180.f);
        s_Npc.m_World.XAxis = { c, s, 0.f };
        s_Npc.m_World.YAxis = { -s, c, 0.f };
        SetPose(s_Npc, p_Pose);
        MoveTo(s_Npc, s_Npc.m_World.Trans);
        return s_Npc;
    }

    // ---- Scenes ----

    // Long enough for the mod to have read every skeleton: it reads 12 a frame.
    void Play(const View& p_View = {}) {
        const float s_ScaleY = 1.f / std::tan(p_View.m_Fov * 3.14159265f / 360.f);
        for (int i = 0; i < 20; ++i) {
            Tick(1.f / g_Fps);
            PlaceViewAt(p_View.m_Yaw, p_View.m_Pitch, p_View.m_Position, s_ScaleY * c_Height / g_Width, s_ScaleY);
            SGameUpdateEvent s_Event {};
            for (auto& s_Update : g_FrameUpdates) s_Update(s_Event);
            Draw();
        }
    }

    void Show(bool p_Skeletons, bool p_Tracers) {
        g_Mod->m_EspEnabled = true;
        g_Mod->m_SkeletonEnabled = p_Skeletons;
        g_Mod->m_Ui.m_Tracers = p_Tracers;
    }

    void Boxes() {
        Person(15.f, 4.f);
        Person(-12.f, 6.f, c_Walking, 120.f);
        Person(3.f, 9.f, c_Aiming, 200.f);
        Person(-3.f, 16.f);
        Person(-27.f, 11.f, c_Seated, 150.f);
        Person(8.5f, 35.f, c_Walking, 90.f);
        Person(46.f, 4.5f); // half off the screen
        Show(false, false);
        Play();
    }

    void Skeletons() {
        Person(22.f, 4.f);
        Person(8.f, 4.f, c_Walking, 110.f);
        Person(-8.f, 4.f, c_Aiming, 215.f);
        Person(-22.f, 4.f, c_Seated, 150.f);
        Show(true, false);
        Play();
    }

    void OwnColors() {
        Person(8.f, 3.5f, c_Aiming, 200.f);
        Person(-9.f, 4.f, c_Walking, 70.f);
        constexpr float c_Green[] = { 0.f, 1.f, 0.f, 1.f }, c_Yellow[] = { 1.f, 0.8f, 0.f, 0.6f };
        std::copy(std::begin(c_Green), std::end(c_Green), g_Mod->m_EspColor);
        std::copy(std::begin(c_Yellow), std::end(c_Yellow), g_Mod->m_SkeletonColor);
        g_Mod->m_SkeletonThickness = 4;
        Show(true, false);
        Play();
    }

    void TracerLines() {
        Person(14.f, 7.f);
        Person(-20.f, 9.f, c_Walking, 60.f);
        Person(75.f, 8.f);   // beside the camera, to the left
        Person(-90.f, 8.f);  // to the right
        Person(160.f, 9.f);  // behind it, to the left
        Person(-150.f, 9.f); // behind it, to the right
        Show(false, true);
        Play();
    }

    void LookingUp() {
        Person(12.f, 15.f, c_Walking, 120.f);
        Person(-10.f, 18.f);
        Person(135.f, 9.f);  // behind the camera, to the left
        Person(-150.f, 9.f); // to the right
        Show(false, true);
        Play({ .m_Pitch = 18.f });
    }

    void Dead() {
        Person(12.f, 5.f, c_Standing, 200.f);
        Kill(Person(-1.f, 5.f, c_Lying, 60.f));
        Kill(Person(-13.f, 5.f)); // shot, but still standing
        Show(true, true);
        Play();
    }

    // Zoomed in like a scope.
    void OutOfRange() {
        Person(3.5f, 36.f);
        Person(0.f, 50.f);
        Person(-3.f, 70.f);
        Show(true, true);
        Play({ .m_Pitch = -1.f, .m_Fov = 8.f });
    }

    void Crowd() {
        constexpr const Pose* c_Poses[] = { &c_Standing, &c_Walking, &c_Aiming, &c_Seated };
        std::mt19937 s_Random(7);
        const auto Roll = [&](float p_From, float p_To) { return p_From + (p_To - p_From) * static_cast<float>(s_Random() % 1000) / 1000.f; };
        for (int i = 0; i < 60; ++i) {
            const float s_Side = Roll(-60.f, 60.f), s_Distance = Roll(5.f, 45.f), s_Yaw = Roll(0.f, 360.f);
            Person(s_Side, s_Distance, *c_Poses[i % std::size(c_Poses)], s_Yaw);
        }
        Show(true, true);
        Play();
    }

    void FromAbove() {
        Person(20.f, 5.f, c_Walking, 250.f);
        Person(-5.f, 7.f, c_Standing, 160.f);
        Person(-30.f, 6.f, c_Seated, 120.f);
        Person(3.f, 14.f, c_Aiming, 200.f);
        Show(true, true);
        Play({ .m_Position = c_CameraPosition + SVector3(-1.f, 0.f, 4.5f), .m_Pitch = -35.f });
    }

    void CloseUp() {
        Person(12.f, 1.1f, c_Aiming, 215.f);
        Person(-25.f, 3.f, c_Walking, 120.f);
        Show(true, true);
        Play();
    }

    void AimbotMark() {
        Npc& s_Npc = Person(9.f, 6.f, c_Walking, 120.f);
        Person(-16.f, 7.f);
        LockOn(s_Npc);
        Show(true, false);
        Run(0.2f);
    }

    struct Scene {
        const char* m_Name;
        const char* m_What; // for whoever looks at the picture
        void (*m_Run)();
    };

    const Scene c_Scenes[] = {
        { "boxes", "Boxes only. Each red box goes from the feet to 1.8 m up, whatever the person does. The one at the left edge has none: that box "
            "wouldn't fit on the screen, and the mod leaves such boxes out.", &Boxes },
        { "skeletons", "Boxes and skeletons: somebody standing, walking, aiming and sitting. The white lines are on the grey body, so little grey is left.", &Skeletons },
        { "own-colours", "Other settings: green boxes, and half see-through yellow skeletons, 4 pixels thick.", &OwnColors },
        { "tracers", "Tracers start at the bottom middle. Two go to the feet of the people in view. Four are not in view: one to the left, one to the "
            "right and two behind the camera. Their lines end at the edge on their side, always in the lower half. One of the two behind is almost straight "
            "behind: that line lies flat on the bottom edge, to the left, and is easy to miss.", &TracerLines },
        { "looking-up", "The camera looks up. Two people are ahead, two are behind the camera, one to each side. The lines to those behind still end in the "
            "lower half: at the top they would look like people ahead.", &LookingUp },
        { "dead", "Only the living one on the left has a box, a skeleton and a tracer. The one on the floor and the one on the right are dead.", &Dead },
        { "out-of-range", "Through a zoom. The nearest is 36 m away and has everything, the next is at 50 m and over the 40 m for skeletons, the "
            "last is at 70 m and over the 60 m for boxes and tracers.", &OutOfRange },
        { "crowd", "60 people within 45 m, with everything on.", &Crowd },
        { "from-above", "The camera is 6 m up and looks down. The boxes stay upright on the screen.", &FromAbove },
        { "close-up", "Two people so near that their feet are below the screen, the left one at 1 m. No boxes, because they wouldn't fit. The skeletons "
            "end at the edge, and the tracers lie flat on the bottom edge.", &CloseUp },
        { "aimbot-mark", "The aimbot holds on to the walking one. Its mark is the light blue x on the head, in the middle of the screen.", &AimbotMark },
    };

    // A floor of 2 m squares.
    void AddFloor(Shot::Writer& p_Shot) {
        constexpr float c_Step = 2.f, c_Side = 20.f, c_Far = 40.f, c_Brightness = 0.17f;
        for (float y = -c_Side; y <= c_Side; y += c_Step) p_Shot.AddLab({ -c_Side, y, 0.f }, { c_Far, y, 0.f }, c_Brightness);
        for (float x = -c_Side; x <= c_Far; x += c_Step) p_Shot.AddLab({ x, -c_Side, 0.f }, { x, c_Side, 0.f }, c_Brightness);
    }

    bool Save(const std::string& p_Shot, const char* p_Path) {
        FILE* s_File = nullptr;
        if (p_Shot.empty() || fopen_s(&s_File, p_Path, "wb") != 0) return false;
        const bool s_IsWhole = fwrite(p_Shot.data(), 1, p_Shot.size(), s_File) == p_Shot.size();
        return fclose(s_File) == 0 && s_IsWhole;
    }

    int List() {
        for (const Scene& s_Scene : c_Scenes) printf("%s\n", s_Scene.m_Name);
        return 0;
    }

    int Run(std::string_view p_Name, const char* p_Path) {
        const auto* s_Scene = std::find_if(std::begin(c_Scenes), std::end(c_Scenes), [&](const Scene& s) { return p_Name == s.m_Name; });
        if (s_Scene == std::end(c_Scenes)) return printf("no such scene\n"), 2;
        SetProcessWorkingSetSize(GetCurrentProcess(), 64u << 20, 128u << 20); // room for VirtualLock
        s_Scene->m_Run();
        Shot::WatchRenderer();
        Shot::Writer s_Shot(s_Scene->m_What);
        AddFloor(s_Shot);
        for (Npc* s_Npc : g_People) s_Shot.AddBody(*s_Npc);
        return Save(s_Shot.Finish(), p_Path) && g_Failed == 0 ? 0 : 1;
    }
}
