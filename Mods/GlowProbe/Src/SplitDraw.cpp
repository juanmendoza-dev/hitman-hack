#include "SplitDraw.h"

#include <Windows.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cmath>

#include "GameMemory.h"
#include "GlowBodies.h"
#include "Logging.h"

using namespace GameMemory;
using namespace SplitDraw;

namespace {
    // Offsets from the exe's base.
    constexpr uintptr_t c_Draw = 0x133FF40; // draws every glow of one view
    constexpr uintptr_t c_DrawCall = 0x11E6F1D; // the only call of it

    using EntryBytes = std::array<uint8_t, 5>; // what a hook writes over
    constexpr EntryBytes c_Entry { 0x44, 0x88, 0x4C, 0x24, 0x20 };
    constexpr std::array<uint8_t, 24> c_AfterEntry {
        0x89, 0x54, 0x24, 0x10, 0x89, 0x4C, 0x24, 0x08, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x50, 0x0C, 0x00
    };
    constexpr EntryBytes c_DrawCallBytes { 0xE8, 0x1E, 0x90, 0x15, 0x00 };

    // The view's lists of what has a glow. The drawing reads no further than this.
    constexpr size_t c_ListsSize = 0x150;
    constexpr size_t c_NearList = 0xC0;
    constexpr size_t c_FarList = 0xD8;
    constexpr size_t c_InstinctList = 0xF0;

    struct List {
        uintptr_t m_Begin;
        uintptr_t m_End;
        uint64_t m_Capacity;
    };

    static_assert(sizeof(List) == 0x18);

    // For the log only.
    constexpr uintptr_t c_ViewShift = 0x360; // in the view's projection matrix
    constexpr uintptr_t c_Upscaler = 0x3166978;
    constexpr uintptr_t c_UpscalerOff = 0x3166C2C;
    constexpr uintptr_t c_DepthSize = 0x3C2BD24;

    using Draw_t = void (*)(
        uint32_t p_Width, uint32_t p_Height, float p_Instinct, uint8_t p_HasFarList, void* p_View, const void* p_Lists, void* p_7,
        const void* p_Target, int32_t p_9, void* p_Depth, void* p_11, void* p_DepthTexture
    );

    uintptr_t g_ModuleBase = 0;
    Draw_t g_Original = nullptr;
    EntryBytes g_HookedEntry {}; // with our hook in it
    std::atomic<bool> g_IsOn { false };
    std::atomic<bool> g_IsPaused { false };

    // Of the last picture.
    std::atomic<uint32_t> g_LastBodies { 0 }, g_LastDrawn { 0 }, g_LastShapes { 0 }, g_LastLoose { 0 }, g_LastDrawings { 0 };
    std::atomic<const char*> g_LastProblem { nullptr };
    std::atomic<uint32_t> g_LastWidth { 0 }, g_LastHeight { 0 };

    // The most since somebody asked.
    std::atomic<int64_t> g_WorstTicks { 0 };
    std::atomic<float> g_MostShiftX { 0.f }, g_MostShiftY { 0.f };

    // Of one drawing, for whoever has g_IsBusy.
    std::atomic<bool> g_IsBusy { false };
    GlowBodies g_Bodies;
    std::array<uint8_t, c_ListsSize> g_Lists;
    std::array<GlowItem, GlowBodies::c_MostInDrawing> g_Items;

    struct Call {
        uint32_t m_Width, m_Height;
        float m_Instinct;
        uint8_t m_HasFarList;
        void* m_View;
        const void* m_Lists;
        void* m_7;
        const void* m_Target;
        int32_t m_9;
        void* m_Depth;
        void* m_11;
        void* m_DepthTexture;

        void Run() const {
            g_Original(m_Width, m_Height, m_Instinct, m_HasFarList, m_View, m_Lists, m_7, m_Target, m_9, m_Depth, m_11, m_DepthTexture);
        }
    };

    int64_t Ticks() {
        LARGE_INTEGER s_Now;
        QueryPerformanceCounter(&s_Now);
        return s_Now.QuadPart;
    }

    template <class T>
    void Raise(std::atomic<T>& p_Most, T p_Value) {
        if (p_Value > p_Most.load()) {
            p_Most = p_Value;
        }
    }

    void NotePicture(const Call& p_Call) {
        std::array<float, 2> s_Shift {};
        g_LastWidth = p_Call.m_Width;
        g_LastHeight = p_Call.m_Height;

        if (TryRead(reinterpret_cast<uintptr_t>(p_Call.m_View) + c_ViewShift, s_Shift)) {
            Raise(g_MostShiftX, std::abs(s_Shift[0]) * p_Call.m_Width / 2.f); // the picture is 2 wide in these units
            Raise(g_MostShiftY, std::abs(s_Shift[1]) * p_Call.m_Height / 2.f);
        }
    }

    // Our copy of the lists gets these items and no others.
    void PutInLists(size_t p_Count) {
        const auto ListAt = [](size_t p_Offset) -> List& { return *reinterpret_cast<List*>(g_Lists.data() + p_Offset); };
        const auto s_Begin = reinterpret_cast<uintptr_t>(g_Items.data());
        ListAt(c_NearList) = { s_Begin, s_Begin + p_Count * sizeof(GlowItem), 0 };
        ListAt(c_FarList) = {};
        ListAt(c_InstinctList) = {};
    }

    // The nearest bodies, so many in each drawing. Returns how many drawings that took.
    uint32_t DrawBodies(const Call& p_Call, size_t p_Bodies, size_t p_MostInOne) {
        uint32_t s_Drawings = 0;

        for (size_t s_First = 0; s_First < p_Bodies; ++s_Drawings) {
            PutInLists(g_Bodies.Fill(s_First, std::min(s_First + p_MostInOne, p_Bodies), g_Items, s_First));
            p_Call.Run();
        }

        return s_Drawings;
    }

    // Also when the drawing throws, every type is put back and the next picture can be split again. No objects with a
    // destructor in here, the compiler doesn't allow them next to __finally.
    void DrawSplit(const Call& p_Call, const Call& p_OurCall) {
        const size_t s_Drawn = std::min(g_Bodies.Count(), c_MostDrawn);
        uint32_t s_Drawings = 0;

        __try {
            const int64_t s_Start = Ticks();
            g_Bodies.SetAll(c_CoveredType, c_SilentType);
            const int64_t s_GameStart = Ticks();
            p_Call.Run();
            const int64_t s_GameEnd = Ticks();

            g_Bodies.SetModels(s_Drawn, c_SilentType, c_CoveredType);
            s_Drawings = DrawBodies(p_OurCall, s_Drawn, c_MostRed);
            g_Bodies.SetModels(s_Drawn, c_CoveredType, c_VisibleType);
            s_Drawings += DrawBodies(p_OurCall, s_Drawn, c_MostGreen);
            Raise(g_WorstTicks, Ticks() - s_GameEnd + s_GameStart - s_Start);
        }
        __finally {
            g_Bodies.SetAll(c_VisibleType, c_CoveredType);
            g_Bodies.SetAll(c_SilentType, c_CoveredType);
            g_LastDrawn = static_cast<uint32_t>(s_Drawn);
            g_LastDrawings = s_Drawings;
            g_IsBusy = false;
        }
    }

    void OnDraw(
        uint32_t p_Width, uint32_t p_Height, float p_Instinct, uint8_t p_HasFarList, void* p_View, const void* p_Lists, void* p_7,
        const void* p_Target, int32_t p_9, void* p_Depth, void* p_11, void* p_DepthTexture
    ) {
        const Call s_Call { p_Width, p_Height, p_Instinct, p_HasFarList, p_View, p_Lists, p_7, p_Target, p_9, p_Depth, p_11, p_DepthTexture };

        if (!g_IsOn.load() || g_IsPaused.load() || g_IsBusy.exchange(true)) {
            s_Call.Run();
            return;
        }

        NotePicture(s_Call);
        const auto s_Lists = reinterpret_cast<uintptr_t>(p_Lists);
        const char* s_Problem = g_Bodies.Read(g_ModuleBase, reinterpret_cast<uintptr_t>(p_View), s_Lists, p_HasFarList != 0, c_CoveredType);

        if (!s_Problem && !TryRead(s_Lists, g_Lists)) {
            s_Problem = "the view's lists can't be read";
        }

        g_LastProblem = s_Problem;
        g_LastBodies = static_cast<uint32_t>(g_Bodies.Count());
        g_LastShapes = static_cast<uint32_t>(g_Bodies.ShapeCount());
        g_LastLoose = static_cast<uint32_t>(g_Bodies.LooseCount());

        if (s_Problem || g_Bodies.ShapeCount() == 0) {
            g_LastDrawn = g_LastDrawings = 0;
            g_IsBusy = false;
            s_Call.Run();
            return;
        }

        Call s_OurCall = s_Call;
        s_OurCall.m_Instinct = 0.f; // our types don't need it, and its list is empty in our copy
        s_OurCall.m_Lists = g_Lists.data();
        DrawSplit(s_Call, s_OurCall);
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

    g_LastProblem = nullptr;
    g_IsPaused = false;
    g_IsOn = true;
    return nullptr;
}

// Taking the hook out would also take out one that somebody put over it. Then it stays, and only passes the call on.
void SplitDraw::Stop() {
    if (g_IsOn.exchange(false) && Holds(g_ModuleBase + c_Draw, g_HookedEntry)) {
        MH_DisableHook(DrawAddress());
    }
}

void SplitDraw::Pause() {
    g_IsPaused = true;
}

const char* SplitDraw::GetProblem() {
    return g_LastProblem.load();
}

SplitDraw::Counts SplitDraw::GetCounts() {
    LARGE_INTEGER s_PerSecond;
    QueryPerformanceFrequency(&s_PerSecond);

    return {
        g_LastBodies.load(), g_LastDrawn.load(), g_LastShapes.load(), g_LastLoose.load(), g_LastDrawings.load(),
        static_cast<float>(g_WorstTicks.exchange(0) * 1000.0 / s_PerSecond.QuadPart)
    };
}

SplitDraw::DepthFacts SplitDraw::GetDepthFacts() {
    DepthFacts s_Facts { { g_LastWidth.load(), g_LastHeight.load() } };
    TryRead(g_ModuleBase + c_DepthSize, s_Facts.m_DepthSize);
    TryRead(g_ModuleBase + c_Upscaler, s_Facts.m_Upscaler[0]);
    TryRead(g_ModuleBase + c_UpscalerOff, s_Facts.m_Upscaler[1]);
    s_Facts.m_Shift = { g_MostShiftX.exchange(0.f), g_MostShiftY.exchange(0.f) };
    return s_Facts;
}
