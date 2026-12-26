#pragma once

#include "RecordFormat.h"

#include <array>
#include <cstdint>
#include <string>

namespace Record {
    constexpr size_t c_RayLayerTableSize = 26; // ERayLayer

    // The joints rays are cast at, as SkeletonJoint numbers.
    constexpr std::array<uint8_t, c_RayJointCount> c_RayJoints { 3, 1, 0, 6, 9, 12, 15 };

    // The game's ray layers a joint is tested on, as ERayLayer numbers. 13: what NPCs can't see through, glass is
    // ignored. 5: what stops a bullet, glass ignored. 3: 47's own shots, stops at glass and at people.
    constexpr std::array<uint8_t, c_RayLayerCount> c_RayLayers { 13, 5, 3 };

    struct HeaderInfo {
        std::string m_Started;       // local time
        uint32_t m_GameTimestamp = 0;
        std::string m_RaysProblem;   // empty: rays work
        std::string m_BoneFailNames; // comma separated, in BoneFail's order
        std::array<uint32_t, c_RayLayerTableSize> m_LayerMasks {}; // which collidable layers each ray layer can hit
        bool m_HasAimAssist = false;
        float m_NpcRange = 0.f;
        float m_RayRange = 0.f;
        float m_MarkAngle = 0.f;
        float m_AmbiguousAngle = 0.f;
    };

    // The header chunk's text. Allocates, so only when a recording starts.
    std::string MakeHeader(const HeaderInfo& p_Info);
}
