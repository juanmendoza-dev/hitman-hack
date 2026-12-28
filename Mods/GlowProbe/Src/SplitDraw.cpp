#include "SplitDraw.h"

#include <Windows.h>
#include <MinHook.h>

#include <algorithm>
#include <array>
#include <atomic>

#include "GameMemory.h"
#include "Logging.h"

using namespace GameMemory;

namespace {
    // Offsets from the exe's base.
    constexpr uintptr_t c_Draw = 0x133FF40; // draws every glow of one view
    constexpr uintptr_t c_DrawCall = 0x11E6F1D; // the only call of it
    constexpr uintptr_t c_NodeTablePointer = 0x3167370;

    using EntryBytes = std::array<uint8_t, 5>; // what a hook writes over
    constexpr EntryBytes c_Entry { 0x44, 0x88, 0x4C, 0x24, 0x20 };
    constexpr std::array<uint8_t, 24> c_AfterEntry {
        0x89, 0x54, 0x24, 0x10, 0x89, 0x4C, 0x24, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x50, 0x0C, 0x00
    };
    constexpr EntryBytes c_DrawCallBytes { 0xE8, 0x1E, 0x90, 0x15, 0x00 };

    constexpr uintptr_t c_NodeStride = 0x40;
    constexpr uintptr_t c_NodeType = 0x61;

    // The view's lists of what has a glow. The drawing reads no further than this.
    constexpr size_t c_ListsSize = 0x150;
    constexpr size_t c_NearList = 0xC0;
    constexpr size_t c_FarList = 0xD8;
    constexpr size_t c_InstinctList = 0xF0;
    constexpr uint64_t c_IsInlineFlag = 1ull << 62; // the items are in the list itself, their number is the low byte

    struct List {
        uintptr_t m_Begin;
        uintptr_t m_End;
        uint64_t m_Capacity;
    };

    struct Item {
        uint64_t m_Other;
        int32_t m_Node; // place in the node table
        uint32_t m_Rest;
    };

    static_assert(sizeof(List) == 0x18 && sizeof(Item) == 0x10);

    constexpr size_t c_ShapesPerDrawing = 31; // each takes 2 of the 63 marks a drawing has
    constexpr size_t c_MostShapes = 4 * c_ShapesPerDrawing;
    constexpr size_t c_MostItems = 4096; // more than this isn't a list

    using Draw_t = void (*)(
        uint32_t p_Width, uint32_t p_Height, float p_Instinct, uint8_t p_HasFarList, void* p_View, const void* p_Lists, void* p_7,
        const void* p_Target, int32_t p_9, void* p_Depth, void* p_11, void* p_DepthTexture
    );

    uintptr_t g_ModuleBase = 0;
    Draw_t g_Original = nullptr;
    EntryBytes g_HookedEntry {}; // with our hook in it
    std::atomic<bool> g_IsOn { false };

    std::atomic<uint32_t> g_LastShapes { 0 };
    std::atomic<uint32_t> g_LastDrawings { 0 };
    std::atomic<const char*> g_LastProblem { nullptr };

    // Of one drawing, for whoever has g_IsBusy.
    std::atomic<bool> g_IsBusy { false };
    std::array<uint8_t, c_ListsSize> g_Lists;
    std::array<Item, c_MostShapes> g_Items;
    std::array<uintptr_t, c_MostShapes> g_Nodes; // of g_Items
    size_t g_ShapeCount = 0;

    List& ListAt(size_t p_Offset) {
        return *reinterpret_cast<List*>(g_Lists.data() + p_Offset);
    }

    // Adds the list's items that are our NPCs.
    const char* CollectFrom(uintptr_t p_List, uintptr_t p_NodeTable) {
        List s_List;

        if (!TryRead(p_List, s_List)) {
            return "a list can't be read";
        }

        const bool s_IsInline = (s_List.m_Capacity & c_IsInlineFlag) != 0;
        const uintptr_t s_First = s_IsInline ? p_List : s_List.m_Begin;
        const size_t s_Count = s_IsInline ? s_List.m_Capacity & 0xFF : (std::max(s_List.m_End, s_List.m_Begin) - s_List.m_Begin) / sizeof(Item);

        if (s_Count > c_MostItems) {
            return "a list is too long to be one";
        }

        for (size_t i = 0; i < s_Count; ++i) {
            Item s_Item;
            uintptr_t s_Node = 0;

            if (!TryRead(s_First + i * sizeof(Item), s_Item)) {
                return "a list's items can't be read";
            }

            if (s_Item.m_Node < 0 || !TryRead(p_NodeTable + s_Item.m_Node * c_NodeStride, s_Node) || s_Node == 0 ||
                !Holds(s_Node + c_NodeType, SplitDraw::c_WholeType)) {
                continue;
            }

            if (g_ShapeCount == c_MostShapes) {
                return "too many shapes, some stay in one colour"; // the ones we have are drawn
            }

            g_Items[g_ShapeCount] = s_Item;
            g_Nodes[g_ShapeCount++] = s_Node;
        }

        return nullptr;
    }

    const char* Collect(uintptr_t p_Lists, bool p_HasFarList) {
        uintptr_t s_NodeTable = 0;
        g_ShapeCount = 0;

        if (!TryRead(p_Lists, g_Lists) || !TryRead(g_ModuleBase + c_NodeTablePointer, s_NodeTable) || s_NodeTable == 0) {
            return "the view's lists can't be read";
        }

        const char* s_Problem = CollectFrom(p_Lists + c_NearList, s_NodeTable);
        return s_Problem || !p_HasFarList ? s_Problem : CollectFrom(p_Lists + c_FarList, s_NodeTable);
    }

    // Only where the type is still the one we left there.
    void ChangeTypes(uint8_t p_From, uint8_t p_To) {
        for (size_t i = 0; i < g_ShapeCount; ++i) {
            if (Holds(g_Nodes[i] + c_NodeType, p_From)) {
                *reinterpret_cast<uint8_t*>(g_Nodes[i] + c_NodeType) = p_To;
            }
        }
    }

    // Our copy of the lists gets these items and no others.
    void PutInLists(size_t p_First, size_t p_Count) {
        const auto s_Begin = reinterpret_cast<uintptr_t>(g_Items.data() + p_First);
        ListAt(c_NearList) = { s_Begin, s_Begin + p_Count * sizeof(Item), 0 };
        ListAt(c_FarList) = {};
        ListAt(c_InstinctList) = {};
    }

    void OnDraw(
        uint32_t p_Width, uint32_t p_Height, float p_Instinct, uint8_t p_HasFarList, void* p_View, const void* p_Lists, void* p_7,
        const void* p_Target, int32_t p_9, void* p_Depth, void* p_11, void* p_DepthTexture
    ) {
        g_Original(p_Width, p_Height, p_Instinct, p_HasFarList, p_View, p_Lists, p_7, p_Target, p_9, p_Depth, p_11, p_DepthTexture);

        if (!g_IsOn.load() || g_IsBusy.exchange(true)) {
            return;
        }

        const char* s_Problem = Collect(reinterpret_cast<uintptr_t>(p_Lists), p_HasFarList != 0);
        uint32_t s_Drawings = 0;
        ChangeTypes(SplitDraw::c_WholeType, SplitDraw::c_VisibleType);

        for (size_t i = 0; i < g_ShapeCount; i += c_ShapesPerDrawing) {
            PutInLists(i, std::min(c_ShapesPerDrawing, g_ShapeCount - i));
            // Without Instinct: our type doesn't need it, and its other list is empty here.
            g_Original(p_Width, p_Height, 0.f, p_HasFarList, p_View, g_Lists.data(), p_7, p_Target, p_9, p_Depth, p_11, p_DepthTexture);
            ++s_Drawings;
        }

        ChangeTypes(SplitDraw::c_VisibleType, SplitDraw::c_WholeType);
        g_LastShapes = static_cast<uint32_t>(g_ShapeCount);
        g_LastDrawings = s_Drawings;
        g_LastProblem = s_Problem;
        g_IsBusy = false;
    }

    void* DrawAddress() {
        return reinterpret_cast<void*>(g_ModuleBase + c_Draw);
    }

    // The drawing thread can be inside this DLL at any time, so it is never unmapped again.
    bool PinSelf() {
        HMODULE s_Self = nullptr;
        return GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&g_ModuleBase), &s_Self
        ) != 0;
    }
}

const char* SplitDraw::CreateHook(uintptr_t p_ModuleBase) {
    if (!IsKnownBuild(p_ModuleBase)) {
        return "another game build";
    }

    if (g_Original) {
        return nullptr; // the mod was unloaded and loaded again, the DLL and its hook stayed
    }

    if (!Holds(p_ModuleBase + c_Draw, c_Entry) || !Holds(p_ModuleBase + c_Draw + c_Entry.size(), c_AfterEntry) ||
        !Holds(p_ModuleBase + c_DrawCall, c_DrawCallBytes)) {
        return "the game's glow drawing is not the known one";
    }

    const MH_STATUS s_Init = MH_Initialize();

    if ((s_Init != MH_OK && s_Init != MH_ERROR_ALREADY_INITIALIZED) || !PinSelf()) {
        return "the hook library can't start";
    }

    g_ModuleBase = p_ModuleBase;
    const MH_STATUS s_Result = MH_CreateHook(DrawAddress(), reinterpret_cast<void*>(&OnDraw), reinterpret_cast<void**>(&g_Original));

    if (s_Result != MH_OK) {
        Logger::Error("[GlowProbe] MH_CreateHook failed: {}", MH_StatusToString(s_Result));
        g_Original = nullptr;
        return "the hook can't be made";
    }

    return nullptr;
}

const char* SplitDraw::Start() {
    if (!g_Original) {
        return "there is no hook";
    }

    if (g_IsOn.load()) {
        return nullptr;
    }

    // Ours can still be in there from the last time, see Stop.
    if (!Holds(g_ModuleBase + c_Draw, g_HookedEntry)) {
        if (!Holds(g_ModuleBase + c_Draw, c_Entry)) {
            return "something else has hooked the glow drawing";
        }

        const MH_STATUS s_Result = MH_EnableHook(DrawAddress());

        if (s_Result != MH_OK || !TryRead(g_ModuleBase + c_Draw, g_HookedEntry)) {
            Logger::Error("[GlowProbe] MH_EnableHook failed: {}", MH_StatusToString(s_Result));
            return "the hook can't be switched on";
        }
    }

    g_LastShapes = g_LastDrawings = 0;
    g_LastProblem = nullptr;
    g_IsOn = true;
    return nullptr;
}

// Taking the hook out would also take out one that somebody put over it. Then it stays, and only passes the call on.
void SplitDraw::Stop() {
    if (g_IsOn.exchange(false) && Holds(g_ModuleBase + c_Draw, g_HookedEntry)) {
        MH_DisableHook(DrawAddress());
    }
}

SplitDraw::Counts SplitDraw::GetCounts() {
    return { g_LastShapes.load(), g_LastDrawings.load(), g_LastProblem.load() };
}
