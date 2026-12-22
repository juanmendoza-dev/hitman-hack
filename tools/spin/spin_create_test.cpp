// Off-game test of when Spin.cpp creates its hooks, with the memory around the targets full or free.
// Spin.cpp's state is static, so each scenario runs in its own process.
// Usage: spin_create_test.exe <path to HITMAN3.exe copy> <scenario>

#include "game_image.h"

#include "Spin.cpp"

#include <string_view>

namespace {
    constexpr uintptr_t c_Range = 0x40000000; // MAX_MEMORY_RANGE in MinHook 1.3.4's buffer.c
    constexpr uintptr_t c_Granularity = 0x10000;
    constexpr uintptr_t c_Outer = 0x11cf7d0, c_Inner = 0xe72ee0;

    uint8_t* g_Image = nullptr;
    std::vector<void*> g_Filler;

    // Reserves (never commits) every free region MinHook could use for either target.
    void FillRange() {
        const auto s_Image = reinterpret_cast<uintptr_t>(g_Image);
        const uintptr_t s_End = s_Image + c_Outer + c_Range + c_Granularity;
        uintptr_t s_At = s_Image + c_Inner - c_Range - c_Granularity;
        MEMORY_BASIC_INFORMATION s_Info;

        while (s_At < s_End && VirtualQuery(reinterpret_cast<void*>(s_At), &s_Info, sizeof(s_Info))) {
            const uintptr_t s_Next = reinterpret_cast<uintptr_t>(s_Info.BaseAddress) + s_Info.RegionSize;
            const uintptr_t s_From = (s_At + c_Granularity - 1) & ~(c_Granularity - 1);
            const uintptr_t s_To = std::min(s_Next, s_End);
            if (s_Info.State == MEM_FREE && s_From < s_To) {
                void* s_Got = VirtualAlloc(reinterpret_cast<void*>(s_From), s_To - s_From, MEM_RESERVE, PAGE_NOACCESS);
                if (s_Got) g_Filler.push_back(s_Got);
                else std::printf("  could not reserve 0x%llx (%lu)\n", s_From, GetLastError());
            }
            s_At = s_Next;
        }
        std::printf("  range filled, %zu region(s) reserved\n", g_Filler.size());
    }

    void FreeRange() {
        for (void* p : g_Filler) VirtualFree(p, 0, MEM_RELEASE);
        g_Filler.clear();
    }

    void Start() { Spin::Start(reinterpret_cast<uintptr_t>(g_Image), true); }
    void Tick(bool p_On) { Spin::SetTicked(Spin::g_SpinTicked, p_On); }
    bool Patched() { return g_Image[c_Outer] == 0xE9 && g_Image[c_Inner] == 0xE9; }
    bool Original() { return g_Image[c_Outer] == 0x40 && g_Image[c_Inner] == 0x48; }

    bool Clickable() {
        Spin::DrawCheckbox();
        return !ImGui::g_LastDisabled;
    }

    // The bug: the first tick comes when the range is already full.
    void Late() {
        Start();
        FillRange();

        void* s_Original = nullptr;
        MH_Initialize();
        Check(MH_CreateHook(g_Image + c_Outer, reinterpret_cast<void*>(&Spin::OuterDetour), &s_Original) ==
            MH_ERROR_MEMORY_ALLOC, "full range: MH_CreateHook gives 9, as in the user's log");

        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::HookFailed && !Spin::g_SpinTicked.load() && Original(),
            "full range: the tick fails, box unticked, game code untouched");
        Check(Clickable(), "the box can still be clicked");
        FreeRange();
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "range free again: the next tick works");
    }
}

int main(int argc, char** argv) {
    g_Image = argc > 2 ? MapImage(argv[1]) : nullptr;
    if (!g_Image) return 2;
    const std::string_view s_Scenario = argv[2];
    std::printf("\n%s\n", argv[2]);

    if (s_Scenario == "late") Late();
    else return 2;

    std::printf("%s (%d failed)\n", g_Failed ? "FAILED" : "PASSED", g_Failed);
    return g_Failed != 0;
}
