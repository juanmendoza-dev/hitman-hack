#include "GlowLooks.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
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
    constexpr size_t c_ColorCount = 2; // the first ones: body and outline
    constexpr uintptr_t c_EntryStride = 0x38;
    constexpr uintptr_t c_EntryId = 0x8;
    constexpr uintptr_t c_EntryOffset = 0x18;
    constexpr uintptr_t c_EntrySetter = 0x28;
    constexpr uintptr_t c_SetterStride = 0x20;

    using Setter_t = void (*)(uintptr_t p_Property, const void* p_Value);

    // Near and far are one property. The last entry is the end.
    constexpr std::array<size_t, c_PropertyCount + 1> c_InLook {
        offsetof(GlowLook, m_Color), offsetof(GlowLook, m_OutlineColor), offsetof(GlowLook, m_OutlineWidth),
        offsetof(GlowLook, m_FadeSpeed), offsetof(GlowLook, m_VignetteRadii), offsetof(GlowLook, m_FadeNear), sizeof(GlowLook)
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
        { 29, 0x1F6FB30, 0x1313F10, 0x848, { 0xFDC6F20D, 0x31CBED66, 0x286CD606, 0x83FF13A4, 0x1E6BFAA8, 0x8BC0BACA } }, // security cameras
    } };

    // The reference type has two more colours, between the outline colour and the width.
    constexpr uintptr_t c_ReferenceColors = 0x324;
    constexpr uintptr_t c_ReferenceRest = 0x364;

    // ---- Our look ----

    constexpr float c_FadeFar = 200.f;
    constexpr int32_t c_FadeSpeed = 255; // the whole way in one picture. A slower one blinks at each change of type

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
        return std::isfinite(p_Reference.m_OutlineWidth) && p_Reference.m_OutlineWidth > 0.f &&
            std::isfinite(p_Reference.m_VignetteRadii[0]) && std::isfinite(p_Reference.m_VignetteRadii[1]);
    }

    // The old values, but what the game has changed since we painted stays.
    GlowLook WithoutOurs(const GlowLook& p_Now, const GlowLook& p_Ours, const GlowLook& p_Old) {
        GlowLook s_Look = p_Now;

        for (size_t i = 0; i < c_PropertyCount; ++i) {
            const size_t s_Size = c_InLook[i + 1] - c_InLook[i];
            const auto At = [&](const GlowLook& p_Look) { return reinterpret_cast<const uint8_t*>(&p_Look) + c_InLook[i]; };

            if (std::memcmp(At(p_Now), At(p_Ours), s_Size) == 0) {
                std::memcpy(reinterpret_cast<uint8_t*>(&s_Look) + c_InLook[i], At(p_Old), s_Size);
            }
        }

        return s_Look;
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

const char* GlowLooks::Write(uint8_t p_Type, const GlowLook& p_Look, size_t p_Properties) const {
    uintptr_t s_Settings = 0;

    if (const char* s_Problem = FindSettings(s_Settings)) {
        return s_Problem;
    }

    if (!AreSettersKnown(m_ModuleBase)) {
        return "the colour setters are not the known ones";
    }

    const TypeInfo& s_Type = c_TypeInfos[*IndexOf(p_Type)];

    for (size_t i = 0; i < p_Properties; ++i) {
        const auto s_Set = reinterpret_cast<Setter_t>(m_ModuleBase + s_Type.m_Setters + i * c_SetterStride);
        s_Set(s_Settings + s_Type.m_Offset + c_InLook[i], reinterpret_cast<const uint8_t*>(&p_Look) + c_InLook[i]);
    }

    return nullptr;
}

const char* GlowLooks::Paint(uint8_t p_Type, const Color& p_Body, const Color& p_Edge) {
    GlowLook s_Reference;

    if (const char* s_Problem = Read(c_ReferenceType, s_Reference)) {
        return s_Problem;
    }

    if (!IsUsable(s_Reference)) {
        return "the level's target glow has no usable width to copy";
    }

    GlowLook s_Ours = s_Reference;
    s_Ours.m_Color = p_Body;
    s_Ours.m_OutlineColor = p_Edge;
    s_Ours.m_FadeSpeed = c_FadeSpeed;
    s_Ours.m_FadeNear = c_FadeNear;
    s_Ours.m_FadeFar = c_FadeFar;
    return Change(p_Type, s_Ours);
}

const char* GlowLooks::Recolor(uint8_t p_Type, const Color& p_Color) {
    if (!IsPainted(p_Type)) {
        return nullptr;
    }

    GlowLook& s_Ours = m_Painted[*IndexOf(p_Type)].m_Ours;
    GlowLook s_New = s_Ours;
    s_New.m_Color = s_New.m_OutlineColor = p_Color;

    if (s_New == s_Ours) {
        return nullptr;
    }

    GlowLook s_Now;

    if (const char* s_Problem = Read(p_Type, s_Now)) {
        return s_Problem;
    }

    if (s_Now != s_Ours) {
        return nullptr;
    }

    const char* const s_Problem = Write(p_Type, s_New, c_ColorCount);

    if (!s_Problem) {
        s_Ours = s_New;
    }

    return s_Problem;
}

const char* GlowLooks::Hide(uint8_t p_Type) {
    GlowLook s_Ours;
    s_Ours.m_FadeSpeed = c_FadeSpeed;
    return Change(p_Type, s_Ours);
}

const char* GlowLooks::Change(uint8_t p_Type, const GlowLook& p_Look) {
    const auto s_Index = IndexOf(p_Type);
    GlowLook s_Old;

    if (!s_Index) {
        return "this type can't be written";
    }

    if (const char* s_Problem = PutBack(p_Type)) {
        return s_Problem;
    }

    if (const char* s_Problem = Read(p_Type, s_Old)) {
        return s_Problem;
    }

    const char* s_Problem = Write(p_Type, p_Look, c_PropertyCount);

    if (!s_Problem) {
        m_Painted[*s_Index] = { true, false, s_Old, p_Look };
    }

    return s_Problem;
}

// With a problem the type stays painted, for another try.
const char* GlowLooks::PutBack(uint8_t p_Type) {
    const auto s_Index = IndexOf(p_Type);
    GlowLook s_Now;

    if (!s_Index || !m_Painted[*s_Index].m_IsOn) {
        return nullptr;
    }

    if (const char* s_Problem = Read(p_Type, s_Now)) {
        return s_Problem;
    }

    Painted& s_Painted = m_Painted[*s_Index];
    const char* s_Problem = nullptr;

    // Another look after a level change is the new level's own.
    if (!s_Painted.m_IsFromOldLevel || s_Now == s_Painted.m_Ours) {
        s_Problem = Write(p_Type, WithoutOurs(s_Now, s_Painted.m_Ours, s_Painted.m_Old), c_PropertyCount);
    }

    s_Painted.m_IsOn = s_Problem != nullptr;
    return s_Problem;
}

bool GlowLooks::IsPainted(uint8_t p_Type) const {
    const auto s_Index = IndexOf(p_Type);
    return s_Index && m_Painted[*s_Index].m_IsOn;
}

bool GlowLooks::IsAnyPainted() const {
    return std::ranges::any_of(m_Painted, &Painted::m_IsOn);
}

bool GlowLooks::HasGameChangedAny() const {
    return std::ranges::any_of(c_Types, [&](uint8_t p_Type) {
        GlowLook s_Now;
        return IsPainted(p_Type) && !Read(p_Type, s_Now) && s_Now != m_Painted[*IndexOf(p_Type)].m_Ours;
    });
}

void GlowLooks::OnLevelCleared() {
    for (Painted& s_Painted : m_Painted) {
        s_Painted.m_IsFromOldLevel = true;
    }
}
