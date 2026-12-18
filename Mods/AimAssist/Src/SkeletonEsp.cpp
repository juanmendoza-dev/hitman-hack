#include "SkeletonEsp.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {
    // Actors looked at per frame; the box ESP's own cap (c_EspMaxTargets) is 500.
    constexpr size_t c_MaxActors = 512;

    // The game-thread stand-in for the render thread's frustum test (IsPointInsideViewFrustum is a renderer call). A
    // cone around the camera forward that holds every pixel of any likely screen: half the diagonal of a 21:9 screen at
    // a 90 deg vertical FOV is 68.5 deg. Widened by atan(c_ConeSlack / distance) so a body half in view is kept, and
    // anything within c_ConeAlwaysKeep of the camera is kept. It only saves reads; the render thread still drops lines
    // behind the camera.
    constexpr float c_ConeHalfAngleRad = 75.f * 3.14159265f / 180.f;
    constexpr float c_ConeSlack = 1.f;
    constexpr float c_ConeAlwaysKeep = 2.f;
    constexpr float c_ConeAimHeight = 1.f; // the cone tests foot + 1 m, about the pelvis

    struct Candidate {
        uint32_t m_Actor;
        float m_DistanceSquared;
    };

    bool InCone(const SVector3& p_Foot, const SVector3& p_Camera, const SVector3& p_Forward) {
        const float x = p_Foot.x - p_Camera.x;
        const float y = p_Foot.y - p_Camera.y;
        const float z = p_Foot.z + c_ConeAimHeight - p_Camera.z;
        const float s_Distance = std::sqrt(x * x + y * y + z * z);

        if (!(s_Distance > c_ConeAlwaysKeep)) {
            return std::isfinite(s_Distance);
        }

        const float s_Cos = (x * p_Forward.x + y * p_Forward.y + z * p_Forward.z) / s_Distance;
        const float s_Angle = std::acos(std::clamp(s_Cos, -1.f, 1.f));

        return s_Angle <= c_ConeHalfAngleRad + std::atan(c_ConeSlack / s_Distance);
    }

    float MicrosSince(std::chrono::steady_clock::time_point p_Start) {
        return std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - p_Start).count();
    }
}

void SkeletonEsp::Clear() {
    m_SlotCount = 0;
    m_FailCounts = {};
    m_PassMicrosMax = 0.f;
    m_ReadMicrosMax = 0.f;
}

void SkeletonEsp::Update(
    BoneReader& p_Reader, const SkeletonActor* p_Actors, size_t p_Count, float p_Range, int p_Reads,
    const SVector3* p_Camera, const SVector3* p_Forward, SkeletonFrame& p_Out
) {
    const auto s_Start = std::chrono::steady_clock::now();

    ++m_Frame; // starts at 1, so a slot's m_TriedFrame of 0 means never read
    p_Out.m_Count = 0;
    p_Out.m_Stats = SkeletonStats {};

    SkeletonStats& s_Stats = p_Out.m_Stats;
    const float s_RangeSquared = p_Range * p_Range;
    const auto s_Budget = static_cast<size_t>(std::clamp(p_Reads, c_SkeletonMinReads, c_SkeletonMaxReads));

    // 1. Actors in range and cone, nearest c_SkeletonMaxFigures kept, nearest first.
    std::array<Candidate, c_MaxActors> s_Candidates;
    size_t s_CandidateCount = 0;

    for (size_t i = 0; i < p_Count && i < c_MaxActors; ++i) {
        const SkeletonActor& s_Actor = p_Actors[i];

        if (s_Actor.m_Id == 0 || !(s_Actor.m_DistanceSquared <= s_RangeSquared)) {
            continue;
        }

        if (p_Camera && p_Forward && !InCone(s_Actor.m_World.Trans, *p_Camera, *p_Forward)) {
            continue;
        }

        s_Candidates[s_CandidateCount++] = Candidate { static_cast<uint32_t>(i), s_Actor.m_DistanceSquared };
    }

    s_Stats.m_Candidates = static_cast<uint32_t>(s_CandidateCount);

    const size_t s_Kept = std::min(s_CandidateCount, c_SkeletonMaxFigures);
    std::partial_sort(
        s_Candidates.begin(), s_Candidates.begin() + s_Kept, s_Candidates.begin() + s_CandidateCount,
        [](const Candidate& a, const Candidate& b) { return a.m_DistanceSquared < b.m_DistanceSquared; }
    );

    // 2. Each kept actor takes its old slot (matched by id) or a fresh one. Actors no longer kept lose theirs.
    for (size_t i = 0; i < s_Kept; ++i) {
        const uintptr_t s_Id = p_Actors[s_Candidates[i].m_Actor].m_Id;
        Slot s_Slot;
        s_Slot.m_Id = s_Id;

        for (size_t k = 0; k < m_SlotCount; ++k) {
            if (m_Slots[k].m_Id == s_Id) {
                s_Slot = m_Slots[k];
                break;
            }
        }

        m_NextSlots[i] = s_Slot;
    }

    m_Slots.swap(m_NextSlots);
    m_SlotCount = s_Kept;

    // 3. Read order: the pose the reader holds already, then the longest since its last read, then the nearest.
    const uintptr_t s_Reusable = p_Reader.ReusableActor();
    std::array<uint8_t, c_SkeletonMaxFigures> s_Order;

    for (size_t i = 0; i < s_Kept; ++i) {
        s_Order[i] = static_cast<uint8_t>(i);
    }

    const auto s_Before = [&](uint8_t a, uint8_t b) {
        const bool s_ReuseA = s_Reusable != 0 && m_Slots[a].m_Id == s_Reusable;
        const bool s_ReuseB = s_Reusable != 0 && m_Slots[b].m_Id == s_Reusable;

        if (s_ReuseA != s_ReuseB) {
            return s_ReuseA;
        }

        if (m_Slots[a].m_TriedFrame != m_Slots[b].m_TriedFrame) {
            return m_Slots[a].m_TriedFrame < m_Slots[b].m_TriedFrame;
        }

        return a < b;
    };

    const size_t s_ReadCount = std::min(s_Budget, s_Kept);
    std::partial_sort(s_Order.begin(), s_Order.begin() + s_ReadCount, s_Order.begin() + s_Kept, s_Before);

    // 4. The reads. Counters are this pass's share of the reader's frame counters.
    const BoneReadStats s_StatsBefore = p_Reader.FrameStats();

    for (size_t r = 0; r < s_ReadCount; ++r) {
        Slot& s_Slot = m_Slots[s_Order[r]];
        const SkeletonActor& s_Actor = p_Actors[s_Candidates[s_Order[r]].m_Actor];
        const auto s_ReadStart = std::chrono::steady_clock::now();
        SkeletonPose s_Model;
        SkeletonPose s_Unused;
        BoneFail s_Why = BoneFail::NotRead;

        if (p_Reader.TryGetSkeleton(s_Actor.m_Id, s_Actor.m_World, s_Model, s_Unused, s_Why)) {
            s_Slot.m_Model = s_Model;
            s_Slot.m_HasPose = true;
            s_Slot.m_PoseFrame = m_Frame;
        }
        else {
            ++s_Stats.m_ReadsFailed;

            if (static_cast<size_t>(s_Why) < m_FailCounts.size()) {
                ++m_FailCounts[static_cast<size_t>(s_Why)];
            }
        }

        s_Slot.m_TriedFrame = m_Frame;
        s_Slot.m_LastRead = s_Why;
        s_Stats.m_ReadMicrosMax = std::max(s_Stats.m_ReadMicrosMax, MicrosSince(s_ReadStart));
    }

    const BoneReadStats& s_StatsAfter = p_Reader.FrameStats();
    s_Stats.m_Reads = static_cast<uint32_t>(s_ReadCount);
    s_Stats.m_PoseCopies = s_StatsAfter.m_PoseCopies - s_StatsBefore.m_PoseCopies;
    s_Stats.m_PageQueries = s_StatsAfter.m_PageQueries - s_StatsBefore.m_PageQueries;
    s_Stats.m_VirtualQueries = s_StatsAfter.m_VirtualQueries - s_StatsBefore.m_VirtualQueries;

    // 5. Every kept figure placed on this frame's matrix, if its stored pose is young enough. Nearest first.
    for (size_t i = 0; i < s_Kept; ++i) {
        Slot& s_Slot = m_Slots[i];
        const SkeletonActor& s_Actor = p_Actors[s_Candidates[i].m_Actor];
        SkeletonFigure& s_Figure = p_Out.m_Figures[i];

        s_Figure = SkeletonFigure {};
        s_Figure.m_Distance = std::sqrt(s_Candidates[i].m_DistanceSquared);
        s_Figure.m_LastRead = s_Slot.m_LastRead;

        if (s_Slot.m_HasPose && m_Frame - s_Slot.m_PoseFrame > c_SkeletonMaxAgeFrames) {
            s_Slot.m_HasPose = false;
        }

        if (s_Slot.m_HasPose) {
            s_Figure.m_Age = static_cast<uint8_t>(m_Frame - s_Slot.m_PoseFrame);
            s_Figure.m_Placed = PlaceSkeleton(s_Slot.m_Model, s_Actor.m_World, s_Figure.m_World);
            s_Figure.m_Drawable = s_Figure.m_Placed == BoneFail::None;
        }

        if (s_Figure.m_Drawable) {
            ++s_Stats.m_Drawable;
            s_Stats.m_Held += s_Figure.m_Age > 0 ? 1 : 0;
        }
        else {
            ++s_Stats.m_NoPose;
        }
    }

    p_Out.m_Count = s_Kept;
    s_Stats.m_PassMicros = MicrosSince(s_Start);
    m_PassMicrosMax = std::max(m_PassMicrosMax, s_Stats.m_PassMicros);
    m_ReadMicrosMax = std::max(m_ReadMicrosMax, s_Stats.m_ReadMicrosMax);
    p_Out.m_FailCounts = m_FailCounts;
    p_Out.m_PassMicrosMax = m_PassMicrosMax;
    p_Out.m_ReadMicrosMax = m_ReadMicrosMax;
}
