// The real Recorder.dll in a made-up game: a level with people, a wall and a pane of glass, a player who presses keys, a
// pause, a level change, and things that go missing. scene_test.py runs it and then reads the recordings.
//
// Built on the benchmark's stand-in SDK. The ray function sits at the game's own address in the stand-in exe, so the
// recorder's checks, its input and output offsets and its release after each frame are tested as compiled. Whether those
// offsets are the game's can only show in the game.
#define RunBench RunBenchmark
#include "../perf/stand_in_sdk.cpp"
#undef RunBench

#include <filesystem>
#include <functional>
#include <map>

#include <TlHelp32.h>

#include <Glacier/ZGameTime.h>
#include <Glacier/ZModule.h>
#include <Glacier/ZScene.h>

ZGameTimeManager* Globals::GameTimeManager;
ZCollisionManager** Globals::CollisionManager;

namespace {
    int g_Failed = 0;
    void Expect(bool p_Ok, const char* p_What) {
        printf("%s  %s\n", p_Ok ? "PASS" : "FAIL", p_What);
        fflush(stdout);
        g_Failed += !p_Ok;
    }

    // ---- Windows, as the DLL sees it ----

    std::map<int, bool> g_Keys;
    int64_t g_Ticks = 0, g_TicksPerSecond = 0;
    SHORT WINAPI FakeKey(int p_Key) { return g_Keys[p_Key] ? static_cast<SHORT>(0x8000) : 0; }
    bool g_IsInFront = true;
    DWORD WINAPI FakeWindowProcess(HWND, DWORD* p_Process) { *p_Process = g_IsInFront ? GetCurrentProcessId() : 4; return 1; }
    BOOL WINAPI FakeClientRect(HWND, RECT* p_Rect) { *p_Rect = { 0, 0, 1920, 1080 }; return TRUE; }
    BOOL WINAPI FakeCounter(LARGE_INTEGER* p_Out) { p_Out->QuadPart = g_Ticks; return TRUE; }

    int Redirect(HMODULE p_Mod, const char* p_Name, void* p_Target) {
        auto* s_Base = reinterpret_cast<uint8_t*>(p_Mod);
        const auto* s_Nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(s_Base + reinterpret_cast<IMAGE_DOS_HEADER*>(s_Base)->e_lfanew);
        const auto s_Rva = s_Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
        int s_Found = 0;
        for (auto* s_Import = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(s_Base + s_Rva); s_Import->Name; ++s_Import) {
            auto* s_Names = reinterpret_cast<IMAGE_THUNK_DATA64*>(s_Base + s_Import->OriginalFirstThunk);
            auto* s_Slots = reinterpret_cast<void**>(s_Base + s_Import->FirstThunk);
            for (; s_Names->u1.AddressOfData; ++s_Names, ++s_Slots) {
                if (IMAGE_SNAP_BY_ORDINAL64(s_Names->u1.Ordinal)) continue;
                if (std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(s_Base + s_Names->u1.AddressOfData)->Name, p_Name) != 0) continue;
                DWORD s_Old;
                VirtualProtect(s_Slots, sizeof(void*), PAGE_READWRITE, &s_Old);
                *s_Slots = p_Target;
                VirtualProtect(s_Slots, sizeof(void*), s_Old, &s_Old);
                ++s_Found;
            }
        }
        return s_Found;
    }

    // ---- The level ----

    struct FakeEntity { // a ZEntityImpl: vtable, type pointer, and room for the rest
        void* m_Vtable = nullptr;
        ZEntityType* m_Type = static_cast<ZEntityType*>(std::calloc(1, sizeof(ZEntityType)));
        uint64_t m_Rest = 0;
        uintptr_t Ref() { return reinterpret_cast<uintptr_t>(&m_Type); }
    };

    struct Solid {
        V m_Low, m_High;
        uint32_t m_Collidable;
        uintptr_t m_Entity;
    };

    struct Person {
        Npc m_Npc;
        FakeEntity m_Body; // what a ray hits, the NPC is its logical parent
        bool m_IsAlive = true;
    };

    std::vector<Person*> g_People;
    std::vector<Solid> g_Solids;
    FakeEntity g_Wall, g_Glass;
    ZEntityType* g_ActorType = nullptr;
    bool g_HasCamera = true, g_HasPlayer = true;
    int g_CameraCalls = 0;

    ZCameraEntity* Camera() { ++g_CameraCalls; return g_HasCamera ? CurrentCamera() : nullptr; }
    TEntityRef<ZHitman5>* Player(void* p_Sdk, TEntityRef<ZHitman5>* p_Out) {
        return g_HasPlayer ? LocalPlayer(p_Sdk, p_Out) : new (p_Out) TEntityRef<ZHitman5>();
    }
    bool IsAlive(void* p_Actor) {
        const auto s_Address = reinterpret_cast<uintptr_t>(p_Actor) & ~0xFFFFull;
        for (Person* s_Person : g_People) if (s_Person->m_Npc.Actor() == s_Address) return s_Person->m_IsAlive;
        return false;
    }

    // p_Side: degrees to the left of straight ahead.
    Person& Add(float p_Side, float p_Distance) {
        static std::array<void*, 256> s_Table;
        s_Table.fill(reinterpret_cast<void*>(&IsAlive));
        Person& s_Person = *new Person;
        Npc& s_Npc = s_Person.m_Npc;
        s_Npc.Build(Posture::Standing, 200.f);
        const float s_Angle = p_Side * 3.14159265f / 180.f;
        s_Npc.m_World.Trans = SVector3(c_CameraPosition.x + p_Distance * std::cos(s_Angle), c_CameraPosition.y + p_Distance * std::sin(s_Angle), 0.f);
        MakeEntity(s_Npc, g_ActorType);
        *reinterpret_cast<void**>(static_cast<IActor*>(reinterpret_cast<ZActor*>(s_Npc.m_Mem))) = s_Table.data();
        reinterpret_cast<ZActor*>(s_Npc.m_Mem)->m_nActorRuntimeId = 1000 + static_cast<int>(g_People.size());
        s_Person.m_Body.m_Type->m_nLogicalParentEntityOffset = static_cast<int64_t>(s_Npc.Actor() + 8 - s_Person.m_Body.Ref());
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        s_Active.data()[g_People.size()].m_entityRef = RefOf(s_Npc);
        s_Active.data()[g_People.size()].m_pInterfaceRef = reinterpret_cast<ZActor*>(s_Npc.m_Mem);
        g_People.push_back(&s_Person);
        s_Active.m_nSize = g_People.size();
        return s_Person;
    }

    // ---- The game's ray, at the game's address ----

    alignas(16) uint8_t g_Collision[0x1000];
    ZCollisionManager* g_CollisionPointer = reinterpret_cast<ZCollisionManager*>(g_Collision);
    int g_Rays = 0, g_ZeroRays = 0, g_Held = 0, g_BadInputs = 0;
    uint32_t* LayerMasks() { return reinterpret_cast<uint32_t*>(g_Collision + 0x1E0); }

    // Slab test; the fraction of the way where the ray enters the box, 2 when it misses.
    float Enter(const Solid& s, const float* a, const float* b) {
        const float s_Low[] = { s.m_Low.x, s.m_Low.y, s.m_Low.z }, s_High[] = { s.m_High.x, s.m_High.y, s.m_High.z };
        float s_In = 0.f, s_Out = 1.f;
        for (int i = 0; i < 3; ++i) {
            const float d = b[i] - a[i];
            if (std::fabs(d) < 1e-9f) { if (a[i] < s_Low[i] || a[i] > s_High[i]) return 2.f; continue; }
            const float u = (s_Low[i] - a[i]) / d, v = (s_High[i] - a[i]) / d;
            s_In = std::max(s_In, std::min(u, v));
            s_Out = std::min(s_Out, std::max(u, v));
        }
        return s_In <= s_Out ? s_In : 2.f;
    }

    bool FakeRay(void* p_Manager, const uint8_t* p_Input, uint8_t* p_Output) {
        const auto* a = reinterpret_cast<const float*>(p_Input);
        const auto* b = a + 4;
        const auto s_Layer = *reinterpret_cast<const uint32_t*>(p_Input + 0x20);
        const bool s_IsPlain = std::all_of(p_Input + 0x24, p_Input + 0x60, [](uint8_t c) { return c == 0; });
        const bool s_IsAligned = (reinterpret_cast<uintptr_t>(p_Input) | reinterpret_cast<uintptr_t>(p_Output)) % 16 == 0;
        g_BadInputs += !s_IsPlain || !s_IsAligned || p_Manager != g_Collision || s_Layer >= 26;

        // First the game empties the output, and with it drops the reference the last hit took.
        g_BadInputs += *reinterpret_cast<int32_t*>(p_Output + 0x24) != -1 || *reinterpret_cast<int32_t*>(p_Output + 0x50) != -1;
        auto& s_Reference = *reinterpret_cast<uint64_t*>(p_Output + 0x38);
        g_Held -= s_Reference != 0;
        s_Reference = 0;
        p_Output[0x2E] = 0;
        *reinterpret_cast<float*>(p_Output + 0x20) = 1.f;
        *reinterpret_cast<uintptr_t*>(p_Output + 0x30) = 0;
        *reinterpret_cast<uint32_t*>(p_Output + 0x58) = 0;

        if (std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) < 0.000244f) { ++g_ZeroRays; return false; }
        ++g_Rays;
        std::vector<Solid> s_Solids = g_Solids;
        for (Person* s_Person : g_People) {
            const SVector3 f = s_Person->m_Npc.m_World.Trans;
            s_Solids.push_back({ { f.x - 0.3f, f.y - 0.3f, f.z }, { f.x + 0.3f, f.y + 0.3f, f.z + 1.9f }, 16, s_Person->m_Body.Ref() });
        }
        const Solid* s_Best = nullptr;
        float s_Nearest = 1.f;
        for (const Solid& s_Solid : s_Solids) {
            if ((LayerMasks()[s_Layer] >> s_Solid.m_Collidable & 1) == 0) continue;
            if (const float t = Enter(s_Solid, a, b); t <= s_Nearest) { s_Nearest = t; s_Best = &s_Solid; }
        }
        if (!s_Best) return false;
        p_Output[0x2E] = 1;
        *reinterpret_cast<float*>(p_Output + 0x20) = s_Nearest;
        *reinterpret_cast<uintptr_t*>(p_Output + 0x30) = s_Best->m_Entity;
        *reinterpret_cast<uint32_t*>(p_Output + 0x58) = s_Best->m_Collidable;
        s_Reference = 1;
        ++g_Held;
        return true;
    }

    void MakeCollision() {
        auto* s_Base = reinterpret_cast<uint8_t*>(GetModuleHandleA(nullptr));
        uint8_t* s_Function = s_Base + 0x10FB100;
        uint8_t s_Jump[14] = { 0xFF, 0x25, 0, 0, 0, 0 }; // jmp [next 8 bytes]
        const auto s_Target = reinterpret_cast<uintptr_t>(&FakeRay);
        std::memcpy(s_Jump + 6, &s_Target, sizeof(s_Target));
        DWORD s_Old;
        VirtualProtect(s_Function, sizeof(s_Jump), PAGE_EXECUTE_READWRITE, &s_Old);
        std::memcpy(s_Function, s_Jump, sizeof(s_Jump));
        auto** s_Table = reinterpret_cast<uint8_t**>(s_Base + 0x1F55810);
        s_Table[20] = s_Function;
        *reinterpret_cast<void**>(g_Collision) = s_Table;
        LayerMasks()[13] = 0xda020c4f;
        LayerMasks()[5] = 0xca604c7f;
        LayerMasks()[3] = 0xce632fff;
        Globals::CollisionManager = &g_CollisionPointer;
    }

    // ---- The game's loop ----

    std::map<EUpdateMode, std::vector<FrameDelegate>> g_Updates;
    int g_Removed = 0;
    void AddByMode(ZUpdateEventContainer*, const FrameDelegate& p_Delegate, int, EUpdateMode p_Mode) { g_Updates[p_Mode].push_back(p_Delegate); }
    void RemoveByMode(ZUpdateEventContainer*, const FrameDelegate&, int, EUpdateMode p_Mode) { g_Updates[p_Mode].clear(); ++g_Removed; }

    IPluginInterface* g_Recorder = nullptr;
    ZEntitySceneContext* g_SceneContext = nullptr;
    std::vector<std::string> g_Texts;
    void DrawText(void*, const ZString& p_Text, const SVector2&, const SVector4&, float, float, TextAlignment, TextAlignment) {
        g_Texts.emplace_back(p_Text.ToStringView());
    }

    bool Shows(const char* p_Text) {
        return std::any_of(g_Texts.begin(), g_Texts.end(), [&](const std::string& s) { return s.find(p_Text) != std::string::npos; });
    }

    constexpr float c_Gain = -0.0645f;
    float g_Turn[2] = {};
    bool g_IsInputTouched = false, g_IsMemoryTouched = false, g_IsReferenceKept = false;
    bool g_IsComparing = true; // game memory before and after each update
    int64_t g_Frames = 0;

    std::vector<uint8_t> CopyMemory_() {
        std::vector<uint8_t> s_Copy(g_Camera, g_Camera + sizeof(g_Camera));
        for (Person* s_Person : g_People) s_Copy.insert(s_Copy.end(), s_Person->m_Npc.m_Mem, s_Person->m_Npc.m_Mem + 0x10000);
        s_Copy.insert(s_Copy.end(), g_Collision, g_Collision + sizeof(g_Collision));
        return s_Copy;
    }

    // The camera shows a mouse move two frames later.
    void Frame(bool p_IsPlaying = true) {
        g_Ticks += g_TicksPerSecond / 60;
        ++g_Frames;
        g_Yaw += g_Turn[1];
        g_Turn[1] = g_Turn[0];
        PlaceCamera();
        const float x = Hooks::ZInputAction_Analog->Call(&g_LookX, 0), y = Hooks::ZInputAction_Analog->Call(&g_LookY, 0);
        g_IsInputTouched |= x != g_MouseX || y != g_MouseY;
        g_Turn[0] = p_IsPlaying ? c_Gain * x : 0.f;

        SGameUpdateEvent s_Event {};
        s_Event.m_GameTimeCurrent = ZGameTime(g_Frames / 60.0);
        s_Event.m_GameTimeDelta = s_Event.m_RealTimeDelta = ZGameTime(1.0 / 60.0);
        const auto s_Before = g_IsComparing ? CopyMemory_() : std::vector<uint8_t>();
        if (p_IsPlaying) for (auto& s_Update : g_Updates[EUpdateMode::eUpdatePlayMode]) s_Update(s_Event);
        for (auto& s_Update : g_Updates[EUpdateMode::eUpdateAlways]) s_Update(s_Event);
        g_IsMemoryTouched |= g_IsComparing && CopyMemory_() != s_Before;
        g_IsReferenceKept |= g_Held != 0;
        g_Texts.clear();
        if (g_Recorder) g_Recorder->OnDraw3D(g_Renderer.Get());
    }

    void Run(int p_Frames, bool p_IsPlaying = true) { for (int i = 0; i < p_Frames; ++i) Frame(p_IsPlaying); }

    void Press(int p_Key, bool p_IsPlaying = true) {
        g_Keys[p_Key] = true;
        Run(3, p_IsPlaying); // held down: still one press
        g_Keys[p_Key] = false;
        Run(2, p_IsPlaying);
    }

    void LookAt(float p_Side) { g_Yaw = p_Side; g_Turn[0] = g_Turn[1] = 0.f; Run(2); }

    // Stops or continues every other thread: the writer, as if the disk hung.
    void HoldOtherThreads(bool p_IsHeld) {
        const HANDLE s_All = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 s_Entry { sizeof(s_Entry) };
        for (BOOL s_Has = Thread32First(s_All, &s_Entry); s_Has; s_Has = Thread32Next(s_All, &s_Entry)) {
            if (s_Entry.th32OwnerProcessID != GetCurrentProcessId() || s_Entry.th32ThreadID == GetCurrentThreadId()) continue;
            const HANDLE s_Thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, s_Entry.th32ThreadID);
            p_IsHeld ? SuspendThread(s_Thread) : ResumeThread(s_Thread);
            CloseHandle(s_Thread);
        }
        CloseHandle(s_All);
    }

    void SetStage(ESceneLoadingStage p_Stage) { g_SceneContext->m_LoadingStage = p_Stage; }

    bool StartRecorder() {
        HMODULE s_Mod = LoadLibraryA("Recorder.dll");
        if (!s_Mod) { printf("mod not loaded: %lu\n", GetLastError()); return false; }
        LARGE_INTEGER s_Value;
        QueryPerformanceFrequency(&s_Value);
        g_TicksPerSecond = s_Value.QuadPart;
        QueryPerformanceCounter(&s_Value);
        g_Ticks = s_Value.QuadPart;
        Expect(Redirect(s_Mod, "GetAsyncKeyState", &FakeKey) == 1 && Redirect(s_Mod, "GetWindowThreadProcessId", &FakeWindowProcess) == 1 &&
            Redirect(s_Mod, "GetClientRect", &FakeClientRect) == 1 && Redirect(s_Mod, "QueryPerformanceCounter", &FakeCounter) == 1,
            "the DLL gets its keys and its clock from the test");
        g_Recorder = reinterpret_cast<GetPluginInterface_t>(GetProcAddress(s_Mod, "GetPluginInterface"))();
        g_Recorder->Init();
        g_Recorder->OnEngineInitialized();
        return true;
    }

    void MakeGame() {
        FakeGameBuild();
        SetUpInterfaces();
        Functions::GetCurrentCamera = MakeFunction(Functions::GetCurrentCamera, &Camera);
        Hooks::ZUpdateEventContainer_AddDelegate = MakeHook(Hooks::ZUpdateEventContainer_AddDelegate, &AddByMode);
        Hooks::ZUpdateEventContainer_RemoveDelegate = MakeHook(Hooks::ZUpdateEventContainer_RemoveDelegate, &RemoveByMode);
        g_Sdk.Set([](IModSDK* p) { TEntityRef<ZHitman5> r = p->GetLocalPlayer(); (void)r; }, &Player);
        g_Renderer.Set([](IRenderer* p) { p->DrawText2D(ZString(std::string_view("")), SVector2(), SVector4()); }, &DrawText);
        MakeWorld(0);
        MakeCollision();
        g_ActorType = *reinterpret_cast<ZEntityType**>(g_Player.m_Mem + 8);
        Globals::GameTimeManager = static_cast<ZGameTimeManager*>(std::calloc(1, sizeof(ZGameTimeManager)));
        Globals::Hitman5Module = static_cast<ZHitman5Module*>(std::calloc(1, sizeof(ZHitman5Module)));
        g_SceneContext = static_cast<ZEntitySceneContext*>(std::calloc(1, sizeof(ZEntitySceneContext)));
        Globals::Hitman5Module->m_pEntitySceneContext = g_SceneContext;
        SetStage(ESceneLoadingStage::eLoading_ScenePlaying);
        PlaceCamera();
        g_Wall.m_Type->m_nEntityID = 0x1111222233334444;
        g_Glass.m_Type->m_nEntityID = 0x5555666677778888;
    }

    // Number, runtime id and where the head really is: what the recording has to say.
    void PrintPeople() {
        for (Person* s_Person : g_People) {
            const V h = s_Person->m_Npc.ExpectedWorld();
            printf("HEAD %d %.5f %.5f %.5f\n", reinterpret_cast<ZActor*>(s_Person->m_Npc.m_Mem)->m_nActorRuntimeId, h.x, h.y, h.z);
        }
    }

    // A box across the view line to someone, 60 % of the way there.
    void PutBetween(Person& p_Person, uint32_t p_Collidable, FakeEntity& p_Entity) {
        const SVector3 f = p_Person.m_Npc.m_World.Trans, c = c_CameraPosition;
        const float x = c.x + (f.x - c.x) * 0.6f, y = c.y + (f.y - c.y) * 0.6f;
        g_Solids.push_back({ { x - 0.05f, y - 1.f, 0.f }, { x + 0.05f, y + 1.f, 3.f }, p_Collidable, p_Entity.Ref() });
    }

    void Play() {
        Add(0.f, 8.f);                       // 1000, in the open
        PutBetween(Add(20.f, 12.f), 1, g_Wall);   // 1001
        PutBetween(Add(-20.f, 12.f), 7, g_Glass); // 1002
        Add(40.f, 9.f).m_IsAlive = false;    // 1003, dead
        *reinterpret_cast<int32_t*>(Add(-40.f, 9.f).m_Npc.X() + 0x10C) = 1; // 1004, the bones stay busy
        Add(5.f, 70.f);                      // 1005, too far for rays
        Add(5.f, 120.f);                     // 1006, too far for anything
        for (int i = 0; i < 4; ++i) Add(60.f + 8.f * i, 15.f); // 1007 to 1010
        PrintPeople();

        g_CameraCalls = 0;
        g_MouseX = 7.f;
        Run(30);
        g_IsInFront = false;
        Press(VK_F5);
        g_IsInFront = true;
        Expect(g_CameraCalls == 0 && g_Rays == 0 && g_Texts.empty(), "off until F5: no camera read, no ray, no sign, and no key from another window");
        Expect(!std::filesystem::exists("mods"), "and no file");

        Press(VK_F5);
        Expect(Shows("REC 00:00"), "F5 starts, the sign shows it");
        for (int i = 0; i < 240; ++i) {
            g_MouseX = 12.f * std::sin(i * 0.5f) * std::cos(i * 0.07f);
            g_MouseY = i % 5 - 2.f;
            Frame();
        }
        g_MouseX = g_MouseY = 0.f;
        Expect(g_Rays > 0 && g_ZeroRays > 0, "rays are cast");

        LookAt(0.f);
        Expect(Shows("0"), "the NPC at the crosshair wears its number");
        Press(VK_F6);
        Expect(Shows("VISIBLE: NPC 0, 8 m"), "F6 marks it visible");
        Expect(Shows(" deg off") && !Shows("FAR OFF"), "the message has the angle, and no warning for a mark on the crosshair");
        LookAt(20.f);
        Press(VK_F7);
        Expect(Shows("HIDDEN: NPC") && Shows("12 m"), "F7 marks the one behind the wall hidden");
        LookAt(-20.f);
        Press(VK_F8);
        Expect(Shows("PARTLY: NPC") && Shows("12 m"), "F8 marks the one behind the glass partly visible");
        LookAt(-6.f); // over 10 degrees from everyone but the first
        Press(VK_F6);
        Expect(Shows("VISIBLE: NPC 0, 8 m, 6.") && Shows("FAR OFF, mark again"), "a mark 6 degrees off says so and asks for another");
        LookAt(150.f);
        Press(VK_F6);
        Expect(Shows("nobody near the crosshair"), "a mark with nobody there says so");
        LookAt(0.f);

        Globals::GameTimeManager->m_bPaused = true;
        Press(VK_F6, false);
        Run(40, false);
        Expect(Shows("NO MARK") && Shows("REC"), "a mark in the pause says so, the recording goes on");
        Globals::GameTimeManager->m_bPaused = false;
        Run(5);

        // A level change: the game clears the scene, loads, and has other people at the same addresses.
        const int s_CallsBefore = g_CameraCalls;
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, true);
        Globals::ActorManager->m_activatedActors.m_nSize = 3;
        for (int i = 0; i < 3; ++i) Globals::ActorManager->m_activatedActors.data()[i].m_pInterfaceRef = reinterpret_cast<ZActor*>(0x10);
        Frame(); // the play update still runs once
        for (int s_Stage = 1; s_Stage < 8; ++s_Stage) { SetStage(static_cast<ESceneLoadingStage>(s_Stage)); Run(4, s_Stage > 5); }
        Expect(g_CameraCalls == s_CallsBefore, "nothing of the level is read while it goes away and loads");
        for (int i = 0; i < 3; ++i) Globals::ActorManager->m_activatedActors.data()[i].m_pInterfaceRef = reinterpret_cast<ZActor*>(g_People[i]->m_Npc.m_Mem);
        Globals::ActorManager->m_activatedActors.m_nSize = g_People.size();
        SetStage(ESceneLoadingStage::eLoading_ScenePlaying);
        Run(35);

        g_HasCamera = false; Run(5); g_HasCamera = true;
        g_HasPlayer = false; Run(6); g_HasPlayer = true;
        Globals::ActorManager->m_activatedActors.m_nSize = 0x7FFFFFFF; Run(7);
        Globals::ActorManager->m_activatedActors.m_nSize = 0; Run(8);
        Globals::ActorManager->m_activatedActors.m_nSize = g_People.size();
        g_CollisionPointer = nullptr; Run(9); g_CollisionPointer = reinterpret_cast<ZCollisionManager*>(g_Collision);
        uintptr_t& s_WallEntity = g_Solids[0].m_Entity;
        s_WallEntity = 0x123456789; Run(12); s_WallEntity = g_Wall.Ref(); // a hit that names nonsense
        Expect(true, "no camera, no player, a broken list, no collision and a broken hit are survived");

        // A clear while the loading stage goes on saying "playing".
        const int s_CallsAtClear = g_CameraCalls, s_RaysAtClear = g_Rays + g_ZeroRays;
        Hooks::ZEntitySceneContext_ClearScene->Call(g_SceneContext, false);
        Run(14);
        Expect(g_CameraCalls == s_CallsAtClear && g_Rays + g_ZeroRays == s_RaysAtClear, "after a clear nothing is read for a while, even if the stage never changed");
        Run(20);
        Expect(g_CameraCalls > s_CallsAtClear && g_Rays > s_RaysAtClear, "and then it goes on");

        Press(VK_F5);
        Sleep(200);
        Run(2);
        Expect(Shows("Saved 00:"), "F5 stops, the sign says it is saved");
        g_CameraCalls = g_Rays = 0;
        Run(8 * 60 + 5);
        Expect(g_CameraCalls == 0 && g_Rays == 0 && g_Texts.empty(), "after that nothing runs, and the sign goes away");
        Expect(!g_IsInputTouched, "the game always got its own mouse input");
        Expect(!g_IsMemoryTouched, "no byte of the NPCs, the camera and the collision manager was changed");
        Expect(!g_IsReferenceKept && g_BadInputs == 0, "every ray had clean input, and no hit's reference was kept over a frame");

        // A game whose ray function isn't the known one: a recording without rays.
        auto** s_Slot = *reinterpret_cast<uint8_t***>(g_Collision) + 20;
        *s_Slot += 16;
        Press(VK_F5);
        Run(30);
        Expect(Shows("NO RAYS: unknown ray function") && g_Rays == 0 && g_ZeroRays > 0, "an unknown ray function is never called, the sign warns");
        Press(VK_F5);
        *s_Slot -= 16;
        Sleep(200);
        Run(2);

        // The disk hangs until frames are dropped. A mark pressed then comes through later.
        Press(VK_F5);
        Run(60);
        g_IsComparing = false;
        HoldOtherThreads(true);
        for (int i = 0; i < 20000 && !Shows("frames dropped"); ++i) Frame();
        Expect(Shows("frames dropped"), "the sign warns about dropped frames");
        Press(VK_F6);
        LookAt(20.f);
        Run(20);
        const bool s_WasTold = Shows("VISIBLE: NPC");
        HoldOtherThreads(false);
        Sleep(300);
        Run(5);
        Expect(!s_WasTold && Shows("VISIBLE: NPC") && Shows("8 m"), "a mark pressed then is told when it is in the file, for the NPC of the press");

        // The mod is unloaded in the middle of it.
        delete g_Recorder;
        g_Recorder = nullptr;
        Expect(g_Removed == 2, "an unloaded mod takes both updates with it");
        printf("%s (%d failed)\n", g_Failed ? "FAILED" : "SCENE DONE", g_Failed);
    }
}

extern "C" __declspec(dllexport) int RunBench(int, char**) {
    SetUnhandledExceptionFilter(&PrintCrash);
    MakeGame();
    if (!StartRecorder()) return 1;
    Play();
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
