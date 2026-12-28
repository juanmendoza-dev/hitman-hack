// The real GlowProbe.dll in a made-up level, on the game's own code: the copy of HITMAN3.exe is laid into the stand-in
// process at its own addresses, so the probe checks the real vtables and property table, and its calls run the real
// functions up to the renderer's lists of changed objects. The NPCs, their models and the settings object are made up,
// with the fields that code uses.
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
    constexpr size_t c_Look24 = 0x7D8, c_Look23 = 0x7A0, c_Look19 = 0x6C0;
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
        PutLook(c_Look19, { { 1.f, 1.f, 1.f, 1.f }, { 1.f, 1.f, 1.f, 1.f }, 1.f, 9, { 0.f, 0.f }, 3.f, 6.f });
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

    constexpr size_t c_ModelSize = 0x1000;
    uint32_t g_NextIndex = 200;

    struct Model {
        uint8_t* m_Mem;
        uint8_t Type() const { return m_Mem[0x159]; }
        uint8_t Below() const { return m_Mem[0x158]; }
        bool IsOn() const { return m_Mem[0x161] & 1; }
        uint32_t Index() const { return At<uint32_t>(m_Mem, 0xC8); }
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

    // What the renderer does after each frame.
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

    // ---- The probe ----

    constexpr int c_Next = VK_ADD, c_Back = VK_SUBTRACT, c_Bright = VK_MULTIPLY, c_Old = VK_DIVIDE;

    bool StartProbe() {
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
        Redirect(s_Mod, "QueryPerformanceCounter", &FakeCounter);
        g_Recorder = reinterpret_cast<GetPluginInterface_t>(GetProcAddress(s_Mod, "GetPluginInterface"))();
        g_Recorder->Init();
        g_Recorder->OnEngineInitialized();
        return true;
    }

    // As after a new start of the game.
    void StartAgain() {
        g_Updates.clear();
        g_Recorder->OnEngineInitialized();
    }

    void TestOffUntilKey() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        g_CameraCalls = 0;
        Run(60);
        g_IsInFront = false;
        Press(c_Next);
        Press(c_Bright);
        g_IsInFront = true;
        Expect(g_CameraCalls == 0 && g_Texts.empty(), "off until a key: nothing read, no sign, no key from another window");
        Expect(CopyModels() == s_Models && CopySettings() == s_Settings, "and not a byte changed");
    }

    void TestSteps() {
        const auto s_Before = CopyModels();
        ForgetMarks();
        LookAt(0.f);
        Press(c_Next);
        const Model& m = g_Models[0];
        Expect(m.IsOn() && m.Type() == 24 && m.Below() == 5, "first press: type 24 on the NPC at the crosshair, the game keeps its old type 5");
        Expect(IsMarkedChanged(m.Index()), "the game's own code told the renderer");
        Expect(OnlyDiffer(s_Before[0], m.Copy(), { c_ChangedFlag, c_DirtyFlags, { 0x158, 0x15A }, { 0x161, 0x162 } }), "no other byte of the model changed");
        Expect(Shows("NPC 1000, type 24, 8 m, 1 changed") && Shows("Num + next type"), "the sign has NPC, type, distance and the next step");
        Expect(Shows("Type 24: seen to 30 m, width 1.50, speed 6") && !Shows("can hide it"), "and how far the type is seen");
        Press(c_Next);
        Expect(m.Type() == 23 && m.Below() == 5 && Shows("type 23"), "second press: type 23, the old type is still known");
        Expect(Shows("can hide it: press Num *"), "a type with fade speed 0 says that its settings can hide it");
        Press(c_Next);
        Expect(m.Type() == 19 && m.Below() == 5, "third press: type 19");
        Expect(Shows("can hide it"), "a type seen to 6 m says so for an NPC at 8 m");
        Press(c_Next);
        Expect(m.Type() == 24 && m.Below() == 5, "fourth press: 24 again");
        LookAt(20.f);
        Press(VK_F2);
        Expect(g_Models[1].Type() == 24 && m.Type() == 24 && Shows("2 changed"), "a second NPC gets its own, with the other key");
        g_Pitch = 80.f;
        Press(c_Next);
        g_Pitch = 0.f;
        Expect(Shows("Nobody near the crosshair"), "nobody there: it says so");
        const auto s_Now = CopyModels();
        Expect(std::equal(s_Now.begin() + 2, s_Now.end(), s_Before.begin() + 2), "no other NPC was changed");

        m.GameChangesPlainType(9);
        Expect(m.Type() == 24, "while ours is on, a change by the game waits below it");
        ForgetMarks();
        Press(c_Back);
        Expect(!m.IsOn() && m.Type() == 9 && !g_Models[1].IsOn() && g_Models[1].Type() == s_Before[1][0x159], "one key puts all back, to what the game wants now");
        Expect(IsMarkedChanged(m.Index()) && IsMarkedChanged(g_Models[1].Index()), "and the renderer is told");
        Expect(OnlyDiffer(s_Before[1], g_Models[1].Copy(), { c_ChangedFlag, c_DirtyFlags, { 0x158, 0x159 } }), "the model is as it was, but for the note of its own old type");
        Expect(Shows("NPCs put back: 2, left alone: 0, waiting: 0"), "the sign says so");
        g_Ticks += g_TicksPerSecond * 9;
        g_CameraCalls = 0;
        Run(30);
        Expect(g_Texts.empty() && g_CameraCalls == 0, "after that it is off again");
    }

    void TestLeavesAlone() {
        LookAt(0.f);
        const Model& m = g_Models[0];
        m.GameSets(28);
        const auto s_Before = m.Copy();
        Press(c_Next);
        Expect(m.Copy() == s_Before && Shows("the game has its own type 28 on it"), "an NPC with the game's own override is left alone");
        reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(m.m_Mem);

        Press(c_Next);
        m.GameSets(28);
        Press(c_Back);
        Expect(m.IsOn() && m.Type() == 28 && Shows("NPCs put back: 0, left alone: 1"), "a type the game put over ours is not taken off");
        reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(m.m_Mem);

        const uintptr_t s_Vtable = At<uintptr_t>(m.m_Mem, 0);
        At<uintptr_t>(m.m_Mem, 0) = Address(0x1F5FD48); // a ZGeomEntity
        const auto s_Other = m.Copy();
        Press(c_Next);
        Expect(m.Copy() == s_Other && Shows("its model is of an unknown kind"), "a model of another kind is left alone");
        Expect(Shows("Kind 1F5FD48"), "and the sign says which kind it is");
        At<uintptr_t>(m.m_Mem, 0) = s_Vtable;

        for (uint8_t* s_Bad : { static_cast<uint8_t*>(nullptr), reinterpret_cast<uint8_t*>(0x10), reinterpret_cast<uint8_t*>(0x7FFF00000000) }) {
            Wear(*g_People[0], s_Bad);
            Press(c_Next);
        }
        Expect(Shows("NPC 1000 left alone"), "no model, or one that can't be read: left alone, no crash");
        Wear(*g_People[0], m.m_Mem);
        At<void*>(g_People[0]->m_Npc.m_Mem, 0xC8) = g_Models[1].m_Mem + 8;
        const auto s_Mixed = CopyModels();
        Press(c_Next);
        Expect(CopyModels() == s_Mixed && Shows("it has no model. Kind 1F5DB58"), "a reference and a pointer that disagree: left alone");
        Wear(*g_People[0], m.m_Mem);

        uintptr_t& s_Slot = At<uintptr_t>(g_Game, 0x1F5DB58 + 75 * 8);
        s_Slot += 16;
        const auto s_All = CopyModels();
        Press(c_Next);
        Expect(CopyModels() == s_All && Shows("the glow calls are not the known ones"), "a changed slot is seen before the call");
        s_Slot -= 16;
    }

    void TestModelGone() {
        LookAt(0.f);
        Press(c_Next);
        const Model s_Old = g_Models[0];
        Expect(s_Old.Type() == 24, "an NPC is changed");
        g_Models[0] = MakeModel(3);
        Wear(*g_People[0], g_Models[0].m_Mem);
        DWORD s_Access;
        VirtualProtect(s_Old.m_Mem, c_ModelSize, PAGE_NOACCESS, &s_Access);
        const auto s_New = g_Models[0].Copy();
        Run(5);
        Expect(Shows("NPC 1000 has another model now"), "it changes its clothes: the old model is dropped, and never touched again");
        Press(c_Back);
        Expect(g_Models[0].Copy() == s_New && Shows("NPCs to put back: 0 now"), "nothing is done to the new model");
        Press(c_Next);
        Expect(g_Models[0].Type() == 24 && g_Models[0].Below() == 3, "which can be changed afterwards");
        Press(c_Back);
        Expect(g_Models[0].Type() == 3, "and put back");
    }

    void TestAway() {
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        LookAt(0.f);
        Press(c_Next);
        const Model& m = g_Models[0];
        std::swap(s_Active.data()[0], s_Active.data()[s_Active.m_nSize - 1]);
        --s_Active.m_nSize;
        DWORD s_Access;
        VirtualProtect(m.m_Mem, c_ModelSize, PAGE_NOACCESS, &s_Access);
        Run(30);
        Press(c_Back);
        g_Ticks += g_TicksPerSecond * 20;
        Run(30);
        VirtualProtect(m.m_Mem, c_ModelSize, PAGE_READWRITE, &s_Access);
        Expect(m.IsOn(), "an NPC the game has put away isn't touched, by its key neither");
        ++s_Active.m_nSize;
        std::swap(s_Active.data()[0], s_Active.data()[s_Active.m_nSize - 1]);
        Run(3);
        Expect(!m.IsOn() && m.Type() == 3 && Shows("NPCs put back: 1"), "when it is back it is put back");
        g_People[0]->m_IsAlive = false;
        Press(c_Next);
        Expect(m.Type() == 24 && Shows("NPC 1000 (dead)"), "a dead NPC can be changed");
        Press(c_Back);
        Expect(m.Type() == 3, "and put back");
        g_People[0]->m_IsAlive = true;
    }

    void TestMany() {
        const auto s_Before = CopyModels();
        for (size_t i = 5; i < g_People.size(); ++i) {
            LookAt(40.f + 15.f * (i - 5));
            Press(c_Next);
        }
        const auto s_On = std::count_if(g_Models.begin(), g_Models.end(), [](const Model& m) { return m.IsOn(); });
        Expect(s_On == 16 && Shows("16 NPCs are changed already"), "at most 16 at once, the 17th press says so");
        Press(VK_DELETE);
        bool s_IsSame = true;
        for (size_t i = 0; i < g_Models.size(); ++i) s_IsSame = s_IsSame && !g_Models[i].IsOn() && g_Models[i].Type() == s_Before[i][0x159];
        Expect(s_IsSame && Shows("NPCs put back: 16"), "all put back with one press");
    }

    void TestBright() {
        LookAt(0.f);
        Press(c_Next);
        const Bytes s_Before = CopySettings();
        ForgetMarks();
        Press(c_Bright);
        const Look l = LookAt_(c_Look24);
        Expect(l.m_Color[0] == 1.f && l.m_Color[1] == 0.f && l.m_Outline[1] == 1.f && l.m_Outline[0] == 0.f && l.m_Near == 150.f && l.m_Far == 200.f,
            "bright: magenta with a green edge, to 200 m");
        Expect(l.m_Width == 1.25f && l.m_Speed == 12 && l.m_Vignette[0] == 0.6f && l.m_Vignette[1] == 0.8f, "width, speed and vignette are copied from the target's glow");
        Expect(OnlyDiffer(s_Before, CopySettings(), { c_DirtyFlags, { c_Look24, c_Look24 + 0x38 } }), "no other byte of the settings changed");
        Expect(IsMarkedChanged(c_SettingsIndex), "the renderer was told");
        Expect(Shows("Type 24 BRIGHT: seen to 200 m"), "the sign says so");
        Press(c_Bright);
        Expect(Shows("it is bright already"), "a second press changes nothing");
        Press(c_Next);
        Press(c_Bright);
        Expect(LookAt_(c_Look23).m_Far == 200.f && LookAt_(c_Look23).m_Speed == 12, "the next type has its own");
        Press(c_Back);
        Expect(g_Models[0].Type() == 3 && LookAt_(c_Look24).m_Far == 200.f, "putting NPCs back leaves the colours");
        g_Ticks += g_TicksPerSecond * 20;
        Run(5);
        Expect(Shows("BRIGHT"), "and the sign stays while colours are changed");
        ForgetMarks();
        Press(c_Old);
        Expect(OnlyDiffer(s_Before, CopySettings(), { c_DirtyFlags }) && IsMarkedChanged(c_SettingsIndex), "one key puts both types' settings back, byte for byte");
        Press(c_Old);
        Expect(Shows("No colours to put back"), "and then there is nothing to put back");
    }

    void TestBrightRefuses() {
        LookAt(0.f);
        const auto Refuses = [](const char* p_Reason, const char* p_What) {
            const Bytes s_Before = CopySettings();
            Press(c_Bright);
            const bool s_IsSame = CopySettings() == s_Before;
            if (!s_IsSame || !Shows(p_Reason)) for (const auto& s : g_Texts) printf("  sign: %s\n", s.c_str());
            Expect(s_IsSame && Shows(p_Reason), p_What);
        };
        At<int>(g_Settings, 0x368) = 0;
        Refuses("no usable width or speed", "a target glow without a speed isn't copied");
        At<int>(g_Settings, 0x368) = 12;
        At<float>(g_Settings, 0x364) = std::numeric_limits<float>::quiet_NaN();
        Refuses("no usable width or speed", "nor one with a broken width");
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
        Press(c_Bright);
        Expect(LookAt_(c_Look24).m_Far == 200.f || LookAt_(c_Look23).m_Far == 200.f, "the settings are found with either form of the game's list");
        Press(c_Old);
        At<void*>(g_Game, c_Manager + 0x440) = g_Node;
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;

        Press(c_Bright);
        At<float>(g_Settings, c_Look23 + 0x34) = 55.f;
        At<float>(g_Settings, c_Look24 + 0x34) = 55.f;
        const Bytes s_Changed = CopySettings();
        Press(c_Old);
        Expect(CopySettings() == s_Changed && Shows("the game has changed it since"), "settings the game has changed since are left alone");
    }

    void TestLevelChange() {
        LookAt(0.f);
        Press(c_Next);
        Press(c_Bright);
        const uint8_t s_OldType = g_Models[0].Type();
        Expect(s_OldType == 24 && LookAt_(c_Look24).m_Far == 200.f, "an NPC and the colours are changed");

        // Cleared, while the stage goes on saying "playing", with nonsense in the list.
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        const auto s_Entries = std::vector(s_Active.data(), s_Active.data() + 3);
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, true);
        for (int i = 0; i < 3; ++i) s_Active.data()[i].m_pInterfaceRef = reinterpret_cast<ZActor*>(0x10);
        g_CameraCalls = 0;
        Frame();
        Press(c_Next);
        Press(c_Back);
        Expect(g_CameraCalls == 0 && Shows("The level isn't ready yet"), "after a clear nothing is read, a key says to wait");
        for (int s_Stage = 1; s_Stage < 8; ++s_Stage) { SetStage(static_cast<ESceneLoadingStage>(s_Stage)); Run(4, s_Stage > 5); }

        // The new level has the same NPCs at the same addresses, and its own settings.
        for (int i = 0; i < 3; ++i) s_Active.data()[i] = s_Entries[i];
        uint8_t* s_OldSettings = g_Settings;
        MakeSettings();
        const Bytes s_NewSettings = CopySettings();
        g_Models[0].m_Mem[0x159] = 5;
        g_Models[0].m_Mem[0x161] = 0x24;
        g_Models[0].GameSets(24); // the game's own this time, on the same NPC
        const auto s_Fresh = CopyModels();
        SetStage(ESceneLoadingStage::eLoading_ScenePlaying);
        Run(35);
        Press(c_Back);
        Press(c_Old);
        Expect(CopyModels() == s_Fresh && CopySettings() == s_NewSettings, "in the new level neither key changes anything: what we did went with the old one");
        Expect(Shows("No colours to put back"), "and the probe knows");
        reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(g_Models[0].m_Mem);
        std::free(s_OldSettings);

        // The same settings object over a restart: still ours to put back.
        Press(c_Next);
        Press(c_Bright);
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false);
        g_Models[0].m_Mem[0x159] = 5;
        g_Models[0].m_Mem[0x161] = 0x24;
        Run(35);
        Expect(Shows("the bright colours are still on"), "settings that stay over a restart are remembered");
        Press(c_Old);
        Expect(OnlyDiffer(s_NewSettings, CopySettings(), { c_DirtyFlags }), "and put back");
    }

    void TestThingsMissing() {
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        LookAt(0.f);
        Press(c_Next);
        const auto s_Size = s_Active.m_nSize;
        g_HasCamera = false; Run(5); Press(c_Next); g_HasCamera = true;
        g_HasPlayer = false; Run(5); g_HasPlayer = true;
        s_Active.m_nSize = 0x7FFFFFFF; Run(5); Press(c_Next); s_Active.m_nSize = 0; Run(5); s_Active.m_nSize = s_Size;
        Globals::Hitman5Module->m_pEntitySceneContext = nullptr; Run(5); Press(c_Next);
        Globals::Hitman5Module->m_pEntitySceneContext = g_SceneContext; Run(20);
        Expect(g_Models[0].Type() == 24, "no camera, no player, a broken list and no scene are survived");
        Press(c_Back);
        Expect(!g_Models[0].IsOn(), "and the NPC is put back after it");
    }

    void TestUnknownGame() {
        const auto Off = [](const char* p_Reason, const char* p_What) {
            StartAgain();
            Run(20);
            const auto s_Models = CopyModels();
            const Bytes s_Settings = CopySettings();
            g_CameraCalls = 0;
            for (const int s_Key : { c_Next, c_Bright, c_Old, c_Back }) Press(s_Key);
            Expect(CopyModels() == s_Models && CopySettings() == s_Settings && g_CameraCalls == 0 && Shows("GLOW PROBE OFF") && Shows(p_Reason), p_What);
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
        LookAt(0.f);
        g_Ticks += g_TicksPerSecond * 9;
        Run(20);
    }

    void TestUnload() {
        Press(c_Next);
        Press(c_Bright);
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        g_Removed = 0;
        delete g_Recorder;
        g_Recorder = nullptr;
        Expect(g_Models[0].IsOn() && CopyModels() == s_Models && CopySettings() == s_Settings, "unloading in the middle calls nothing: the type and the colours stay");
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
    if (!StartProbe()) return 1;

    AddNpc(0.f, 8.f, 5);    // 1000
    AddNpc(20.f, 12.f, 1);  // 1001
    AddNpc(-20.f, 12.f, 7); // 1002
    AddNpc(-40.f, 30.f, 0); // 1003
    AddNpc(5.f, 120.f, 2);  // 1004, too far to be aimed at
    for (int i = 0; i < 17; ++i) AddNpc(40.f + 15.f * i, 10.f, 1);

    TestOffUntilKey();
    TestSteps();
    TestLeavesAlone();
    TestModelGone();
    TestAway();
    TestMany();
    TestBright();
    TestBrightRefuses();
    TestLevelChange();
    TestThingsMissing();
    TestUnknownGame();
    TestUnload();
    printf("%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
