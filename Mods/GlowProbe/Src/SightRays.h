#pragma once

#include "NpcList.h"

#include <array>
#include <cstdint>
#include <span>

#include "BoneRead.h"
#include "RayCaster.h"

// Asks the game whether the camera has a free line to an NPC, with the recorder's ray. Game thread only.
class SightRays {
public:
    void Init(uintptr_t p_ModuleBase);

    // Null when rays can be cast, otherwise why not.
    const char* FindProblem();

    // Around the rays of one update.
    void Begin();
    void End();

    bool IsAnyJointReached(const SVector3& p_Camera, const NpcSight& p_Npc);

private:
    using Points = std::array<Record::Vec3, Record::c_RayJoints.size()>;

    std::span<const Record::Vec3> FindPoints(const NpcSight& p_Npc, Points& p_Points);

    uintptr_t m_ModuleBase = 0;
    BoneReader m_Bones;
    RayCaster m_Rays;
};
