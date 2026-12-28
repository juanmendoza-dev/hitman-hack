// The real GlowProbe.dll in a made-up level, on the game's own code: the copy of HITMAN3.exe is laid into the stand-in
// process at its own addresses, so the mod checks the real vtables and property table, and its calls run the real
// functions up to the renderer's lists of changed objects. The NPCs, their models, the settings object, the walls and the
// ray are made up, with the fields that code uses.
//
// What it can't show: that a real NPC's model looks like these, and what the renderer draws. Only the game can.
//
//     glow.exe <copy of HITMAN3.exe 3.300.1.0>
//
// Built on the recorder's made-up game. Its own test, RunBench, is in here too and isn't called.
#include "../recorder/scene.cpp"

#include <fstream>
#include <iterator>

namespace {
    using Bytes = std::vector<uint8_t>;

    uint8_t* g_Game = nullptr; // the process, where the exe would be

    template <class T>
    T& At(void* p_Base, size_t p_Offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(p_Base) + p_Offset); }
    uintptr_t Address(uintptr_t p_Rva) { return reinterpret_cast<uintptr_t>(g_Game) + p_Rva; }

    // ---- The exe ----

    constexpr uint32_t c_First = 0x50000, c_End = 0x4811000; // what is laid in: nearly all code, and all data

    bool LayIn(const char* p_Path) {
        std::ifstream s_In(p_Path, std::ios::binary);
        const std::vector<char> s_File((std::istreambuf_iterator<char>(s_In)), {});
        if (s_File.size() < 0x1000) { printf("no exe at %s\n", p_Path); return false; }
        const auto* s_Nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(s_File.data() + reinterpret_cast<const IMAGE_DOS_HEADER*>(s_File.data())->e_lfanew);
        if (s_Nt->FileHeader.TimeDateStamp != 0x6B128685) { printf("not HITMAN3.exe 3.300.1.0\n"); return false; }

        // Only over the host's big array: its own code and data come first.
        const uint8_t* s_Room = reinterpret_cast<const uint8_t* (*)()>(GetProcAddress(GetModuleHandleA(nullptr), "GameRoom"))();
        if (s_Room > g_Game + c_First) { printf("the host's own code is in the way\n"); return false; }

        DWORD s_Old;
        if (!VirtualProtect(g_Game + c_First, c_End - c_First, PAGE_EXECUTE_READWRITE, &s_Old)) { printf("no room for the exe\n"); return false; }

        const auto* s_Section = IMAGE_FIRST_SECTION(s_Nt);
        const char* s_Relocations = nullptr;
        for (int i = 0; i < s_Nt->FileHeader.NumberOfSections; ++i, ++s_Section) {
            const uint32_t s_Size = std::min<uint32_t>(s_Section->SizeOfRawData, s_Section->Misc.VirtualSize);
            const uint32_t s_From = std::max<uint32_t>(s_Section->VirtualAddress, c_First), s_To = std::min<uint32_t>(s_Section->VirtualAddress + s_Size, c_End);
            if (s_From < s_To) std::memcpy(g_Game + s_From, s_File.data() + s_Section->PointerToRawData + (s_From - s_Section->VirtualAddress), s_To - s_From);
            if (std::memcmp(s_Section->Name, ".reloc", 6) == 0) s_Relocations = s_File.data() + s_Section->PointerToRawData;
        }

        const uint64_t s_Moved = reinterpret_cast<uint64_t>(g_Game) - s_Nt->OptionalHeader.ImageBase;
        const uint32_t s_RelocationSize = s_Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size;
        for (uint32_t s_At = 0; s_Relocations && s_At < s_RelocationSize;) {
            const auto* s_Block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(s_Relocations + s_At);
            if (s_Block->SizeOfBlock < sizeof(*s_Block)) break;
            const auto* s_Items = reinterpret_cast<const uint16_t*>(s_Block + 1);
            for (size_t i = 0; i < (s_Block->SizeOfBlock - sizeof(*s_Block)) / 2; ++i) {
                const uint32_t s_Rva = s_Block->VirtualAddress + (s_Items[i] & 0xFFF);
                if (s_Items[i] >> 12 == IMAGE_REL_BASED_DIR64 && s_Rva >= c_First && s_Rva + 8 <= c_End) At<uint64_t>(g_Game, s_Rva) += s_Moved;
            }
            s_At += s_Block->SizeOfBlock;
        }

        // The two imports on the way.
        At<void*>(g_Game, 0x1B65518) = reinterpret_cast<void*>(&EnterCriticalSection);
        At<void*>(g_Game, 0x1B65508) = reinterpret_cast<void*>(&LeaveCriticalSection);
        return true;
    }

    // ---- The renderer's side: its manager with the lists of changed objects, and the level's settings object ----

    constexpr uintptr_t c_ManagerPointer = 0x3167278, c_Manager = 0x37BC1E0, c_EntityTable = 0x3167378;
    constexpr size_t c_SettingsSize = 0xC00, c_MostObjects = 4096;
    std::array<uint64_t, c_MostObjects / 64> g_ChangedObjects; // one bit per object
    std::array<uint64_t, 64> g_ChangedGroups;
    std::array<void*, c_MostObjects> g_Objects;
    uint8_t* g_Settings = nullptr;
    uint8_t* g_Node = nullptr;

    bool IsMarkedChanged(uint32_t p_Index) { return g_ChangedObjects[p_Index / 64] >> p_Index % 64 & 1; }

    void MakeRenderer() {
        uint8_t* s_Manager = g_Game + c_Manager;
        At<uintptr_t>(g_Game, c_ManagerPointer) = Address(c_Manager);
        At<uintptr_t>(s_Manager, 0) = Address(0x1F623B0);
        InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(s_Manager + 0x4300));
        for (const size_t s_List : { 0x1EA8, 0x1EC8, 0x1EE8 }) {
            At<void*>(s_Manager, s_List) = g_ChangedGroups.data();
            At<void*>(s_Manager, s_List + 8) = g_ChangedObjects.data();
        }
        At<void*>(g_Game, c_EntityTable) = g_Objects.data();
    }

    // Colour, outline, width, fade speed, vignette, near and far.
    struct Look { float m_Color[4], m_Outline[4], m_Width; int m_Speed; float m_Vignette[2], m_Near, m_Far; };

    void PutLook(size_t p_Offset, const Look& p_Look) { std::memcpy(g_Settings + p_Offset, &p_Look, sizeof(Look)); }
    Look LookAt_(size_t p_Offset) { Look l; std::memcpy(&l, g_Settings + p_Offset, sizeof(l)); return l; }
    constexpr size_t c_Look24 = 0x7D8, c_Look23 = 0x7A0;
    constexpr uint32_t c_SettingsIndex = 77;

    void MakeSettings() {
        g_Settings = static_cast<uint8_t*>(std::calloc(1, c_SettingsSize));
        g_Node = static_cast<uint8_t*>(std::calloc(1, 0x1000));
        for (size_t i = 0x300; i < c_SettingsSize; ++i) g_Settings[i] = static_cast<uint8_t>(i * 7); // to see any other write
        At<uintptr_t>(g_Settings, 0) = Address(0x1F869D0);
        At<void*>(g_Settings, 0xB8) = g_Node;
        At<uint32_t>(g_Settings, 0xC8) = c_SettingsIndex;
        g_Settings[0xCF] = 0x10; // known to the renderer
        PutLook(c_Look24, { { 0.1f, 0.2f, 0.3f, 0.4f }, { 0.5f, 0.6f, 0.7f, 0.8f }, 1.5f, 6, { 0.7f, 0.9f }, 5.f, 30.f });
        PutLook(c_Look23, { { 0.9f, 0.2f, 0.3f, 0.4f }, { 0.5f, 0.6f, 0.7f, 0.8f }, 2.5f, 0, { 0.f, 0.f }, 10.f, 20.f });
        At<float>(g_Settings, 0x364) = 1.25f; // the reference type 8
        At<int>(g_Settings, 0x368) = 12;
        At<float>(g_Settings, 0x36C) = 0.6f;
        At<float>(g_Settings, 0x370) = 0.8f;
        At<float>(g_Settings, 0x374) = 40.f;
        At<float>(g_Settings, 0x378) = 60.f;
        At<uintptr_t>(g_Node, 0) = Address(0x1F7D9C8);
        At<void*>(g_Node, 8) = g_Settings;
        g_Objects[c_SettingsIndex] = g_Settings;
        At<void*>(g_Game, c_Manager + 0x440) = g_Node; // one element, kept in place
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;
    }

    // ---- Models ----

    constexpr size_t c_ModelSize = 0x1000, c_NodeAt = 0x800; // its render node, for simplicity in the same page
    uint32_t g_NextIndex = 200;

    struct Model {
        uint8_t* m_Mem;
        uint8_t Type() const { return m_Mem[0x159]; }
        uint8_t Below() const { return m_Mem[0x158]; }
        bool IsOn() const { return m_Mem[0x161] & 1; }
        uint32_t Index() const { return At<uint32_t>(m_Mem, 0xC8); }
        uint8_t* Node() const { return m_Mem + c_NodeAt; }
        Bytes Copy() const { return Bytes(m_Mem, m_Mem + 0x200); }
        // The game's own calls: the override, its end, and the plain change of type.
        void GameSets(uint8_t p_Type) const { reinterpret_cast<void (*)(void*, uint8_t)>(Address(0x11C7A60))(m_Mem, p_Type); }
        void GameChangesPlainType(uint8_t p_Type) const { reinterpret_cast<void (*)(void*, uint8_t)>(Address(0x11C7B30))(m_Mem, p_Type); }
    };

    Model MakeModel(uint8_t p_Type) {
        Model m { static_cast<uint8_t*>(VirtualAlloc(nullptr, c_ModelSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) };
        for (size_t i = 0; i < 0x200; ++i) m.m_Mem[i] = static_cast<uint8_t>(i * 5 + 1);
        At<uintptr_t>(m.m_Mem, 0) = Address(0x1F5DB58);
        At<uint32_t>(m.m_Mem, 0x6C) = 0x80001;
        At<uint32_t>(m.m_Mem, 0xC8) = g_NextIndex++;
        m.m_Mem[0xCC] = 0;
        m.m_Mem[0xCD] = 0;
        m.m_Mem[0xCF] = 0x10; // known to the renderer
        m.m_Mem[0x158] = 0;
        m.m_Mem[0x159] = p_Type;
        m.m_Mem[0x161] = 0x24; // other flags, not the override
        At<void*>(m.m_Mem, 0xB8) = m.Node();
        At<void*>(m.Node(), 8) = m.m_Mem;
        At<uint32_t>(m.Node(), 0x1C) = m.Index();
        return m;
    }

    void Wear(Person& p_Person, uint8_t* p_Model) {
        uint8_t* s_Actor = p_Person.m_Npc.m_Mem;
        At<void*>(s_Actor, 0xC8) = p_Model ? p_Model + 8 : nullptr;
        At<void*>(s_Actor, 0xD0) = p_Model;
    }

    std::vector<Model> g_Models; // of g_People, in the same order

    Person& AddNpc(float p_Side, float p_Distance, uint8_t p_Type) {
        Person& s_Person = Add(p_Side, p_Distance);
        g_Models.push_back(MakeModel(p_Type));
        Wear(s_Person, g_Models.back().m_Mem);
        return s_Person;
    }

    // What the renderer does after each frame. ForgetMarks: it has seen the changes. Draw: a glow it lets through comes up.
    void Draw() {
        for (const Model& m : g_Models) {
            m.Node()[0x61] = m.Type();
            m.Node()[0x95] = m.Type() >= 19 && m.Type() <= 24 ? 255 : 0;
        }
    }
    void ForgetMarks() {
        g_ChangedObjects = {};
        g_ChangedGroups = {};
        g_Settings[0xCD] = 0;
        for (const Model& m : g_Models) m.m_Mem[0xCD] = 0;
    }

    std::vector<Bytes> CopyModels() {
        std::vector<Bytes> s_All;
        for (const Model& m : g_Models) s_All.push_back(m.Copy());
        return s_All;
    }
    Bytes CopySettings() { return Bytes(g_Settings, g_Settings + c_SettingsSize); }

    // Which bytes differ, all of them in p_Allowed.
    bool OnlyDiffer(const Bytes& a, const Bytes& b, const std::vector<std::pair<size_t, size_t>>& p_Allowed) {
        for (size_t i = 0; i < a.size(); ++i) {
            const bool s_IsAllowed = std::any_of(p_Allowed.begin(), p_Allowed.end(), [&](const auto& r) { return i >= r.first && i < r.second; });
            if (a[i] != b[i] && !s_IsAllowed) { printf("  byte %zx: %02x -> %02x\n", i, a[i], b[i]); return false; }
        }
        return true;
    }
    const std::pair<size_t, size_t> c_ChangedFlag { 0x6C, 0x6D }, c_DirtyFlags { 0xCD, 0xCE }; // the renderer's, cleared by it

    // ---- The mod ----

    constexpr int c_Key = VK_ADD;

    int g_Allocations = 0;
    decltype(&HeapAlloc) g_RealHeapAlloc = &HeapAlloc;
    LPVOID WINAPI CountedHeapAlloc(HANDLE p_Heap, DWORD p_Flags, SIZE_T p_Size) { ++g_Allocations; return g_RealHeapAlloc(p_Heap, p_Flags, p_Size); }

    bool StartMod_() {
        HMODULE s_Mod = LoadLibraryA("GlowProbe.dll");
        if (!s_Mod) { printf("mod not loaded: %lu\n", GetLastError()); return false; }
        LARGE_INTEGER s_Frequency;
        QueryPerformanceFrequency(&s_Frequency);
        g_TicksPerSecond = s_Frequency.QuadPart;
        Expect(Redirect(s_Mod, "GetAsyncKeyState", &FakeKey) == 1 && Redirect(s_Mod, "GetWindowThreadProcessId", &FakeWindowProcess) == 1 &&
            Redirect(s_Mod, "GetClientRect", &FakeClientRect) == 1, "the DLL gets its keys from the test");
        // The clock comes through the C++ library, which can be linked into the DLL or not.
        LARGE_INTEGER s_Now;
        QueryPerformanceCounter(&s_Now);
        g_Ticks = s_Now.QuadPart;
        Expect(Redirect(s_Mod, "QueryPerformanceCounter", &FakeCounter) == 1, "and its clock");
        Redirect(s_Mod, "HeapAlloc", &CountedHeapAlloc);
        g_Recorder = reinterpret_cast<GetPluginInterface_t>(GetProcAddress(s_Mod, "GetPluginInterface"))();
        Expect(g_Allocations > 0, "and the memory it allocates is counted");
        g_Recorder->Init();
        g_Recorder->OnEngineInitialized();
        return true;
    }

    // As after a new start of the game.
    void StartAgain() {
        g_Updates.clear();
        g_Recorder->OnEngineInitialized();
    }

    void Wait(double p_Seconds) { Run(static_cast<int>(p_Seconds * 60.) + 1); }
    size_t CountOn() { return std::count_if(g_Models.begin(), g_Models.end(), [](const Model& m) { return m.IsOn(); }); }
    bool IsSeen(size_t p_Npc) { return g_Models[p_Npc].IsOn() && g_Models[p_Npc].Type() == 23; }
    bool IsBlocked(size_t p_Npc) { return g_Models[p_Npc].IsOn() && g_Models[p_Npc].Type() == 24; }

    // Every model as before, but for the renderer's notes and the game's own note of the type below.
    bool AreModelsBack(const std::vector<Bytes>& p_Before) {
        for (size_t i = 0; i < p_Before.size(); ++i) {
            if (!OnlyDiffer(p_Before[i], g_Models[i].Copy(), { c_ChangedFlag, c_DirtyFlags, { 0x158, 0x159 } })) return false;
        }
        return true;
    }
    bool AreSettingsBack(const Bytes& p_Before) { return OnlyDiffer(p_Before, CopySettings(), { c_DirtyFlags }); }

    void Place(size_t p_Npc, float p_Side, float p_Distance) {
        Npc& s_Npc = g_People[p_Npc]->m_Npc;
        const float s_Angle = p_Side * 3.14159265f / 180.f;
        s_Npc.m_World.Trans = SVector3(c_CameraPosition.x + p_Distance * std::cos(s_Angle), c_CameraPosition.y + p_Distance * std::sin(s_Angle), 0.f);
        reinterpret_cast<ZSpatialEntity*>(s_Npc.m_Mem)->m_mTransform = s_Npc.m_World;
    }

    // Everybody who can get a mark has had their turn.
    constexpr double c_Settled = 0.5;

    // On, the check, and off again. Each test starts and ends with chams off.
    void On() { Press(c_Key); Wait(c_Settled); }
    void Off() { Press(c_Key); }

    void TestOffUntilKey() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        g_CameraCalls = g_Rays = 0;
        Run(60);
        g_IsInFront = false;
        Press(c_Key);
        g_IsInFront = true;
        Expect(g_CameraCalls == 0 && g_Rays == 0 && g_Texts.empty(), "off until the key: nothing read, no ray, no sign, no key from another window");
        Expect(CopyModels() == s_Models && CopySettings() == s_Settings, "and not a byte changed");
    }

    void TestEveryone() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        ForgetMarks();
        LookAt(0.f);
        Press(c_Key);
        Wait(c_Settled);
        Expect(IsSeen(0), "one key: an NPC in the open gets type 23, seen");
        Expect(IsBlocked(1), "one behind a wall gets type 24, blocked");
        Expect(IsSeen(2), "one behind glass counts as seen");
        Expect(!g_Models[3].IsOn() && !g_Models[4].IsOn(), "a dead one and one at 120 m are left alone");
        Expect(CountOn() == 23, "everybody else is marked, more than the old 16");
        Expect(g_Models[0].Below() == 5 && IsMarkedChanged(g_Models[0].Index()), "the game keeps the old type and told the renderer");
        Expect(OnlyDiffer(s_Models[0], g_Models[0].Copy(), { c_ChangedFlag, c_DirtyFlags, { 0x158, 0x15A }, { 0x161, 0x162 } }), "no other byte of the model changed");

        const Look s_Seen = LookAt_(c_Look23), s_Blocked = LookAt_(c_Look24);
        const auto Is = [](const float* c, float r, float g, float b) { return c[0] == r && c[1] == g && c[2] == b && c[3] == 1.f; };
        Expect(Is(s_Seen.m_Color, 0, 1, 0) && Is(s_Seen.m_Outline, 0, 1, 0), "type 23 is green, body and edge");
        Expect(Is(s_Blocked.m_Color, 1, 0, 0) && Is(s_Blocked.m_Outline, 1, 0, 0), "type 24 is red, body and edge");
        bool s_IsSame = true;
        for (const Look& l : { s_Seen, s_Blocked }) s_IsSame = s_IsSame && l.m_Near == 150.f && l.m_Far == 200.f && l.m_Speed == 255 && l.m_Width == 1.25f && l.m_Vignette[0] == 0.6f && l.m_Vignette[1] == 0.8f;
        Expect(s_IsSame, "both reach over the range, come up at once, and have the width of the target's glow");
        Expect(OnlyDiffer(s_Settings, CopySettings(), { c_DirtyFlags, { c_Look23, c_Look23 + 0x70 } }) && IsMarkedChanged(c_SettingsIndex), "no other setting changed, and the renderer was told");

        Expect(Shows("CHAMS ON: 23 in range, 23 marked (22 seen, 1 blocked), 0 refused"), "the sign has the numbers");
        Expect(Shows("1000: 23 seen, marked") && Shows("1001: 24 blocked, marked"), "every NPC wears number, type, seen or blocked, and that it is marked");
        Expect(Shows("1004: out of range, 120 m") && !Shows("1003:"), "one too far away says so, a dead one has no label");
        Expect(Shows("At the crosshair, 8 m: 1000: 23 seen"), "the NPC at the crosshair is on the sign too");

        ForgetMarks();
        Run(300);
        const bool s_IsQuiet = std::all_of(g_ChangedObjects.begin(), g_ChangedObjects.end(), [](uint64_t b) { return b == 0; });
        Expect(s_IsQuiet, "while nobody's state changes, the game isn't called");

        AddNpc(-60.f, 14.f, 3);
        Wait(c_Settled);
        Expect(IsSeen(g_Models.size() - 1), "an NPC that appears later is marked too");

        Press(VK_F2);
        Expect(CountOn() == 0 && AreModelsBack(s_Models) && g_Models.back().Type() == 3, "the other key switches off: every NPC as before");
        Expect(AreSettingsBack(s_Settings), "and both types' settings, byte for byte");
        Expect(IsMarkedChanged(g_Models[0].Index()) && IsMarkedChanged(c_SettingsIndex), "the renderer is told");
        Expect(Shows("CHAMS OFF") && Shows("nothing of ours is left on an NPC") && !Shows("1000:"), "the sign says so, the labels are gone");
        g_Ticks += g_TicksPerSecond * 9;
        g_CameraCalls = g_Rays = 0;
        Run(30);
        Expect(g_Texts.empty() && g_CameraCalls == 0 && g_Rays == 0, "after that it is off again, nothing is read");
    }

    void TestSight() {
        const auto s_Models = CopyModels();
        On();
        Expect(IsBlocked(1) && IsSeen(0), "a wall in between: blocked");
        const auto s_Walls = g_Solids;
        g_Solids.clear();
        Run(8);
        Expect(IsBlocked(1), "the wall goes: not at once");
        Run(35);
        Expect(IsSeen(1), "but soon: seen");
        g_Solids = s_Walls;
        Run(43);
        Expect(IsBlocked(1), "and blocked again");

        // At an edge the answer changes all the time.
        bool s_IsSteady = true;
        for (int i = 0; i < 600; ++i) {
            g_Solids = i / 5 % 2 ? std::vector<Solid>() : s_Walls;
            Frame();
            s_IsSteady = s_IsSteady && IsBlocked(1);
        }
        g_Solids = s_Walls;
        Expect(s_IsSteady, "an answer that keeps changing doesn't change the colour");

        // Only the head over a low wall.
        const SVector3 f = g_People[0]->m_Npc.m_World.Trans;
        g_Solids.push_back({ { f.x - 0.8f, f.y - 2.f, 0.f }, { f.x - 0.7f, f.y + 2.f, 1.3f }, 1, g_Wall.Ref() });
        Wait(1.);
        Expect(IsSeen(0), "a head over a low wall is enough to be seen");
        g_Solids.back().m_High.z = 3.f;
        Wait(1.);
        Expect(IsBlocked(0), "a high wall isn't");
        g_Solids = s_Walls;

        // Bones that can't be read.
        *reinterpret_cast<int32_t*>(g_People[1]->m_Npc.X() + 0x10C) = 1;
        *reinterpret_cast<int32_t*>(g_People[0]->m_Npc.X() + 0x10C) = 1;
        Wait(1.);
        Expect(IsSeen(0) && IsBlocked(1), "without bones, two points over the feet do");
        *reinterpret_cast<int32_t*>(g_People[1]->m_Npc.X() + 0x10C) = 0;
        *reinterpret_cast<int32_t*>(g_People[0]->m_Npc.X() + 0x10C) = 0;

        g_People[5]->m_IsAlive = false; // 23 of them, 4 a frame: everybody is the last of a frame at some time
        int s_Most = 0;
        bool s_IsReleased = true;
        for (int i = 0; i < 60; ++i) {
            g_Rays = 0;
            Frame();
            s_Most = std::max(s_Most, g_Rays);
            s_IsReleased = s_IsReleased && g_Held == 0;
        }
        Expect(s_Most > 0 && s_Most <= 28, "at most 28 rays a frame");
        Expect(s_IsReleased && g_BadInputs == 0, "every ray had clean input, and no hit's reference was kept over a frame");
        g_People[5]->m_IsAlive = true;
        Off();
        Expect(AreModelsBack(s_Models), "after all these switches every NPC has its own type back");
    }

    void TestAllocations() {
        On();
        g_Ticks += g_TicksPerSecond * 3;
        Run(2); // the line in the log
        const auto s_Walls = g_Solids;
        g_Solids.clear(); // and with marks changing
        g_Allocations = 0;
        Run(60);
        Expect(IsSeen(1) && g_Allocations == 0, "no memory is allocated in an update or for the sign");
        g_Solids = s_Walls;
        Off();
    }

    void TestLimit() {
        const size_t s_First = g_Models.size();
        const auto s_Before = CopyModels();
        for (int i = 0; i < 30; ++i) AddNpc(60.f + 2.f * i, 30.f + i, 1);
        On();
        Expect(CountOn() == 40, "with 54 in range, 40 are marked");
        bool s_IsNearest = true;
        for (int i = 0; i < 30; ++i) s_IsNearest = s_IsNearest && g_Models[s_First + i].IsOn() == (i < 16);
        Expect(s_IsNearest, "the nearest ones");
        LookAt(100.f);
        Expect(Shows("CHAMS ON: 54 in range, 40 marked") && Shows(": no mark left"), "the sign has both numbers, the others say there is no mark left");
        LookAt(0.f);

        const size_t s_Last = s_First + 15, s_Next = s_First + 16; // 45 and 46 m
        Place(s_Next, 92.f, 44.f);
        Wait(c_Settled);
        Expect(g_Models[s_Last].IsOn() && !g_Models[s_Next].IsOn(), "one that is a little nearer doesn't take the last mark");
        Place(s_Next, 92.f, 20.f);
        Wait(c_Settled);
        Expect(!g_Models[s_Last].IsOn() && g_Models[s_Next].IsOn() && CountOn() == 40, "one that is much nearer does");

        Off();
        Expect(CountOn() == 0 && AreModelsBack(s_Before), "all put back at once");
        for (int i = 0; i < 30; ++i) Place(s_First + i, 180.f, 300.f);
    }

    void TestRange() {
        On();
        Place(0, 0.f, 101.f);
        Run(5);
        Expect(g_Models[0].IsOn(), "a marked one keeps it just over the range");
        Place(0, 0.f, 107.f);
        Run(5);
        Expect(!g_Models[0].IsOn() && g_Models[0].Type() == 5 && Shows("1000: out of range"), "and loses it further out");
        Place(0, 0.f, 101.f);
        Wait(c_Settled);
        Expect(!g_Models[0].IsOn(), "it comes back inside the range only");
        Place(0, 0.f, 99.f);
        Wait(c_Settled);
        Expect(IsSeen(0), "at 99 m it does");
        Place(0, 0.f, std::numeric_limits<float>::quiet_NaN());
        Run(5);
        Expect(!g_Models[0].IsOn(), "one that is nowhere is put back");
        Place(0, 0.f, 8.f);
        Off();
    }

    void TestLeavesAlone() {
        LookAt(0.f);
        const Model& m = g_Models[0];
        const auto GameClears = [&] { reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(m.m_Mem); };
        m.GameSets(28);
        const auto s_Before = m.Copy();
        On();
        Expect(m.Copy() == s_Before && Shows("1000: 23 seen, refused: the game has type 28 on it"), "an NPC with the game's own override is left alone, the label says why");
        GameClears();
        Run(3);
        Expect(IsSeen(0), "when the game is done with it, it is marked");

        Wait(1.5);
        m.GameSets(28);
        Run(3);
        Expect(m.Type() == 28 && Shows("the game has type 28 on it"), "the game's type over ours stays");
        Off();
        Expect(m.IsOn() && m.Type() == 28, "and isn't taken off with ours");
        GameClears();

        On();
        Wait(1.5);
        int s_Marks = 0;
        for (int i = 0; i < 120; ++i) { GameClears(); Frame(); s_Marks += m.IsOn(); }
        Expect(s_Marks >= 1 && s_Marks <= 3 && Shows("the game took it off"), "when the game keeps taking ours off, we try once a second");
        Wait(1.5);
        m.GameChangesPlainType(9);
        Expect(m.Type() == 23, "a plain change by the game waits below ours");
        Off();
        Expect(!m.IsOn() && m.Type() == 9, "and is what comes back");
        m.GameChangesPlainType(5);

        const uintptr_t s_Vtable = At<uintptr_t>(m.m_Mem, 0);
        At<uintptr_t>(m.m_Mem, 0) = Address(0x1F5FD48); // a ZGeomEntity
        const auto s_Other = m.Copy();
        On();
        Expect(m.Copy() == s_Other && Shows("refused: its model is of an unknown kind") && Shows("1 refused"), "a model of another kind is left alone");
        At<uintptr_t>(m.m_Mem, 0) = s_Vtable;
        Run(3);
        Expect(IsSeen(0), "the others go on, and it is marked when it is the right kind");
        Off();

        On();
        for (uint8_t* s_Bad : { static_cast<uint8_t*>(nullptr), reinterpret_cast<uint8_t*>(0x10), reinterpret_cast<uint8_t*>(0x7FFF00000000) }) {
            Wear(*g_People[0], s_Bad);
            Run(10);
        }
        Expect(Shows("1000: 23 seen, refused: ") && CountOn() > 20, "no model, or one that can't be read: left alone, no crash");
        Wear(*g_People[0], m.m_Mem);
        Off();
        GameClears(); // its model came back after others, so ours on it was given up

        At<void*>(g_People[0]->m_Npc.m_Mem, 0xC8) = g_Models[1].m_Mem + 8;
        const auto s_Mixed = m.Copy();
        On();
        Expect(m.Copy() == s_Mixed && Shows("refused: it has no model"), "a reference and a pointer that disagree: left alone");
        Off();
        Wear(*g_People[0], m.m_Mem);

        On();
        Wear(*g_People[0], nullptr);
        Run(5);
        Wear(*g_People[0], m.m_Mem);
        Run(5);
        Expect(IsSeen(0), "a model that is away for a moment is still known as ours");
        uintptr_t& s_Slot = At<uintptr_t>(g_Game, 0x1F5DB58 + 75 * 8);
        s_Slot += 16;
        const auto s_All = CopyModels();
        const auto s_Walls = g_Solids;
        g_Solids.clear();
        Wait(1.);
        Expect(CopyModels() == s_All && Shows("the glow calls are not the known ones"), "a changed slot is seen before the call");
        Press(c_Key);
        Expect(CopyModels() == s_All, "switching off doesn't call it either");
        s_Slot -= 16;
        g_Solids = s_Walls;
        Run(3);
        Expect(CountOn() == 0, "and all are put back once it is right again");
    }

    void TestDrawn() {
        LookAt(0.f);
        On();
        Draw();
        Run(1);
        Expect(!Shows("not drawn") && Shows("Renderer: type 23, fade 255, hidden no"), "the sign has what the renderer keeps for the NPC at the crosshair");
        g_Models[1].Node()[0x95] = 0;
        Run(1);
        Expect(Shows("1001: 24 blocked, marked, not drawn"), "marked, but the renderer never brought it up: the label says so");
        At<uint32_t>(g_Models[1].Node(), 0x10) = 0x1000000;
        Run(1);
        Expect(Shows("1001: 24 blocked, marked, hidden by the game, not drawn"), "and so when the game hides the model");
        At<uint32_t>(g_Models[1].Node(), 0x10) = 0;
        At<void*>(g_Models[1].Node(), 8) = g_Models[0].m_Mem;
        At<void*>(g_Models[2].m_Mem, 0xB8) = reinterpret_cast<void*>(0x10);
        At<void*>(g_Models[0].m_Mem, 0xB8) = nullptr;
        Run(3);
        Expect(Shows("1001: 24 blocked, marked") && !Shows("not drawn") && !Shows("Renderer:"), "a node that isn't theirs, or can't be read, says nothing");
        for (size_t i = 0; i < 3; ++i) { At<void*>(g_Models[i].Node(), 8) = g_Models[i].m_Mem; At<void*>(g_Models[i].m_Mem, 0xB8) = g_Models[i].Node(); }
        Off();
    }

    void TestModelGone() {
        On();
        const Model s_Old = g_Models[0];
        Expect(IsSeen(0), "an NPC is marked");
        g_Models[0] = MakeModel(3);
        Wear(*g_People[0], g_Models[0].m_Mem);
        DWORD s_Access;
        VirtualProtect(s_Old.m_Mem, c_ModelSize, PAGE_NOACCESS, &s_Access);
        Run(5);
        Expect(IsSeen(0) && g_Models[0].Below() == 3, "it changes its clothes: the new model is marked, the old one never touched again");
        Off();
        Expect(!g_Models[0].IsOn() && g_Models[0].Type() == 3, "and put back");

        On();
        const Model s_Marked = g_Models[0];
        g_Models[0] = MakeModel(3);
        g_Models[0].GameSets(23);
        const auto s_New = g_Models[0].Copy();
        Wear(*g_People[0], g_Models[0].m_Mem);
        Run(5);
        Off();
        Expect(g_Models[0].Copy() == s_New && s_Marked.IsOn(), "a new model that comes with the game's own 23 isn't taken for ours");
        g_Models[0] = s_Marked;
        reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(s_Marked.m_Mem);
        Wear(*g_People[0], s_Marked.m_Mem);
    }

    void TestAway() {
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        const auto SwapOut = [&] { std::swap(s_Active.data()[0], s_Active.data()[s_Active.m_nSize - 1]); };
        const Model& m = g_Models[0];
        DWORD s_Access;
        On();
        SwapOut();
        --s_Active.m_nSize;
        VirtualProtect(m.m_Mem, c_ModelSize, PAGE_NOACCESS, &s_Access);
        Run(30);
        Off();
        Expect(Shows("1 NPCs get their own glow back when"), "switched off while the game has put a marked NPC away: the sign says one is left");
        g_Ticks += g_TicksPerSecond * 20;
        Run(30);
        VirtualProtect(m.m_Mem, c_ModelSize, PAGE_READWRITE, &s_Access);
        Expect(m.IsOn() && CountOn() == 1 && g_Texts.empty(), "it isn't touched, the others are back, and the sign goes away");
        ++s_Active.m_nSize;
        SwapOut();
        Run(3);
        Expect(!m.IsOn() && m.Type() == 3, "when it returns it is put back");
        Wait(3.);
        Expect(Shows("nothing of ours is left"), "and the sign says so long enough to read it");

        On();
        SwapOut();
        --s_Active.m_nSize;
        Run(5);
        Off();
        On();
        ++s_Active.m_nSize;
        SwapOut();
        Wait(c_Settled);
        Expect(IsSeen(0) && !Shows("1000: 23 seen, refused"), "switched off and on in between: it is still known as ours");

        g_People[0]->m_IsAlive = false;
        Run(2);
        Expect(!m.IsOn() && m.Type() == 3 && !Shows("1000:"), "an NPC that dies gets its own glow back");
        g_People[0]->m_IsAlive = true;
        Off();
    }

    void TestLooks() {
        const auto Refuses = [](const char* p_Reason, const char* p_What) {
            const Bytes s_Before = CopySettings();
            const auto s_Models = CopyModels();
            Press(c_Key);
            Wait(c_Settled);
            const bool s_IsSame = AreSettingsBack(s_Before) && CopyModels() == s_Models;
            if (!s_IsSame || !Shows(p_Reason)) for (const auto& s : g_Texts) printf("  sign: %s\n", s.c_str());
            Expect(s_IsSame && Shows("CHAMS OFF") && Shows(p_Reason), p_What);
        };
        At<float>(g_Settings, 0x364) = std::numeric_limits<float>::quiet_NaN();
        Refuses("no usable width", "a target glow with a broken width isn't copied, chams stay off");
        At<float>(g_Settings, 0x364) = 1.25f;
        g_Objects[c_SettingsIndex] = nullptr;
        Refuses("the glow settings don't look right", "an object the game doesn't list isn't written");
        g_Objects[c_SettingsIndex] = g_Settings;
        At<void*>(g_Settings, 0xB8) = nullptr;
        Refuses("the glow settings don't look right", "nor one that doesn't know its node");
        At<void*>(g_Settings, 0xB8) = g_Node;
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62;
        Refuses("the level has no glow settings", "a level without settings");
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;
        At<uintptr_t>(g_Game, c_ManagerPointer) = 0;
        Refuses("the renderer isn't there", "no renderer");
        At<uintptr_t>(g_Game, c_ManagerPointer) = Address(c_Manager);
        uintptr_t& s_Setter = At<uintptr_t>(g_Game, 0x1F6F938 + 0x28);
        s_Setter += 0x20;
        Refuses("the colour setters are not the known ones", "a changed setter is seen before the call");
        s_Setter -= 0x20;

        // The list in its other form, with the element elsewhere.
        static void* s_Element = g_Node;
        At<void*>(g_Game, c_Manager + 0x440) = &s_Element;
        At<void*>(g_Game, c_Manager + 0x448) = &s_Element + 1;
        At<uint64_t>(g_Game, c_Manager + 0x450) = reinterpret_cast<uint64_t>(&s_Element + 1);
        On();
        Expect(LookAt_(c_Look24).m_Far == 200.f && LookAt_(c_Look23).m_Far == 200.f, "the settings are found with either form of the game's list");
        Off();
        At<void*>(g_Game, c_Manager + 0x440) = g_Node;
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;

        const Bytes s_Before = CopySettings();
        On();
        At<float>(g_Settings, c_Look23 + 0x34) = 55.f;
        Wait(2.1);
        Expect(Shows("Colours: the game has changed them"), "colours the game changes meanwhile are on the sign");
        Off();
        Expect(OnlyDiffer(s_Before, CopySettings(), { c_DirtyFlags, { c_Look23 + 0x30, c_Look23 + 0x38 } }) && At<float>(g_Settings, c_Look23 + 0x34) == 55.f,
            "switched off, its change stays and all of ours goes");
        std::memcpy(g_Settings, s_Before.data(), s_Before.size());

        // Switching off while the settings can't be reached.
        On();
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62;
        Off();
        Expect(CountOn() == 0 && Shows("Colours: the level has no glow settings"), "colours that can't be put back are on the sign");
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;
        Wait(2.1);
        Expect(AreSettingsBack(s_Before), "and put back as soon as they can");
    }

    void TestRays() {
        auto** s_Slot = *reinterpret_cast<uint8_t***>(g_Collision) + 20;
        *s_Slot += 16;
        g_Rays = 0;
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        Press(c_Key);
        Wait(c_Settled);
        Expect(CopyModels() == s_Models && CopySettings() == s_Settings && g_Rays == 0 && Shows("Chams stay off: unknown ray function"), "an unknown ray function is never called, chams stay off");
        *s_Slot -= 16;
        On();
        g_CollisionPointer = nullptr;
        Wait(2.1);
        Expect(IsSeen(0) && IsBlocked(1) && Shows("Seen or blocked isn't up to date: no collision manager"), "rays that go away: the marks stay, the sign warns");
        g_CollisionPointer = reinterpret_cast<ZCollisionManager*>(g_Collision);
        Off();
    }

    void TestLevelChange() {
        On();
        Expect(IsSeen(0) && LookAt_(c_Look24).m_Far == 200.f, "NPCs and the colours are changed");

        // Cleared, while the stage goes on saying "playing", with nonsense in the list.
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        const auto s_Entries = std::vector(s_Active.data(), s_Active.data() + 3);
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, true);
        for (int i = 0; i < 3; ++i) s_Active.data()[i].m_pInterfaceRef = reinterpret_cast<ZActor*>(0x10);
        g_CameraCalls = g_Rays = 0;
        Frame();
        Expect(Shows("The level was cleared, chams are off"), "a cleared level switches chams off");
        Press(c_Key);
        Expect(g_CameraCalls == 0 && g_Rays == 0 && Shows("The level isn't ready yet"), "nothing is read, the key says to wait");
        for (int s_Stage = 1; s_Stage < 8; ++s_Stage) { SetStage(static_cast<ESceneLoadingStage>(s_Stage)); Run(4, s_Stage > 5); }

        // The new level has the same NPCs at the same addresses, and its own settings.
        for (int i = 0; i < 3; ++i) s_Active.data()[i] = s_Entries[i];
        uint8_t* s_OldSettings = g_Settings;
        MakeSettings();
        At<float>(g_Settings, c_Look24 + 0x20) = 1.25f; // like ours by chance
        const Bytes s_NewSettings = CopySettings();
        for (const Model& m : g_Models) { m.m_Mem[0x159] = 5; m.m_Mem[0x161] = 0x24; }
        g_Models[1].GameSets(24); // the game's own this time, on an NPC that had ours
        const auto s_Fresh = CopyModels();
        SetStage(ESceneLoadingStage::eLoading_ScenePlaying);
        Wait(3.);
        Expect(CopyModels() == s_Fresh && CopySettings() == s_NewSettings, "in the new level nothing is changed: what we did went with the old one");
        On();
        Expect(g_Models[1].Copy() == s_Fresh[1] && Shows("1001: 24 blocked, refused: the game has type 24 on it") && IsSeen(0), "on again: the game's own 24 is not taken for ours");
        Off();
        Expect(CopySettings() != s_NewSettings ? AreSettingsBack(s_NewSettings) : true, "off again: the new level's own colours");
        reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(g_Models[1].m_Mem);
        std::free(s_OldSettings);

        // The same settings object over a restart: still ours to put back.
        On();
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false);
        for (const Model& m : g_Models) { m.m_Mem[0x159] = 5; m.m_Mem[0x161] = 0x24; }
        const auto s_Restarted = CopyModels();
        Wait(3.);
        Expect(AreSettingsBack(s_NewSettings), "settings that stay over a restart are put back by themselves");
        Expect(CopyModels() == s_Restarted, "and no NPC is touched");
    }

    void TestThingsMissing() {
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        On();
        const auto s_Size = s_Active.m_nSize;
        g_HasCamera = false; Run(5); g_HasCamera = true; Run(5);
        g_HasPlayer = false; Run(5); g_HasPlayer = true;
        s_Active.m_nSize = 0x7FFFFFFF; Run(5); s_Active.m_nSize = 0; Run(5); s_Active.m_nSize = s_Size;
        Globals::Hitman5Module->m_pEntitySceneContext = nullptr; Run(5);
        Globals::Hitman5Module->m_pEntitySceneContext = g_SceneContext; Run(20);
        Wait(c_Settled);
        Expect(IsSeen(0) && IsBlocked(1), "no camera, no player, a broken list and no scene are survived");
        std::swap(s_Active.data()[0], s_Active.data()[5]);
        s_Active.data()[6] = s_Active.data()[7]; // the same NPC twice
        Wait(c_Settled);
        Expect(IsSeen(0) && IsBlocked(1), "another order, or an NPC that is listed twice, too");
        s_Active.data()[6].m_entityRef = RefOf(g_People[6]->m_Npc);
        s_Active.data()[6].m_pInterfaceRef = reinterpret_cast<ZActor*>(g_People[6]->m_Npc.m_Mem);
        std::swap(s_Active.data()[0], s_Active.data()[5]);
        Run(3);
        Off();
        Expect(CountOn() == 0, "and all are put back after it");
    }

    void TestUnknownGame() {
        const auto Off = [](const char* p_Reason, const char* p_What) {
            StartAgain();
            Run(20);
            const auto s_Models = CopyModels();
            const Bytes s_Settings = CopySettings();
            g_CameraCalls = g_Rays = 0;
            Press(c_Key);
            Press(c_Key);
            Expect(CopyModels() == s_Models && CopySettings() == s_Settings && g_CameraCalls == 0 && g_Rays == 0 && Shows("CHAMS CAN'T RUN") && Shows(p_Reason), p_What);
        };
        const int32_t s_Header = At<int32_t>(g_Game, 0x3C);
        DWORD s_Old;
        VirtualProtect(g_Game, 0x1000, PAGE_READWRITE, &s_Old);
        At<uint32_t>(g_Game, s_Header + 8) = 0x6B128686;
        Off("another game build", "another game build: off, with the reason on the screen");
        At<uint32_t>(g_Game, s_Header + 8) = 0x6B128685;
        for (const size_t s_Slot : { 75, 76 }) {
            At<uintptr_t>(g_Game, 0x1F5DB58 + s_Slot * 8) += 16;
            Off("the glow calls are not the known ones", "an unknown function in a slot: off");
            At<uintptr_t>(g_Game, 0x1F5DB58 + s_Slot * 8) -= 16;
        }
        StartAgain();
        g_Ticks += g_TicksPerSecond * 9;
        Run(20);
    }

    void TestUnload() {
        On();
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        g_Removed = 0;
        delete g_Recorder;
        g_Recorder = nullptr;
        Expect(g_Models[0].IsOn() && CopyModels() == s_Models && CopySettings() == s_Settings, "unloading in the middle calls nothing: types and colours stay");
        Expect(g_Removed == 1, "and the update is gone");
    }
}

extern "C" __declspec(dllexport) int RunGlow(int argc, char** argv) {
    SetUnhandledExceptionFilter(&PrintCrash);
    g_Game = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
    g_IsComparing = false;
    if (argc < 2 || !LayIn(argv[1])) return 1;
    MakeGame();
    MakeRenderer();
    MakeSettings();
    if (!StartMod_()) return 1;

    AddNpc(0.f, 8.f, 5);                                  // 1000, in the open
    PutBetween(AddNpc(20.f, 12.f, 1), 1, g_Wall);         // 1001
    PutBetween(AddNpc(-20.f, 12.f, 7), 7, g_Glass);       // 1002
    AddNpc(-40.f, 30.f, 0).m_IsAlive = false;             // 1003
    AddNpc(5.f, 120.f, 2);                                // 1004, too far
    for (int i = 0; i < 20; ++i) AddNpc(60.f + 5.f * i, 15.f, 1);

    TestOffUntilKey();
    TestEveryone();
    TestSight();
    TestAllocations();
    TestLimit();
    TestRange();
    TestLeavesAlone();
    TestDrawn();
    TestModelGone();
    TestAway();
    TestLooks();
    TestRays();
    TestLevelChange();
    TestThingsMissing();
    TestUnknownGame();
    TestUnload();
    printf("%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
