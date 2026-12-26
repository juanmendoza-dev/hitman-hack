#pragma once

// The recording's file format, version 1. tools/lab/recording.py in the hitman hacks repo reads it: change both together
// and raise c_FormatVersion. No SDK header here, so the test lab can compile the writer on its own.
//
// File: FilePreamble, then chunks. A chunk is a ChunkHead and m_Size bytes. The first chunk is the header (text,
// "key=value" lines), then one frame chunk per frame, then an end chunk. Without an end chunk the file was cut off.
// Everything is little-endian and packed. World positions are metres, Z up.
//
// Frame chunk: FrameHead, then
//   m_NpcCount times    NpcHead, [int16 x 3 head] if NpcFlag::Head, [uint16 mask, int16 x 3 per set bit] if NpcFlag::Skeleton
//   m_RayNpcCount times RayNpcHead, then m_JointCount times (uint8 joint, one RayResult per layer in the header's order)
//   m_ThingCount times  Thing
//   m_MarkCount times   Mark
// Joint positions are world millimetres from the NPC's root position.

#include <array>
#include <cstddef>
#include <cstdint>

namespace Record {
    constexpr std::array<char, 8> c_FileMagic { 'H', 'M', 'R', 'E', 'C', 'O', 'R', 'D' };
    constexpr uint32_t c_FormatVersion = 1;
    constexpr uint32_t c_ChunkMagic = 0x4B4E4843; // "CHNK"

    constexpr size_t c_MaxNpcs = 48;
    constexpr size_t c_MaxSkeletons = 24;
    constexpr size_t c_JointCount = 16; // SkeletonJoint in BoneRead.h
    constexpr size_t c_MaxRayNpcs = 4;
    constexpr size_t c_RayJointCount = 7;
    constexpr size_t c_RayLayerCount = 3;
    constexpr size_t c_MaxThings = 16;
    constexpr size_t c_MaxMarks = 4;
    constexpr uint16_t c_NoNpc = 0xFFFF;
    constexpr uint16_t c_NoThing = 0xFFFF;

    enum class ChunkType : uint32_t { Header = 1, Frame = 2, End = 3 };

    enum class EndReason : uint32_t { Key = 1, ModUnloaded = 2 };

    namespace FrameFlag {
        enum : uint32_t {
            Playing = 1 << 0,    // the play-mode update ran: camera, NPCs and rays below are this frame's
            Paused = 1 << 1,     // the game clock's own pause flag
            Camera = 1 << 2,     // m_Camera is valid
            Player = 1 << 3,     // m_Player is valid
            Render = 1 << 4,     // m_Render* is valid
            Foreground = 1 << 5, // the game's window has the keyboard
            AimButton = 1 << 6,  // right mouse
            FireButton = 1 << 7, // left mouse
            Rays = 1 << 8,       // rays can be cast
            Bones = 1 << 9,      // the bone reader knows this game build
            Actors = 1 << 10,    // the NPC list was there and made sense
        };
    }

    namespace NpcFlag {
        enum : uint8_t {
            Alive = 1 << 0,
            Head = 1 << 1,         // the head bone was read
            Skeleton = 1 << 2,
            JointTooFar = 1 << 3,  // a joint over 32 m from the root was left out
        };
    }

    // Why an NPC has rays this frame or not. Only Tested has results.
    enum class RayState : uint8_t { Tested = 1, NotItsTurn = 2, TooFar = 3, NoBones = 4, RaysOff = 5 };

    enum class RayPick : uint8_t { Marked = 1, Crosshair = 2, Turn = 3 };

    enum class HitKind : uint8_t {
        Nothing = 0,     // the ray reached the joint
        Target = 1,      // the NPC it was cast at
        OtherNpc = 2,    // m_Npc
        Player = 3,
        Something = 4,   // m_Thing
        Unidentified = 5 // a hit, but the game named no entity or it couldn't be read
    };

    enum class MarkKind : uint8_t { Visible = 1, Hidden = 2, Partly = 3 };

    enum class MarkState : uint8_t {
        Ok = 1,
        Ambiguous = 2, // another NPC was almost as near the crosshair
        NoNpc = 3,     // nobody near the crosshair
    };

    struct Vec3 {
        float x = 0.f, y = 0.f, z = 0.f;
    };

    // Rows of a transform: right, up, backward and position for a camera, X, Y, Z axis and position for a character.
    struct Transform {
        Vec3 m_X, m_Y, m_Z, m_Position;
    };

#pragma pack(push, 1)
    struct FilePreamble {
        std::array<char, 8> m_Magic = c_FileMagic;
        uint32_t m_Version = c_FormatVersion;
    };

    struct ChunkHead {
        uint32_t m_Magic = c_ChunkMagic;
        ChunkType m_Type = ChunkType::Frame;
        uint32_t m_Size = 0;
        uint32_t m_Sequence = 0; // counts dropped frames too, so a gap is a drop
        uint32_t m_Crc = 0;      // CRC-32 of m_Type to m_Sequence and the payload
    };

    struct FrameHead {
        uint64_t m_TimeMicros = 0; // since the recording started
        int64_t m_GameTicks = 0;   // the game clock, 2^20 a second
        float m_GameDelta = 0.f;   // seconds
        float m_RealDelta = 0.f;
        uint32_t m_Flags = 0;
        uint32_t m_Dropped = 0;    // frames lost so far
        uint16_t m_Scene = 0;      // goes up when the game clears its scene
        uint8_t m_LoadingStage = 0xFF; // ESceneLoadingStage, 8 = playing, 0xFF = not known

        Transform m_Camera;
        Transform m_Player;

        // What the renderer drew last, read on the render thread. Its forward is +m_Z, unlike the camera entity's.
        Transform m_Render;
        float m_ProjectionX = 0.f; // cameraViewToClip.m11
        float m_ProjectionY = 0.f; // cameraViewToClip.m22, cot(vertical FOV / 2)
        uint32_t m_RenderFrame = 0;
        uint32_t m_RenderAgeMicros = 0;

        // The game's own reads of the two look actions since the last frame: the last value, and how many reads.
        float m_LookX = 0.f;
        float m_LookY = 0.f;
        uint16_t m_LookReadsX = 0;
        uint16_t m_LookReadsY = 0;

        uint16_t m_ActiveNpcs = 0;    // in the game's list
        uint16_t m_NpcsInRange = 0;
        uint16_t m_NpcCount = 0;      // recorded here: the nearest ones
        uint16_t m_SkeletonsTried = 0;
        uint8_t m_RayNpcCount = 0;
        uint8_t m_ThingCount = 0;
        uint8_t m_MarkCount = 0;
        uint16_t m_RayMicros = 0;     // time spent on rays
        uint16_t m_CaptureMicros = 0; // time spent on the whole frame, rays included

        uint16_t m_CrosshairNpc = c_NoNpc; // the NPC a mark would go to
        float m_CrosshairAngle = 0.f;      // degrees
    };

    struct NpcHead {
        uint16_t m_Id = c_NoNpc; // same NPC, same id, for the whole recording
        uint8_t m_Flags = 0;
        uint8_t m_HeadFail = 0;     // BoneFail
        uint8_t m_SkeletonFail = 0; // BoneFail
        RayState m_RayState = RayState::NotItsTurn;
        int32_t m_RuntimeId = 0;    // the game's own number
        Vec3 m_Position;
        std::array<int16_t, 9> m_Axes {}; // X, Y, Z axis, 1 = c_AxisScale
    };

    struct RayNpcHead {
        uint16_t m_Id = c_NoNpc;
        RayPick m_Pick = RayPick::Turn;
        uint8_t m_JointCount = 0;
    };

    struct RayResult {
        float m_Distance = 0.f; // from the camera to the hit, or to the joint when nothing was hit
        HitKind m_Kind = HitKind::Nothing;
        uint8_t m_HitLayer = 0; // ECollidableLayer
        uint16_t m_Npc = c_NoNpc;
        uint16_t m_Thing = c_NoThing;
    };

    // Says once what a thing number stands for.
    struct Thing {
        uint16_t m_Number = c_NoThing;
        uint64_t m_EntityId = 0; // the same in every session
        uint64_t m_Address = 0;
    };

    struct Mark {
        MarkKind m_Kind = MarkKind::Visible;
        MarkState m_State = MarkState::NoNpc;
        uint16_t m_Npc = c_NoNpc;
        float m_Angle = 0.f; // degrees off the crosshair
        float m_Distance = 0.f;
        uint16_t m_RunnerUp = c_NoNpc;
        float m_RunnerUpAngle = 0.f;
        uint64_t m_PressMicros = 0;
    };

    struct EndChunk {
        EndReason m_Reason = EndReason::Key;
        uint32_t m_FramesWritten = 0;
        uint32_t m_FramesDropped = 0;
        uint64_t m_TimeMicros = 0;
    };
#pragma pack(pop)

    constexpr float c_AxisScale = 16384.f;
    constexpr float c_JointScale = 1000.f;
    constexpr size_t c_PackedPointSize = 3 * sizeof(int16_t);
    constexpr size_t c_MaxNpcSize = sizeof(NpcHead) + c_PackedPointSize;
    constexpr size_t c_MaxSkeletonSize = sizeof(uint16_t) + c_JointCount * c_PackedPointSize;
    constexpr size_t c_MaxRayNpcSize = sizeof(RayNpcHead) + c_RayJointCount * (1 + c_RayLayerCount * sizeof(RayResult));
    constexpr size_t c_MaxFrameSize = sizeof(FrameHead) + c_MaxNpcs * c_MaxNpcSize + c_MaxSkeletons * c_MaxSkeletonSize +
        c_MaxRayNpcs * c_MaxRayNpcSize + c_MaxThings * sizeof(Thing) + c_MaxMarks * sizeof(Mark);

    // ---- One frame as the recorder fills it, before packing ----

    struct Npc {
        NpcHead m_Head; // m_Axes and the two pose flags are filled in by EncodeFrame
        Transform m_Root;
        bool m_HasHead = false;
        Vec3 m_HeadBone;
        uint16_t m_Joints = 0; // bit i: m_Joint[i] is valid, 0 = no skeleton
        std::array<Vec3, c_JointCount> m_Joint {};
    };

    struct RayJoint {
        uint8_t m_Joint = 0;
        std::array<RayResult, c_RayLayerCount> m_Layers {};
    };

    struct RayNpc {
        RayNpcHead m_Head;
        std::array<RayJoint, c_RayJointCount> m_Joints {};
    };

    // The counts in m_Head say how much of each array is used.
    struct Frame {
        FrameHead m_Head;
        std::array<Npc, c_MaxNpcs> m_Npcs {};
        std::array<RayNpc, c_MaxRayNpcs> m_RayNpcs {};
        std::array<Thing, c_MaxThings> m_Things {};
        std::array<Mark, c_MaxMarks> m_Marks {};
    };

    using FrameBytes = std::array<uint8_t, c_MaxFrameSize>;

    // Packs the frame, returns the size. Never more than c_MaxFrameSize: counts over their array's size are cut.
    size_t EncodeFrame(const Frame& p_Frame, FrameBytes& p_Out);
}
