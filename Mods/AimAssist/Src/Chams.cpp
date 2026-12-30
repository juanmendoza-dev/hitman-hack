#include "Chams.h"

#include <algorithm>

#include "Logging.h"
#include "SplitDraw.h"

namespace {
    constexpr uint8_t c_Type = SplitDraw::c_CoveredType;
    constexpr float c_KeepMargin = 5.f;            // metres. At the edge of the range an NPC doesn't come and go
    constexpr std::chrono::seconds c_RetryTime(1); // when the game takes ours off, it isn't fought over in every update
}

const char* Chams::Init(uintptr_t p_ModuleBase) {
    return m_Override.Init(p_ModuleBase);
}

bool Chams::HasMarks() const {
    return std::ranges::any_of(Records(), &Record::m_HasOurs);
}

void Chams::Update(const NpcList& p_Npcs, bool p_IsOn, float p_Range, Clock::time_point p_Now) {
    const NpcSight* const s_Aimed = p_Npcs.FindAimed();
    size_t s_Next = 0;
    m_Now = p_Now;
    m_Counts = {};
    m_IsAimed = false;

    for (Record& s_Record : Records()) {
        s_Record.m_IsHere = false;
    }

    for (const NpcSight& s_Npc : p_Npcs.All()) {
        Record* const s_Record = FindOrAdd(s_Npc.m_Key, s_Next);

        if (!s_Record || s_Record->m_IsHere) {
            continue;
        }

        s_Record->m_IsHere = true;
        s_Next = s_Record - m_Records.data() + 1;

        const float s_Range = p_Range + (s_Record->m_HasOurs ? c_KeepMargin : 0.f);
        const bool s_IsInRange = s_Npc.m_IsAlive && s_Npc.m_Distance <= s_Range; // false for a NaN
        Mark(s_Npc, *s_Record, p_IsOn && s_IsInRange);

        if (s_IsInRange) {
            Note(s_Npc, *s_Record, &s_Npc == s_Aimed);
        }
    }

    m_Counts.m_Away = std::ranges::count_if(Records(), [](const Record& r) { return !r.m_IsHere && r.m_HasOurs; });

    // A marked NPC that the game has put away stays, to be put back when it returns.
    const auto s_Gone = std::ranges::remove_if(Records(), [&](const Record& r) { return !r.m_HasOurs && !(r.m_IsHere && p_IsOn); });
    m_RecordCount -= s_Gone.size();
}

// The game's list keeps its order, so the next NPC's record is nearly always the next one.
Chams::Record* Chams::FindOrAdd(const NpcKey& p_Key, size_t p_Start) {
    for (size_t i = 0; i < m_RecordCount; ++i) {
        Record& s_Record = m_Records[(p_Start + i) % m_RecordCount];

        if (s_Record.m_Key == p_Key) {
            return &s_Record;
        }
    }

    if (m_RecordCount == m_Records.size()) {
        return nullptr;
    }

    m_Records[m_RecordCount] = { p_Key };
    return &m_Records[m_RecordCount++];
}

void Chams::Mark(const NpcSight& p_Npc, Record& p_Record, bool p_IsWanted) {
    // The last refusal is kept: the log has it once, however often the NPC comes into the range.
    if (!p_IsWanted && !p_Record.m_HasOurs) {
        return;
    }

    uint8_t s_GameType = 0;
    const char* const s_Refusal = Apply(p_Npc, p_Record, p_IsWanted, s_GameType);

    if (s_Refusal && s_Refusal != p_Record.m_Refusal) {
        Logger::Info("[Chams] NPC {} left alone: {}. Type {}, kind {:X}, {:.0f} m", p_Npc.m_Key.m_Id, s_Refusal, s_GameType,
            m_Override.ReadKind(p_Npc.m_ModelPointer), p_Npc.m_Distance);
    }

    p_Record.m_Refusal = s_Refusal;
}

void Chams::Note(const NpcSight& p_Npc, const Record& p_Record, bool p_IsAimed) {
    GlowOverride::Drawn s_Drawn;
    const bool s_HasDrawn = p_Record.m_HasOurs && m_Override.ReadDrawn(p_Record.m_Model, s_Drawn);

    ++m_Counts.m_InRange;
    m_Counts.m_Marked += p_Record.m_HasOurs;
    m_Counts.m_Refused += p_Record.m_Refusal != nullptr;
    m_Counts.m_Drawn += s_HasDrawn && s_Drawn.m_Fade > 0;

    if (p_IsAimed) {
        m_Aimed = { p_Npc.m_Key.m_Id, p_Npc.m_Distance, p_Record.m_HasOurs, p_Record.m_Refusal, s_HasDrawn, s_Drawn };
        m_IsAimed = true;
    }
}

// Makes the NPC's override what it should be. The game is only called when that is a change. Null when it worked,
// otherwise why not. p_GameType: the game's own override, when that is why.
const char* Chams::Apply(const NpcSight& p_Npc, Record& p_Record, bool p_IsWanted, uint8_t& p_GameType) {
    if (p_Npc.m_Model == 0) {
        return "it has no model";
    }

    // Another model: the old one may be gone, so nothing is called on it.
    if (p_Npc.m_Model != p_Record.m_Model) {
        p_Record.m_Model = p_Npc.m_Model;
        p_Record.m_HasOurs = false;
        p_Record.m_SetTime = {};
    }

    GlowOverride::State s_State;

    if (const char* s_Problem = m_Override.Read(p_Record.m_Model, s_State)) {
        return s_Problem; // ours may still be on it, so that stays noted
    }

    // The game can take ours off, or put its own over it.
    if (!s_State.m_IsOn || s_State.m_Type != c_Type) {
        p_Record.m_HasOurs = false;
    }

    if (s_State.m_IsOn && !p_Record.m_HasOurs) {
        p_GameType = s_State.m_Type;
        return "the game has its own type on it"; // ours would take its place, and taking ours off would then end the game's
    }

    if (p_IsWanted == p_Record.m_HasOurs) {
        return nullptr;
    }

    return p_IsWanted ? PutOn(p_Record) : TakeOff(p_Record);
}

const char* Chams::PutOn(Record& p_Record) {
    if (m_Now - p_Record.m_SetTime < c_RetryTime) {
        return "the game took it off, trying again";
    }

    if (const char* s_Problem = m_Override.Set(p_Record.m_Model, c_Type)) {
        return s_Problem;
    }

    GlowOverride::State s_State;
    const char* const s_Problem = m_Override.Read(p_Record.m_Model, s_State);
    p_Record.m_SetTime = m_Now;
    p_Record.m_HasOurs = s_Problem || (s_State.m_IsOn && s_State.m_Type == c_Type); // can't be read: it may be on it
    return s_Problem || p_Record.m_HasOurs ? s_Problem : "it didn't take";
}

// It counts as ours until it is seen to be off, so the next update tries again.
const char* Chams::TakeOff(Record& p_Record) {
    if (const char* s_Problem = m_Override.Clear(p_Record.m_Model)) {
        return s_Problem;
    }

    GlowOverride::State s_State;

    if (const char* s_Problem = m_Override.Read(p_Record.m_Model, s_State)) {
        return s_Problem;
    }

    if (s_State.m_IsOn && s_State.m_Type == c_Type) {
        return "ours didn't come off";
    }

    p_Record.m_HasOurs = false;
    p_Record.m_SetTime = {};
    return nullptr;
}
