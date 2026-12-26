// Feeds made-up frames to the recorder's real writer. recording_test.py runs it and reads the files back.
//
//   test.exe good <file> <values>      300 frames, and every number of them as text
//   test.exe wrong <file>              frames with a NaN, a teleport and other nonsense
//   test.exe drops <file>              a buffer that is far too small
//   test.exe crash <file>              the process ends in the middle of recording
//   test.exe checks <folder>           what doesn't need the reader; prints PASS and FAIL lines
#include "RecordHeader.h"
#include "RecordWriter.h"

#include <Windows.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <string_view>

using namespace Record;

static thread_local int g_Allocations = 0;
void* operator new(size_t p_Size) {
    ++g_Allocations;
    if (void* s_Memory = std::malloc(p_Size)) return s_Memory;
    throw std::bad_alloc();
}
void operator delete(void* p_Memory) noexcept { std::free(p_Memory); }
void operator delete(void* p_Memory, size_t) noexcept { std::free(p_Memory); }

namespace {
    constexpr int c_Frames = 300, c_NpcCount = 30, c_SkeletonCount = 12;
    constexpr float c_Gain = -0.043f; // degrees per unit of look input, seen two frames later

    float Look(int p_Frame) { return p_Frame < 0 ? 0.f : 20.f * std::sin(p_Frame * 0.7f) * std::cos(p_Frame * 0.13f); }

    Transform Turned(float p_Degrees, Vec3 p_Position, bool p_IsCamera) {
        const float s = std::sin(p_Degrees * 3.14159265f / 180.f), c = std::cos(p_Degrees * 3.14159265f / 180.f);
        if (p_IsCamera) return { { s, -c, 0.f }, { 0.f, 0.f, 1.f }, { -c, -s, 0.f }, p_Position };
        return { { c, s, 0.f }, { -s, c, 0.f }, { 0.f, 0.f, 1.f }, p_Position };
    }

    Npc MakeNpc(int p_Index, int p_Frame) {
        const Vec3 s_Foot { 3.f + p_Index * 1.7f + p_Frame * 0.01f, p_Index * 0.9f - 12.f, p_Index % 3 * 2.5f };
        Npc s_Npc;
        s_Npc.m_Head.m_Id = static_cast<uint16_t>(p_Index);
        s_Npc.m_Head.m_RuntimeId = p_Index * 1001 - 5;
        s_Npc.m_Head.m_Flags = p_Index % 7 == 6 && p_Frame > 150 ? 0 : NpcFlag::Alive;
        s_Npc.m_Head.m_RayState = p_Index < 2 ? RayState::Tested : p_Index < 20 ? RayState::NotItsTurn : RayState::TooFar;
        s_Npc.m_Root = Turned(p_Index * 37.f + p_Frame, s_Foot, false);
        s_Npc.m_HasHead = p_Index % 11 != 10;
        s_Npc.m_Head.m_HeadFail = s_Npc.m_HasHead ? 0 : 5;
        s_Npc.m_HeadBone = { s_Foot.x + 0.0513f, s_Foot.y - 0.1027f, s_Foot.z + 1.6549f };
        s_Npc.m_Head.m_SkeletonFail = p_Index < c_SkeletonCount ? 0 : 2;
        if (p_Index >= c_SkeletonCount) return s_Npc;
        s_Npc.m_Joints = p_Index % 5 == 4 ? 0xF00F : 0xFFFF; // some rigs lack joints
        for (int j = 0; j < static_cast<int>(c_JointCount); ++j)
            s_Npc.m_Joint[j] = { s_Foot.x + 0.031f * j, s_Foot.y - 0.017f * j, s_Foot.z + 0.1f * j + 0.0004f * p_Frame };
        return s_Npc;
    }

    float Distance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

    RayNpc MakeRays(const Npc& p_Npc, Vec3 p_Camera, int p_Frame) {
        RayNpc s_Rays;
        s_Rays.m_Head = { p_Npc.m_Head.m_Id, p_Npc.m_Head.m_Id == 0 ? RayPick::Crosshair : RayPick::Turn, c_RayJointCount };
        for (size_t j = 0; j < c_RayJointCount; ++j) {
            const float s_Full = Distance(p_Npc.m_Joint[c_RayJoints[j]], p_Camera);
            const bool s_IsBlocked = (p_Frame / 50 + j) % 3 == 0;
            auto& s_Layers = s_Rays.m_Joints[j].m_Layers;
            s_Rays.m_Joints[j].m_Joint = c_RayJoints[j];
            s_Layers[0] = s_IsBlocked ? RayResult { s_Full * 0.5f, HitKind::Something, 1, c_NoNpc, 0 } : RayResult { s_Full };
            s_Layers[1] = { s_Full * 0.75f, HitKind::OtherNpc, 21, 7, c_NoThing };
            s_Layers[2] = { s_Full * 0.99f, HitKind::Target, 16, p_Npc.m_Head.m_Id, c_NoThing };
        }
        return s_Rays;
    }

    // One second of pause from frame 200 on, a new scene from 260 on.
    void FillFrame(Frame& p_Frame, int p_Index, float& p_Yaw) {
        p_Frame = Frame {};
        FrameHead& s_Head = p_Frame.m_Head;
        const bool s_IsPlaying = p_Index < 200 || p_Index >= 260;
        s_Head.m_TimeMicros = 1000 + p_Index * 16667ull;
        s_Head.m_GameTicks = (int64_t(1) << 40) + p_Index * 17476;
        s_Head.m_GameDelta = 0.016667f;
        s_Head.m_RealDelta = 0.016668f;
        s_Head.m_Scene = p_Index < 260 ? 0 : 1;
        s_Head.m_LoadingStage = 8;
        s_Head.m_LookX = Look(p_Index);
        s_Head.m_LookY = Look(p_Index + 1000);
        s_Head.m_LookReadsX = 1;
        s_Head.m_LookReadsY = s_IsPlaying ? 1 : 2; // the game reads each once a frame, the 2 shows that the axes aren't swapped
        p_Yaw += c_Gain * Look(p_Index - 2);
        if (!s_IsPlaying) {
            s_Head.m_Flags = FrameFlag::Paused | FrameFlag::Foreground;
            return;
        }

        s_Head.m_Flags = FrameFlag::Playing | FrameFlag::Camera | FrameFlag::Player | FrameFlag::Render | FrameFlag::Rays |
            FrameFlag::Bones | FrameFlag::Actors | (p_Index % 2 ? FrameFlag::AimButton : 0u);
        const Vec3 s_Camera { -2.5f, 0.25f, 1.75f };
        s_Head.m_Camera = s_Head.m_Render = Turned(p_Yaw, s_Camera, true);
        s_Head.m_Player = Turned(p_Yaw, { 0.f, 0.f, 0.f }, false);
        s_Head.m_ProjectionX = 0.97428f;
        s_Head.m_ProjectionY = 1.73205f;
        s_Head.m_RenderFrame = p_Index * 3;
        s_Head.m_RenderAgeMicros = 7000 + p_Index;
        s_Head.m_ActiveNpcs = 90;
        s_Head.m_NpcsInRange = 41;
        s_Head.m_NpcCount = c_NpcCount;
        s_Head.m_SkeletonsTried = c_SkeletonCount;
        s_Head.m_RayMicros = 210;
        s_Head.m_CaptureMicros = 480;
        s_Head.m_CrosshairNpc = 0;
        s_Head.m_CrosshairAngle = 1.25f;
        for (int i = 0; i < c_NpcCount; ++i) p_Frame.m_Npcs[i] = MakeNpc(i, p_Index);
        s_Head.m_RayNpcCount = 2;
        for (int i = 0; i < 2; ++i) p_Frame.m_RayNpcs[i] = MakeRays(p_Frame.m_Npcs[i], s_Camera, p_Index);
        if (p_Index == 0) p_Frame.m_Things[s_Head.m_ThingCount++] = { 0, 0xFEDCBA9876543210ull, 0x7FF612345678ull };
        if (p_Index % 60 == 30)
            p_Frame.m_Marks[s_Head.m_MarkCount++] = { static_cast<MarkKind>(p_Index / 60 % 3 + 1), MarkState::Ok, 0, 1.25f, 12.5f, 3, 6.5f, s_Head.m_TimeMicros - 900 };
    }

    // The header a real recording has. Layer 13 can hit walls, 5 items, 3 people.
    std::string Header() {
        HeaderInfo s_Info { "2026-12-26 12:00:00", 0x6B128685, "", "None,Disabled,NotRead,WrongBuild,NullPointer,Unreadable", {}, false, 80.f, 60.f, 10.f, 1.f };
        s_Info.m_LayerMasks[13] = 0xda020c4f;
        s_Info.m_LayerMasks[5] = 0xca604c7f;
        s_Info.m_LayerMasks[3] = 0xce632fff;
        return MakeHeader(s_Info);
    }

    // ---- The frame as text, in the order recording_test.py flattens the reader's frame ----

    void Print(FILE* p_File, float p_Value) { fprintf(p_File, "%.9g ", p_Value); }
    void Print(FILE* p_File, uint64_t p_Value) { fprintf(p_File, "i%llu ", p_Value); }
    void Print(FILE* p_File, int64_t p_Value) { fprintf(p_File, "i%lld ", p_Value); }
    void Print(FILE* p_File, Vec3 v) { Print(p_File, v.x); Print(p_File, v.y); Print(p_File, v.z); }
    void Print(FILE* p_File, const Transform& t) { Print(p_File, t.m_X); Print(p_File, t.m_Y); Print(p_File, t.m_Z); Print(p_File, t.m_Position); }
    template <class... T> void PrintInts(FILE* p_File, T... p_Values) { (Print(p_File, static_cast<uint64_t>(p_Values)), ...); }

    void PrintFrame(FILE* p_File, const Frame& f) {
        const FrameHead& h = f.m_Head;
        PrintInts(p_File, h.m_TimeMicros);
        Print(p_File, h.m_GameTicks);
        Print(p_File, h.m_GameDelta); Print(p_File, h.m_RealDelta);
        PrintInts(p_File, h.m_Flags, h.m_Dropped, h.m_Scene, h.m_LoadingStage);
        Print(p_File, h.m_Camera); Print(p_File, h.m_Player); Print(p_File, h.m_Render);
        Print(p_File, h.m_ProjectionX); Print(p_File, h.m_ProjectionY);
        PrintInts(p_File, h.m_RenderFrame, h.m_RenderAgeMicros);
        Print(p_File, h.m_LookX); Print(p_File, h.m_LookY);
        PrintInts(p_File, h.m_LookReadsX, h.m_LookReadsY, h.m_ActiveNpcs, h.m_NpcsInRange, h.m_SkeletonsTried, h.m_RayMicros, h.m_CaptureMicros, h.m_CrosshairNpc);
        Print(p_File, h.m_CrosshairAngle);
        for (int i = 0; i < h.m_NpcCount; ++i) {
            const Npc& n = f.m_Npcs[i];
            PrintInts(p_File, n.m_Head.m_Id, n.m_Head.m_Flags & 1, n.m_Head.m_HeadFail, n.m_Head.m_SkeletonFail, n.m_Head.m_RayState);
            Print(p_File, static_cast<int64_t>(n.m_Head.m_RuntimeId));
            Print(p_File, n.m_Root.m_Position); Print(p_File, n.m_Root.m_X); Print(p_File, n.m_Root.m_Y); Print(p_File, n.m_Root.m_Z);
            if (n.m_HasHead) Print(p_File, n.m_HeadBone);
            for (size_t j = 0; j < c_JointCount; ++j)
                if (n.m_Joints >> j & 1) { PrintInts(p_File, j); Print(p_File, n.m_Joint[j]); }
        }
        for (int i = 0; i < h.m_RayNpcCount; ++i) {
            const RayNpc& r = f.m_RayNpcs[i];
            PrintInts(p_File, r.m_Head.m_Id, r.m_Head.m_Pick);
            for (int j = 0; j < r.m_Head.m_JointCount; ++j) {
                PrintInts(p_File, r.m_Joints[j].m_Joint);
                for (const RayResult& s : r.m_Joints[j].m_Layers) { Print(p_File, s.m_Distance); PrintInts(p_File, s.m_Kind, s.m_HitLayer, s.m_Npc, s.m_Thing); }
            }
        }
        for (int i = 0; i < h.m_ThingCount; ++i) PrintInts(p_File, f.m_Things[i].m_Number, f.m_Things[i].m_EntityId, f.m_Things[i].m_Address);
        for (int i = 0; i < h.m_MarkCount; ++i) {
            const Mark& m = f.m_Marks[i];
            PrintInts(p_File, m.m_Kind, m.m_State, m.m_Npc); Print(p_File, m.m_Angle); Print(p_File, m.m_Distance);
            PrintInts(p_File, m.m_RunnerUp); Print(p_File, m.m_RunnerUpAngle); PrintInts(p_File, m.m_PressMicros);
        }
        fprintf(p_File, "\n");
    }

    // ---- The files ----

    Frame g_Frame;

    void Good(Writer& p_Writer, const char* p_File, const char* p_Values) {
        FILE* s_Values = nullptr;
        fopen_s(&s_Values, p_Values, "w");
        p_Writer.Start(p_File, Header());
        float s_Yaw = 0.f;
        for (int i = 0; i < c_Frames; ++i) {
            FillFrame(g_Frame, i, s_Yaw);
            p_Writer.Push(g_Frame);
            PrintFrame(s_Values, g_Frame);
            if (i % 100 == 0) Sleep(30); // lets the writer thread take some in between
        }
        p_Writer.StopAndWait(EndReason::Key);
        fclose(s_Values);
    }

    void Wrong(Writer& p_Writer, const char* p_File) {
        p_Writer.Start(p_File, Header());
        float s_Yaw = 0.f;
        for (int i = 0; i < 190; ++i) {
            FillFrame(g_Frame, i, s_Yaw);
            FrameHead& s_Head = g_Frame.m_Head;
            s_Head.m_LookX = Look(i * 31 + 500); // has nothing to do with the camera's turns
            if (i == 20) s_Head.m_Camera.m_X.y = std::numeric_limits<float>::quiet_NaN();
            if (i == 30) g_Frame.m_Npcs[5].m_Root.m_Position.x += 4.f;
            if (i == 40) g_Frame.m_Npcs[3].m_Head.m_Id = 4;
            if (i == 50) g_Frame.m_Npcs[2].m_Head.m_RayState = RayState::Tested; // no rays for it
            if (i == 60) g_Frame.m_RayNpcs[0].m_Joints[0].m_Layers[0] = { 1.f, HitKind::Something, 13, c_NoNpc, 0 }; // 13 can't hit people
            if (i == 70) s_Head.m_TimeMicros -= 100000;
            if (i == 80) g_Frame.m_Npcs[1].m_Joint[9].x += 50.f; // doesn't fit in 16 bits
            if (i == 90) s_Head.m_ProjectionY = 0.f;
            if (i == 100) g_Frame.m_Npcs[4].m_Root.m_Position.z = std::numeric_limits<float>::infinity();
            if (i == 110) s_Head.m_Flags &= ~FrameFlag::Player;
            if (i == 120) g_Frame.m_RayNpcs[1].m_Joints[2].m_Layers[1].m_Distance = 500.f;
            p_Writer.Push(g_Frame);
        }
        p_Writer.StopAndWait(EndReason::Key);
    }

    void FillWorst(Frame& p_Frame) {
        float s_Yaw = 0.f;
        FillFrame(p_Frame, 0, s_Yaw);
        FrameHead& s_Head = p_Frame.m_Head;
        s_Head.m_NpcCount = 0xFFFF; // more than there is room for: cut
        s_Head.m_RayNpcCount = s_Head.m_ThingCount = s_Head.m_MarkCount = 0xFF;
        for (Npc& s_Npc : p_Frame.m_Npcs) s_Npc = MakeNpc(0, 0);
        for (RayNpc& s_Rays : p_Frame.m_RayNpcs) s_Rays.m_Head.m_JointCount = 0xFF;
    }

    // ---- Checks that need no reader ----

    int g_Failed = 0;
    void Expect(bool p_Ok, const char* p_What) {
        printf("%s  %s\n", p_Ok ? "PASS" : "FAIL", p_What);
        g_Failed += !p_Ok;
    }

    void Checks(const std::filesystem::path& p_Folder) {
        FrameBytes s_Bytes;
        FillWorst(g_Frame);
        const size_t s_Worst = EncodeFrame(g_Frame, s_Bytes);
        Expect(s_Worst == c_MaxFrameSize, "a frame with everything full, and counts far too high, is the largest size");
        const double s_Megabytes = (c_MaxFrameSize + sizeof(ChunkHead)) * 144.0 * 300.0 / 1e6;
        Expect(s_Megabytes < 300.0, "5 minutes of the largest frame at 144 fps are under 300 MB");
        printf("      largest frame %zu bytes, 5 minutes %.0f MB\n", c_MaxFrameSize, s_Megabytes);

        Writer s_Writer;
        const auto s_File = p_Folder / "checks.hmrec";
        Expect(!s_Writer.Push(g_Frame), "a frame before the start is refused");
        Expect(s_Writer.Start(s_File, Header()), "starts");
        Expect(!s_Writer.Start(p_Folder / "second.hmrec", Header()), "a second start while recording is refused");
        const int s_Before = g_Allocations;
        for (int i = 0; i < 200; ++i) s_Writer.Push(g_Frame);
        Expect(g_Allocations == s_Before, "200 frames take no memory from the heap");
        s_Writer.Stop(EndReason::Key);
        Expect(!s_Writer.Push(g_Frame), "a frame after the stop is refused");
        s_Writer.StopAndWait(EndReason::ModUnloaded);
        Expect(s_Writer.GetState() == Writer::State::Idle, "idle after the stop");
        Expect(s_Writer.BytesWritten() == std::filesystem::file_size(s_File), "the size it reports is the file's");

        Expect(s_Writer.Start(s_File, Header()), "starts again");
        s_Writer.StopAndWait(EndReason::Key);
        Expect(s_Writer.GetState() == Writer::State::OpenFailed && s_Writer.ErrorCode() == ERROR_FILE_EXISTS, "never writes over a file that exists");
        Expect(s_Writer.Start(p_Folder / "no*such" / "a.hmrec", Header()), "starts after a failure");
        while (s_Writer.GetState() == Writer::State::Recording) Sleep(1);
        Expect(s_Writer.GetState() == Writer::State::OpenFailed, "a folder that can't be made is reported while recording");
        Expect(!s_Writer.Push(g_Frame), "and takes no frames");
        s_Writer.StopAndWait(EndReason::Key);
        Expect(s_Writer.GetState() == Writer::State::OpenFailed, "the error stays after the stop");

        // Another handle locks the file from 1 MB on, so the disk refuses a write in the middle of a recording.
        const auto s_Locked = p_Folder / "locked.hmrec";
        s_Writer.Start(s_Locked, Header());
        while (s_Writer.BytesWritten() == 0) Sleep(1);
        const HANDLE s_File2 = CreateFileW(s_Locked.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        OVERLAPPED s_From {};
        s_From.Offset = 1 << 20;
        const bool s_IsLocked = LockFileEx(s_File2, LOCKFILE_EXCLUSIVE_LOCK, 0, 1 << 30, 0, &s_From) != 0;
        for (int i = 0; i < 2000 && s_Writer.GetState() == Writer::State::Recording; ++i) { s_Writer.Push(g_Frame); Sleep(i % 50 == 0); }
        Expect(s_IsLocked && s_Writer.GetState() == Writer::State::WriteFailed && s_Writer.ErrorCode() == ERROR_LOCK_VIOLATION,
            "a write that fails in the middle is reported while recording");
        CloseHandle(s_File2);
        s_Writer.StopAndWait(EndReason::Key);
        printf("%s (%d failed)\n", g_Failed ? "FAILED" : "CHECKS DONE", g_Failed);
    }
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::string_view s_Mode = argv[1];

    if (s_Mode == "checks") {
        Checks(argv[2]);
        return g_Failed != 0;
    }

    Writer s_Writer(s_Mode == "drops" ? 100'000 : Writer::c_BufferSize);
    float s_Yaw = 0.f;

    if (s_Mode == "good" && argc > 3) {
        Good(s_Writer, argv[2], argv[3]);
    }
    else if (s_Mode == "wrong") {
        Wrong(s_Writer, argv[2]);
    }
    else if (s_Mode == "blind") { // two layers hit nothing, the third never says it was the NPC
        s_Writer.Start(argv[2], Header());
        for (int i = 0; i < 190; ++i) {
            FillFrame(g_Frame, i, s_Yaw);
            for (size_t n = 0; n < g_Frame.m_Head.m_RayNpcCount; ++n)
                for (auto& s_Joint : g_Frame.m_RayNpcs[n].m_Joints) {
                    const float s_Distance = s_Joint.m_Layers[2].m_Distance;
                    s_Joint.m_Layers[0] = s_Joint.m_Layers[1] = RayResult { s_Distance };
                    s_Joint.m_Layers[2] = { s_Distance, HitKind::Something, 16, c_NoNpc, 0 };
                }
            s_Writer.Push(g_Frame);
        }
        s_Writer.StopAndWait(EndReason::Key);
    }
    else if (s_Mode == "drops") {
        s_Writer.Start(argv[2], Header());
        for (int i = 0; i < c_Frames; ++i) {
            FillFrame(g_Frame, i % 200, s_Yaw);
            g_Frame.m_Head.m_TimeMicros = i * 16667ull + 1;
            s_Writer.Push(g_Frame);
            if (i % 50 == 49) Sleep(60);
        }
        s_Writer.StopAndWait(EndReason::ModUnloaded);
        printf("dropped %u\n", s_Writer.FramesDropped());
    }
    else if (s_Mode == "crash") {
        s_Writer.Start(argv[2], Header());
        for (int i = 0; i < 100; ++i) {
            FillFrame(g_Frame, i, s_Yaw);
            s_Writer.Push(g_Frame);
        }
        Sleep(200);
        TerminateProcess(GetCurrentProcess(), 77);
    }
    return s_Writer.GetState() == Writer::State::Idle ? 0 : 1;
}
