#pragma once

#include "BoneRead.h"
#include "NumberTable.h"
#include "RayCaster.h"
#include "RecordFormat.h"

#include <array>
#include <cstdint>
#include <span>

class ZActor;

// Game thread, play-mode update. Copies what the game has right now into a frame. Every game pointer is found again each
// time and dropped before Fill returns: only numbers stay, and they are only compared.
class Capture {
public:
    static constexpr float c_NpcRange = 80.f;       // metres from the camera
    static constexpr float c_RayRange = 60.f;
    static constexpr float c_MarkAngle = 10.f;      // degrees off the crosshair, further away nobody is marked
    static constexpr float c_AmbiguousAngle = 1.f;  // the runner-up is this close behind

    struct Target {
        uint16_t m_Npc = Record::c_NoNpc;
        float m_Angle = 0.f;
        float m_Distance = 0.f;
        uint16_t m_RunnerUp = Record::c_NoNpc;
        float m_RunnerUpAngle = 0.f;
        Record::Vec3 m_Position; // its head, or a point over its feet
    };

    void Init(uintptr_t p_ModuleBase);

    // Before a recording. Null, or why there will be no rays.
    const char* Reset();
    std::array<uint32_t, Record::c_RayLayerTableSize> ReadLayerMasks() const { return m_Rays.ReadLayerMasks(); }
    uint32_t GameTimestamp() const { return m_Bones.PeTimestamp(); }

    // Camera, player, NPCs and bones. Returns who a mark would go to.
    Target ReadWorld(Record::Frame& p_Frame);

    // Rays for the NPCs of p_Marked first, then for the one at the crosshair, then for those that waited longest.
    void CastRays(Record::Frame& p_Frame, std::span<const uint16_t> p_Marked);

    // The frame is in the file: what it says about things needn't be said again.
    void OnFrameKept(const Record::Frame& p_Frame);

private:
    static constexpr size_t c_MostNpcs = 4096;
    static constexpr size_t c_MostThings = 8192;

    // Of one frame: the entity refs of the recorded NPCs and 47, to recognise them in a hit. Emptied by CastRays.
    struct Entities {
        std::array<uintptr_t, Record::c_MaxNpcs> m_Npcs {};
        uintptr_t m_Player = 0;
    };

    void ReadCamera(Record::FrameHead& p_Head) const;
    void ReadPlayer(Record::FrameHead& p_Head);
    void ReadNpcs(Record::Frame& p_Frame);
    void ReadBones(uintptr_t p_Actor, bool p_WantsSkeleton, Record::Npc& p_Npc);
    Target FindTarget(const Record::Frame& p_Frame) const;

    void CastAt(Record::Frame& p_Frame, size_t p_Npc, Record::RayPick p_Pick);
    Record::RayResult Identify(const RayCaster::Hit& p_Hit, size_t p_Target, Record::Frame& p_Frame);
    uint16_t FindThing(uintptr_t p_EntityRef, uint64_t p_EntityId, Record::Frame& p_Frame);

    uintptr_t m_ModuleBase = 0;
    BoneReader m_Bones;
    RayCaster m_Rays;
    Entities m_Entities;

    NumberTable<c_MostNpcs> m_NpcNumbers;
    NumberTable<c_MostThings> m_ThingNumbers;
    std::array<uint32_t, c_MostNpcs> m_LastRays {}; // m_FrameCount of an NPC's last rays, by number
    std::array<bool, c_MostThings> m_IsThingKnown {};
    uint32_t m_FrameCount = 0;
};
