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

    void Early() { Spin::CreateHooksEarly(reinterpret_cast<uintptr_t>(g_Image), true); }
    void Start() { Spin::Start(reinterpret_cast<uintptr_t>(g_Image), true); }
    void Tick(bool p_On) { Spin::SetTicked(Spin::g_SpinTicked, p_On); }
    bool Patched() { return g_Image[c_Outer] == 0xE9 && g_Image[c_Inner] == 0xE9; }
    bool Original() { return g_Image[c_Outer] == 0x40 && g_Image[c_Inner] == 0x48; }

    Spin::BoxState Spinning() { return Spin::ReadBox(Spin::Box::Spin); }
    Spin::BoxState LookingDown() { return Spin::ReadBox(Spin::Box::LookDown); }
    bool Clickable() { return Spinning().m_CanTick && LookingDown().m_CanTick; }
    bool BothSay(const char* p_Note) {
        return !std::strcmp(Spinning().m_Note, p_Note) && !std::strcmp(LookingDown().m_Note, p_Note);
    }

    // With the range full, opens one hole of a known size and compares it with the logged count.
    void CountHole() {
        const auto s_Target = reinterpret_cast<uintptr_t>(g_Image + c_Outer);
        for (void*& p : g_Filler) {
            const auto s_At = reinterpret_cast<uintptr_t>(p);
            if (s_At < s_Target - c_Range || s_At + 3 * c_Granularity > s_Target + c_Range) continue;
            MEMORY_BASIC_INFORMATION s_Info;
            VirtualQuery(p, &s_Info, sizeof(s_Info));
            if (s_Info.RegionSize <= 3 * c_Granularity) continue;
            VirtualFree(p, 0, MEM_RELEASE);
            p = VirtualAlloc(reinterpret_cast<void*>(s_At + 3 * c_Granularity), s_Info.RegionSize - 3 * c_Granularity,
                MEM_RESERVE, PAGE_NOACCESS);
            Spin::LogMemoryNear(s_Target, 0);
            Check(p && Logger::g_Last.find(" 1 usable free region(s), 3 usable address(es)") != std::string::npos,
                "a 192K hole is counted as 1 region, 3 addresses");
            return;
        }
        Check(false, "no filler to open a hole in");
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
        Spin::TickBox(Spin::Box::LookDown, true);
        Check(!Spinning().m_IsTicked && !LookingDown().m_IsTicked && BothSay("MinHook failed, tick to try again (see the log)"),
            "a failed tick through the menu's way in: both boxes read off and say how to retry");
        CountHole();
        FreeRange();
        Spin::TickBox(Spin::Box::Spin, true);
        Check(Spinning().m_IsTicked && !LookingDown().m_IsTicked && !std::strcmp(Spinning().m_Note, "on, waiting for 47 to be drawn") &&
            !*LookingDown().m_Note, "the retry ticks this box only, and only it has a note");
        Spin::TickBox(Spin::Box::Spin, false);
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "range free again: the next tick works");
    }

    // The fix: created first, the range fills up afterwards.
    void EarlyThenFull() {
        Early();
        Check(Spin::g_Created && Original(), "created early, game code untouched");
        FillRange();
        Start();
        Check(Spin::g_Status.load() == Spin::Status::Off && Clickable() && Original(), "after Start: off, box usable");
        Check(BothSay(""), "nothing to say while off");
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "full range: tick works");
        Tick(false);
        Check(Spin::g_Status.load() == Spin::Status::Off && Original(), "full range: untick works");
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "full range: tick again works");
    }

    // Early creation fails too, and memory frees up later.
    void EarlyFails() {
        FillRange();
        Early();
        Start();
        Check(!Spin::g_Created && Clickable(), "early creation failed, the box can be clicked");
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::HookFailed && Clickable(), "still full: the tick fails, box still clickable");
        FreeRange();
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "range free again: the next tick works");
    }

    void InnerFails() {
        DWORD s_Old = 0;
        VirtualProtect(g_Image + c_Inner, 1, PAGE_READWRITE, &s_Old);
        Early();
        Check(!Spin::g_Created && MH_RemoveHook(g_Image + c_Outer) == MH_ERROR_NOT_CREATED,
            "inner can't be hooked: the outer hook is taken back");
        Start();
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::HookFailed && Original(), "same on a tick");
        VirtualProtect(g_Image + c_Inner, 1, s_Old, &s_Old);
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "inner fine again: the next tick works");
    }

    // The pin keeps this DLL's statics across an unload and a load.
    void Reload() {
        Early();
        Start();
        Tick(true);
        const auto s_Original = Spin::g_OrigOuter;
        Spin::Stop();
        Check(Original() && Spin::g_Created && !Clickable(), "unload: hooks off, kept");
        Early();
        Start();
        Check(Spin::g_OrigOuter == s_Original && Original() && Clickable(), "load again: nothing created twice, off");
        Tick(true);
        Check(Spin::g_Status.load() == Spin::Status::On && Patched(), "tick works after a reload");
        Spin::Stop();
        Early();
        Spin::Stop();
        Check(Original(), "unload before the engine started: nothing enabled");
    }

    void BadPattern() {
        g_Image[c_Inner + 1] ^= 0xFF;
        Early();
        Start();
        Tick(true);
        Check(!Spin::g_Created && Spin::g_Status.load() == Spin::Status::PatternMissing && !Clickable(),
            "pattern gone: no hook, box locked after a tick");
        Check(MH_Uninitialize() == MH_ERROR_NOT_INITIALIZED, "MinHook never touched");
    }

    void WrongBuild() {
        const auto s_Base = reinterpret_cast<uintptr_t>(g_Image);
        Spin::CreateHooksEarly(s_Base, false);
        Spin::Start(s_Base, false);
        Tick(true);
        Check(!Spin::g_Created && !Clickable() && Original() && MH_Uninitialize() == MH_ERROR_NOT_INITIALIZED,
            "wrong build: nothing created, box locked");
        Check(BothSay("unavailable: made for HITMAN 3 3.300.1.0 only"), "and both boxes say why");
    }
}

int main(int argc, char** argv) {
    g_Image = argc > 2 ? MapImage(argv[1]) : nullptr;
    if (!g_Image) return 2;
    const std::string_view s_Scenario = argv[2];
    std::printf("\n%s\n", argv[2]);

    if (s_Scenario == "late") Late();
    else if (s_Scenario == "early") EarlyThenFull();
    else if (s_Scenario == "early-fails") EarlyFails();
    else if (s_Scenario == "inner-fails") InnerFails();
    else if (s_Scenario == "reload") Reload();
    else if (s_Scenario == "bad-pattern") BadPattern();
    else if (s_Scenario == "wrong-build") WrongBuild();
    else return 2;

    std::printf("%s (%d failed)\n", g_Failed ? "FAILED" : "PASSED", g_Failed);
    return g_Failed != 0;
}
