#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "BoneRead.h"

// Figures kept and handed to the render thread per frame: the nearest this many actors that pass range and cone.
constexpr size_t c_SkeletonMaxFigures = 64;
// A figure not read again within this many frames is not drawn (its stored pose is too old).
constexpr uint32_t c_SkeletonMaxAgeFrames = 3;
constexpr int c_SkeletonMinReads = 1;
constexpr int c_SkeletonMaxReads = 32;

// One actor the box ESP has this frame. m_Id is the ZActor address as a number, compared only.
struct SkeletonActor {
    uintptr_t m_Id = 0;
    float m_DistanceSquared = 0.f; // to the player's foot
    SMatrix43 m_World;             // m_mTransform this frame
};

struct SkeletonFigure {
    SkeletonPose m_World;              // valid when m_Drawable
    bool m_Drawable = false;
    uint8_t m_Age = 0;                 // frames since m_World's pose was read; 0 = read this frame
    BoneFail m_LastRead = BoneFail::NotRead; // the last read of this actor (None = good), NotRead before the first
    BoneFail m_Placed = BoneFail::None;      // PlaceSkeleton on this frame's matrix, when a stored pose exists
    float m_Distance = 0.f;
};

struct SkeletonStats {
    uint32_t m_Candidates = 0;     // in range and cone (before the 64 cap)
    uint32_t m_Reads = 0;          // TryGetSkeleton calls this frame
    uint32_t m_ReadsFailed = 0;
    uint32_t m_PoseCopies = 0;     // bulk pose copies by those reads (a reused head read's pose adds none)
    uint32_t m_PageQueries = 0;
    uint32_t m_VirtualQueries = 0;
    uint32_t m_Drawable = 0;       // figures with a pose to draw (read this frame or held)
    uint32_t m_Held = 0;           // of those, drawn from a stored pose
    uint32_t m_NoPose = 0;         // kept but nothing to draw: never read well, too old, or rejected on this frame's matrix
    float m_PassMicros = 0.f;      // the whole pass this frame
    float m_ReadMicrosMax = 0.f;   // largest single read this frame
};

// Game thread to render thread. Fixed size.
struct SkeletonFrame {
    size_t m_Count = 0;
    std::array<SkeletonFigure, c_SkeletonMaxFigures> m_Figures;
    SkeletonStats m_Stats;
    BoneFailCounts m_FailCounts {}; // failed reads by reason since the last Clear
    float m_PassMicrosMax = 0.f;    // since the last Clear
    float m_ReadMicrosMax = 0.f;    // since the last Clear

    // Only the figures in use.
    void CopyFrom(const SkeletonFrame& p_Other) {
        m_Count = std::min(p_Other.m_Count, m_Figures.size());
        std::copy_n(p_Other.m_Figures.begin(), m_Count, m_Figures.begin());
        m_Stats = p_Other.m_Stats;
        m_FailCounts = p_Other.m_FailCounts;
        m_PassMicrosMax = p_Other.m_PassMicrosMax;
        m_ReadMicrosMax = p_Other.m_ReadMicrosMax;
    }
};

// Game thread only. Picks which actors to read this frame within the budget, keeps each actor's last good model pose
// as plain values (no pointers), and places every kept pose on this frame's matrix.
//
// Budget: at most p_Reads skeleton reads a frame. Order: the actor whose pose the reader already holds from a good head
// read this frame (no second pose copy), then the one read longest ago, nearest first on a tie. So every kept figure is
// read once every ceil(figures / reads) frames. A figure not read this frame is drawn from its last good model pose
// on this frame's m_mTransform, for at most c_SkeletonMaxAgeFrames frames, then not drawn.
class SkeletonEsp {
public:
    // Scene change, or the toggle off: forget every stored pose and the counts.
    void Clear();

    // p_Camera / p_Forward: camera position and unit forward, or null to skip the cone test. p_Range in metres.
    void Update(
        BoneReader& p_Reader, const SkeletonActor* p_Actors, size_t p_Count, float p_Range, int p_Reads,
        const SVector3* p_Camera, const SVector3* p_Forward, SkeletonFrame& p_Out
    );

private:
    struct Slot {
        uintptr_t m_Id = 0;
        SkeletonPose m_Model;
        bool m_HasPose = false;
        uint32_t m_PoseFrame = 0;  // frame of the last good read
        uint32_t m_TriedFrame = 0; // frame of the last read, good or not; 0 = never
        BoneFail m_LastRead = BoneFail::NotRead;
    };

    std::array<Slot, c_SkeletonMaxFigures> m_Slots {};
    std::array<Slot, c_SkeletonMaxFigures> m_NextSlots {};
    size_t m_SlotCount = 0;
    uint32_t m_Frame = 0;
    BoneFailCounts m_FailCounts {};
    float m_PassMicrosMax = 0.f;
    float m_ReadMicrosMax = 0.f;
};
