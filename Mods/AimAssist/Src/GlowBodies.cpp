#include "GlowBodies.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

#include "GameMemory.h"

using namespace GameMemory;

namespace {
    // Offsets from the exe's base.
    constexpr uintptr_t c_NodeTablePointer = 0x3167370;
    constexpr uintptr_t c_RenderGraphManagerPointer = 0x3167278;
    constexpr uintptr_t c_RenderGraphManager = 0x37BC1E0;
    constexpr uintptr_t c_ManagerLinks = 0x4330;

    constexpr uintptr_t c_ViewCamera = 0x5F0;
    constexpr size_t c_NearList = 0xC0; // in the view's lists
    constexpr size_t c_FarList = 0xD8;

    constexpr uintptr_t c_NodeIndex = 0x1C;
    constexpr uintptr_t c_NodeKind = 0x28;
    constexpr uintptr_t c_NodeType = 0x61;
    constexpr uint8_t c_LastModelKind = 1; // a node of a higher kind has no parts drawn with it

    struct List {
        uintptr_t m_Begin;
        uintptr_t m_End;
        uint64_t m_Capacity;
    };

    static_assert(sizeof(List) == 0x18);
    constexpr uint64_t c_IsInlineFlag = 1ull << 62; // the items are in the list itself, their number is the low byte
    constexpr size_t c_MostItems = 4096;            // more than this isn't a list

    struct Place { // in the node table
        uintptr_t m_Node;
        std::array<float, 4> m_Rotation;
        std::array<float, 3> m_Position;
    };

    constexpr uintptr_t c_PlaceStride = 0x40;

    struct Link {
        uint32_t m_Next;
        uint32_t m_Part;
        int32_t m_Parent;
    };

    constexpr uint32_t c_NoLink = 0xFFFFFFFF;
    constexpr size_t c_MostSteps = 256; // through one bucket

    // As the game does it (0x58E770), the bytes count as signed.
    uint32_t HashOf(uint32_t p_Index) {
        uint32_t s_Hash = 0x811C9DC5;

        for (int s_Shift = 0; s_Shift < 32; s_Shift += 8) {
            s_Hash = (s_Hash ^ static_cast<uint32_t>(static_cast<int8_t>(p_Index >> s_Shift))) * 0x1000193;
        }

        return s_Hash;
    }

    bool IsBitSet(uintptr_t p_Bits, uint32_t p_Bit) {
        uint64_t s_Bits = 0;
        return TryRead(p_Bits + p_Bit / 64 * sizeof(s_Bits), s_Bits) && (s_Bits >> p_Bit % 64 & 1) != 0;
    }

    bool ReadPlace(uintptr_t p_Table, int32_t p_Index, Place& p_Place) {
        return p_Index >= 0 && TryRead(p_Table + p_Index * c_PlaceStride, p_Place) && p_Place.m_Node != 0;
    }
}

// ---- The links ----

bool GlowLinks::Read(uintptr_t p_ModuleBase) {
    const uintptr_t s_Manager = p_ModuleBase + c_RenderGraphManager;
    return Holds(p_ModuleBase + c_RenderGraphManagerPointer, s_Manager) && TryRead(s_Manager + c_ManagerLinks, m_Table);
}

int32_t GlowLinks::FindParent(uint32_t p_Index) const {
    uint32_t s_Next = c_NoLink;

    if (m_Table.m_Count == 0 || m_Table.m_BucketCount == 0 || !IsBitSet(m_Table.m_Groups, p_Index / 128) || !IsBitSet(m_Table.m_Bits, p_Index) ||
        !TryRead(m_Table.m_Buckets + HashOf(p_Index) % m_Table.m_BucketCount * sizeof(s_Next), s_Next)) {
        return -1;
    }

    for (size_t i = 0; i < c_MostSteps && s_Next != c_NoLink; ++i) {
        Link s_Link;

        if (!TryRead(m_Table.m_Links + s_Next * sizeof(Link), s_Link)) {
            return -1;
        }

        if (s_Link.m_Part == p_Index) {
            return s_Link.m_Parent;
        }

        s_Next = s_Link.m_Next;
    }

    return -1;
}

// ---- Reading ----

const char* GlowBodies::Read(uintptr_t p_ModuleBase, uintptr_t p_View, uintptr_t p_Lists, bool p_HasFarList, uint8_t p_Type) {
    m_ShapeCount = m_BodyCount = m_PlaceCount = m_LooseCount = 0;

    if (!TryRead(p_ModuleBase + c_NodeTablePointer, m_NodeTable) || m_NodeTable == 0 || !TryRead(p_View + c_ViewCamera, m_Camera) ||
        !m_Links.Read(p_ModuleBase)) {
        return "the renderer's tables can't be read";
    }

    const char* s_Problem = ReadList(p_Lists + c_NearList, p_Type);

    if (!s_Problem && p_HasFarList) {
        s_Problem = ReadList(p_Lists + c_FarList, p_Type);
    }

    if (s_Problem) {
        m_ShapeCount = m_BodyCount = 0;
        return s_Problem;
    }

    PutInOrder();
    return nullptr;
}

const char* GlowBodies::ReadList(uintptr_t p_List, uint8_t p_Type) {
    List s_List;

    if (!TryRead(p_List, s_List)) {
        return "a list can't be read";
    }

    const bool s_IsInline = (s_List.m_Capacity & c_IsInlineFlag) != 0;
    const uintptr_t s_First = s_IsInline ? p_List : s_List.m_Begin;
    const size_t s_Count = s_IsInline ? s_List.m_Capacity & 0xFF : (std::max(s_List.m_End, s_List.m_Begin) - s_List.m_Begin) / sizeof(GlowItem);

    if (s_Count > c_MostItems) {
        return "a list is too long to be one";
    }

    for (size_t i = 0; i < s_Count; ++i) {
        GlowItem s_Item;
        Place s_Place;

        if (!TryRead(s_First + i * sizeof(GlowItem), s_Item)) {
            return "a list's items can't be read";
        }

        if (ReadPlace(m_NodeTable, s_Item.m_Node, s_Place) && Holds(s_Place.m_Node + c_NodeType, p_Type) && !AddShape(s_Item, s_Place.m_Node)) {
            return "too many shapes";
        }
    }

    return nullptr;
}

// Which model a part belongs to is decided as the game's drawing does it (0x13409FC).
bool GlowBodies::AddShape(const GlowItem& p_Item, uintptr_t p_Node) {
    uint32_t s_Index = 0;

    if (!TryRead(p_Node + c_NodeIndex, s_Index)) {
        return true; // no use to the game either
    }

    const int32_t s_Parent = m_Links.FindParent(s_Index);
    Place s_Place;
    uint8_t s_Kind = 0;
    const bool s_IsPart = ReadPlace(m_NodeTable, s_Parent, s_Place) && TryRead(s_Place.m_Node + c_NodeKind, s_Kind) && s_Kind <= c_LastModelKind;
    const uint16_t s_Body = s_IsPart ? FindOrAddBody(s_Place.m_Node, s_Parent) : FindOrAddBody(p_Node, s_Index);

    if (m_ShapeCount == c_MostShapes || s_Body == c_MostBodies) {
        return false;
    }

    m_Shapes[m_ShapeCount++] = { p_Item, p_Node, s_Body, !s_IsPart };
    ++m_Bodies[s_Body].m_ShapeCount;
    m_Bodies[s_Body].m_HasModel |= !s_IsPart;
    return true;
}

// The shapes of a body mostly follow each other, so the last one is tried first.
uint16_t GlowBodies::FindOrAddBody(uintptr_t p_Node, uint32_t p_Index) {
    for (size_t i = m_BodyCount; i-- > 0;) {
        if (m_Bodies[i].m_Node == p_Node) {
            return static_cast<uint16_t>(i);
        }
    }

    if (m_BodyCount == c_MostBodies) {
        return c_MostBodies;
    }

    Place s_Place;
    float s_Distance = std::numeric_limits<float>::infinity();

    if (ReadPlace(m_NodeTable, static_cast<int32_t>(p_Index), s_Place)) {
        const auto& p = s_Place.m_Position;
        const float s_Length = std::hypot(p[0] - m_Camera[0], p[1] - m_Camera[1], p[2] - m_Camera[2]);
        s_Distance = std::isfinite(s_Length) ? s_Length : s_Distance;
    }

    m_Bodies[m_BodyCount] = { p_Node, s_Distance, 0, c_MostBodies, false };
    return static_cast<uint16_t>(m_BodyCount++);
}

void GlowBodies::PutInOrder() {
    for (size_t i = 0; i < m_BodyCount; ++i) {
        if (m_Bodies[i].m_HasModel) {
            m_Places[m_PlaceCount++] = static_cast<uint16_t>(i);
        }
        else {
            m_LooseCount += m_Bodies[i].m_ShapeCount;
        }
    }

    const auto s_Places = std::span(m_Places).first(m_PlaceCount);
    std::ranges::sort(s_Places, {}, [&](uint16_t p_Body) { return m_Bodies[p_Body].m_Distance; });

    for (size_t i = 0; i < m_PlaceCount; ++i) {
        m_Bodies[m_Places[i]].m_Place = static_cast<uint16_t>(i);
    }
}

// ---- Drawing ----

void GlowBodies::SetAll(uint8_t p_From, uint8_t p_To) const {
    for (const Shape& s_Shape : std::span(m_Shapes).first(m_ShapeCount)) {
        TryReplace(s_Shape.m_Node + c_NodeType, p_From, p_To);
    }
}

void GlowBodies::SetModels(size_t p_Count, uint8_t p_From, uint8_t p_To) const {
    for (const uint16_t s_Body : std::span(m_Places).first(std::min(p_Count, m_PlaceCount))) {
        TryReplace(m_Bodies[s_Body].m_Node + c_NodeType, p_From, p_To);
    }
}

// The game gives no mark to an item when its number in the list is, by chance, the index of a part (0x13405CA looks up the
// one instead of the other). So a model never gets such a number, a part does: it needs no mark.
size_t GlowBodies::Fill(size_t p_First, size_t p_Last, std::array<GlowItem, c_MostInDrawing>& p_Items, size_t& p_Next) const {
    size_t s_Room = 0;
    p_Next = p_First;

    while (p_Next < std::min(p_Last, m_PlaceCount)) {
        s_Room += m_Bodies[m_Places[p_Next]].m_ShapeCount;

        if (s_Room > c_MostInDrawing && p_Next > p_First) {
            break;
        }

        ++p_Next;
    }

    const auto FindNext = [&](size_t p_From, bool p_IsModel) {
        while (p_From < m_ShapeCount) {
            const Shape& s_Shape = m_Shapes[p_From];
            const size_t s_Place = m_Bodies[s_Shape.m_Body].m_Place;

            if (s_Shape.m_IsModel == p_IsModel && s_Place >= p_First && s_Place < p_Next) {
                break;
            }

            ++p_From;
        }

        return p_From;
    };

    size_t s_Model = FindNext(0, true);
    size_t s_Part = FindNext(0, false);
    size_t s_Count = 0;

    while (s_Count < p_Items.size() && (s_Model < m_ShapeCount || s_Part < m_ShapeCount)) {
        const bool s_IsPartNext = s_Model == m_ShapeCount || (s_Part < m_ShapeCount && m_Links.FindParent(static_cast<uint32_t>(s_Count)) != -1);
        size_t& s_Next = s_IsPartNext ? s_Part : s_Model;
        p_Items[s_Count++] = m_Shapes[s_Next].m_Item;
        s_Next = FindNext(s_Next + 1, !s_IsPartNext);
    }

    return s_Count;
}
