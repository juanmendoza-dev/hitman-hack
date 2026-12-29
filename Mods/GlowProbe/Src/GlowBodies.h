#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// One thing with a glow, as the view's lists have it.
struct GlowItem {
    uint64_t m_Other;
    int32_t m_Node; // place in the node table
    uint32_t m_Rest;
};

static_assert(sizeof(GlowItem) == 0x10);

// The game's table of which model parts belong to which model.
class GlowLinks {
public:
    bool Read(uintptr_t p_ModuleBase);

    // -1 when it belongs to none.
    int32_t FindParent(uint32_t p_Index) const;

private:
    struct Table {
        uintptr_t m_Groups; // one bit per 128 indices
        uintptr_t m_Bits;   // one per index: is it in here
        uint64_t m_Unknown[2];
        uint32_t m_Count;
        int32_t m_FirstFree;
        uint32_t m_BucketCount;
        uint32_t m_Padding;
        uintptr_t m_Buckets;
        uintptr_t m_Links;
    };

    static_assert(sizeof(Table) == 0x40);

    Table m_Table {};
};

// Our NPCs in one view, nearest first. An NPC is several shapes: the model, and parts that belong to it. The game draws
// the parts with the model, with its marks and in its colour. Drawing thread only, nothing is kept over a picture.
class GlowBodies {
public:
    static constexpr size_t c_MostShapes = 4096;
    static constexpr size_t c_MostBodies = 512;
    static constexpr size_t c_MostInDrawing = 1024; // shapes, the game leaves out the rest

    // Everything of this type in the view's lists. With a problem there are none. Null when it worked.
    const char* Read(uintptr_t p_ModuleBase, uintptr_t p_View, uintptr_t p_Lists, bool p_HasFarList, uint8_t p_Type);

    size_t Count() const { return m_PlaceCount; }
    size_t ShapeCount() const { return m_ShapeCount; }
    size_t LooseCount() const { return m_LooseCount; } // parts whose model isn't there. Nobody draws them

    // Changes the byte only where it holds what we left there, or found.
    void SetAll(uint8_t p_From, uint8_t p_To) const;
    void SetModels(size_t p_Count, uint8_t p_From, uint8_t p_To) const; // of the nearest

    // The items of the nearest bodies from p_First on, up to p_Last, or fewer when they are too many shapes for one
    // drawing. p_Next is the first body that isn't in it.
    size_t Fill(size_t p_First, size_t p_Last, std::array<GlowItem, c_MostInDrawing>& p_Items, size_t& p_Next) const;

private:
    struct Shape {
        GlowItem m_Item;
        uintptr_t m_Node;
        uint16_t m_Body;
        bool m_IsModel; // false: a part
    };

    struct Body {
        uintptr_t m_Node;
        float m_Distance;
        uint16_t m_ShapeCount;
        uint16_t m_Place; // 0 is the nearest
        bool m_HasModel;  // the game draws no parts without it
    };

    const char* ReadList(uintptr_t p_List, uint8_t p_Type);
    bool AddShape(const GlowItem& p_Item, uintptr_t p_Node);
    uint16_t FindOrAddBody(uintptr_t p_Node, uint32_t p_Index); // c_MostBodies when there is no room
    void PutInOrder();

    uintptr_t m_NodeTable = 0;
    std::array<float, 3> m_Camera {};
    GlowLinks m_Links;

    std::array<Shape, c_MostShapes> m_Shapes;
    size_t m_ShapeCount = 0;
    std::array<Body, c_MostBodies> m_Bodies;
    size_t m_BodyCount = 0;
    std::array<uint16_t, c_MostBodies> m_Places; // bodies, nearest first
    size_t m_PlaceCount = 0;
    size_t m_LooseCount = 0;
};
