#include "GlowLooks.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

#include "GameMemory.h"

using namespace GameMemory;

namespace {
    // ---- The way to the settings object. Offsets from the exe's base ----

    constexpr uintptr_t c_RenderGraphManagerPointer = 0x3167278;
    constexpr uintptr_t c_RenderGraphManager = 0x37BC1E0;
    constexpr uintptr_t c_RenderGraphManagerVtable = 0x1F623B0;
    constexpr uintptr_t c_EntityTablePointer = 0x3167378;
    constexpr uintptr_t c_NodeVtable = 0x1F7D9C8;     // ZRenderGraphNodeRenderGlobal
    constexpr uintptr_t c_SettingsVtable = 0x1F869D0; // ZRenderGlobalEntity

    constexpr uintptr_t c_ManagerNodes = 0x440; // begin, end, capacity and flags
    constexpr uint64_t c_IsInlineFlag = 1ull << 62; // the elements are where begin and end would be, the count is the low byte
    constexpr uintptr_t c_NodeSettings = 0x8;
    constexpr uintptr_t c_SettingsNode = 0xB8;
    constexpr uintptr_t c_SettingsIndex = 0xC8;

    // ---- The property table ----

    constexpr size_t c_PropertyCount = 6;
    constexpr uintptr_t c_EntryStride = 0x38;
    constexpr uintptr_t c_EntryId = 0x8;
    constexpr uintptr_t c_EntryOffset = 0x18;
    constexpr uintptr_t c_EntrySetter = 0x28;
    constexpr uintptr_t c_SetterStride = 0x20;

    using Setter_t = void (*)(uintptr_t p_Property, const void* p_Value);

    constexpr std::array<size_t, c_PropertyCount> c_InLook {
        offsetof(GlowLook, m_Color), offsetof(GlowLook, m_OutlineColor), offsetof(GlowLook, m_OutlineWidth),
        offsetof(GlowLook, m_FadeSpeed), offsetof(GlowLook, m_VignetteRadii), offsetof(GlowLook, m_FadeNear)
    };

    // The six properties of a type follow each other, in the table, in the object and in the code.
    struct TypeInfo {
        uint8_t m_Type;
        uintptr_t m_Entries;
        uintptr_t m_Setters;
        uintptr_t m_Offset;
        std::array<uint32_t, c_PropertyCount> m_Ids;
    };

    constexpr std::array<TypeInfo, GlowLooks::c_Types.size()> c_TypeInfos { {
        { 24, 0x1F6F890, 0x1313D90, 0x7D8, { 0xF9F4ABF9, 0xDEF8D622, 0xE56C8D9E, 0x104324D8, 0x84464F68, 0x5F38A006 } }, // GlowVSOpponent
        { 23, 0x1F6F740, 0x1313CD0, 0x7A0, { 0x9B025367, 0xCE95DA42, 0x6264EF42, 0x031E76FA, 0xC9300B97, 0x1BD578FF } }, // GlowPlayerSeenInLVA
        { 19, 0x1F6F200, 0x13139D0, 0x6C0, { 0x72BBA117, 0xCC07D6AC, 0x964A9B1E, 0xD058A198, 0xF41AB68B, 0x511E53AC } }, // GlowInteraction
    } };

    // The reference type has two more colours, between the outline colour and the width.
    constexpr uintptr_t c_ReferenceColors = 0x324;
    constexpr uintptr_t c_ReferenceRest = 0x364;

    // ---- The bright look. Two colours, to tell the body from its edge ----

    constexpr std::array<float, 4> c_Magenta { 1.f, 0.f, 1.f, 1.f };
    constexpr std::array<float, 4> c_Green { 0.f, 1.f, 0.f, 1.f };
    constexpr float c_BrightNear = 150.f;
    constexpr float c_BrightFar = 200.f;

    std::optional<size_t> IndexOf(uint8_t p_Type) {
        const auto s_Found = std::ranges::find(GlowLooks::c_Types, p_Type);
        return s_Found == GlowLooks::c_Types.end() ? std::nullopt : std::optional<size_t>(s_Found - GlowLooks::c_Types.begin());
    }

    bool IsKnownProperty(uintptr_t p_ModuleBase, const TypeInfo& p_Type, size_t p_Property) {
        const uintptr_t s_Entry = p_ModuleBase + p_Type.m_Entries + p_Property * c_EntryStride;

        return Holds(s_Entry + c_EntryId, p_Type.m_Ids[p_Property]) &&
            Holds(s_Entry + c_EntryOffset, p_Type.m_Offset + c_InLook[p_Property]) &&
            Holds(s_Entry + c_EntrySetter, p_ModuleBase + p_Type.m_Setters + p_Property * c_SetterStride);
    }

    bool AreSettersKnown(uintptr_t p_ModuleBase) {
        for (const TypeInfo& s_Type : c_TypeInfos) {
            for (size_t i = 0; i < c_PropertyCount; ++i) {
                if (!IsKnownProperty(p_ModuleBase, s_Type, i)) {
                    return false;
                }
            }
        }

        return true;
    }

    // As the game's own accessor does it (0x1239FC0).
    uintptr_t FindFirstNode(uintptr_t p_Manager) {
        std::array<uint64_t, 3> s_Nodes {};
        uintptr_t s_First = 0;

        if (!TryRead(p_Manager + c_ManagerNodes, s_Nodes)) {
            return 0;
        }

        const auto [s_Begin, s_End, s_Capacity] = s_Nodes;

        if (s_Capacity & c_IsInlineFlag) {
            return (s_Capacity & 0xFF) != 0 ? s_Begin : 0;
        }

        return s_End > s_Begin && TryRead(s_Begin, s_First) ? s_First : 0;
    }

    bool IsUsable(const GlowLook& p_Reference) {
        return std::isfinite(p_Reference.m_OutlineWidth) && p_Reference.m_OutlineWidth > 0.f && p_Reference.m_FadeSpeed > 0 &&
            std::isfinite(p_Reference.m_VignetteRadii[0]) && std::isfinite(p_Reference.m_VignetteRadii[1]);
    }
}

const char* GlowLooks::Init(uintptr_t p_ModuleBase) {
    const bool s_IsKnown = IsKnownBuild(p_ModuleBase) && AreSettersKnown(p_ModuleBase);
    m_ModuleBase = s_IsKnown ? p_ModuleBase : 0;

    return s_IsKnown ? nullptr : "the colour setters are not the known ones";
}

// Manager, node, object, and back again both ways: only when all of them agree is it the live one.
const char* GlowLooks::FindSettings(uintptr_t& p_Settings) const {
    if (m_ModuleBase == 0) {
        return "the colour setters are not the known ones";
    }

    const uintptr_t s_Manager = m_ModuleBase + c_RenderGraphManager;

    if (!Holds(m_ModuleBase + c_RenderGraphManagerPointer, s_Manager) || !Holds(s_Manager, m_ModuleBase + c_RenderGraphManagerVtable)) {
        return "the renderer isn't there";
    }

    const uintptr_t s_Node = FindFirstNode(s_Manager);
    uintptr_t s_Settings = 0;

    if (!Holds(s_Node, m_ModuleBase + c_NodeVtable) || !TryRead(s_Node + c_NodeSettings, s_Settings)) {
        return "the level has no glow settings";
    }

    uint32_t s_Index = 0;
    uintptr_t s_Table = 0;

    if (!Holds(s_Settings, m_ModuleBase + c_SettingsVtable) || !Holds(s_Settings + c_SettingsNode, s_Node) ||
        !TryRead(s_Settings + c_SettingsIndex, s_Index) || !TryRead(m_ModuleBase + c_EntityTablePointer, s_Table) ||
        !Holds(s_Table + s_Index * sizeof(uintptr_t), s_Settings)) {
        return "the glow settings don't look right";
    }

    p_Settings = s_Settings;
    return nullptr;
}

const char* GlowLooks::Read(uint8_t p_Type, GlowLook& p_Look) const {
    uintptr_t s_Settings = 0;

    if (const char* s_Problem = FindSettings(s_Settings)) {
        return s_Problem;
    }

    bool s_IsRead = false;

    if (const auto s_Index = IndexOf(p_Type)) {
        s_IsRead = TryRead(s_Settings + c_TypeInfos[*s_Index].m_Offset, p_Look);
    }
    else if (p_Type == c_ReferenceType) {
        constexpr size_t c_ColorsSize = offsetof(GlowLook, m_OutlineWidth);
        s_IsRead = TryCopy(&p_Look, s_Settings + c_ReferenceColors, c_ColorsSize) &&
            TryCopy(&p_Look.m_OutlineWidth, s_Settings + c_ReferenceRest, sizeof(GlowLook) - c_ColorsSize);
    }

    return s_IsRead ? nullptr : "the glow settings can't be read";
}

const char* GlowLooks::Write(uint8_t p_Type, const GlowLook& p_Look) const {
    uintptr_t s_Settings = 0;

    if (const char* s_Problem = FindSettings(s_Settings)) {
        return s_Problem;
    }

    if (!AreSettersKnown(m_ModuleBase)) {
        return "the colour setters are not the known ones";
    }

    const TypeInfo& s_Type = c_TypeInfos[*IndexOf(p_Type)];

    for (size_t i = 0; i < c_PropertyCount; ++i) {
        const auto s_Set = reinterpret_cast<Setter_t>(m_ModuleBase + s_Type.m_Setters + i * c_SetterStride);
        s_Set(s_Settings + s_Type.m_Offset + c_InLook[i], reinterpret_cast<const uint8_t*>(&p_Look) + c_InLook[i]);
    }

    return nullptr;
}

const char* GlowLooks::MakeBright(uint8_t p_Type) {
    const auto s_Index = IndexOf(p_Type);
    GlowLook s_Old, s_Reference;

    if (!s_Index) {
        return "this type can't be written";
    }

    if (const char* s_Problem = Read(p_Type, s_Old)) {
        return s_Problem;
    }

    Change& s_Change = m_Changes[*s_Index];

    if (s_Change.m_IsOn && s_Old == s_Change.m_Ours) {
        return "it is bright already";
    }

    if (const char* s_Problem = Read(c_ReferenceType, s_Reference)) {
        return s_Problem;
    }

    if (!IsUsable(s_Reference)) {
        return "the level's target glow has no usable width or speed to copy";
    }

    GlowLook s_Bright = s_Reference;
    s_Bright.m_Color = c_Magenta;
    s_Bright.m_OutlineColor = c_Green;
    s_Bright.m_FadeNear = c_BrightNear;
    s_Bright.m_FadeFar = c_BrightFar;

    const char* s_Problem = Write(p_Type, s_Bright);

    if (!s_Problem) {
        s_Change = { true, s_Old, s_Bright };
    }

    return s_Problem;
}

const char* GlowLooks::PutBack(uint8_t p_Type) {
    const auto s_Index = IndexOf(p_Type);
    GlowLook s_Now;

    if (!s_Index || !m_Changes[*s_Index].m_IsOn) {
        return "it wasn't changed";
    }

    if (const char* s_Problem = Read(p_Type, s_Now)) {
        return s_Problem; // still ours to put back, the next press tries again
    }

    Change& s_Change = m_Changes[*s_Index];

    if (s_Now != s_Change.m_Ours) {
        s_Change.m_IsOn = false;
        return "the game has changed it since, left alone";
    }

    const char* s_Problem = Write(p_Type, s_Change.m_Old);
    s_Change.m_IsOn = s_Problem != nullptr;

    return s_Problem;
}

bool GlowLooks::IsBright(uint8_t p_Type) const {
    const auto s_Index = IndexOf(p_Type);
    return s_Index && m_Changes[*s_Index].m_IsOn;
}

bool GlowLooks::IsAnyBright() const {
    return std::ranges::any_of(m_Changes, &Change::m_IsOn);
}

void GlowLooks::ForgetReplaced() {
    for (size_t i = 0; i < c_Types.size(); ++i) {
        GlowLook s_Now;

        if (m_Changes[i].m_IsOn && !Read(c_Types[i], s_Now) && s_Now != m_Changes[i].m_Ours) {
            m_Changes[i].m_IsOn = false;
        }
    }
}
