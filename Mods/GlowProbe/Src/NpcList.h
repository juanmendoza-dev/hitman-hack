#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "Glacier/ZMath.h"

// Who an NPC is, as plain numbers. They are only compared: to use a model it has to be in the game's list right now.
struct NpcKey {
    int32_t m_Id = 0;
    uintptr_t m_Actor = 0;
    uintptr_t m_Entity = 0;

    bool operator==(const NpcKey&) const = default;
};

struct NpcSight {
    NpcKey m_Key;
    uintptr_t m_Model = 0; // body and clothes. Weapons and held items are objects of their own. 0 unless the next two agree
    uintptr_t m_ModelPointer = 0;
    uintptr_t m_ModelEntity = 0;
    SMatrix43 m_World;      // the origin is between the feet
    float m_Distance = 0.f; // from the camera
    float m_Angle = 0.f;    // off the crosshair, in degrees
    bool m_IsAlive = false;
};

// The NPCs the game has active. Read fresh and cleared again in every update.
class NpcList {
public:
    static constexpr size_t c_MostNpcs = 500; // the game's own array has this size

    void Read();
    void Clear() { m_Count = 0; }

    std::span<const NpcSight> All() const { return std::span(m_Npcs).first(m_Count); }
    const NpcSight* FindAimed() const;
    const SVector3& Camera() const { return m_Camera; } // only when there are NPCs

private:
    std::array<NpcSight, c_MostNpcs> m_Npcs;
    size_t m_Count = 0;
    SVector3 m_Camera;
};
