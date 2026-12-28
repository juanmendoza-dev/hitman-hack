#include "SightRays.h"

#include "SightRule.h"

namespace {
    // ACTOR_VISIBILITY: stops at what NPCs can't see through. Not at glass, NPCs or 47.
    constexpr uint32_t c_Layer = 13;

    // Over the feet, for an NPC without bones to aim at.
    constexpr std::array<float, 2> c_BonelessHeights { 1.6f, 1.f };

    Record::Vec3 ToVec3(const SVector3& p) {
        return { p.x, p.y, p.z };
    }
}

void SightRays::Init(uintptr_t p_ModuleBase) {
    m_ModuleBase = p_ModuleBase;
    m_Bones.Init(p_ModuleBase);
}

const char* SightRays::FindProblem() {
    return m_Rays.FindProblem(m_ModuleBase, m_Bones.IsRightBuild());
}

void SightRays::Begin() {
    m_Bones.BeginFrame();
}

void SightRays::End() {
    m_Rays.Release();
}

std::span<const Record::Vec3> SightRays::FindPoints(const NpcSight& p_Npc, Points& p_Points) {
    SkeletonPose s_Model, s_Pose;
    BoneFail s_Why = BoneFail::None;
    size_t s_Count = 0;

    if (m_Bones.TryGetSkeleton(p_Npc.m_Key.m_Actor, p_Npc.m_World, s_Model, s_Pose, s_Why)) {
        for (const uint8_t s_Joint : Record::c_RayJoints) {
            if (s_Pose.Has(static_cast<SkeletonJoint>(s_Joint))) {
                p_Points[s_Count++] = ToVec3(s_Pose.m_Joints[s_Joint]);
            }
        }
    }

    if (s_Count == 0) {
        for (const float s_Height : c_BonelessHeights) {
            const SVector3& s_Foot = p_Npc.m_World.Trans;
            p_Points[s_Count++] = { s_Foot.x, s_Foot.y, s_Foot.z + s_Height };
        }
    }

    return std::span(p_Points).first(s_Count);
}

bool SightRays::IsAnyJointReached(const SVector3& p_Camera, const NpcSight& p_Npc) {
    Points s_Points;

    return IsAnyReached(FindPoints(p_Npc, s_Points), [&](const Record::Vec3& p_Point) {
        return m_Rays.Cast(ToVec3(p_Camera), p_Point, c_Layer).m_IsHit;
    });
}
