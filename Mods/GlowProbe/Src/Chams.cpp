#include "Chams.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Logging.h"

namespace {
    constexpr size_t c_TestsPerUpdate = 4;  // NPCs, up to 7 rays each
    constexpr float c_KeepMargin = 5.f;     // metres. At the edge of the range, or of the marks, an NPC doesn't come and go
    constexpr float c_LabelRange = 150.f;   // out of range is said up to here
    constexpr std::chrono::seconds c_RetryTime(1); // when the game takes ours off, it isn't fought over in every update
}

uint8_t Chams::TypeFor(Sight p_Sight) const {
    if (m_TypeForAll != 0) {
        return m_TypeForAll;
    }

    switch (p_Sight) {
        case Sight::Seen: return c_SeenType;
        case Sight::Blocked: return c_BlockedType;
        default: return 0;
    }
}

const char* Chams::Init(uintptr_t p_ModuleBase) {
    m_Rays.Init(p_ModuleBase);
    return m_Override.Init(p_ModuleBase);
}

const char* Chams::FindProblem() {
    return m_Rays.FindProblem();
}

void Chams::SetPlan(uint8_t p_TypeForAll, size_t p_MostMarks) {
    m_TypeForAll = p_TypeForAll;
    m_MostMarks = p_MostMarks;
}

bool Chams::HasMarks() const {
    return std::ranges::any_of(Records(), [](const Record& r) { return r.m_Type != 0; });
}

void Chams::Update(const NpcList& p_Npcs, bool p_IsOn, Clock::time_point p_Now) {
    m_Now = p_Now;
    ++m_UpdateNumber;
    Match(p_Npcs);

    if (p_IsOn && m_TypeForAll == 0) {
        TestSome(p_Npcs);
    }

    MarkInOrder(p_Npcs, p_IsOn);
    DropUnmarked(p_IsOn);
}

// ---- Who is there ----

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

void Chams::Match(const NpcList& p_Npcs) {
    const auto s_Npcs = p_Npcs.All();
    size_t s_Next = 0;
    m_PlaceCount = 0;

    for (Record& s_Record : Records()) {
        s_Record.m_IsHere = false;
    }

    for (size_t i = 0; i < s_Npcs.size(); ++i) {
        Record* s_Record = FindOrAdd(s_Npcs[i].m_Key, s_Next);

        if (!s_Record || s_Record->m_IsHere) {
            continue;
        }

        const size_t s_Index = s_Record - m_Records.data();
        const float s_Rank = s_Npcs[i].m_Distance - (s_Record->m_Type != 0 ? c_KeepMargin : 0.f);
        const bool s_IsCandidate = s_Npcs[i].m_IsAlive && std::isfinite(s_Rank);

        s_Record->m_IsHere = true;
        s_Next = s_Index + 1;
        m_Places[m_PlaceCount++] = {
            s_IsCandidate ? s_Rank : std::numeric_limits<float>::infinity(), static_cast<uint16_t>(i), static_cast<uint16_t>(s_Index)
        };
    }

    const auto s_Places = std::span(m_Places).first(m_PlaceCount);
    std::ranges::sort(s_Places, {}, &Place::m_Rank);
    m_InRange = std::ranges::count_if(s_Places, [](const Place& p) { return p.m_Rank <= c_Range; });
}

// ---- Seen or blocked ----

// Only those that can get a mark, longest wait first.
void Chams::TestSome(const NpcList& p_Npcs) {
    const auto s_Marked = std::span(m_Places).first(std::min(m_InRange, m_MostMarks));

    if (s_Marked.empty() || m_Rays.FindProblem()) {
        return;
    }

    const double s_Seconds = std::chrono::duration<double>(m_Now.time_since_epoch()).count();
    m_Rays.Begin();

    for (size_t i = 0; i < std::min(c_TestsPerUpdate, s_Marked.size()); ++i) {
        const auto s_Next = std::ranges::min_element(s_Marked, {}, [&](const Place& p) { return m_Records[p.m_Record].m_LastTest; });
        Record& s_Record = m_Records[s_Next->m_Record];
        s_Record.m_LastTest = m_UpdateNumber;
        s_Record.m_Sight.Add(m_Rays.IsAnyJointReached(p_Npcs.Camera(), p_Npcs.All()[s_Next->m_Npc]), s_Seconds);
    }

    m_Rays.End();
}

// ---- The marks ----

void Chams::MarkInOrder(const NpcList& p_Npcs, bool p_IsOn) {
    const NpcSight* s_Aimed = p_Npcs.FindAimed();
    m_Counts = {};
    m_LabelCount = 0;
    m_IsAimed = false;

    for (size_t i = 0; i < m_PlaceCount; ++i) {
        const NpcSight& s_Npc = p_Npcs.All()[m_Places[i].m_Npc];
        Record& s_Record = m_Records[m_Places[i].m_Record];
        const Status s_Status = MarkOne(i, s_Npc, s_Record, p_IsOn);

        if (!s_Npc.m_IsAlive || !(s_Npc.m_Distance <= c_LabelRange)) {
            continue;
        }

        const Label s_Label = MakeLabel(s_Npc, s_Record, s_Status);
        Count(s_Label);

        if (m_LabelCount < m_Labels.size()) {
            m_Labels[m_LabelCount++] = s_Label;
        }

        if (&s_Npc == s_Aimed) {
            m_Aimed = s_Label;
            m_IsAimed = true;
        }
    }

    m_Counts.m_InRange = m_InRange;
    m_Counts.m_Away = std::ranges::count_if(Records(), [](const Record& r) { return !r.m_IsHere && r.m_Type != 0; });
}

Chams::Status Chams::MarkOne(size_t p_Place, const NpcSight& p_Npc, Record& p_Record, bool p_IsOn) {
    const bool s_HasPlace = p_Place < std::min(m_InRange, m_MostMarks);
    const uint8_t s_Type = p_IsOn && s_HasPlace ? TypeFor(p_Record.m_Sight.Get()) : 0;
    const char* const s_Refusal = Apply(p_Npc, p_Record, s_Type);

    if (s_Refusal && s_Refusal != p_Record.m_Refusal) {
        Logger::Info("[GlowProbe] NPC {} left alone: {}. Type {}, kind {:X}, {:.0f} m", p_Npc.m_Key.m_Id, s_Refusal, p_Record.m_GameType,
            m_Override.ReadKind(p_Npc.m_ModelPointer), p_Npc.m_Distance);
    }

    p_Record.m_Refusal = s_Refusal;

    if (p_Place >= m_InRange) {
        return Status::OutOfRange;
    }

    if (!s_HasPlace) {
        return Status::NoMarkLeft;
    }

    return s_Refusal ? Status::Refused : p_Record.m_Type != 0 ? Status::Marked : Status::NotTested;
}

// Makes the NPC's override what it should be, 0 for none. The game is only called when that is a change. Null when it
// worked, otherwise why not.
const char* Chams::Apply(const NpcSight& p_Npc, Record& p_Record, uint8_t p_Type) {
    p_Record.m_GameType = 0;

    if (p_Type == 0 && p_Record.m_Type == 0) {
        return nullptr;
    }

    if (p_Npc.m_Model == 0) {
        return "it has no model";
    }

    // Another model: the old one may be gone, so nothing is called on it.
    if (p_Npc.m_Model != p_Record.m_Model) {
        p_Record.m_Model = p_Npc.m_Model;
        p_Record.m_Type = 0;
        p_Record.m_SetTime = {};
    }

    GlowOverride::State s_State;

    if (const char* s_Problem = m_Override.Read(p_Record.m_Model, s_State)) {
        return s_Problem; // ours may still be on it, so that stays noted
    }

    // The game can take ours off, or put its own over it.
    if (!s_State.m_IsOn || s_State.m_Type != p_Record.m_Type) {
        p_Record.m_Type = 0;
    }

    if (s_State.m_IsOn && p_Record.m_Type == 0) {
        p_Record.m_GameType = s_State.m_Type;
        return "the game has its own type on it"; // ours would take its place, and taking ours off would then end the game's
    }

    if (p_Type == p_Record.m_Type) {
        return nullptr;
    }

    return p_Type == 0 ? TakeOff(p_Record) : PutOn(p_Record, p_Type);
}

const char* Chams::PutOn(Record& p_Record, uint8_t p_Type) {
    if (p_Record.m_Type == 0 && m_Now - p_Record.m_SetTime < c_RetryTime) {
        return "the game took it off, trying again";
    }

    GlowOverride::State s_State;
    const char* s_Problem = m_Override.Set(p_Record.m_Model, p_Type);
    p_Record.m_SetTime = m_Now;

    if (!s_Problem && (m_Override.Read(p_Record.m_Model, s_State) || !s_State.m_IsOn || s_State.m_Type != p_Type)) {
        s_Problem = "it didn't take";
    }

    p_Record.m_Type = s_Problem ? 0 : p_Type;
    return s_Problem;
}

const char* Chams::TakeOff(Record& p_Record) {
    GlowOverride::State s_State;
    const char* s_Problem = m_Override.Clear(p_Record.m_Model);
    p_Record.m_Type = 0;
    p_Record.m_SetTime = {};

    if (!s_Problem && (m_Override.Read(p_Record.m_Model, s_State) || s_State.m_IsOn)) {
        s_Problem = "ours didn't come off";
    }

    return s_Problem;
}

// ---- What there is to say ----

Chams::Label Chams::MakeLabel(const NpcSight& p_Npc, const Record& p_Record, Status p_Status) const {
    const Sight s_Sight = p_Record.m_Sight.Get();
    Label s_Label {
        p_Npc.m_World.Trans, p_Npc.m_Key.m_Id, p_Npc.m_Distance, p_Status, s_Sight, TypeFor(s_Sight), m_TypeForAll != 0, p_Record.m_Refusal,
        p_Record.m_GameType
    };
    s_Label.m_HasDrawn = p_Status == Status::Marked && m_Override.ReadDrawn(p_Record.m_Model, s_Label.m_Drawn);
    return s_Label;
}

void Chams::Count(const Label& p_Label) {
    switch (p_Label.m_Status) {
        case Status::Marked: ++(p_Label.m_IsTest ? m_Counts.m_Same : p_Label.m_Sight == Sight::Seen ? m_Counts.m_Seen : m_Counts.m_Blocked); break;
        case Status::Refused: ++m_Counts.m_Refused; break;
        case Status::NotTested: ++m_Counts.m_NotTested; break;
        case Status::NoMarkLeft: ++m_Counts.m_NoMarkLeft; break;
        case Status::OutOfRange: break;
    }

    m_Counts.m_Drawn += p_Label.m_HasDrawn && p_Label.m_Drawn.m_Fade > 0;
}

// A marked NPC that the game has put away stays, to be put back when it returns.
void Chams::DropUnmarked(bool p_IsOn) {
    const auto s_Gone = std::ranges::remove_if(Records(), [&](const Record& r) { return r.m_Type == 0 && !(r.m_IsHere && p_IsOn); });
    m_RecordCount -= s_Gone.size();
}
