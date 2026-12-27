// Writes a small made-up recording with the recorder's real writer, so the replay is tested on every PC, also without the
// real clips. It has one of everything a replay can get wrong. No program but this one knows how it was made: replay.py
// reads the file like any other.
//
//   made_up_clip.exe <file>
#include "BoneRead.h"
#include "RecordHeader.h"
#include "RecordWriter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

using namespace Record;

namespace {
    constexpr int c_Frames = 700;
    constexpr int c_PauseFrom = 300, c_PauseTo = 360;
    constexpr int c_NewScene = 420; // from one frame to the next, with the same NPCs somewhere else
    constexpr float c_Pi = 3.14159265f;

    struct Pose {
        float m_Yaw = 0.f, m_Pitch = 0.f;
    };

    Vec3 Add(Vec3 a, Vec3 b, float s = 1.f) { return { a.x + b.x * s, a.y + b.y * s, a.z + b.z * s }; }
    float Distance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
    bool IsPlaying(int p_Frame) { return p_Frame < c_PauseFrom || p_Frame >= c_PauseTo; }

    // ---- 47 and the camera ----

    float Fov(int p_Frame) { return 40.f - 15.f * std::clamp((p_Frame - 200) / 20.f, 0.f, 1.f) + 15.f * std::clamp((p_Frame - 260) / 20.f, 0.f, 1.f); }

    // Whole units, as a mouse gives them, and still right before the pause: what the game does with a turn that is under
    // way then isn't known. Near the end a long push up, into the limit of 45 degrees, and back.
    Vec3 Mouse(int p_Frame) {
        if (p_Frame == c_PauseFrom - 1) return {};
        const int s_Played = p_Frame < c_PauseTo ? p_Frame : p_Frame - (c_PauseTo - c_PauseFrom); // the swing goes on where it was
        const float s_Push = p_Frame >= 600 && p_Frame < 630 ? -40.f : p_Frame >= 650 && p_Frame < 680 ? 25.f : 0.f;
        return { std::round(24.f * std::sin(s_Played * 0.05f)), std::round(3.f * std::sin(s_Played * 0.11f) + s_Push), 0.f };
    }

    Pose Turned(Pose p_From, int p_Frame) {
        if (p_Frame == 0 || !IsPlaying(p_Frame) || !IsPlaying(p_Frame - 1)) return p_From;
        const Vec3 s_Mouse = Mouse(p_Frame - 1);
        const float s_PerUnit = -0.00171875f * Fov(p_Frame - 1); // the zoom of the last picture
        return { p_From.m_Yaw + s_PerUnit * s_Mouse.x, std::clamp(p_From.m_Pitch + s_PerUnit * s_Mouse.y, -70.f, 45.f) };
    }

    Vec3 PlayerFoot(int p_Frame) { return { 100.f + 0.01f * p_Frame, -50.f, 2.f }; }

    // 4 m behind 47 and 0.4 m to the right of a point 1.7 m over the feet.
    Transform Camera(Pose p_Pose, int p_Frame) {
        const float y = p_Pose.m_Yaw * c_Pi / 180.f, p = p_Pose.m_Pitch * c_Pi / 180.f;
        const Vec3 s_Right { std::sin(y), -std::cos(y), 0.f };
        const Vec3 s_Back { -std::cos(p) * std::cos(y), -std::cos(p) * std::sin(y), -std::sin(p) };
        const Vec3 s_Up { s_Back.y * s_Right.z - s_Back.z * s_Right.y, s_Back.z * s_Right.x - s_Back.x * s_Right.z, s_Back.x * s_Right.y - s_Back.y * s_Right.x };
        const Vec3 s_Pivot = Add(PlayerFoot(p_Frame), { 0.f, 0.f, 1.7f });
        return { s_Right, s_Up, s_Back, Add(Add(s_Pivot, s_Right, 0.4f), s_Back, 4.f) };
    }

    // ---- NPCs ----

    // Standing, from the root, x ahead and y to the left. In SkeletonJoint's order.
    constexpr std::array<Vec3, c_JointCount> c_Standing { {
        { 0.f, 0.f, 0.95f }, { 0.02f, 0.f, 1.3f }, { 0.02f, 0.f, 1.48f }, { 0.05f, 0.f, 1.6f },
        { 0.f, 0.18f, 1.42f }, { 0.02f, 0.22f, 1.14f }, { 0.1f, 0.24f, 0.9f }, { 0.f, -0.18f, 1.42f }, { 0.02f, -0.22f, 1.14f }, { 0.1f, -0.24f, 0.9f },
        { 0.f, 0.1f, 0.9f }, { 0.02f, 0.11f, 0.5f }, { 0.f, 0.11f, 0.08f }, { 0.f, -0.1f, 0.9f }, { 0.02f, -0.11f, 0.5f }, { 0.f, -0.11f, 0.08f },
    } };
    constexpr uint16_t c_NoHands = 0xFFFF & ~(1 << 6 | 1 << 9);

    enum Id : uint16_t { Walker, Turner, HeadOnly, Dying, Leaving, Failing, IdCount };

    Transform Root(int p_Id, int p_Frame) {
        const bool s_IsLater = p_Frame >= c_NewScene;
        const float s_Yaw = (p_Id * 50.f + p_Frame * (p_Id == Turner ? 1.5f : 0.2f)) * c_Pi / 180.f, c = std::cos(s_Yaw), s = std::sin(s_Yaw);
        const float s_Side = (p_Id - 2) * 2.5f + (p_Id == Walker ? 0.02f * p_Frame : 0.004f * p_Frame) + (s_IsLater ? 3.f : 0.f);
        return { { c, s, 0.f }, { -s, c, 0.f }, { 0.f, 0.f, 1.f }, { 109.f + 2.f * p_Id + (p_Id == HeadOnly ? 25.f : 0.f), -50.f + s_Side, 2.f } };
    }

    // Everyone sways, each in their own rhythm, so two NPCs or two frames are never alike.
    Vec3 JointAt(const Transform& p_Root, int p_Id, int p_Joint, int p_Frame) {
        Vec3 s_Model = c_Standing[p_Joint];
        s_Model.x += 0.05f * std::sin(p_Frame * 0.13f + p_Id) * s_Model.z;
        s_Model.y += 0.04f * std::sin(p_Frame * 0.09f + p_Id * 2.f) * s_Model.z;
        return Add(Add(Add(p_Root.m_Position, p_Root.m_X, s_Model.x), p_Root.m_Y, s_Model.y), p_Root.m_Z, s_Model.z);
    }

    BoneFail ReadResult(int p_Id, int p_Frame) {
        if (p_Id == Walker && (p_Frame == c_NewScene || p_Frame == c_NewScene + 1)) return BoneFail::Busy; // the first reads in the new scene
        if (p_Id != Failing) return BoneFail::None;
        if (p_Frame >= 60 && p_Frame < 63) return BoneFail::Busy;
        if (p_Frame == 80) return BoneFail::Torn;
        return p_Frame >= 90 && p_Frame < 140 ? BoneFail::ImplausibleOffset : BoneFail::None;
    }

    bool IsThere(int p_Id, int p_Frame) { return p_Id != Leaving || p_Frame < 120; }

    Npc MakeNpc(int p_Id, int p_Frame) {
        const BoneFail s_Fail = ReadResult(p_Id, p_Frame);
        Npc s_Npc;
        s_Npc.m_Head.m_Id = static_cast<uint16_t>(p_Id);
        s_Npc.m_Head.m_RuntimeId = 500 + p_Id;
        s_Npc.m_Head.m_Flags = p_Id == Dying && p_Frame >= 100 ? 0 : NpcFlag::Alive;
        s_Npc.m_Head.m_HeadFail = static_cast<uint8_t>(s_Fail);
        s_Npc.m_Head.m_SkeletonFail = static_cast<uint8_t>(s_Fail == BoneFail::None && p_Id == HeadOnly ? BoneFail::NotRead : s_Fail);
        s_Npc.m_Head.m_RayState = s_Fail != BoneFail::None ? RayState::NoBones : p_Id == HeadOnly ? RayState::TooFar : RayState::NotItsTurn;
        s_Npc.m_Root = Root(p_Id, p_Frame);
        if (s_Fail != BoneFail::None) return s_Npc;
        s_Npc.m_HasHead = true;
        s_Npc.m_HeadBone = JointAt(s_Npc.m_Root, p_Id, 3, p_Frame);
        if (p_Id == HeadOnly) return s_Npc;
        s_Npc.m_Joints = p_Id == Turner ? c_NoHands : 0xFFFF;
        for (int i = 0; i < static_cast<int>(c_JointCount); ++i) s_Npc.m_Joint[i] = JointAt(s_Npc.m_Root, p_Id, i, p_Frame);
        return s_Npc;
    }

    // The walker's rays reach every joint, the turner's stop at a wall.
    RayNpc MakeRays(const Npc& p_Npc, Vec3 p_Camera) {
        RayNpc s_Rays;
        s_Rays.m_Head = { p_Npc.m_Head.m_Id, RayPick::Turn, c_RayJointCount };
        for (size_t i = 0; i < c_RayJointCount; ++i) {
            const float s_Full = Distance(p_Npc.m_Joint[c_RayJoints[i]], p_Camera);
            const RayResult s_Wall { s_Full * 0.5f, HitKind::Something, 1, c_NoNpc, 0 };
            s_Rays.m_Joints[i].m_Joint = c_RayJoints[i];
            s_Rays.m_Joints[i].m_Layers.fill(p_Npc.m_Head.m_Id == Walker ? RayResult { s_Full } : s_Wall);
            if (p_Npc.m_Head.m_Id == Walker) s_Rays.m_Joints[i].m_Layers.back() = { s_Full, HitKind::Target, 16, Walker, c_NoThing };
        }
        return s_Rays;
    }

    // ---- A frame ----

    void AddNpcs(Frame& p_Frame, int p_Index) {
        FrameHead& s_Head = p_Frame.m_Head;
        const int s_RayTurn = p_Index % 6;
        for (int i = 0; i < IdCount; ++i) {
            if (!IsThere(i, p_Index)) continue;
            Npc& s_Npc = p_Frame.m_Npcs[s_Head.m_NpcCount++] = MakeNpc(i, p_Index);
            if (s_RayTurn != i || i > Turner || !s_Npc.m_HasHead) continue;
            s_Npc.m_Head.m_RayState = RayState::Tested;
            p_Frame.m_RayNpcs[s_Head.m_RayNpcCount++] = MakeRays(s_Npc, s_Head.m_Camera.m_Position);
        }
        s_Head.m_ActiveNpcs = 40;
        s_Head.m_NpcsInRange = 20;
        s_Head.m_SkeletonsTried = s_Head.m_NpcCount;
    }

    void FillFrame(Frame& p_Frame, int p_Index, Pose& p_Pose, Transform& p_Drawn) {
        p_Frame = Frame {};
        FrameHead& s_Head = p_Frame.m_Head;
        const Vec3 s_Mouse = Mouse(p_Index);
        s_Head.m_TimeMicros = 1000 + p_Index * 7143ull;
        s_Head.m_GameTicks = p_Index * 7490;
        s_Head.m_GameDelta = s_Head.m_RealDelta = 0.007143f;
        s_Head.m_Scene = p_Index < c_NewScene ? 1 : 2;
        s_Head.m_LoadingStage = 8;
        s_Head.m_LookX = s_Mouse.x;
        s_Head.m_LookY = s_Mouse.y;
        s_Head.m_LookReadsX = s_Head.m_LookReadsY = 1;
        s_Head.m_Flags = FrameFlag::Paused | FrameFlag::Foreground;
        p_Pose = Turned(p_Pose, p_Index);
        if (!IsPlaying(p_Index)) return;

        s_Head.m_Flags = FrameFlag::Playing | FrameFlag::Camera | FrameFlag::Player | FrameFlag::Render | FrameFlag::Foreground |
            FrameFlag::Rays | FrameFlag::Bones | FrameFlag::Actors;
        s_Head.m_Camera = Camera(p_Pose, p_Index);
        s_Head.m_Player = { { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f }, { 0.f, 0.f, 1.f }, PlayerFoot(p_Index) };
        s_Head.m_Render = p_Index ? p_Drawn : s_Head.m_Camera; // what was drawn last, looking along +Z
        s_Head.m_ProjectionY = 1.f / std::tan(Fov(std::max(p_Index - 1, 0)) * c_Pi / 360.f);
        s_Head.m_ProjectionX = s_Head.m_ProjectionY * 9.f / 16.f;
        s_Head.m_RenderFrame = p_Index;
        p_Drawn = s_Head.m_Camera;
        p_Drawn.m_Z = Add({}, p_Drawn.m_Z, -1.f);
        AddNpcs(p_Frame, p_Index);
        if (p_Index == 0) p_Frame.m_Things[s_Head.m_ThingCount++] = { 0, 0x1234, 0x5678 };
        if (p_Index == 250) p_Frame.m_Marks[s_Head.m_MarkCount++] = { MarkKind::Visible, MarkState::Ok, Walker, 1.f, 12.f, Turner, 9.f, s_Head.m_TimeMicros };
    }

    std::string Header() {
        HeaderInfo s_Info { "2026-12-27 12:00:00", 0x6B128685, "", "", {}, false, 80.f, 60.f, 10.f, 1.f };
        s_Info.m_LayerMasks.fill(0xFFFFFFFF);
        for (int i = 0; i < static_cast<int>(BoneFail::Count); ++i)
            s_Info.m_BoneFailNames += (i ? "," : "") + std::string(BoneFailName(static_cast<BoneFail>(i)));
        return MakeHeader(s_Info);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::error_code s_Error;
    std::filesystem::remove(argv[1], s_Error); // the writer never writes over a file
    Writer s_Writer;
    if (!s_Writer.Start(argv[1], Header())) return 1;
    static Frame s_Frame;
    Pose s_Pose { 33.f, 0.f }; // the mouse swings it from here to -33 and back, over the NPCs
    Transform s_Drawn;
    for (int i = 0; i < c_Frames; ++i) {
        FillFrame(s_Frame, i, s_Pose, s_Drawn);
        s_Writer.Push(s_Frame);
    }
    s_Writer.StopAndWait(EndReason::Key);
    return s_Writer.GetState() == Writer::State::Idle && s_Writer.FramesDropped() == 0 ? 0 : 1;
}
