#pragma once

#include "GlowOverride.h"
#include "NpcList.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <span>

// Gives every living NPC in range our glow type and takes it off again. Which of them are drawn is up to SplitDraw. Game
// thread only.
//
// What it did to an NPC is kept as numbers that are compared with the game's list, never read through.
class Chams {
public:
    using Clock = std::chrono::steady_clock;

    // Metres from the camera.
    static constexpr float c_MinRange = 5.f;
    static constexpr float c_MaxRange = 100.f;
    static constexpr float c_DefaultRange = c_MaxRange;

    struct Counts {
        size_t m_InRange = 0; // living NPCs: what we want to mark
        size_t m_Marked = 0;
        size_t m_Refused = 0;
        size_t m_Drawn = 0; // marked, and in the last picture
        size_t m_Away = 0;  // ours is on them, but the game has them put away
    };

    // The NPC at the crosshair, for the log.
    struct Aimed {
        int32_t m_Id = 0;
        float m_Distance = 0.f;
        bool m_IsMarked = false;
        const char* m_Refusal = nullptr;
        bool m_HasDrawn = false;
        GlowOverride::Drawn m_Drawn;
    };

    const char* Init(uintptr_t p_ModuleBase);

    // Once per update while it is on, and after that until nothing of ours is left on an NPC. p_Range: in metres from the camera.
    void Update(const NpcList& p_Npcs, bool p_IsOn, float p_Range, Clock::time_point p_Now);

    // The level took the NPCs and our types with it.
    void Forget() { m_RecordCount = 0; }

    bool HasMarks() const;
    const Counts& GetCounts() const { return m_Counts; }
    const Aimed* GetAimed() const { return m_IsAimed ? &m_Aimed : nullptr; }

private:
    // An NPC that is in the game's list, or was when it got our type.
    struct Record {
        NpcKey m_Key;
        uintptr_t m_Model = 0;
        bool m_HasOurs = false;
        bool m_IsHere = false;
        Clock::time_point m_SetTime {};
        const char* m_Refusal = nullptr;
    };

    std::span<Record> Records() { return std::span(m_Records).first(m_RecordCount); }
    std::span<const Record> Records() const { return std::span(m_Records).first(m_RecordCount); }

    Record* FindOrAdd(const NpcKey& p_Key, size_t p_Start);
    void Mark(const NpcSight& p_Npc, Record& p_Record, bool p_IsWanted);
    void Note(const NpcSight& p_Npc, const Record& p_Record, bool p_IsAimed);
    const char* Apply(const NpcSight& p_Npc, Record& p_Record, bool p_IsWanted, uint8_t& p_GameType);
    const char* PutOn(Record& p_Record);
    const char* TakeOff(Record& p_Record);

    GlowOverride m_Override;
    std::array<Record, 2 * NpcList::c_MostNpcs> m_Records {}; // the NPCs there are, and the marked ones put away
    size_t m_RecordCount = 0;

    // Of one update.
    Clock::time_point m_Now {};
    Counts m_Counts;
    Aimed m_Aimed;
    bool m_IsAimed = false;
};
