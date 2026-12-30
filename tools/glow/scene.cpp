// The chams of the real AimAssist.dll in a made-up level, on the game's own code: the copy of HITMAN3.exe is laid into the stand-in
// process at its own addresses, so the mod checks the real vtables and property table, and its calls run the real
// functions up to the renderer's lists of changed objects. The NPCs, their models and the settings object are made up, with
// the fields that code uses.
//
// What it can't show: that a real NPC's model looks like these, and what the renderer draws. Only the game can.
// The drawing of the glows is a stand-in behind the real first instruction: it notes what the hook gives it, and hands out
// marks as the game does, with the game's own tables.
//
//     glow.exe <copy of HITMAN3.exe 3.300.1.0>
//
// Built on the recorder's made-up game. Its own test, RunBench, is in here too and isn't called.
#include "../recorder/scene.cpp"
#include "../lab/menu_driver.h"

#include <fstream>
#include <iterator>

#include <spdlog/sinks/base_sink.h>

namespace {
    using Bytes = std::vector<uint8_t>;

    uint8_t* g_Game = nullptr; // the process, where the exe would be

    template <class T>
    T& At(void* p_Base, size_t p_Offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(p_Base) + p_Offset); }
    uintptr_t Address(uintptr_t p_Rva) { return reinterpret_cast<uintptr_t>(g_Game) + p_Rva; }

    // The setters take the renderer's lock: a moment in the middle of a change.
    void (*g_DuringSetter)() = nullptr;
    void WINAPI EnterLock(CRITICAL_SECTION* p_Lock) {
        if (const auto s_Do = std::exchange(g_DuringSetter, nullptr)) s_Do();
        EnterCriticalSection(p_Lock);
    }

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
        At<void*>(g_Game, 0x1B65518) = reinterpret_cast<void*>(&EnterLock);
        At<void*>(g_Game, 0x1B65508) = reinterpret_cast<void*>(&LeaveCriticalSection);
        return true;
    }

    // ---- The renderer's side: its manager with the lists of changed objects, and the level's settings object ----

    constexpr uintptr_t c_ManagerPointer = 0x3167278, c_Manager = 0x37BC1E0, c_EntityTable = 0x3167378, c_NodeTable = 0x3167370;
    constexpr size_t c_SettingsSize = 0xC00, c_MostObjects = 4096;
    std::array<uint64_t, c_MostObjects / 64> g_ChangedObjects; // one bit per object
    std::array<uint64_t, 64> g_ChangedGroups;
    std::array<void*, c_MostObjects> g_Objects;
    std::array<std::array<void*, 8>, c_MostObjects> g_NodePlaces; // the node, then things nobody reads here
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
        At<void*>(g_Game, c_NodeTable) = g_NodePlaces.data();
    }

    // Colour, outline, width, fade speed, vignette, near and far.
    struct Look { float m_Color[4], m_Outline[4], m_Width; int m_Speed; float m_Vignette[2], m_Near, m_Far; };

    void PutLook(size_t p_Offset, const Look& p_Look) { std::memcpy(g_Settings + p_Offset, &p_Look, sizeof(Look)); }
    Look LookAt_(size_t p_Offset) { Look l; std::memcpy(&l, g_Settings + p_Offset, sizeof(l)); return l; }
    constexpr size_t c_Look24 = 0x7D8, c_Look23 = 0x7A0, c_Look29 = 0x848;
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

    void AddLink(uint32_t p_Part, int32_t p_Parent);

    // Position in the node table, after the rotation.
    float* PositionOf(uint32_t p_Index) { return reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(&g_NodePlaces[p_Index]) + 0x18); }

    struct Model {
        uint8_t* m_Mem;
        std::vector<uint32_t> m_Parts; // hair, clothes: nodes of their own that belong to this one
        uint8_t Type() const { return m_Mem[0x159]; }
        uint8_t Below() const { return m_Mem[0x158]; }
        bool IsOn() const { return m_Mem[0x161] & 1; }
        uint32_t Index() const { return At<uint32_t>(m_Mem, 0xC8); }
        uint8_t* Node() const { return m_Mem + c_NodeAt; }
        Bytes Copy() const { return Bytes(m_Mem, m_Mem + 0x200); }
        std::vector<uint32_t> Nodes() const { auto s_All = m_Parts; s_All.insert(s_All.begin(), Index()); return s_All; }
        // The game's own calls: the override, its end, and the plain change of type.
        void GameSets(uint8_t p_Type) const { reinterpret_cast<void (*)(void*, uint8_t)>(Address(0x11C7A60))(m_Mem, p_Type); }
        void GameClears() const { reinterpret_cast<void (*)(void*)>(Address(0x11C7AA0))(m_Mem); }
        void GameChangesPlainType(uint8_t p_Type) const { reinterpret_cast<void (*)(void*, uint8_t)>(Address(0x11C7B30))(m_Mem, p_Type); }
    };

    Model MakeModel(uint8_t p_Type, int p_Parts = 0) {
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
        g_NodePlaces[m.Index()][0] = m.Node();
        for (int i = 0; i < p_Parts; ++i) {
            auto* s_Part = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
            const uint32_t s_Index = g_NextIndex++;
            At<uint32_t>(s_Part, 0x1C) = s_Index;
            g_NodePlaces[s_Index][0] = s_Part;
            AddLink(s_Index, static_cast<int32_t>(m.Index()));
            m.m_Parts.push_back(s_Index);
        }
        return m;
    }

    void Wear(Person& p_Person, uint8_t* p_Model) {
        uint8_t* s_Actor = p_Person.m_Npc.m_Mem;
        At<void*>(s_Actor, 0xC8) = p_Model ? p_Model + 8 : nullptr;
        At<void*>(s_Actor, 0xD0) = p_Model;
    }

    std::vector<Model> g_Models; // of g_People, in the same order

    Person& AddNpc(float p_Side, float p_Distance, uint8_t p_Type, int p_Parts = 3) {
        Person& s_Person = Add(p_Side, p_Distance);
        g_Models.push_back(MakeModel(p_Type, p_Parts));
        Wear(s_Person, g_Models.back().m_Mem);
        return s_Person;
    }

    // What the renderer does after each frame. ForgetMarks: it has seen the changes. Draw: the nodes get the type, the
    // parts that of their model, and a glow it lets through comes up.
    void Draw() {
        for (size_t i = 0; i < g_Models.size(); ++i) {
            const Model& m = g_Models[i];
            for (const uint32_t n : m.Nodes()) static_cast<uint8_t*>(g_NodePlaces[n][0])[0x61] = m.Type();
            m.Node()[0x95] = (m.Type() >= 19 && m.Type() <= 24) || m.Type() == 29 ? 255 : 0;
            const SVector3 s_Foot = g_People[i]->m_Npc.m_World.Trans;
            const float s_Position[3] { s_Foot.x, s_Foot.y, s_Foot.z };
            for (const uint32_t n : m.Nodes()) std::memcpy(PositionOf(n), s_Position, sizeof(s_Position));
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

    // ---- Which parts belong to which model: the renderer's table, read back with the game's own two functions ----

    struct Link { uint32_t m_Next, m_Part; int32_t m_Parent; };
    std::array<uint64_t, c_MostObjects / 64> g_LinkBits;
    std::array<uint64_t, 1> g_LinkGroups;
    std::array<uint32_t, 61> g_LinkBuckets;
    std::array<Link, c_MostObjects> g_Links;

    uint8_t* LinkTable() { return g_Game + c_Manager + 0x4330; }
    uint32_t& LinkCount() { return At<uint32_t>(LinkTable(), 0x20); }

    uint32_t BucketOf(uint32_t p_Part) {
        const auto Step = [](uint32_t h, int8_t b) { return (h ^ static_cast<uint32_t>(static_cast<int32_t>(b))) * 16777619u; };
        uint32_t h = 2166136261u;
        for (const int i : { 0, 8, 16, 24 }) h = Step(h, static_cast<int8_t>(p_Part >> i));
        return h % g_LinkBuckets.size();
    }

    void MakeLinks() {
        g_LinkBuckets.fill(~0u);
        At<void*>(LinkTable(), 0) = g_LinkGroups.data();
        At<void*>(LinkTable(), 8) = g_LinkBits.data();
        LinkCount() = 0;
        At<int32_t>(LinkTable(), 0x24) = -1;
        At<uint32_t>(LinkTable(), 0x28) = static_cast<uint32_t>(g_LinkBuckets.size());
        At<void*>(LinkTable(), 0x30) = g_LinkBuckets.data();
        At<void*>(LinkTable(), 0x38) = g_Links.data();
    }

    void AddLink(uint32_t p_Part, int32_t p_Parent) {
        uint32_t& s_First = g_LinkBuckets[BucketOf(p_Part)];
        g_Links[LinkCount()] = { s_First, p_Part, p_Parent };
        s_First = LinkCount()++;
        g_LinkBits[p_Part / 64] |= 1ull << p_Part % 64;
        g_LinkGroups[p_Part / 128 / 64] |= 1ull << p_Part / 128 % 64;
    }
    void HideLink(uint32_t p_Part) { g_LinkBits[p_Part / 64] &= ~(1ull << p_Part % 64); }

    // -1: none.
    int32_t GameFindsParent(uint32_t p_Index) {
        if (!reinterpret_cast<bool (*)(void*, uint32_t)>(Address(0xE32060))(LinkTable(), p_Index)) return -1;
        return *reinterpret_cast<int32_t* (*)(void*, const uint32_t*)>(Address(0x58E770))(LinkTable() + 0x20, &p_Index);
    }

    // ---- The mod ----

    constexpr int c_Key = VK_F2;

    int g_Allocations = 0;
    decltype(&HeapAlloc) g_RealHeapAlloc = &HeapAlloc;
    LPVOID WINAPI CountedHeapAlloc(HANDLE p_Heap, DWORD p_Flags, SIZE_T p_Size) { ++g_Allocations; return g_RealHeapAlloc(p_Heap, p_Flags, p_Size); }

    std::vector<std::string> g_Log;
    struct LogSink : spdlog::sinks::base_sink<spdlog::details::null_mutex> {
        void sink_it_(const spdlog::details::log_msg& p_Message) override { g_Log.emplace_back(p_Message.payload.data(), p_Message.payload.size()); }
        void flush_() override {}
    };
    bool IsLogged(const char* p_Text) {
        return std::any_of(g_Log.begin(), g_Log.end(), [&](const std::string& s) { return s.find(p_Text) != std::string::npos; });
    }

    // What the menu writes, as far as it measures it: notes and most labels.
    std::vector<std::string> g_MenuTexts;
    ImVec2 RecordText(const char* p_Text, const char* p_End, bool p_HideAfterHashes, float p_Wrap) {
        g_MenuTexts.emplace_back(p_Text, p_End ? p_End : p_Text + std::strlen(p_Text));
        return ImGui::CalcTextSize(p_Text, p_End, p_HideAfterHashes, p_Wrap);
    }

    IPluginInterface* GetPlugin() { return reinterpret_cast<GetPluginInterface_t>(GetProcAddress(GetModuleHandleA("AimAssist.dll"), "GetPluginInterface"))(); }

    bool StartMod_() {
        (*GetLoggers().Loggers)->sinks().push_back(std::make_shared<LogSink>());
        HMODULE s_Mod = LoadLibraryA("AimAssist.dll");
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
        Expect(Redirect(s_Mod, "?CalcTextSize@ImGui@@YA?AUImVec2@@PEBD0_NM@Z", &RecordText) == 1, "and the menu's texts are read");
        return true;
    }

    void LoadMod() {
        g_Recorder = GetPlugin();
        g_Mod = static_cast<AimAssist*>(g_Recorder);
        g_Recorder->Init();
        g_Recorder->OnEngineInitialized();
    }

    void UnloadMod() {
        Hooks::ZInputAction_Analog->RemoveDetoursWithContext(g_Recorder); // the SDK does this first
        Hooks::ZEntitySceneContext_ClearScene->RemoveDetoursWithContext(g_Recorder);
        Hooks::ZHM5WeaponRecoilController_RecoilWeapon->RemoveDetoursWithContext(g_Recorder);
        delete g_Recorder;
        g_Recorder = g_Mod = nullptr;
    }

    // The recorder's version clears the whole list. AimAssist has several updates, and each has to take its own out.
    void RemoveOne(ZUpdateEventContainer*, const FrameDelegate& p_Delegate, int, EUpdateMode p_Mode) {
        g_Removed += static_cast<int>(std::erase_if(g_Updates[p_Mode], [&](const FrameDelegate& d) { return d.m_mfp == p_Delegate.m_mfp && d.pInst == p_Delegate.pInst; }));
    }
    size_t CountUpdates() {
        size_t s_Count = 0;
        for (const auto& [s_Mode, s_List] : g_Updates) s_Count += s_List.size();
        return s_Count;
    }

    // As after a new start of the game.
    void StartAgain() {
        g_Updates.clear();
        g_Recorder->OnEngineInitialized();
    }

    void Wait(double p_Seconds) { Run(static_cast<int>(p_Seconds * 60.) + 1); }
    size_t CountOn() { return std::count_if(g_Models.begin(), g_Models.end(), [](const Model& m) { return m.IsOn(); }); }
    bool IsMarked(size_t p_Npc) { return g_Models[p_Npc].IsOn() && g_Models[p_Npc].Type() == 24; }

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

    // On, and off again. Each test starts and ends with chams off.
    void On() { Press(c_Key); }
    void Off() { Press(c_Key); }

    // ---- The menu ----

    bool MenuShows(const char* p_Text) {
        g_MenuTexts.clear();
        MenuFrame();
        return std::any_of(g_MenuTexts.begin(), g_MenuTexts.end(), [&](const std::string& s) { return s.find(p_Text) != std::string::npos; });
    }
    void OpenMenu() {
        MenuFrame(30);
        Use(ImHashStr("Visuals", 0, Root()));
        MenuFrame(5);
    }
    void CloseMenu() { g_Mod->OnDrawUI(false); }
    void ClickChams() { Use(ImHashStr("Chams", 0, Page())); }
    bool IsTicked() { return g_Mod->m_Chams.m_IsWanted; }

    // ---- The renderer's drawing of glows ----

    // One thing with a glow, as the view's lists have it.
    struct Shape { uint64_t m_Other; int32_t m_Node; uint32_t m_Rest; bool operator==(const Shape&) const = default; };
    using Shapes = std::vector<Shape>;

    // The things that share a mark, and with it a colour.
    struct Group { const uint8_t* m_Node; uint8_t m_Type; int m_Order; float m_Distance; };

    struct Drawing {
        bool m_IsGames;
        float m_Instinct;
        bool m_HasOtherArguments;
        Shapes m_Near, m_Far, m_Instincts, m_Players;
        std::vector<Group> m_Groups; // that got marks
        int m_Marks = 0;
        std::vector<std::pair<int32_t, uint8_t>> m_Painted; // node, and the type whose colour it gets
    };

    constexpr uintptr_t c_Draw = 0x133FF40;
    constexpr size_t c_MostMarks = 63, c_MostGroups = 64, c_MostInDrawing = 1024;
    alignas(16) std::array<uint8_t, 0x150> g_Lists;
    alignas(16) std::array<uint8_t, 0x700> g_View;
    Shapes g_Near, g_Far, g_Instincts;
    std::vector<Drawing> g_Drawings;
    void (*g_DuringOurs)() = nullptr;
    size_t g_ThrowIn = 0; // the number of the drawing, 0: none
    int g_Seventh, g_Target, g_Depth, g_Eleventh, g_DepthTexture;

    using Draw_t = void (*)(uint32_t, uint32_t, float, uint8_t, void*, const void*, void*, const void*, int32_t, void*, void*, void*);

    void PutList(size_t p_Offset, Shapes& p_Shapes) {
        At<Shape*>(g_Lists.data(), p_Offset) = p_Shapes.data();
        At<Shape*>(g_Lists.data(), p_Offset + 8) = p_Shapes.data() + p_Shapes.size();
        At<uint64_t>(g_Lists.data(), p_Offset + 16) = reinterpret_cast<uint64_t>(p_Shapes.data() + p_Shapes.size());
    }
    Shapes ReadList(const void* p_Lists, size_t p_Offset) {
        auto* s_List = static_cast<uint8_t*>(const_cast<void*>(p_Lists)) + p_Offset;
        const uint64_t s_Capacity = At<uint64_t>(s_List, 16);
        if (s_Capacity >> 62 & 1) return Shapes(reinterpret_cast<Shape*>(s_List), reinterpret_cast<Shape*>(s_List) + (s_Capacity & 0xFF));
        return Shapes(At<Shape*>(s_List, 0), At<Shape*>(s_List, 8));
    }
    uint8_t* NodeAt(int32_t p_Node) { return static_cast<uint8_t*>(g_NodePlaces[p_Node][0]); }
    uint8_t& NodeType(int32_t p_Node) { return NodeAt(p_Node)[0x61]; }

    // The drawing's own tables: which types go first, take two marks, and show without Instinct.
    int OrderOf(uint8_t p_Type) {
        const uint8_t* s_Code = g_Game + At<uint32_t>(g_Game, 0x13425A8 + p_Type * 4); // mov r8d, <number>, or a register that is 0
        return s_Code[0] == 0x41 && s_Code[1] == 0xB8 ? *reinterpret_cast<const int32_t*>(s_Code + 2) : 0;
    }
    bool HasTwoMarks(uint8_t p_Type) { return At<uint32_t>(g_Game, 0x134264C + g_Game[0x1342654 + p_Type] * 4) == 0x1340B8A; }
    bool NeedsInstinct(uint8_t p_Type) { return At<uint32_t>(g_Game, 0x1342580 + g_Game[0x1342588 + p_Type] * 4) == 0x13408D8; }
    float FarOf(uint8_t p_Type) { return p_Type == 23 || p_Type == 24 || p_Type == 29 ? LookAt_(p_Type == 23 ? c_Look23 : p_Type == 24 ? c_Look24 : c_Look29).m_Far : 200.f; }

    // Who gets a mark and what is drawn with it, step by step as the game's function does it (0x1340540 to 0x1340BC0).
    void GiveMarks(Drawing& d) {
        const auto IsIn = [&](uint8_t p_Type) { return d.m_Instinct != 0.f || !NeedsInstinct(p_Type); };
        const float* c = reinterpret_cast<const float*>(g_View.data() + 0x5F0);
        std::vector<Group> s_Groups;
        for (const Shapes* s_List : { &d.m_Near, &d.m_Far }) {
            for (size_t i = 0; i < s_List->size(); ++i) {
                if (GameFindsParent(static_cast<uint32_t>(i)) != -1) continue; // its number in the list, not its node: the game's own slip
                const int32_t s_Index = (*s_List)[i].m_Node;
                const uint8_t* s_Node = NodeAt(s_Index);
                const uint8_t s_Type = s_Node[0x61];
                if (!IsIn(s_Type) || std::any_of(s_Groups.begin(), s_Groups.end(), [&](const Group& g) { return g.m_Node == s_Node; })) continue;
                const float* p = PositionOf(s_Index);
                const Group g { s_Node, s_Type, OrderOf(s_Type), std::hypot(p[0] - c[0], p[1] - c[1], p[2] - c[2]) };
                if (g.m_Distance >= FarOf(s_Type)) continue;
                const auto s_Place = std::find_if(s_Groups.begin(), s_Groups.end(), [&](const Group& o) { return g.m_Order < o.m_Order || (g.m_Order == o.m_Order && g.m_Distance < o.m_Distance); });
                s_Groups.insert(s_Place, g);
                if (s_Groups.size() > c_MostGroups) s_Groups.pop_back();
            }
        }
        size_t s_Left = c_MostMarks, s_Count = 0;
        for (const Group& g : s_Groups) {
            const size_t s_Needed = HasTwoMarks(g.m_Type) ? 2 : 1;
            if (s_Needed <= s_Left) { s_Left -= s_Needed; ++s_Count; }
        }
        s_Groups.resize(s_Count);
        for (const Group& g : s_Groups) d.m_Marks += HasTwoMarks(g.m_Type) ? 2 : 1;

        size_t s_Items = 0;
        for (const Shapes* s_List : { &d.m_Near, &d.m_Far }) {
            for (const Shape& s : *s_List) {
                if (s_Items == c_MostInDrawing || !IsIn(NodeType(s.m_Node))) continue;
                const uint8_t* s_Owner = NodeAt(s.m_Node);
                const int32_t s_Parent = GameFindsParent(At<uint32_t>(const_cast<uint8_t*>(s_Owner), 0x1C));
                if (s_Parent >= 0 && NodeAt(s_Parent) && NodeAt(s_Parent)[0x28] <= 1) s_Owner = NodeAt(s_Parent);
                for (const Group& g : s_Groups) if (g.m_Node == s_Owner) { d.m_Painted.emplace_back(s.m_Node, g.m_Type); ++s_Items; }
            }
        }
        d.m_Groups = s_Groups;
    }

    // In the place of the game's function: notes what it is given and what the game would draw. Its lists can be broken when
    // the game's come from a test of that.
    bool g_AreListsBroken = false, g_IsWithoutMarks = false;
    void FakeDraw(uint32_t p_Width, uint32_t p_Height, float p_Instinct, uint8_t p_HasFar, void* p_View, const void* p_Lists, void* p_7, const void* p_Target,
        int32_t p_9, void* p_Depth, void* p_11, void* p_DepthTexture) {
        Drawing d { p_Lists == g_Lists.data(), p_Instinct };
        d.m_HasOtherArguments = p_Width == 1920 && p_Height == 1080 && p_HasFar == 1 && p_View == g_View.data() && p_7 == &g_Seventh && p_Target == &g_Target &&
            p_9 == 1 && p_Depth == &g_Depth && p_11 == &g_Eleventh && p_DepthTexture == &g_DepthTexture;
        if (!(d.m_IsGames && g_AreListsBroken)) {
            d.m_Near = ReadList(p_Lists, 0xC0);
            d.m_Far = ReadList(p_Lists, 0xD8);
            d.m_Instincts = ReadList(p_Lists, 0xF0);
            d.m_Players = ReadList(p_Lists, 0x138);
            if (!g_IsWithoutMarks) GiveMarks(d);
        }
        g_Drawings.push_back(d);
        if (!d.m_IsGames && g_DuringOurs) g_DuringOurs();
        if (g_Drawings.size() == g_ThrowIn) RaiseException(0xE0000001, 0, 0, nullptr);
    }

    // The hook takes the first instruction, the rest of the function is ours.
    void ReplaceDraw() {
        const uint8_t s_Jump[] { 0xFF, 0x25, 0, 0, 0, 0 };
        std::memcpy(g_Game + c_Draw + 5, s_Jump, sizeof(s_Jump));
        At<void*>(g_Game, c_Draw + 5 + sizeof(s_Jump)) = reinterpret_cast<void*>(&FakeDraw);
    }

    constexpr uint8_t c_EntryBytes[] { 0x44, 0x88, 0x4C, 0x24, 0x20 };
    bool IsHooked() { return std::memcmp(g_Game + c_Draw, c_EntryBytes, 5) != 0; }

    void CallDraw() {
        g_Drawings.clear();
        reinterpret_cast<Draw_t>(Address(c_Draw))(1920, 1080, 0.75f, 1, g_View.data(), g_Lists.data(), &g_Seventh, &g_Target, 1, &g_Depth, &g_Eleventh, &g_DepthTexture);
    }

    // False when the drawing throws.
    bool TryDraw() {
        __try { CallDraw(); return true; }
        __except (GetExceptionCode() == 0xE0000001 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return false; }
    }

    // One picture: every NPC is in the near list, some with a part before the model, and with them two glows of the game's own.
    Model g_Own[2];
    SVector3 g_ViewFrom = c_CameraPosition;
    void PutPicture() {
        static Shape s_Player { 1, 7, 2 };
        Draw();
        g_Near.clear();
        for (const Model& m : g_Models) {
            auto s_Nodes = m.Nodes();
            if (m.Index() % 2) std::reverse(s_Nodes.begin(), s_Nodes.end());
            for (const uint32_t n : s_Nodes) g_Near.push_back({ 0x1111111111111111ull * (n % 7), static_cast<int32_t>(n), n * 3 });
        }
        for (int i = 0; i < 2; ++i) {
            if (!g_Own[i].m_Mem) g_Own[i] = MakeModel(i ? 29 : 28);
            g_Own[i].Node()[0x61] = i ? 29 : 28;
            PositionOf(g_Own[i].Index())[0] = 90.f; // far away, so they are the last to get a mark
            g_Near.insert(g_Near.begin() + i * 3, { 5, static_cast<int32_t>(g_Own[i].Index()), 9 });
        }
        g_Instincts = { { 6, 7, 6 } };
        PutList(0xC0, g_Near);
        PutList(0xD8, g_Far);
        PutList(0xF0, g_Instincts);
        At<Shape>(g_Lists.data(), 0x138) = s_Player;
        At<uint64_t>(g_Lists.data(), 0x148) = 1ull << 62 | 1; // in place
        const float s_Camera[3] { g_ViewFrom.x, g_ViewFrom.y, g_ViewFrom.z };
        std::memcpy(g_View.data() + 0x5F0, s_Camera, sizeof(s_Camera));
    }
    void DrawPicture() { PutPicture(); CallDraw(); }

    // The types whose colours end up on a node, one over the other. p_IsOurs: in our drawings, or in the game's own.
    std::vector<uint8_t> ColorsOf(uint32_t p_Node, bool p_IsOurs) {
        std::vector<uint8_t> s_Types;
        for (const Drawing& d : g_Drawings) {
            for (const auto& [n, t] : d.m_Painted) if (d.m_IsGames != p_IsOurs && n == static_cast<int32_t>(p_Node)) s_Types.push_back(t);
        }
        return s_Types;
    }
    // Red over the whole body, then green over the whole body, and nothing from the game.
    bool IsSplit(size_t p_Npc) {
        for (const uint32_t n : g_Models[p_Npc].Nodes()) if (ColorsOf(n, true) != std::vector<uint8_t> { 24, 29 } || !ColorsOf(n, false).empty()) return false;
        return true;
    }
    bool IsBare(size_t p_Npc) {
        for (const uint32_t n : g_Models[p_Npc].Nodes()) if (!ColorsOf(n, true).empty() || !ColorsOf(n, false).empty()) return false;
        return true;
    }
    size_t CountSplit() { size_t c = 0; for (size_t i = 0; i < g_Models.size(); ++i) c += IsSplit(i); return c; }
    bool HasRoom() { return std::all_of(g_Drawings.begin(), g_Drawings.end(), [](const Drawing& d) { return d.m_IsGames || (d.m_Marks <= 63 && d.m_Near.size() <= c_MostInDrawing); }); }
    bool AreOwnDrawn() { return ColorsOf(g_Own[0].Index(), false) == std::vector<uint8_t> { 28 } && ColorsOf(g_Own[1].Index(), false) == std::vector<uint8_t> { 29 } &&
        ColorsOf(g_Own[0].Index(), true).empty() && ColorsOf(g_Own[1].Index(), true).empty(); }

    bool AreNodesBack() {
        return NodeType(g_Own[0].Index()) == 28 && NodeType(g_Own[1].Index()) == 29 && std::all_of(g_Models.begin(), g_Models.end(), [](const Model& m) {
            const auto s_Nodes = m.Nodes();
            return std::all_of(s_Nodes.begin(), s_Nodes.end(), [&](uint32_t n) { return NodeType(n) == m.Type(); });
        });
    }

    bool IsColor(const float* c, float r, float g, float b, float a) { return c[0] == r && c[1] == g && c[2] == b && c[3] == a; }

    // ---- The tests ----

    void TestOffUntilKey() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        g_CameraCalls = 0;
        Run(60);
        g_IsInFront = false;
        Press(c_Key);
        g_IsInFront = true;
        Expect(g_CameraCalls == 0 && g_Texts.empty(), "off until the key: nothing read, no sign, no key from another window");
        for (const int s_Old : { VK_SUBTRACT, VK_DELETE }) Press(s_Old);
        Expect(g_CameraCalls == 0 && g_Texts.empty(), "the keys of the old tests do nothing");
        Expect(CopyModels() == s_Models && CopySettings() == s_Settings && !IsHooked(), "and not a byte changed");
    }

    void TestEveryone() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        ForgetMarks();
        LookAt(0.f);
        Press(c_Key);
        Expect(IsMarked(0) && IsMarked(1) && IsMarked(2) && IsHooked(), "one key: the NPCs get type 24, in the open or behind a wall, and the drawing is hooked");
        Expect(!g_Models[3].IsOn() && !g_Models[4].IsOn() && CountOn() == 23, "a dead one and one at 120 m are left alone, everybody else is marked");
        Expect(g_Models[0].Below() == 5 && IsMarkedChanged(g_Models[0].Index()), "the game keeps the old type and told the renderer");
        Expect(OnlyDiffer(s_Models[0], g_Models[0].Copy(), { c_ChangedFlag, c_DirtyFlags, { 0x158, 0x15A }, { 0x161, 0x162 } }), "no other byte of the model changed");

        const Look s_Red = LookAt_(c_Look24), s_Green = LookAt_(c_Look29), s_Silent = LookAt_(c_Look23);
        Expect(IsColor(s_Red.m_Color, 1, 0, 0, 1) && IsColor(s_Red.m_Outline, 1, 0, 0, 1), "type 24 is red, body and edge");
        Expect(IsColor(s_Green.m_Color, 0, 1, 0, 1) && IsColor(s_Green.m_Outline, 0, 1, 0, 1), "type 29 is green, body and edge");
        bool s_IsSame = true;
        for (const Look& l : { s_Red, s_Green }) s_IsSame = s_IsSame && l.m_Near == 150.f && l.m_Far == 200.f && l.m_Speed == 255 && l.m_Width == 1.25f && l.m_Vignette[0] == 0.6f && l.m_Vignette[1] == 0.8f;
        Expect(s_IsSame, "both reach over the range, come up at once, and have the width of the target's glow");
        Expect(IsColor(s_Silent.m_Color, 0, 0, 0, 0) && IsColor(s_Silent.m_Outline, 0, 0, 0, 0) && s_Silent.m_Near == 0.f && s_Silent.m_Far == 0.f, "type 23 has no colour and reaches nowhere, so it takes no mark");
        Expect(OnlyDiffer(s_Settings, CopySettings(), { c_DirtyFlags, { c_Look23, c_Look24 + 0x38 }, { c_Look29, c_Look29 + 0x38 } }) && IsMarkedChanged(c_SettingsIndex), "no other setting changed, and the renderer was told");

        Expect(g_Texts.size() == 1 && Shows("Chams on"), "the sign says so, in one line, and nobody wears a label");
        Expect(IsLogged("NPCs: 23 in range, 23 marked, 0 refused"), "the log has the numbers");
        Wait(5.);
        Expect(g_Texts.empty() && CountOn() == 23, "after that there is no text on the screen");

        ForgetMarks();
        Run(300);
        const bool s_IsQuiet = std::all_of(g_ChangedObjects.begin(), g_ChangedObjects.end(), [](uint64_t b) { return b == 0; });
        Expect(s_IsQuiet, "while nobody's state changes, the game isn't called");

        AddNpc(-60.f, 14.f, 3);
        Run(1);
        Expect(IsMarked(g_Models.size() - 1), "an NPC that appears later is marked in the next update");

        Press(VK_ADD);
        Expect(CountOn() == 0 && AreModelsBack(s_Models) && g_Models.back().Type() == 3 && !IsHooked(), "the other key switches off: every NPC as before, the hook is out");
        Expect(AreSettingsBack(s_Settings), "and the settings, byte for byte");
        Expect(IsMarkedChanged(g_Models[0].Index()) && IsMarkedChanged(c_SettingsIndex), "the renderer is told");
        Expect(Shows("Chams off") && IsLogged("nothing of ours is left on an NPC"), "the sign and the log say so");
        g_Ticks += g_TicksPerSecond * 5;
        g_CameraCalls = 0;
        Run(30);
        Expect(g_Texts.empty() && g_CameraCalls == 0, "after that nothing is read");
    }

    void TestLinksAreReal() {
        bool s_IsSame = true;
        for (const Model& m : g_Models) for (const uint32_t n : m.m_Parts) s_IsSame = s_IsSame && GameFindsParent(n) == static_cast<int32_t>(m.Index());
        Expect(s_IsSame && GameFindsParent(g_Models[0].Index()) == -1, "the made-up table of parts is one that the game's own code can read");
        Expect(OrderOf(8) == 0 && OrderOf(24) == 1 && OrderOf(29) == 5 && HasTwoMarks(29) && !HasTwoMarks(24) && !HasTwoMarks(23) && NeedsInstinct(8) && !NeedsInstinct(23), "and the drawing's own tables are");
    }

    void TestSplit() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        DrawPicture();
        Expect(g_Drawings.size() == 1 && AreOwnDrawn(), "chams off: one drawing, the game's");
        On();
        DrawPicture();
        const auto s_Lists = g_Lists;
        const auto s_Near = g_Near;
        Expect(CountOn() == 24 && CountSplit() == 24, "all 24 NPCs are red and over that green, with all their parts");
        Expect(ColorsOf(g_Models[3].Index(), true).empty() && ColorsOf(g_Models[4].Index(), true).empty(), "the dead one and the one too far away aren't in it");
        Expect(g_Drawings.size() == 3 && HasRoom() && g_Drawings[1].m_Marks == 24 && g_Drawings[2].m_Marks == 48, "in two drawings: one mark for an NPC in red, two in green, none for its parts");
        const Drawing &a = g_Drawings[0], &b = g_Drawings[1], &c = g_Drawings[2];
        Expect(a.m_IsGames && a.m_Instinct == 0.75f && a.m_HasOtherArguments && a.m_Near == g_Near && a.m_Instincts == g_Instincts, "first the game's own drawing, with nothing changed");
        Expect(AreOwnDrawn(), "with the game's own glows in it, and none of our NPCs");
        Expect(!b.m_IsGames && !c.m_IsGames && b.m_Near.size() == 24 * 4 && b.m_Far.empty() && b.m_Instincts.empty() && c.m_Near == b.m_Near, "then ours: only the marked NPCs");
        Expect(std::all_of(b.m_Near.begin(), b.m_Near.end(), [&](const Shape& s) { return std::find(s_Near.begin(), s_Near.end(), s) != s_Near.end(); }), "each item is the game's, unchanged");
        Expect(b.m_Instinct == 0.f && b.m_HasOtherArguments && c.m_HasOtherArguments && b.m_Players == a.m_Players && b.m_Players.size() == 1, "without Instinct, the other arguments are the same");
        Expect(AreNodesBack() && g_Lists == s_Lists && g_Near == s_Near, "after it every type is back, and the game's lists were never written");

        g_Allocations = 0;
        for (int i = 0; i < 100; ++i) CallDraw();
        Expect(g_Allocations == 0, "no memory is allocated for it");

        // The far list, and a list that is kept in place.
        g_Far = { { 3, static_cast<int32_t>(g_Models[2].Index()), 4 } };
        DrawPicture();
        Expect(g_Drawings.size() == 3 && g_Drawings[1].m_Near.size() == 97 && std::count(g_Drawings[1].m_Near.begin(), g_Drawings[1].m_Near.end(), g_Far[0]) == 1 && g_Drawings[1].m_Far.empty() && g_Drawings[1].m_Marks == 24 && AreNodesBack(), "the far list is in it too, an NPC in both takes one mark");
        At<Shape>(g_Lists.data(), 0xD8) = g_Far[0];
        At<uint64_t>(g_Lists.data(), 0xE8) = 1ull << 62 | 1;
        CallDraw();
        Expect(g_Drawings.size() == 3 && g_Drawings[1].m_Near.size() == 97 && AreNodesBack(), "and with the list in its other form");
        g_Far.clear();

        // The table of parts can say no, or name a node that takes no parts.
        const uint32_t s_Part = g_Models[0].m_Parts[0];
        HideLink(s_Part);
        DrawPicture();
        Expect(IsSplit(0) && g_Drawings[1].m_Marks == 25, "a part that belongs to nobody gets its own marks");
        g_LinkBits[s_Part / 64] |= 1ull << s_Part % 64;
        g_Models[0].Node()[0x28] = 2;
        DrawPicture();
        Expect(IsSplit(0) && g_Drawings[1].m_Marks == 27, "and so do the parts of a model that is of a kind without");
        g_Models[0].Node()[0x28] = 0;

        // The model itself isn't in the view's lists: the game draws no parts then.
        PutPicture();
        std::erase_if(g_Near, [](const Shape& s) { return s.m_Node == static_cast<int32_t>(g_Models[0].Index()); });
        PutList(0xC0, g_Near);
        g_Ticks += g_TicksPerSecond * 3;
        g_Log.clear();
        CallDraw();
        Run(1);
        Expect(IsBare(0) && IsSplit(1) && IsLogged("(3 loose)") && AreNodesBack(), "parts without their model aren't drawn, and the log counts them");
        Off();
        Expect(!IsHooked() && AreModelsBack(s_Models) && AreSettingsBack(s_Settings), "off: every NPC and all colours as before, the hook is out");
    }

    // The game gives no mark to the item whose number in the list is, by chance, the index of a part.
    void TestUnluckyNumbers() {
        On();
        for (uint32_t i = 0; i < 50; i += 1 + i % 3) AddLink(i, static_cast<int32_t>(g_Own[0].Index()));
        DrawPicture();
        Expect(CountSplit() == 24 && HasRoom(), "every NPC is drawn, whatever numbers the game leaves out");
        for (uint32_t i = 0; i < 50; ++i) HideLink(i);
        Off();
    }

    void TestThrow() {
        On();
        for (const size_t s_Number : { 1, 2, 3 }) {
            PutPicture();
            g_ThrowIn = s_Number;
            const bool s_IsThrough = TryDraw();
            g_ThrowIn = 0;
            const bool s_AreBack = AreNodesBack();
            DrawPicture();
            Expect(!s_IsThrough && s_AreBack && CountSplit() == 24 && AreNodesBack(), "a drawing that throws: the types are put back, and the next picture is split again");
        }
        Off();
    }

    void TestMeanwhile() {
        On();
        g_DuringOurs = [] { NodeType(g_Models[0].Index()) = 5; };
        DrawPicture();
        Expect(NodeType(g_Models[0].Index()) == 5 && NodeType(g_Models[1].Index()) == 24, "a type that the game changes meanwhile isn't written over");
        g_DuringOurs = [] { g_DuringOurs = nullptr; const auto d = g_Drawings; CallDraw(); const size_t s_Count = g_Drawings.size(); g_Drawings = d; g_Drawings.resize(d.size() + s_Count); };
        DrawPicture();
        Expect(g_Drawings.size() == 4 && AreNodesBack(), "a drawing within ours is only passed on");

        // A node that can be read and not written.
        DWORD s_Access;
        uint8_t* s_Part = NodeAt(g_Models[1].m_Parts[0]);
        PutPicture();
        VirtualProtect(s_Part, 0x1000, PAGE_READONLY, &s_Access);
        const bool s_IsThrough = TryDraw();
        VirtualProtect(s_Part, 0x1000, PAGE_READWRITE, &s_Access);
        Expect(s_IsThrough && IsSplit(0) && IsSplit(2) && AreNodesBack(), "a type that can't be written is no crash, the others go on");
        Off();
    }

    void TestBrokenLists() {
        On();
        // The game's drawing goes on, ours is left out.
        const auto IsLeftOut = [](const char* p_What) {
            g_AreListsBroken = true;
            CallDraw();
            g_AreListsBroken = false;
            Expect(g_Drawings.size() == 1 && g_Drawings[0].m_IsGames && AreNodesBack(), p_What);
        };
        const auto IsInLog = [](const char* p_Text, const char* p_What) {
            g_Log.clear();
            g_Ticks += g_TicksPerSecond * 3;
            Run(1);
            Expect(IsLogged(p_Text), p_What);
        };
        PutPicture();
        At<uint64_t>(g_Lists.data(), 0xC0) = 0x10;
        At<uint64_t>(g_Lists.data(), 0xC8) = 0x10 + 5 * 16;
        IsLeftOut("a list that can't be read: only the game's drawing");
        IsInLog("a list's items can't be read", "and the log says so");
        Expect(Shows("Chams: a list's items can't be read"), "and the sign, for as long as it lasts");
        At<uint64_t>(g_Lists.data(), 0xC8) = 0x7FFF00000000;
        IsLeftOut("a list without an end");
        At<uint64_t>(g_Lists.data(), 0xC8) = 0;
        IsLeftOut("a list that ends before it begins");
        g_Near.assign(5000, { 0, static_cast<int32_t>(g_Models[1].Index()), 0 });
        PutList(0xC0, g_Near);
        IsLeftOut("a list that is too long to be one");
        g_Near.resize(4000);
        PutList(0xC0, g_Near);
        g_Far.assign(200, { 0, static_cast<int32_t>(g_Models[1].Index()), 0 });
        PutList(0xD8, g_Far);
        IsLeftOut("more shapes than there is room for");
        IsInLog("too many shapes", "and the log says that too");
        g_Far.clear();
        PutList(0xD8, g_Far);
        g_Near = { { 0, -1, 0 }, { 0, 4000, 0 } };
        PutList(0xC0, g_Near);
        IsLeftOut("things without a node");
        PutPicture();
        for (const uintptr_t s_Pointer : { c_NodeTable, c_ManagerPointer }) {
            const auto s_Table = At<void*>(g_Game, s_Pointer);
            At<void*>(g_Game, s_Pointer) = nullptr;
            IsLeftOut("one of the renderer's tables is missing");
            At<void*>(g_Game, s_Pointer) = s_Table;
        }
        // The table of parts. The game's own code would hang or crash on these, so the marks aren't worked out.
        g_IsWithoutMarks = true;
        const auto GoesOn = [](const char* p_What) {
            CallDraw();
            Expect(g_Drawings.size() >= 3 && g_Drawings[1].m_Near.size() == 62 && AreNodesBack(), p_What);
        };
        const auto s_Table = At<std::array<uint8_t, 0x40>>(LinkTable(), 0);
        At<uint32_t>(LinkTable(), 0x28) = 0;
        GoesOn("a table of parts without buckets: every shape counts as an NPC of its own");
        At<std::array<uint8_t, 0x40>>(LinkTable(), 0) = s_Table;
        for (const size_t s_Offset : { 0, 8, 0x30, 0x38 }) {
            At<uintptr_t>(LinkTable(), s_Offset) = 0x10;
            GoesOn("or with a pointer that can't be read");
            At<std::array<uint8_t, 0x40>>(LinkTable(), 0) = s_Table;
        }
        for (uint32_t i = 0; i < LinkCount(); ++i) g_Links[i] = { i, ~0u, 0 };
        GoesOn("or with chains that go round");
        g_IsWithoutMarks = false;
        MakeLinks();
        g_LinkBits = {};
        g_LinkGroups = {};
        for (const Model& m : g_Models) for (const uint32_t n : m.m_Parts) AddLink(n, static_cast<int32_t>(m.Index()));
        DrawPicture();
        Run(1);
        Expect(CountSplit() == 24 && !Shows("Chams:"), "and with everything right again the NPCs are split again, and the warning goes");
        Off();
    }

    void TestOtherHooks() {
        uint8_t* s_Entry = g_Game + c_Draw;
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        s_Entry[0] = 0xE9;
        Press(c_Key);
        Expect(s_Entry[0] == 0xE9 && Shows("Chams stay off: something else has hooked the glow drawing") && AreModelsBack(s_Models) && AreSettingsBack(s_Settings), "somebody else's hook is left alone, chams stay off");
        s_Entry[0] = c_EntryBytes[0];

        // One that is put over ours: a jump to where ours went, so that it still works.
        On();
        s_Entry[4] ^= 1;
        const uint8_t s_Theirs = s_Entry[4];
        Off();
        Expect(s_Entry[4] == s_Theirs, "a hook over ours isn't taken out with it");
        s_Entry[4] ^= 1;
        DrawPicture();
        Expect(g_Drawings.size() == 1, "ours then only passes the call on");
        On();
        DrawPicture();
        Expect(CountSplit() == 24, "and is used again by the next switch on");
        Off();
        Expect(!IsHooked(), "and taken out after it");
    }

    void TestLog() {
        const float s_Shift[2] { 0.001f, -0.002f };
        std::memcpy(g_View.data() + 0x360, s_Shift, sizeof(s_Shift));
        At<int32_t>(g_Game, 0x3166978) = 2;
        At<int32_t>(g_Game, 0x3166C2C) = 0;
        At<std::array<uint32_t, 2>>(g_Game, 0x3C2BD24) = { 960, 540 };
        LookAt(0.f);
        On();
        DrawPicture();
        g_Log.clear();
        g_Ticks += g_TicksPerSecond * 3;
        Run(1);
        Expect(IsLogged("drawing: 24 NPCs in view, 24 split, 96 shapes (0 loose) in 2 drawings"), "the log has what was drawn");
        Expect(IsLogged("picture 1920 x 1080, depth 960 x 540 before upscaling, upscaler 2 (0), shifted up to 0.96 x 1.08 pixels"), "and what the green is cut with");
        Expect(IsLogged("at the crosshair: 1000, 8 m, marked, ok. Renderer: has it, type 24, fade 255, hidden false"), "and what the renderer keeps for the NPC at the crosshair");
        At<uint32_t>(g_Models[0].Node(), 0x10) = 0x1000000;
        g_Models[0].Node()[0x95] = 0;
        g_Log.clear();
        g_Ticks += g_TicksPerSecond * 3;
        Run(1);
        Expect(IsLogged("Renderer: has it, type 24, fade 0, hidden true") && IsLogged("24 marked, 0 refused, 23 up in the renderer"), "also when the game hides the model");
        At<uint32_t>(g_Models[0].Node(), 0x10) = 0;
        At<void*>(g_Models[0].m_Mem, 0xB8) = nullptr;
        At<void*>(g_Models[2].m_Mem, 0xB8) = reinterpret_cast<void*>(0x10);
        g_Log.clear();
        g_Ticks += g_TicksPerSecond * 3;
        Run(1);
        Expect(IsLogged("Renderer: nothing") && IsLogged("22 up in the renderer"), "a node that is missing or can't be read says nothing");
        for (const size_t i : { 0, 2 }) At<void*>(g_Models[i].m_Mem, 0xB8) = g_Models[i].Node();

        g_Ticks += g_TicksPerSecond * 3;
        Run(2); // the lines in the log
        g_Allocations = 0;
        Run(60);
        Expect(g_Allocations == 0, "no memory is allocated in an update or for the sign");
        Off();
    }

    void TestCrowd() {
        const size_t s_First = g_Models.size();
        const auto s_Before = CopyModels();
        for (int i = 0; i < 70; ++i) AddNpc(2.f * i, 20.f + i, 1, 8); // 20 to 89 m
        On();
        Expect(CountOn() == 94, "with 94 in range, all 94 are marked");
        DrawPicture();
        Expect(CountSplit() == 62 && HasRoom() && AreNodesBack(), "62 are drawn in both colours, with no more marks than there are");
        bool s_IsNearest = true;
        for (int i = 0; i < 70; ++i) s_IsNearest = s_IsNearest && (i < 38 ? IsSplit(s_First + i) : IsBare(s_First + i));
        Expect(s_IsNearest, "the nearest ones. The others have neither colour, not red alone");
        Expect(g_Drawings.size() == 4 && g_Drawings[1].m_Marks == 62 && g_Drawings[2].m_Marks == 62 && g_Drawings[3].m_Marks == 62, "in three drawings, one red and two green");
        Expect(AreOwnDrawn(), "and the game's own glows still get their marks");
        g_Allocations = 0;
        for (int i = 0; i < 100; ++i) CallDraw();
        Expect(g_Allocations == 0, "no memory is allocated for a crowd either");

        g_ViewFrom = g_People[s_First + 69]->m_Npc.m_World.Trans;
        DrawPicture();
        Expect(CountSplit() == 62 && IsSplit(s_First + 69) && HasRoom(), "nearest to the camera of that view, wherever it is");
        g_ViewFrom = c_CameraPosition;
        DrawPicture();

        // What it costs, with next to nothing done in the drawings themselves.
        const auto TimeOf = [] {
            LARGE_INTEGER a, b, f;
            QueryPerformanceFrequency(&f);
            QueryPerformanceCounter(&a);
            for (int i = 0; i < 200; ++i) CallDraw();
            QueryPerformanceCounter(&b);
            return (b.QuadPart - a.QuadPart) * 1000. / f.QuadPart / 200;
        };
        g_IsWithoutMarks = true;
        const double s_Time = TimeOf();
        g_IsWithoutMarks = false;
        printf("  %zu shapes, %.3f ms a picture\n", g_Near.size(), s_Time);
        Expect(s_Time < 2., "a picture of the crowd takes under 2 ms of the drawing thread");

        // Only those in the view count.
        PutPicture();
        std::erase_if(g_Near, [&](const Shape& s) { return s.m_Node < static_cast<int32_t>(g_Models[s_First + 20].Index()) && s.m_Node >= static_cast<int32_t>(g_Models[0].Index()); });
        PutList(0xC0, g_Near);
        CallDraw();
        Expect(IsSplit(s_First + 69) && IsSplit(s_First + 38) && CountSplit() == 50, "with fewer in the view, the farthest are drawn as well");
        Off();
        Expect(CountOn() == 0 && AreModelsBack(s_Before), "all put back at once");
        for (int i = 0; i < 70; ++i) Place(s_First + i, 180.f, 300.f);

        // More shapes than the game takes in one drawing.
        for (int i = 0; i < 38; ++i) AddNpc(3.f * i, 4.f, 1, 30);
        On();
        DrawPicture();
        Expect(CountSplit() == 62 && HasRoom() && g_Drawings.size() == 5, "NPCs of 31 shapes: red takes a second drawing, and nobody loses a part");
        Off();
        for (size_t i = s_First + 70; i < g_Models.size(); ++i) Place(i, 180.f, 300.f);
    }

    void TestRange() {
        On();
        Place(0, 0.f, 101.f);
        Run(5);
        Expect(g_Models[0].IsOn(), "a marked one keeps it just over the range");
        Place(0, 0.f, 107.f);
        Run(5);
        Expect(!g_Models[0].IsOn() && g_Models[0].Type() == 5, "and loses it further out");
        Place(0, 0.f, 101.f);
        Run(5);
        Expect(!g_Models[0].IsOn(), "it comes back inside the range only");
        Place(0, 0.f, 99.f);
        Run(5);
        Expect(IsMarked(0), "at 99 m it does");
        Place(0, 0.f, std::numeric_limits<float>::quiet_NaN());
        Run(5);
        Expect(!g_Models[0].IsOn(), "one that is nowhere is put back");
        Place(0, 0.f, 8.f);
        Off();
    }

    void SetRange(float p_Range) { g_Mod->m_Chams.SetRange(p_Range); }

    // The game's two calls tell the renderer each time, and an NPC gets one at most in an update.
    size_t CountCalls(int p_Updates) {
        size_t s_Calls = 0;
        for (; p_Updates > 0; --p_Updates) {
            ForgetMarks();
            Frame();
            s_Calls += std::count_if(g_Models.begin(), g_Models.end(), [](const Model& m) { return IsMarkedChanged(m.Index()); });
        }
        return s_Calls;
    }
    size_t CountLogged(const char* p_Text) {
        return std::count_if(g_Log.begin(), g_Log.end(), [&](const std::string& s) { return s.find(p_Text) != std::string::npos; });
    }

    // Four NPCs at 8 to 14 m, twenty at 15 m, and here 25 more: 18.5, 21.5, 24.5 and so on to 90.5 m.
    void TestRangeSetting() {
        const size_t s_First = g_Models.size() - 25;
        for (int i = 0; i < 25; ++i) Place(s_First + i, 3.f * i, 18.5f + 3.f * i);
        const auto s_Before = CopyModels();
        SetRange(20.f);
        Expect(CountCalls(30) == 0 && AreModelsBack(s_Before), "a range set while chams are off touches nothing");
        SetRange(100.f);
        On();
        Expect(CountOn() == 49, "at 100 m all 49 are marked, as without the setting");

        const auto s_All = CopyModels();
        SetRange(20.f);
        Expect(CopyModels() == s_All, "a shorter range writes nothing itself, that isn't the game's thread");
        Expect(CountCalls(1) == 22 && CountOn() == 27, "the next update takes it off those out of range, with one call for each");
        Expect(IsMarked(s_First) && IsMarked(s_First + 2) && !g_Models[s_First + 3].IsOn(), "with 5 m of slack: at 24.5 m it stays, at 27.5 m it goes");
        DrawPicture();
        Expect(CountSplit() == 27 && IsBare(s_First + 3) && IsBare(s_First + 24), "only the near ones are drawn, the others look as the game wants");
        g_Ticks += g_TicksPerSecond * 3;
        g_Log.clear();
        Run(1);
        Expect(IsLogged("range 20 m, NPCs: 27 in range, 27 marked, 0 refused"), "the log has the range");
        size_t s_Calls = 0;
        for (int i = 0; i < 60; ++i) { SetRange(20.f); s_Calls += CountCalls(1); }
        Expect(s_Calls == 0, "a slider that is held still makes no call");
        SetRange(50.f);
        Expect(CountCalls(1) == 8 && CountOn() == 35, "a longer range marks the others in the next update, without a wait");

        SetRange(20.f);
        Place(0, 0.f, 24.f);
        Run(5);
        Expect(IsMarked(0), "an NPC that walks out keeps it to 25 m");
        Place(0, 0.f, 26.f);
        Run(5);
        Expect(!g_Models[0].IsOn() && g_Models[0].Type() == 5, "and loses it after that");
        Place(0, 0.f, 21.f);
        Run(5);
        Expect(!g_Models[0].IsOn(), "it comes back inside the range only");
        Place(0, 0.f, 8.f);
        SetRange(100.f);
        Run(1);

        // From one end to the other and back, 1 m in each update.
        size_t s_Down = 0, s_Up = 0;
        g_Log.clear();
        for (int m = 99; m >= 5; --m) { SetRange(static_cast<float>(m)); s_Down += CountCalls(1); }
        Expect(s_Down == 48 && CountOn() == 1 && IsMarked(0), "dragged down to 5 m: one call for each NPC on the way");
        for (int m = 6; m <= 100; ++m) { SetRange(static_cast<float>(m)); s_Up += CountCalls(1); }
        Expect(s_Up == 48 && CountOn() == 49, "and back up: one again");
        Expect(CountLogged("left alone") == 0 && CountLogged("[Chams]") <= 4 * 2, "the log only gets its lines of every 2 seconds");

        // An NPC that we can't mark, while the slider goes back and forth over it.
        g_Models[s_First].GameSets(28);
        g_Log.clear();
        for (int i = 0; i < 100; ++i) { SetRange(i % 2 ? 100.f : 10.f); Run(1); }
        Expect(CountLogged("left alone") == 1, "an NPC with the game's own type is in the log once, not at every pass");
        Expect(g_Models[s_First].Type() == 28, "and keeps the game's type");
        g_Models[s_First].GameClears();
        Run(3);
        Expect(IsMarked(s_First), "it is marked when the game is done with it");
        g_Models[s_First].GameSets(28);
        Wait(1.5);
        Expect(CountLogged("left alone") == 2, "a new reason is in the log again");
        g_Models[s_First].GameClears();
        Wait(1.5);

        // Put away by the game while it is marked, and the range gets shorter meanwhile.
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        std::swap(s_Active.data()[s_First + 24], s_Active.data()[s_Active.m_nSize - 1]);
        --s_Active.m_nSize;
        SetRange(20.f);
        Run(5);
        const bool s_IsLeft = g_Models[s_First + 24].IsOn();
        ++s_Active.m_nSize;
        std::swap(s_Active.data()[s_First + 24], s_Active.data()[s_Active.m_nSize - 1]);
        Run(1);
        Expect(s_IsLeft && !g_Models[s_First + 24].IsOn(), "an NPC that comes back out of range loses its mark at once");

        Off();
        Expect(CountOn() == 0 && AreModelsBack(s_Before), "off: every NPC as before");
        On();
        Expect(CountOn() == 25, "on again: the range is still 20 m");
        Off();
        SetRange(100.f);
        for (int i = 0; i < 25; ++i) Place(s_First + i, 180.f, 300.f);
    }

    // Nobody or one NPC in range is no reason for a warning.
    void TestFewInRange() {
        const auto s_IsQuiet = [] {
            Run(2);
            return !Shows("Chams:");
        };
        Place(0, 0.f, 12.f);
        SetRange(5.f);
        On();
        Expect(CountOn() == 0 && Shows("Chams on") && !Shows("Chams:"), "switched on with nobody in range: on, without a warning");
        DrawPicture();
        Expect(g_Drawings.size() == 1 && AreOwnDrawn() && s_IsQuiet(), "the drawing is the game's alone, and still no warning");
        g_Near.clear();
        PutList(0xC0, g_Near);
        CallDraw();
        Expect(g_Drawings.size() == 1 && s_IsQuiet(), "nor when nothing at all glows");
        At<uint64_t>(g_Lists.data(), 0xD0) = 1ull << 62;
        CallDraw();
        Expect(g_Drawings.size() == 1 && s_IsQuiet(), "nor with the empty list in its other form");

        Place(0, 0.f, 4.f);
        Run(1);
        DrawPicture();
        Expect(CountOn() == 1 && CountSplit() == 1 && IsSplit(0) && g_Drawings.size() == 3 && s_IsQuiet(), "one NPC in range: it alone is split, without a warning");
        At<Shape>(g_Lists.data(), 0xC0) = { 3, static_cast<int32_t>(g_Models[0].Index()), 4 };
        At<uint64_t>(g_Lists.data(), 0xD0) = 1ull << 62 | 1;
        CallDraw();
        Expect(g_Drawings.size() == 3 && g_Drawings[1].m_Near.size() == 1 && g_Drawings[1].m_Marks == 1 && AreNodesBack() && s_IsQuiet(), "also when it is all there is in the list");

        // A warning of the crowd doesn't outlive the crowd.
        SetRange(100.f);
        Run(1);
        PutPicture();
        g_Near.assign(4000, { 0, static_cast<int32_t>(g_Models[1].Index()), 0 });
        PutList(0xC0, g_Near);
        g_Far.assign(200, { 0, static_cast<int32_t>(g_Models[1].Index()), 0 });
        PutList(0xD8, g_Far);
        g_IsWithoutMarks = true;
        CallDraw();
        g_IsWithoutMarks = false;
        g_Far.clear();
        Run(1);
        const bool s_HasWarned = Shows("Chams: too many shapes");
        SetRange(5.f);
        Run(1);
        DrawPicture();
        Expect(s_HasWarned && s_IsQuiet(), "too many shapes at 100 m: a shorter range takes the warning away");
        Off();
        SetRange(100.f);
        Place(0, 0.f, 8.f);
        Expect(CountOn() == 0, "off");
    }

    void TestLeavesAlone() {
        LookAt(0.f);
        const Model& m = g_Models[0];
        m.GameSets(28);
        const auto s_Before = m.Copy();
        g_Log.clear();
        On();
        Expect(m.Copy() == s_Before && IsLogged("NPC 1000 left alone: the game has its own type on it. Type 28"), "an NPC with the game's own override is left alone, the log says why");
        m.GameClears();
        Run(3);
        Expect(IsMarked(0), "when the game is done with it, it is marked");

        Wait(1.5);
        m.GameSets(28);
        Run(3);
        Expect(m.Type() == 28, "the game's type over ours stays");
        Off();
        Expect(m.IsOn() && m.Type() == 28, "and isn't taken off with ours");
        m.GameClears();

        On();
        Wait(1.5);
        int s_Marks = 0;
        for (int i = 0; i < 120; ++i) { m.GameClears(); Frame(); s_Marks += m.IsOn(); }
        Expect(s_Marks >= 1 && s_Marks <= 3, "when the game keeps taking ours off, we try once a second");
        Wait(1.5);
        m.GameChangesPlainType(9);
        Expect(m.Type() == 24, "a plain change by the game waits below ours");
        Off();
        Expect(!m.IsOn() && m.Type() == 9, "and is what comes back");
        m.GameChangesPlainType(5);

        const uintptr_t s_Vtable = At<uintptr_t>(m.m_Mem, 0);
        At<uintptr_t>(m.m_Mem, 0) = Address(0x1F5FD48); // a ZGeomEntity
        const auto s_Other = m.Copy();
        g_Log.clear();
        On();
        Expect(m.Copy() == s_Other && IsLogged("NPC 1000 left alone: its model is of an unknown kind") && IsLogged("1 refused"), "a model of another kind is left alone");
        At<uintptr_t>(m.m_Mem, 0) = s_Vtable;
        Run(3);
        Expect(IsMarked(0), "the others go on, and it is marked when it is the right kind");
        Off();

        On();
        for (uint8_t* s_Bad : { static_cast<uint8_t*>(nullptr), reinterpret_cast<uint8_t*>(0x10), reinterpret_cast<uint8_t*>(0x7FFF00000000) }) {
            Wear(*g_People[0], s_Bad);
            Run(10);
        }
        Expect(CountOn() > 20, "no model, or one that can't be read: left alone, no crash");
        Wear(*g_People[0], m.m_Mem);
        Off();
        m.GameClears(); // its model came back after others, so ours on it was given up

        At<void*>(g_People[0]->m_Npc.m_Mem, 0xC8) = g_Models[1].m_Mem + 8;
        const auto s_Mixed = m.Copy();
        g_Log.clear();
        On();
        Expect(m.Copy() == s_Mixed && IsLogged("NPC 1000 left alone: it has no model"), "a reference and a pointer that disagree: left alone");
        Off();
        Wear(*g_People[0], m.m_Mem);

        On();
        Wear(*g_People[0], nullptr);
        Run(5);
        Wear(*g_People[0], m.m_Mem);
        Run(5);
        Expect(IsMarked(0), "a model that is away for a moment is still known as ours");
        uintptr_t& s_Slot = At<uintptr_t>(g_Game, 0x1F5DB58 + 75 * 8);
        s_Slot += 16;
        const auto s_All = CopyModels();
        g_Log.clear();
        Press(c_Key);
        Expect(CopyModels() == s_All && IsLogged("the glow calls are not the known ones"), "a changed slot is seen before the call, also when switching off");
        s_Slot -= 16;
        Run(3);
        Expect(CountOn() == 0, "and all are put back once it is right again");
    }

    // The game's call runs and does nothing.
    void TestStaysOn() {
        const auto s_Before = CopyModels();
        On();
        uint8_t& s_Clear = g_Game[0x11C7AA0];
        const uint8_t s_Byte = s_Clear;
        s_Clear = 0xC3;
        g_Log.clear();
        Off();
        Run(5);
        Expect(CountOn() == 24 && IsLogged("ours didn't come off"), "ours that doesn't come off is noticed");
        s_Clear = s_Byte;
        Run(1);
        Expect(CountOn() == 0 && AreModelsBack(s_Before), "it is still known as ours, and comes off as soon as it can");
    }

    void TestModelGone() {
        On();
        const Model s_Old = g_Models[0];
        Expect(IsMarked(0), "an NPC is marked");
        g_Models[0] = MakeModel(3);
        Wear(*g_People[0], g_Models[0].m_Mem);
        DWORD s_Access;
        VirtualProtect(s_Old.m_Mem, c_ModelSize, PAGE_NOACCESS, &s_Access);
        Run(5);
        Expect(IsMarked(0) && g_Models[0].Below() == 3, "it changes its clothes: the new model is marked, the old one never touched again");
        Off();
        Expect(!g_Models[0].IsOn() && g_Models[0].Type() == 3, "and put back");

        On();
        const Model s_Marked = g_Models[0];
        g_Models[0] = MakeModel(3);
        g_Models[0].GameSets(24);
        const auto s_New = g_Models[0].Copy();
        Wear(*g_People[0], g_Models[0].m_Mem);
        Run(5);
        Off();
        Expect(g_Models[0].Copy() == s_New && s_Marked.IsOn(), "a new model that comes with the game's own 24 isn't taken for ours");
        g_Models[0] = s_Marked;
        s_Marked.GameClears();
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
        g_Log.clear();
        Off();
        Expect(!IsLogged("nothing of ours is left"), "switched off while the game has put a marked NPC away: one is left");
        g_Ticks += g_TicksPerSecond * 20;
        Run(30);
        VirtualProtect(m.m_Mem, c_ModelSize, PAGE_READWRITE, &s_Access);
        Expect(m.IsOn() && CountOn() == 1 && g_Texts.empty(), "it isn't touched, the others are back, and the sign goes away");
        ++s_Active.m_nSize;
        SwapOut();
        Run(3);
        Expect(!m.IsOn() && m.Type() == 3 && IsLogged("nothing of ours is left"), "when it returns it is put back");

        On();
        SwapOut();
        --s_Active.m_nSize;
        Run(5);
        Off();
        On();
        ++s_Active.m_nSize;
        SwapOut();
        g_Log.clear();
        Run(5);
        Expect(IsMarked(0) && !IsLogged("NPC 1000 left alone"), "switched off and on in between: it is still known as ours");

        g_People[0]->m_IsAlive = false;
        Run(2);
        Expect(!m.IsOn() && m.Type() == 3, "an NPC that dies gets its own glow back");
        g_People[0]->m_IsAlive = true;
        Off();
    }

    void TestLooks() {
        const auto Refuses = [](const char* p_Reason, const char* p_What) {
            const Bytes s_Before = CopySettings();
            const auto s_Models = CopyModels();
            Press(c_Key);
            const bool s_IsSame = AreSettingsBack(s_Before) && CopyModels() == s_Models && !IsHooked();
            if (!s_IsSame || !Shows(p_Reason)) for (const auto& s : g_Texts) printf("  sign: %s\n", s.c_str());
            Expect(s_IsSame && Shows("Chams stay off") && Shows(p_Reason), p_What);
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
        Expect(LookAt_(c_Look24).m_Far == 200.f && LookAt_(c_Look29).m_Far == 200.f, "the settings are found with either form of the game's list");
        Off();
        At<void*>(g_Game, c_Manager + 0x440) = g_Node;
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;

        const Bytes s_Before = CopySettings();
        On();
        At<float>(g_Settings, c_Look24 + 0x34) = 55.f;
        Run(1);
        Expect(Shows("Chams: the game has changed the colours"), "colours the game changes meanwhile are on the sign");
        Off();
        Expect(OnlyDiffer(s_Before, CopySettings(), { c_DirtyFlags, { c_Look24 + 0x30, c_Look24 + 0x38 } }) && At<float>(g_Settings, c_Look24 + 0x34) == 55.f,
            "switched off, its change stays and all of ours goes");
        std::memcpy(g_Settings, s_Before.data(), s_Before.size());

        // Switching off while the settings can't be reached.
        On();
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62;
        Off();
        Expect(CountOn() == 0 && Shows("Chams: the level has no glow settings"), "colours that can't be put back are on the sign");
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;
        Wait(2.1);
        Expect(AreSettingsBack(s_Before), "and put back as soon as they can");
    }

    // The game makes everything new: no NPC has our type any more.
    void ResetModels() { for (const Model& m : g_Models) { m.m_Mem[0x159] = 5; m.m_Mem[0x161] = 0x24; } }

    void TestMenu() {
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        OpenMenu();
        Run(60);
        Expect(!IsTicked() && !IsHooked() && !MenuShows("waiting for") && !MenuShows("not working"), "the menu is open: chams are off, without a note");
        ClickChams();
        Expect(IsTicked() && CopyModels() == s_Models && CopySettings() == s_Settings && !IsHooked(), "a click touches nothing of the game, that isn't its thread");
        Run(1);
        DrawPicture();
        Expect(IsHooked() && CountSplit() == 24 && Shows("Chams on") && !MenuShows("waiting for"), "the next update does it, and no note flashes up");
        CloseMenu();
        Run(60);
        DrawPicture();
        Expect(IsTicked() && CountSplit() == 24, "with the menu closed they keep working");

        Press(c_Key);
        Expect(!IsTicked() && !IsHooked() && CountOn() == 0, "the key switches off, and the switch follows");
        Press(VK_ADD);
        Expect(IsTicked() && CountOn() == 24, "the other one on, too");
        OpenMenu();
        ClickChams();
        Run(1);
        Expect(!IsTicked() && !IsHooked() && AreModelsBack(s_Models) && AreSettingsBack(s_Settings) && Shows("Chams off"), "a click switches off what a key switched on, everything is as before");

        // In the pause there are no updates.
        ClickChams();
        Run(1);
        Run(30, false);
        ClickChams();
        Run(30, false);
        DrawPicture();
        Expect(!IsTicked() && CountSplit() == 24 && MenuShows("waiting for the game to go on"), "switched off in the pause: it waits, the menu says so, and the picture stays whole");
        Run(1);
        Expect(!IsHooked() && CountOn() == 0 && !MenuShows("waiting for"), "after the pause they go off");
        ClickChams();
        Run(30, false);
        ClickChams();
        Run(30);
        Expect(!IsTicked() && !IsHooked() && CopySettings()[c_Look24] == s_Settings[c_Look24] && !MenuShows("waiting for"), "on and off again within a pause does nothing");

        // Something is wrong at the click.
        g_Game[c_Draw] = 0xE9;
        ClickChams();
        Run(1);
        Expect(!IsTicked() && Shows("Chams stay off: something else has hooked") && MenuShows("not working, tick to try again: something else has hooked the glow drawing"), "when it fails the switch goes back, with the reason");
        Expect(AreSettingsBack(s_Settings) && CountOn() == 0, "and nothing is left behind");
        g_Game[c_Draw] = c_EntryBytes[0];
        ClickChams();
        Run(1);
        Expect(IsTicked() && IsHooked() && CountOn() == 24 && !MenuShows("not working"), "another click tries again, and the note goes");
        ClickChams();
        Run(1);
        CloseMenu();
        Expect(!IsHooked(), "off");
    }

    bool HasColors(const ChamsSwitch::Colors& c) {
        const Look s_Hidden = LookAt_(c_Look24), s_Seen = LookAt_(c_Look29);
        const auto s_Is = [](const Look& l, const GlowLooks::Color& p_Color) {
            return std::equal(p_Color.begin(), p_Color.end(), l.m_Color) && std::equal(p_Color.begin(), p_Color.end(), l.m_Outline);
        };
        return s_Is(s_Hidden, c.m_Hidden) && s_Is(s_Seen, c.m_Seen);
    }

    // The setters tell the renderer with every value, also with the same one again.
    bool WritesSettings(int p_Updates, bool p_IsPlaying = true) {
        ForgetMarks();
        Run(p_Updates, p_IsPlaying);
        return IsMarkedChanged(c_SettingsIndex);
    }

    void TestColours() {
        const Bytes s_Settings = CopySettings();
        const auto s_Models = CopyModels();
        const ChamsSwitch::Colors s_Mine { { 0.1f, 0.2f, 0.3f, 0.5f }, { 0.9f, 0.8f, 0.7f, 0.25f } };
        const auto s_Set = [](const ChamsSwitch::Colors& c) { g_Mod->m_Chams.SetColors(c); };
        ForgetMarks();
        const Bytes s_Quiet = CopySettings();
        s_Set(s_Mine);
        Expect(!WritesSettings(30) && CopySettings() == s_Quiet, "colours picked while chams are off touch nothing");
        On();
        DrawPicture();
        Expect(HasColors(s_Mine) && CountSplit() == 24, "switched on they have them, with their opacity");
        Run(30);
        Expect(!WritesSettings(60), "nothing is written while nothing changes");

        const Bytes s_On = CopySettings();
        ChamsSwitch::Colors s_New = s_Mine;
        s_New.m_Seen = { 1.f, 1.f, 0.f, 1.f };
        s_Set(s_New);
        Expect(CopySettings() == s_On && !IsMarkedChanged(c_SettingsIndex), "picking writes nothing itself, that isn't the game's thread");
        Expect(WritesSettings(1) && HasColors(s_New), "the next update does, body and edge, and the renderer is told");
        Expect(OnlyDiffer(s_On, CopySettings(), { c_DirtyFlags, { c_Look29, c_Look29 + 0x20 } }), "only of the one that changed");
        int s_Writes = 0;
        for (int i = 0; i < 60; ++i) { s_Set(s_New); s_Writes += WritesSettings(1); }
        Expect(s_Writes == 0, "a picker that is held still writes nothing");
        bool s_IsEveryStep = true;
        for (int i = 1; i <= 30; ++i) {
            s_New.m_Hidden[1] = i / 60.f;
            s_Set(s_New);
            s_IsEveryStep = s_IsEveryStep && WritesSettings(1) && HasColors(s_New) && !WritesSettings(2);
        }
        Expect(s_IsEveryStep, "a drag writes every new colour once");
        DrawPicture();
        Expect(CountSplit() == 24, "the split stays");

        s_Set(s_Mine);
        Run(30, false);
        Expect(HasColors(s_New), "picked in the pause: it waits");
        Run(1);
        Expect(HasColors(s_Mine), "and shows when the game goes on");

        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62;
        s_Set(s_New);
        Run(5);
        Expect(HasColors(s_Mine) && Shows("Chams: the level has no glow settings"), "picked while the settings can't be reached: the sign says so");
        At<uint64_t>(g_Game, c_Manager + 0x450) = 1ull << 62 | 1;
        Run(2);
        Expect(HasColors(s_New) && !Shows("no glow settings"), "it is written as soon as they can");

        Off();
        Expect(AreSettingsBack(s_Settings) && AreModelsBack(s_Models), "off after all that: the game's own colours are back, byte for byte");

        On();
        for (size_t i = 0; i < 4; ++i) At<float>(g_Settings, c_Look29 + i * 4) = 0.375f;
        const Bytes s_Changed = CopySettings();
        s_Set(s_Mine);
        Run(3);
        Expect(OnlyDiffer(s_Changed, CopySettings(), { c_DirtyFlags, { c_Look24, c_Look24 + 0x20 } }) && Shows("Chams: the game has changed the colours"), "a colour the game has changed meanwhile isn't written over");
        Off();
        Expect(OnlyDiffer(s_Settings, CopySettings(), { c_DirtyFlags, { c_Look29, c_Look29 + 0x10 } }) && At<float>(g_Settings, c_Look29 + 4) == 0.375f, "nor when they go off");
        std::memcpy(g_Settings, s_Settings.data(), s_Settings.size());

        // With the menu's own picker.
        s_Set({});
        OpenMenu();
        ClickChams();
        Run(1);
        const ImVec2 s_Shade = OpenPicker("Colour hidden");
        Expect(s_Shade.x > 0.f && HasColors({}), "the picker is open");
        Click(s_Shade);
        Run(1);
        const ChamsSwitch::Colors s_Picked = g_Mod->m_Ui.m_ChamsColors;
        Expect(s_Picked.m_Hidden != ChamsSwitch::Colors().m_Hidden && s_Picked.m_Seen == ChamsSwitch::Colors().m_Seen && HasColors(s_Picked), "a click in it changes the NPCs in the next update");
        ClosePicker();
        ClickChams();
        Run(1);
        CloseMenu();
        Expect(AreSettingsBack(s_Settings), "off");
        g_Mod->m_Ui.m_ChamsColors = {};
        s_Set({});
    }

    void TestMenuAndLevels() {
        OpenMenu();
        ClickChams();
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false);
        ResetModels();
        Run(60);
        Expect(!IsTicked() && !IsHooked() && CountOn() == 0, "a click right before the level is cleared goes with it");

        On();
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false);
        ResetModels();
        Expect(!IsTicked(), "a restart: the switch goes off with the level");
        SetStage(static_cast<ESceneLoadingStage>(3));
        Run(30, false);
        ClickChams();
        g_CameraCalls = 0;
        Run(60);
        Expect(IsTicked() && CountOn() == 0 && !IsHooked() && g_CameraCalls == 0 && MenuShows("waiting for the game"), "a click while it loads waits, and nothing is read");
        SetStage(ESceneLoadingStage::eLoading_ScenePlaying);
        Run(10);
        Expect(CountOn() == 0 && !IsHooked(), "also until the new level has settled");
        Run(10);
        DrawPicture();
        Expect(IsTicked() && CountSplit() == 24 && !MenuShows("waiting for"), "then they go on by themselves");

        // The level is cleared from another thread, while the update switches on.
        ClickChams();
        Run(1);
        Expect(!IsHooked(), "off");
        ClickChams();
        ForgetMarks();
        g_DuringSetter = [] { Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false); };
        Run(1);
        DrawPicture();
        Expect(g_DuringSetter == nullptr && g_Drawings.size() == 1 && !IsTicked(), "a level that is cleared in the middle of switching on: the drawing is left alone");
        ResetModels();
        Wait(3.);
        Expect(!IsHooked() && CountOn() == 0, "and they are off in the next one");
        CloseMenu();
    }

    // Before anything else: the DLL is new and has no hook yet.
    void TestHookAtStart() {
        const Bytes s_Settings = CopySettings();
        uint8_t* s_Entry = g_Game + c_Draw;
        uint32_t& s_Timestamp = At<uint32_t>(g_Game, At<int32_t>(g_Game, 0x3C) + 8);
        DWORD s_Old;
        VirtualProtect(g_Game, 0x1000, PAGE_READWRITE, &s_Old);

        s_Timestamp = 0x6B128686;
        LoadMod();
        Expect(g_Allocations > 0, "the memory it allocates is counted");
        Expect(g_Mod->m_Chams.m_Problem.load() && !IsHooked(), "loaded into another game build: chams can't be used");
        UnloadMod();
        s_Timestamp = 0x6B128685;

        s_Entry[0] = 0xE9;
        LoadMod();
        Run(20);
        Expect(g_Mod->m_Chams.m_Failure.load() && !g_Mod->m_Chams.m_Problem.load(), "loaded after somebody else hooked the drawing: no hook, and none was made for the other build");
        OpenMenu();
        Expect(MenuShows("not working, tick to try again: the game's glow drawing is not the known one"), "the menu says so");
        ClickChams();
        Run(1);
        Expect(!IsTicked() && s_Entry[0] == 0xE9 && AreSettingsBack(s_Settings) && Shows("Chams stay off"), "a click tries again, and paints nothing when that fails");
        s_Entry[0] = c_EntryBytes[0];
        ClickChams();
        Run(1);
        Expect(IsTicked() && IsHooked() && !MenuShows("not working"), "with the drawing free again the next click makes the hook");
        ClickChams();
        Run(1);
        Expect(!IsHooked() && AreSettingsBack(s_Settings), "off again");
        CloseMenu();
        Wait(5.);
        g_Texts.clear();
    }

    void TestLevelChange() {
        On();
        Expect(IsMarked(0) && LookAt_(c_Look24).m_Far == 200.f, "NPCs and the colours are changed");

        // Cleared, while the stage goes on saying "playing", with nonsense in the list.
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        const auto s_Entries = std::vector(s_Active.data(), s_Active.data() + 3);
        PutPicture();
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, true);
        CallDraw();
        Expect(g_Drawings.size() == 1 && g_Drawings[0].m_IsGames && !IsBare(0) && AreNodesBack(), "from the clear on the drawing is the game's alone, also before the next update");
        for (int i = 0; i < 3; ++i) s_Active.data()[i].m_pInterfaceRef = reinterpret_cast<ZActor*>(0x10);
        g_CameraCalls = 0;
        Frame();
        Expect(Shows("The level was cleared, chams are off") && !IsHooked(), "a cleared level switches chams off, and the hook goes with the next update");
        Press(c_Key);
        Expect(g_CameraCalls == 0 && Shows("The level isn't ready yet"), "nothing is read, the key says to wait");
        for (int s_Stage = 1; s_Stage < 8; ++s_Stage) { SetStage(static_cast<ESceneLoadingStage>(s_Stage)); Run(4, s_Stage > 5); }

        // The new level has the same NPCs at the same addresses, and its own settings.
        for (int i = 0; i < 3; ++i) s_Active.data()[i] = s_Entries[i];
        uint8_t* s_OldSettings = g_Settings;
        MakeSettings();
        At<float>(g_Settings, c_Look24 + 0x20) = 1.25f; // like ours by chance
        const Bytes s_NewSettings = CopySettings();
        ResetModels();
        g_Models[1].GameSets(24); // the game's own this time, on an NPC that had ours
        const auto s_Fresh = CopyModels();
        SetStage(ESceneLoadingStage::eLoading_ScenePlaying);
        Wait(3.);
        Expect(CopyModels() == s_Fresh && CopySettings() == s_NewSettings, "in the new level nothing is changed: what we did went with the old one");
        g_Log.clear();
        On();
        Expect(g_Models[1].Copy() == s_Fresh[1] && IsLogged("NPC 1001 left alone: the game has its own type on it. Type 24") && IsMarked(0), "on again: the game's own 24 is not taken for ours");
        DrawPicture();
        Expect(IsSplit(0), "and the drawing is split again");
        Off();
        Expect(AreSettingsBack(s_NewSettings), "off again: the new level's own colours");
        g_Models[1].GameClears();
        std::free(s_OldSettings);

        // The same settings object over a restart: still ours to put back.
        On();
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false);
        ResetModels();
        const auto s_Restarted = CopyModels();
        DrawPicture();
        Expect(g_Drawings.size() == 1, "a restart: the drawing is the game's alone at once");
        Wait(3.);
        Expect(AreSettingsBack(s_NewSettings) && !IsHooked(), "settings that stay over a restart are put back by themselves, the hook is out");
        Expect(CopyModels() == s_Restarted, "and no NPC is touched");
        On();
        DrawPicture();
        Expect(IsSplit(0), "after the restart the key works as before");
        Off();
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
        Expect(IsMarked(0) && IsMarked(1), "no camera, no player, a broken list and no scene are survived");
        std::swap(s_Active.data()[0], s_Active.data()[5]);
        s_Active.data()[6] = s_Active.data()[7]; // the same NPC twice
        Run(5);
        Expect(IsMarked(0) && IsMarked(1), "another order, or an NPC that is listed twice, too");
        s_Active.data()[6].m_entityRef = RefOf(g_People[6]->m_Npc);
        s_Active.data()[6].m_pInterfaceRef = reinterpret_cast<ZActor*>(g_People[6]->m_Npc.m_Mem);
        std::swap(s_Active.data()[0], s_Active.data()[5]);
        Run(3);
        Off();
        Expect(CountOn() == 0, "and all are put back after it");
    }

    void TestUnknownGame() {
        const auto StaysOff = [](const char* p_Reason, const char* p_What) {
            StartAgain();
            Run(20);
            const auto s_Models = CopyModels();
            const Bytes s_Settings = CopySettings();
            g_CameraCalls = 0;
            Press(c_Key);
            Press(c_Key);
            Expect(!IsHooked() && CopyModels() == s_Models && CopySettings() == s_Settings && g_CameraCalls == 0 && Shows("Chams can't run") && Shows(p_Reason), p_What);
            OpenMenu();
            ClickChams();
            Run(3);
            Expect(!IsTicked() && MenuShows("unavailable: ") && MenuShows(p_Reason) && !IsHooked() && CopySettings() == s_Settings, "the menu says why, and its switch can't be ticked");
            CloseMenu();
        };
        const int32_t s_Header = At<int32_t>(g_Game, 0x3C);
        DWORD s_Old;
        VirtualProtect(g_Game, 0x1000, PAGE_READWRITE, &s_Old);
        At<uint32_t>(g_Game, s_Header + 8) = 0x6B128686;
        StaysOff("another game build", "another game build: off, with the reason on the screen");
        At<uint32_t>(g_Game, s_Header + 8) = 0x6B128685;
        for (const size_t s_Slot : { 75, 76 }) {
            At<uintptr_t>(g_Game, 0x1F5DB58 + s_Slot * 8) += 16;
            StaysOff("the glow calls are not the known ones", "an unknown function in a slot: off");
            At<uintptr_t>(g_Game, 0x1F5DB58 + s_Slot * 8) -= 16;
        }
        StartAgain();
        g_Ticks += g_TicksPerSecond * 9;
        Run(20);
    }

    void TestUnload() {
        On();
        Expect(IsHooked(), "chams are on");
        const auto s_Models = CopyModels();
        const Bytes s_Settings = CopySettings();
        g_Removed = 0;
        const int s_Updates = static_cast<int>(CountUpdates());
        UnloadMod();
        Expect(g_Models[0].IsOn() && CopyModels() == s_Models && CopySettings() == s_Settings, "unloading in the middle calls nothing: types and colours stay");
        Expect(s_Updates > 1 && g_Removed == s_Updates && CountUpdates() == 0 && !IsHooked(), "and every update and the hook are gone");
        DrawPicture();
        Expect(g_Drawings.size() == 1, "the game draws on");
    }

    // The hook keeps the DLL in memory, so the SDK gets the same one again, with all its static values.
    void TestReload() {
        g_Allocations = 0;
        GetPlugin();
        Expect(g_Allocations > 0, "loaded again: the mod makes a new plugin object, the deleted one isn't used");
        if (g_Allocations == 0) return;
        LoadMod();
        Run(20);
        Expect(!IsHooked(), "and chams are off");
        const auto s_Left = CopyModels();
        const Bytes s_Settings = CopySettings();
        On();
        DrawPicture();
        Expect(IsHooked() && CountSplit() == 24 && CopyModels() == s_Left, "on again in the same level: the NPCs still have our type from before and are split, no second hook is needed");
        Off();
        Expect(!IsHooked() && CopyModels() == s_Left && AreSettingsBack(s_Settings), "off again: what the first load left behind stays, it isn't known as ours any more");
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, true);
        ResetModels();
        MakeSettings();
        const auto s_Models = CopyModels();
        const Bytes s_NewSettings = CopySettings();
        Wait(3.);
        On();
        Expect(IsMarked(0) && CountOn() == 24, "the next level is as after a normal start");
        Off();
        Expect(AreModelsBack(s_Models) && AreSettingsBack(s_NewSettings), "and everything is put back in it");
    }
}

extern "C" __declspec(dllexport) int RunGlow(int argc, char** argv) {
    SetUnhandledExceptionFilter(&PrintCrash);
    g_Game = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
    g_IsComparing = false;
    if (argc < 2 || !LayIn(argv[1])) return 1;
    MakeGame();
    Hooks::ZUpdateEventContainer_RemoveDelegate = MakeHook(Hooks::ZUpdateEventContainer_RemoveDelegate, &RemoveOne);
    MakeRenderer();
    MakeLinks();
    MakeSettings();
    if (!StartMod_()) return 1;
    SetUpMenu();
    TestHookAtStart();
    UnloadMod();
    LoadMod();
    Expect(!IsHooked(), "the game's code isn't changed by the start");
    ReplaceDraw();

    AddNpc(0.f, 8.f, 5);                                  // 1000, in the open
    PutBetween(AddNpc(20.f, 12.f, 1), 1, g_Wall);         // 1001
    AddNpc(-20.f, 12.f, 7);                               // 1002
    AddNpc(-40.f, 30.f, 0).m_IsAlive = false;             // 1003
    AddNpc(5.f, 120.f, 2);                                // 1004, too far
    for (int i = 0; i < 20; ++i) AddNpc(60.f + 5.f * i, 15.f, 1);

    TestOffUntilKey();
    TestEveryone();
    TestLinksAreReal();
    TestSplit();
    TestUnluckyNumbers();
    TestThrow();
    TestMeanwhile();
    TestBrokenLists();
    TestOtherHooks();
    TestLog();
    TestCrowd();
    TestRange();
    TestRangeSetting();
    TestFewInRange();
    TestLeavesAlone();
    TestStaysOn();
    TestModelGone();
    TestAway();
    TestLooks();
    TestMenu();
    TestColours();
    TestLevelChange();
    TestMenuAndLevels();
    TestThingsMissing();
    TestUnknownGame();
    TestUnload();
    TestReload();
    printf("%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
