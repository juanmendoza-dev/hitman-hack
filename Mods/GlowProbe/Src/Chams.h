#pragma once

#include "GlowOverride.h"
#include "NpcList.h"
#include "SightRays.h"
#include "SightRule.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <span>

// Gives every living NPC in range the glow type for seen or for blocked, or one type for all of them, and takes it off
// again. Game thread only.
//
// What it did to an NPC is kept as numbers that are compared with the game's list, never read through.
class Chams {
public:
    using Clock = std::chrono::steady_clock;

    // 24 is the type whose fill has been seen in the game, so a missing glow behind a wall can't be blamed on the type.
    static constexpr uint8_t c_SeenType = 23;
    static constexpr uint8_t c_BlockedType = 24;

    static constexpr float c_Range = 100.f; // metres from the camera
    static constexpr size_t c_MostMarks = 40; // the renderer has 63 a picture, for the game's own glows too
    static constexpr size_t c_MostLabels = 128;

    enum class Status : uint8_t { Marked, Refused, NotTested, NoMarkLeft, OutOfRange };

    struct Label {
        SVector3 m_Foot;
        int32_t m_Id = 0;
        float m_Distance = 0.f;
        Status m_Status = Status::OutOfRange;
        Sight m_Sight = Sight::Unknown;
        uint8_t m_Type = 0;    // what we want on it, 0 when that isn't known
        bool m_IsTest = false; // the type is the same for all
        const char* m_Why = nullptr; // refused
        uint8_t m_GameType = 0;      // refused for this one, or 0
        bool m_HasDrawn = false;
        GlowOverride::Drawn m_Drawn;
    };

    struct Counts {
        size_t m_InRange = 0; // living NPCs: what we want to mark
        size_t m_Seen = 0;    // marked as seen
        size_t m_Blocked = 0; // marked as blocked
        size_t m_Same = 0;    // marked with the type for all
        size_t m_Refused = 0;
        size_t m_NotTested = 0;
        size_t m_NoMarkLeft = 0;
        size_t m_Drawn = 0;   // marked, and in the last picture
        size_t m_Away = 0;    // ours is on them, but the game has them put away

        size_t Marked() const { return m_Seen + m_Blocked + m_Same; }
    };

    const char* Init(uintptr_t p_ModuleBase);

    // Null when seen and blocked can be told apart.
    const char* FindProblem();

    // From the next update on. Type 0: seen or blocked, by the rays. Any other: that one for every NPC.
    void SetPlan(uint8_t p_TypeForAll, size_t p_MostMarks);

    // Once per update while it is on, and after that until nothing of ours is left on an NPC.
    void Update(const NpcList& p_Npcs, bool p_IsOn, Clock::time_point p_Now);

    // The level took the NPCs and our types with it.
    void Forget() { m_RecordCount = 0; }

    bool HasMarks() const;
    const Counts& GetCounts() const { return m_Counts; }
    std::span<const Label> GetLabels() const { return std::span(m_Labels).first(m_LabelCount); }
    const Label* GetAimed() const { return m_IsAimed ? &m_Aimed : nullptr; }

private:
    // An NPC that is in the game's list, or was when it got our type.
    struct Record {
        NpcKey m_Key;
        uintptr_t m_Model = 0;
        uint8_t m_Type = 0; // ours that is on it, 0: none
        bool m_IsHere = false;
        SteadySight m_Sight;
        uint32_t m_LastTest = 0;
        Clock::time_point m_SetTime {};
        const char* m_Refusal = nullptr;
        uint8_t m_GameType = 0;
    };

    struct Place {
        float m_Rank; // the distance, a little less for one that is marked
        uint16_t m_Npc;
        uint16_t m_Record;
    };

    std::span<Record> Records() { return std::span(m_Records).first(m_RecordCount); }
    std::span<const Record> Records() const { return std::span(m_Records).first(m_RecordCount); }

    uint8_t TypeFor(Sight p_Sight) const; // 0 when it isn't known
    Record* FindOrAdd(const NpcKey& p_Key, size_t p_Start);
    void Match(const NpcList& p_Npcs);
    void TestSome(const NpcList& p_Npcs);
    void MarkInOrder(const NpcList& p_Npcs, bool p_IsOn);
    Status MarkOne(size_t p_Place, const NpcSight& p_Npc, Record& p_Record, bool p_IsOn);
    const char* Apply(const NpcSight& p_Npc, Record& p_Record, uint8_t p_Type);
    const char* PutOn(Record& p_Record, uint8_t p_Type);
    const char* TakeOff(Record& p_Record);
    Label MakeLabel(const NpcSight& p_Npc, const Record& p_Record, Status p_Status) const;
    void Count(const Label& p_Label);
    void DropUnmarked(bool p_IsOn);

    GlowOverride m_Override;
    SightRays m_Rays;
    uint8_t m_TypeForAll = 0;
    size_t m_MostMarks = c_MostMarks;

    std::array<Record, 2 * NpcList::c_MostNpcs> m_Records {}; // the NPCs there are, and the marked ones put away
    size_t m_RecordCount = 0;

    // Of one update.
    Clock::time_point m_Now {};
    uint32_t m_UpdateNumber = 0;
    std::array<Place, NpcList::c_MostNpcs> m_Places {}; // nearest first, those in range at the front
    size_t m_PlaceCount = 0;
    size_t m_InRange = 0;

    Counts m_Counts;
    std::array<Label, c_MostLabels> m_Labels {};
    size_t m_LabelCount = 0;
    Label m_Aimed;
    bool m_IsAimed = false;
};
