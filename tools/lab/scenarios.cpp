// Behaviour tests of the real AimAssist.dll: a scene with a few NPCs, a player who presses buttons and moves the mouse,
// and checks on what comes out: where the camera ends up, what input the game gets, what is drawn, what is in the ini.
// One scenario per process: bench.exe <AimAssist.dll> <scenario>. For the pictures see picture_scenes.h.
//
// Built on the benchmark's stand-in SDK. Private fields are only used to tick the mod's boxes. The DLL runs on a fake
// clock (its QueryPerformanceCounter import), so a second takes no time and every run is the same.
#ifndef SCENARIOS_ENTRY // replay.cpp builds on this file and has its own
#define SCENARIOS_ENTRY RunBench
#endif
#define RunBench RunBenchmark
#include "../perf/stand_in_sdk.cpp"
#undef RunBench

#include <cstdarg>
#include <functional>
#include <map>

#include <Glacier/ZModule.h>
#include <Glacier/ZScene.h>

#include "../recorder/fake_rays.h"

namespace {
    int g_Failed = 0;

    void Expect(bool p_Ok, const char* p_What, ...) {
        va_list s_Arguments;
        va_start(s_Arguments, p_What);
        printf("%s  ", p_Ok ? "PASS" : "FAIL");
        vprintf(p_What, s_Arguments);
        printf("\n");
        va_end(s_Arguments);
        g_Failed += !p_Ok;
    }

    // ---- The game around the mod ----

    // The user's own numbers, docs/logs/2026-12-16-nudge-test-ZHMModLoader.log: degrees per unit of look input, a turn seen
    // in the camera two frames after the mod sent it, and a hand moving the mouse at about 30 units a frame.
    constexpr float c_GainYaw = -0.06445f, c_GainPitch = -0.05816f, c_Hand = 30.f;
    constexpr const char* c_Names = "eIAKBMLookHorizontal|eIAKBMLookVertical";

    int64_t g_Ticks = 0, g_TicksPerSecond = 0;
    float g_Fps = 60.f;
    float g_ComingYaw = 0.f, g_ComingPitch = 0.f; // the turn the next frame shows
    float g_GameX = 0.f, g_GameY = 0.f; // the look input the game got this frame
    float g_ZoomFov = 0.f; // vertical render FOV in degrees, 0 = the stand-in's 60
    bool g_PanicHeld = false, g_HasCamera = true, g_HasPlayer = true;
    std::map<std::string, std::string> g_Ini;
    std::vector<uintptr_t> g_Dead;

    BOOL WINAPI FakeCounter(LARGE_INTEGER* p_Out) {
        p_Out->QuadPart = g_Ticks;
        return TRUE;
    }

    // Points the DLL's own import of QueryPerformanceCounter (steady_clock) at the fake clock.
    void TakeClock(HMODULE p_Mod) {
        LARGE_INTEGER s_Value;
        QueryPerformanceFrequency(&s_Value);
        g_TicksPerSecond = s_Value.QuadPart;
        QueryPerformanceCounter(&s_Value);
        g_Ticks = s_Value.QuadPart;

        auto* s_Base = reinterpret_cast<uint8_t*>(p_Mod);
        const auto* s_Nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(s_Base + reinterpret_cast<IMAGE_DOS_HEADER*>(s_Base)->e_lfanew);
        const auto s_Rva = s_Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
        auto* const s_Real = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("kernel32.dll"), "QueryPerformanceCounter"));
        int s_Found = 0;
        for (auto* s_Import = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(s_Base + s_Rva); s_Import->Name; ++s_Import) {
            for (auto** s_Slot = reinterpret_cast<void**>(s_Base + s_Import->FirstThunk); *s_Slot; ++s_Slot) {
                if (*s_Slot != s_Real) continue;
                DWORD s_Old;
                VirtualProtect(s_Slot, sizeof(void*), PAGE_READWRITE, &s_Old);
                *s_Slot = reinterpret_cast<void*>(&FakeCounter);
                VirtualProtect(s_Slot, sizeof(void*), s_Old, &s_Old);
                ++s_Found;
            }
        }
        Expect(s_Found == 1, "the DLL runs on the fake clock");
    }

    bool Digital(ZInputAction* p_Action, int) {
        if (g_Mod->m_UiHasFocus) return false; // the game's input is off while the menu has the mouse
        const std::string_view s_Name = p_Action->m_szName;
        return s_Name == "AimAssistAimKey" ? g_AimHeld : s_Name == "AimAssistPanicKey" && g_PanicHeld;
    }

    ZCameraEntity* Camera() { return g_HasCamera ? CurrentCamera() : nullptr; }

    TEntityRef<ZHitman5>* Player(void* p_Sdk, TEntityRef<ZHitman5>* p_Out) {
        return g_HasPlayer ? LocalPlayer(p_Sdk, p_Out) : new (p_Out) TEntityRef<ZHitman5>();
    }

    // Every virtual call on an NPC lands here; IsAlive is the only one the mod makes. An NPC owns its 64 KB.
    bool IsAlive(void* p_Actor) {
        return std::find(g_Dead.begin(), g_Dead.end(), reinterpret_cast<uintptr_t>(p_Actor) & ~0xFFFFull) == g_Dead.end();
    }

    std::string Key(const ZString& p_Section, const ZString& p_Name) {
        return std::string(p_Section.ToStringView()) + "/" + std::string(p_Name.ToStringView());
    }

    void SetUpGame() {
        static const ZString s_Empty(std::string_view(""));
        Functions::ZInputAction_Digital = MakeFunction(Functions::ZInputAction_Digital, &Digital);
        Functions::GetCurrentCamera = MakeFunction(Functions::GetCurrentCamera, &Camera);
        g_Sdk.Set([](IModSDK* p) { TEntityRef<ZHitman5> r = p->GetLocalPlayer(); (void)r; }, &Player);
        g_Sdk.Set([](IModSDK* p) { p->SetPluginSetting(nullptr, s_Empty, s_Empty, s_Empty); },
            +[](void*, void*, const ZString& p_Section, const ZString& p_Name, const ZString& p_Value) {
                g_Ini[Key(p_Section, p_Name)] = p_Value.ToStringView();
            });
        g_Sdk.Set([](IModSDK* p) { p->RemovePluginSetting(nullptr, s_Empty, s_Empty); },
            +[](void*, void*, const ZString& p_Section, const ZString& p_Name) { g_Ini.erase(Key(p_Section, p_Name)); });
        // GetPluginSetting returns a string, so its slot can't be recorded: it is the one before GetPluginSettingInt.
        g_Sdk.Set([](IModSDK* p) { p->GetPluginSettingInt(nullptr, s_Empty, s_Empty, 0); },
            +[](void*, void*, const ZString&, const ZString&, int64 p_Default) { return p_Default; });
        g_Sdk.m_Table[g_CalledSlot - 1] = reinterpret_cast<void*>(
            +[](void*, ZString* p_Out, void*, const ZString& p_Section, const ZString& p_Name, const ZString& p_Default) {
                const auto s_Entry = g_Ini.find(Key(p_Section, p_Name));
                return s_Entry == g_Ini.end() ? new (p_Out) ZString(p_Default) : new (p_Out) ZString(std::string_view(s_Entry->second));
            });
    }

    void Tick(float p_Seconds) { g_Ticks += static_cast<int64_t>(p_Seconds * static_cast<double>(g_TicksPerSecond)); }

    // The camera takes the last frame's input, the game reads this frame's through the mod.
    void ReadInput() {
        g_Yaw += g_ComingYaw;
        g_Pitch += g_ComingPitch;
        PlaceCamera();
        if (g_ZoomFov > 0.f)
            Globals::RenderManager->m_pDevice->m_Constants.cameraViewToClip.m22 = 1.f / std::tan(g_ZoomFov * 3.14159265f / 360.f);
        g_GameX = Hooks::ZInputAction_Analog->Call(&g_LookX, 0);
        g_GameY = Hooks::ZInputAction_Analog->Call(&g_LookY, 0);
        g_ComingYaw = c_GainYaw * g_GameX;
        g_ComingPitch = c_GainPitch * g_GameY;
    }

    void Draw() {
        g_LineCount = 0;
        g_Mod->OnDraw3D(g_Renderer.Get());
    }

    void Frame() {
        Tick(1.f / g_Fps);
        ReadInput();
        SGameUpdateEvent s_Event {};
        for (auto& s_Update : g_FrameUpdates) s_Update(s_Event);
        Draw();
    }

    // Pause menu: time passes and frames are drawn, the game's update doesn't run.
    void PausedFrame() {
        Tick(1.f / g_Fps);
        ReadInput();
        Draw();
    }

    void Run(float p_Seconds, const std::function<void()>& p_EachFrame = [] {}) {
        for (int i = static_cast<int>(p_Seconds * g_Fps); i > 0; --i) {
            Frame();
            p_EachFrame();
        }
    }

    // ---- The scene ----

    ZEntityType* g_EntityType = nullptr;

    // Where someone stands p_Distance from the camera, p_Side degrees to the left of straight ahead.
    SVector3 Spot(float p_Side, float p_Distance) {
        const float s_Angle = p_Side * 3.14159265f / 180.f;
        return { c_CameraPosition.x + p_Distance * std::cos(s_Angle), c_CameraPosition.y + p_Distance * std::sin(s_Angle), 0.f };
    }

    void MoveTo(Npc& p_Npc, const SVector3& p_Foot) {
        p_Npc.m_World.Trans = p_Foot;
        reinterpret_cast<ZSpatialEntity*>(p_Npc.m_Mem)->m_mTransform = p_Npc.m_World;
    }

    // Replaces the scene's NPCs. They are never moved in memory: the mod knows them by address.
    std::vector<Npc*> g_People;

    Npc& Add(const SVector3& p_Foot, Posture p_Posture = Posture::Standing) {
        static std::array<void*, 256> s_Table;
        s_Table.fill(reinterpret_cast<void*>(&IsAlive));
        Npc& s_Npc = *new Npc;
        s_Npc.Build(p_Posture, 200.f);
        MakeEntity(s_Npc, g_EntityType);
        reinterpret_cast<ZActor*>(s_Npc.m_Mem)->m_nActorRuntimeId = static_cast<int>(g_People.size()); // as in the game, used again in the next level
        *reinterpret_cast<void**>(static_cast<IActor*>(reinterpret_cast<ZActor*>(s_Npc.m_Mem))) = s_Table.data();
        MoveTo(s_Npc, p_Foot);
        auto& s_Active = Globals::ActorManager->m_activatedActors;
        s_Active.data()[g_People.size()].m_entityRef = RefOf(s_Npc);
        s_Active.data()[g_People.size()].m_pInterfaceRef = reinterpret_cast<ZActor*>(s_Npc.m_Mem);
        g_People.push_back(&s_Npc);
        s_Active.m_nSize = g_People.size();
        return s_Npc;
    }

    void Kill(Npc& p_Npc) { g_Dead.push_back(p_Npc.Actor()); }
    void BreakBones(Npc& p_Npc, bool p_Broken) { *reinterpret_cast<int32_t*>(p_Npc.X() + 0x10C) = p_Broken ? 1 : 0; }

    // Where the aimbot should aim: 6 cm over the head joint, or 1.65 m over the feet when the head can't be read.
    SVector3 Head(const Npc& p_Npc) {
        const V s_Joint = p_Npc.ExpectedWorld();
        return { s_Joint.x, s_Joint.y, s_Joint.z + 0.06f };
    }
    SVector3 OverFeet(const Npc& p_Npc) { return p_Npc.m_World.Trans + SVector3(0.f, 0.f, 1.65f); }

    // How far the crosshair's line passes from a point, in metres.
    float Miss(const SVector3& p_Point) {
        const float s_Yaw = g_Yaw * 3.14159265f / 180.f, s_Pitch = g_Pitch * 3.14159265f / 180.f;
        const SVector3 s_Forward(std::cos(s_Pitch) * std::cos(s_Yaw), std::cos(s_Pitch) * std::sin(s_Yaw), std::sin(s_Pitch));
        const SVector3 s_To = p_Point - c_CameraPosition;
        const float s_Along = s_To.x * s_Forward.x + s_To.y * s_Forward.y + s_To.z * s_Forward.z;
        return s_Along <= 0.f ? 1000.f : (s_To - s_Forward * s_Along).Length();
    }

    constexpr float c_OnHead = 0.06f; // metres, the aimbot corrects anything larger

    void ExpectOn(const SVector3& p_Point, const char* p_What) {
        const float s_Miss = Miss(p_Point);
        Expect(s_Miss < c_OnHead, "%s (%.1f cm off)", p_What, s_Miss * 100.f);
    }

    // The user's mouse reaches the game untouched, for p_Seconds. Moved back and forth, so the view stays put.
    bool MouseIsFree(float p_Seconds, const std::function<void()>& p_Step = &Frame) {
        bool s_Free = true;
        for (int i = 0; i < static_cast<int>(p_Seconds * g_Fps) / 2 * 2; ++i) {
            g_MouseX = i % 2 ? -4.f : 4.f;
            g_MouseY = i % 2 ? -2.f : 2.f;
            p_Step();
            s_Free &= g_GameX == g_MouseX && g_GameY == g_MouseY;
        }
        g_MouseX = g_MouseY = 0.f;
        p_Step(); // the camera shows the last move
        return s_Free;
    }

    void LookAhead() {
        g_Yaw = g_Pitch = g_ComingYaw = g_ComingPitch = 0.f;
        PlaceCamera();
    }

    // Aimbot ticked. Without a stored mouse speed the user moves the mouse sideways first, as the menu asks.
    void TickAimbot() {
        g_Mod->m_AimbotEnabled = true;
        for (int i = 0; i < 40; ++i) {
            g_MouseX = i % 2 ? -c_Hand : c_Hand;
            Frame();
        }
        g_MouseX = 0.f;
        Run(0.1f);
        LookAhead();
    }

    std::string GainLine(float p_Yaw, float p_Pitch, const char* p_Build = "6B128685", float p_Fov = 60.f) {
        char s_Line[200];
        snprintf(s_Line, sizeof(s_Line), "v1|%s|%.5f|%.5f|%.1f|%s", p_Build, p_Yaw, p_Pitch, p_Fov, c_Names);
        return s_Line;
    }

    // Yaw and pitch gain in the ini, 0 when there is no entry.
    std::pair<float, float> SavedGain() {
        float s_Yaw = 0.f, s_Pitch = 0.f;
        if (const auto s_Entry = g_Ini.find("gain/stored"); s_Entry != g_Ini.end())
            sscanf_s(s_Entry->second.c_str(), "v1|6B128685|%f|%f", &s_Yaw, &s_Pitch);
        return { s_Yaw, s_Pitch };
    }

    void ExpectGoodGainSaved() {
        const auto [s_Yaw, s_Pitch] = SavedGain();
        Expect(std::fabs(s_Yaw / c_GainYaw - 1.f) < 0.05f && std::fabs(s_Pitch / c_GainPitch - 1.f) < 0.05f,
            "the ini has the camera's real gain (%.5f %.5f)", s_Yaw, s_Pitch);
    }

    // Ticks the aimbot, holds the button and waits for the crosshair to be on this NPC's head.
    void LockOn(Npc& p_Npc) {
        TickAimbot();
        Expect(Miss(Head(p_Npc)) > 0.3f, "before: the crosshair is not on the head (%.2f m off)", Miss(Head(p_Npc)));
        g_AimHeld = true;
        Run(1.5f);
        ExpectOn(Head(p_Npc), "before: locked on the head");
    }

    void PressAgain() {
        g_AimHeld = false;
        Run(0.2f);
        LookAhead();
        g_AimHeld = true;
    }

    // Holding the button turned nothing, and the mouse is the user's.
    void ExpectNoAimbot(const char* p_What) {
        const float s_Yaw = g_Yaw, s_Pitch = g_Pitch;
        float s_Turned = 0.f;
        Run(0.5f, [&] { s_Turned = std::max({ s_Turned, std::fabs(g_Yaw - s_Yaw), std::fabs(g_Pitch - s_Pitch) }); });
        const bool s_Free = MouseIsFree(0.5f);
        Expect(s_Turned == 0.f && s_Free, "%s (view turned %.2f deg, mouse %s)", p_What, s_Turned, s_Free ? "free" : "taken");
    }

    // ---- What is drawn ----

    using Color = std::array<float, 4>;
    struct Line { SVector3 a, b; Color m_Color {}; };

    std::vector<Line> Lines() {
        std::vector<Line> s_Out;
        for (size_t i = 0; i + 1 < g_LineCount; i += 2) {
            const float* a = g_Lines[i].m_Values;
            const float* b = g_Lines[i + 1].m_Values;
            s_Out.push_back({ { a[0], a[1], a[2] }, { b[0], b[1], b[2] }, { a[3], a[4], a[5], a[6] } });
        }
        return s_Out;
    }

    SVector2 Pixel(const SVector3& p_Point) {
        SVector2 s_Out { -1.f, -1.f };
        WorldToScreen(nullptr, p_Point, s_Out);
        return s_Out;
    }

    // Lines [p_First, p_First + 4) are a box from the feet to 1.8 m, 0.45 as wide as high.
    bool IsBoxOn(const std::vector<Line>& p_Lines, size_t p_First, const Npc& p_Npc) {
        if (p_Lines.size() < p_First + 4) return false;
        const SVector3 s_FootPoint = p_Npc.m_World.Trans;
        const SVector2 s_Foot = Pixel(s_FootPoint), s_Top = Pixel(s_FootPoint + SVector3(0.f, 0.f, 1.8f));
        float s_Left = 1e9f, s_Right = -1e9f, s_High = 1e9f, s_Low = -1e9f;
        for (size_t i = p_First; i < p_First + 4; ++i) {
            for (const SVector3& s_Point : { p_Lines[i].a, p_Lines[i].b }) {
                const SVector2 s_Pixel = Pixel(s_Point);
                s_Left = std::min(s_Left, s_Pixel.x);
                s_Right = std::max(s_Right, s_Pixel.x);
                s_High = std::min(s_High, s_Pixel.y);
                s_Low = std::max(s_Low, s_Pixel.y);
            }
        }
        const float s_Width = (s_Foot.y - s_Top.y) * 0.45f, s_Middle = (s_Foot.x + s_Top.x) * 0.5f;
        const auto Near = [](float a, float b) { return std::fabs(a - b) < 1.5f; };
        return Near(s_Low, s_Foot.y) && Near(s_High, s_Top.y) && Near(s_Left, s_Middle - s_Width * 0.5f) &&
            Near(s_Right, s_Middle + s_Width * 0.5f);
    }

    // ---- Aimbot ----

    void FirstPress() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        float s_Worst = 0.f;
        Run(1.f, [&] { s_Worst = std::max(s_Worst, Miss(Head(s_Npc))); });
        Expect(s_Worst < c_OnHead, "stays on the head for a second (%.1f cm at worst)", s_Worst * 100.f);
        g_AimHeld = false;
        Run(0.1f);
        ExpectNoAimbot("button released: nothing turns the view");
        ExpectGoodGainSaved();
    }

    void MovingTarget() {
        Npc& s_Npc = Add(Spot(-8.f, 10.f));
        const auto Walk = [&] { MoveTo(s_Npc, s_Npc.m_World.Trans + SVector3(0.f, 1.5f / g_Fps, 0.f)); };
        TickAimbot();
        g_AimHeld = true;
        Run(1.f, Walk);
        float s_Worst = 0.f;
        Run(1.f, [&] { s_Worst = std::max(s_Worst, Miss(Head(s_Npc))); Walk(); });
        Expect(s_Worst < 0.1f, "on the head of someone walking across at 1.5 m/s (%.1f cm at worst)", s_Worst * 100.f);
    }

    void FrameRates() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        TickAimbot();
        for (const float s_Fps : { 30.f, 60.f, 165.f }) {
            g_Fps = s_Fps;
            PressAgain();
            Run(2.f);
            Expect(Miss(Head(s_Npc)) < c_OnHead, "%.0f fps: on the head (%.1f cm off)", s_Fps, Miss(Head(s_Npc)) * 100.f);
        }
    }

    void HandOnMouse() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        float s_Worst = 0.f;
        g_MouseX = 20.f;
        g_MouseY = -10.f;
        Run(1.f, [&] { s_Worst = std::max(s_Worst, Miss(Head(s_Npc))); });
        Expect(s_Worst < c_OnHead, "pulling the mouse away doesn't move the lock (%.1f cm at worst)", s_Worst * 100.f);
    }

    void TargetDies() {
        Npc& s_First = Add(Spot(5.f, 12.f));
        Npc& s_Second = Add(Spot(-7.f, 14.f));
        LockOn(s_First);
        Kill(s_First);
        Frame();
        Expect(MouseIsFree(0.12f), "right after the kill the mouse is free");
        Run(1.f);
        ExpectOn(Head(s_Second), "then on the next living NPC's head");
        Kill(s_Second);
        Frame();
        ExpectNoAimbot("nobody left: nothing turns the view");
    }

    void TargetDiesNoSwitch() {
        Npc& s_First = Add(Spot(5.f, 12.f));
        Npc& s_Second = Add(Spot(-7.f, 14.f));
        g_Mod->m_AimbotAutoSwitch = false;
        LockOn(s_First);
        Kill(s_First);
        Frame();
        ExpectNoAimbot("auto switch off: the kill ends the lock");
        PressAgain();
        Run(1.5f);
        ExpectOn(Head(s_Second), "a new press takes the next NPC");
    }

    void DeadSkipped() {
        Npc& s_Dead = Add(Spot(1.f, 8.f));
        Npc& s_Alive = Add(Spot(9.f, 12.f));
        Kill(s_Dead);
        TickAimbot();
        g_AimHeld = true;
        Run(1.5f);
        ExpectOn(Head(s_Alive), "a corpse nearer the crosshair is passed over");
    }

    void NoTarget() {
        Npc& s_Aside = Add(Spot(22.f, 12.f)); // the cone is 15 degrees to each side
        Npc& s_Far = Add(Spot(3.f, 80.f));
        TickAimbot();
        g_AimHeld = true;
        MoveTo(s_Far, Spot(180.f, 80.f));
        ExpectNoAimbot("an NPC outside the cone: nothing happens");
        MoveTo(s_Aside, Spot(180.f, 12.f));
        MoveTo(s_Far, Spot(3.f, 80.f));
        ExpectNoAimbot("one straight ahead but out of range: nothing happens");
        MoveTo(s_Aside, Spot(8.f, 12.f));
        Run(1.5f);
        ExpectOn(Head(s_Aside), "the same press locks when he walks into the cone");
    }

    void HeadReadFails() {
        Npc& s_Npc = Add(Spot(9.f, 12.f), Posture::Seated);
        Expect(Head(s_Npc).z < 1.3f, "seated: the head is well under 1.65 m (%.2f m)", Head(s_Npc).z);
        LockOn(s_Npc);
        BreakBones(s_Npc, true);
        for (int i = 0; i < 3; ++i) Frame();
        BreakBones(s_Npc, false);
        float s_Worst = 0.f;
        Run(0.5f, [&] { s_Worst = std::max(s_Worst, Miss(Head(s_Npc))); });
        Expect(s_Worst < c_OnHead, "head unreadable for 3 frames: stays on it (%.1f cm at worst)", s_Worst * 100.f);
        BreakBones(s_Npc, true);
        float s_Before = g_Pitch, s_Jump = 0.f;
        Run(1.5f, [&] { s_Jump = std::max(s_Jump, std::fabs(g_Pitch - s_Before)); s_Before = g_Pitch; });
        ExpectOn(OverFeet(s_Npc), "unreadable for good: aims 1.65 m over the feet");
        Expect(s_Jump < 1.f, "and gets there without a jump (%.2f deg in one frame at most)", s_Jump);
        BreakBones(s_Npc, false);
        Run(1.5f);
        ExpectOn(Head(s_Npc), "readable again: back on the head");
    }

    void Pause() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        MoveTo(s_Npc, s_Npc.m_World.Trans + SVector3(0.f, 1.f, 0.f));
        Frame(); // the mod has a turn ready when the game pauses
        const float s_Yaw = g_Yaw;
        for (int i = 0; i < 4; ++i) PausedFrame();
        Expect(std::fabs(g_Yaw - s_Yaw) < 5.f, "paused: at most the turn already sent (%.2f deg)", std::fabs(g_Yaw - s_Yaw));
        Expect(MouseIsFree(1.f, &PausedFrame), "paused: the mouse is free");
        ExpectNoAimbot("back in the game, button still held: no lock");
        PressAgain();
        Run(1.5f);
        ExpectOn(Head(s_Npc), "a new press locks again");
    }

    void LevelChange() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        g_Mod->m_EspEnabled = true;
        g_Mod->m_SkeletonEnabled = true;
        Run(0.1f);
        Expect(!Lines().empty(), "before: boxes and skeletons are drawn");
        Hooks::ZEntitySceneContext_ClearScene->Call(nullptr, true);
        Frame();
        ExpectNoAimbot("scene cleared: the lock ends, whoever is still there");
        Globals::ActorManager->m_activatedActors.m_nSize = 0;
        for (Npc* s_Old : g_People) VirtualFree(s_Old->m_Mem, 0, MEM_RELEASE);
        g_People.clear();
        Run(0.5f);
        Expect(Lines().empty(), "old NPCs' memory gone: nothing is drawn, no crash");
        Npc& s_New = Add(Spot(-6.f, 10.f));
        PressAgain();
        Run(1.5f);
        ExpectOn(Head(s_New), "new scene: a new press locks");
    }

    void PanicKey() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        g_PanicHeld = true;
        Frame();
        g_PanicHeld = false;
        MoveTo(s_Npc, s_Npc.m_World.Trans + SVector3(0.f, 1.f, 0.f));
        Frame();
        ExpectNoAimbot("End pressed: the lock is gone");
        PressAgain();
        ExpectNoAimbot("and a new press does nothing");
    }

    void MenuOpens() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        g_Mod->m_UiHasFocus = true;
        MoveTo(s_Npc, s_Npc.m_World.Trans + SVector3(0.f, 1.f, 0.f));
        Frame();
        ExpectNoAimbot("menu open: nothing turns the view");
        g_Mod->OnDrawUI(false); // any ImGui call ends the program
        Expect(!g_Mod->m_UiHasFocus, "menu closed: nothing drawn");
        ExpectNoAimbot("button still held: no lock");
        PressAgain();
        Run(1.5f);
        ExpectOn(Head(s_Npc), "a new press locks again");
    }

    void NoCameraNoPlayer() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        g_Mod->m_EspEnabled = true;
        Run(0.1f);
        Expect(IsBoxOn(Lines(), 0, s_Npc), "before: his box is drawn");
        g_HasCamera = false;
        Frame();
        ExpectNoAimbot("no camera: the lock ends, no crash");
        Expect(Lines().empty(), "no camera: no box");
        g_HasCamera = true;
        PressAgain();
        Run(1.5f);
        ExpectOn(Head(s_Npc), "camera back: a new press locks");
        g_HasPlayer = false;
        Frame();
        ExpectNoAimbot("no player: the lock ends, no crash");
        Expect(Lines().empty(), "no player: no box");
    }

    // ---- The stored gain ----

    // Presses and returns how far the view went the wrong way, in degrees, before it landed.
    float WrongWay(float p_Seconds) {
        float s_Wrong = 0.f;
        g_AimHeld = true;
        Run(p_Seconds, [&] { s_Wrong = std::max({ s_Wrong, -g_Yaw, g_Pitch }); });
        return s_Wrong;
    }

    void StoredGain() {
        Expect(SavedGain().first != 0.f, "before: a gain is in the ini");
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        g_Mod->m_AimbotEnabled = true;
        Run(0.1f); // no mouse moves first: the mouse speed is stored too
        const float s_Wrong = WrongWay(0.5f);
        ExpectOn(Head(s_Npc), "on the head half a second after the first press of the launch");
        Expect(s_Wrong < 0.1f, "straight there, nothing measured first (%.2f deg the wrong way)", s_Wrong);
        g_AimHeld = false;
        Run(0.2f);
        ExpectGoodGainSaved();
    }

    void StoredGainWrong() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        g_Mod->m_AimbotEnabled = true;
        Run(0.1f);
        const float s_Wrong = WrongWay(1.f);
        Expect(s_Wrong > 0.1f && s_Wrong < 5.f, "a gain with the wrong sign is stopped soon (%.2f deg the wrong way)", s_Wrong);
        g_AimHeld = false;
        Run(0.2f);
        Expect(SavedGain().first == 0.f, "and deleted from the ini");
        LookAhead();
        g_AimHeld = true;
        Run(1.5f);
        ExpectOn(Head(s_Npc), "the next press measures it and lands");
        g_AimHeld = false;
        Run(0.2f);
        ExpectGoodGainSaved();
    }

    // An entry that can't be used, for any reason: deleted at the start, and the first press works as if it was never there.
    void StoredGainRefused() {
        Expect(!g_Ini.contains("gain/stored"), "deleted from the ini at the start");
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        LockOn(s_Npc);
        g_AimHeld = false;
        Run(0.2f);
        ExpectGoodGainSaved();
    }

    void ScopeZoom() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        g_ZoomFov = 20.f;
        g_Mod->m_AimbotEnabled = true;
        Run(0.1f);
        g_AimHeld = true;
        Run(1.f);
        g_AimHeld = false;
        Run(0.2f);
        Expect(SavedGain().first == 0.f, "a gain measured at another zoom is dropped");
        LookAhead();
        g_AimHeld = true;
        Run(1.5f);
        ExpectOn(Head(s_Npc), "the next press measures it and lands");
    }

    // ---- ESP ----

    void Boxes() {
        Npc& s_Npc = Add(Spot(5.f, 12.f));
        Npc& s_Dead = Add(Spot(-5.f, 12.f));
        Npc& s_Far = Add(Spot(-10.f, 75.f));
        Add(Spot(180.f, 10.f));
        Kill(s_Dead);
        Run(0.1f);
        Expect(Lines().empty(), "ESP off: nothing is drawn");
        g_Mod->m_EspEnabled = true;
        Frame();
        Expect(Lines().size() == 4 && IsBoxOn(Lines(), 0, s_Npc), "one box, on the living NPC in range: %zu lines", Lines().size());
        MoveTo(s_Npc, Spot(-3.f, 20.f));
        Frame();
        Expect(Lines().size() == 4 && IsBoxOn(Lines(), 0, s_Npc), "the box follows him the same frame");
        MoveTo(s_Far, Spot(-10.f, 40.f));
        Frame();
        Expect(Lines().size() == 8 && IsBoxOn(Lines(), 4, s_Far), "the far one walks into range: a second box");
        Kill(s_Npc);
        Frame();
        Expect(Lines().size() == 4 && IsBoxOn(Lines(), 0, s_Far), "a dead NPC loses his box");
        g_Mod->m_EspEnabled = false;
        Frame();
        Expect(Lines().empty(), "ESP off again: nothing is drawn");
    }

    void EspPause() {
        Npc& s_Npc = Add(Spot(5.f, 12.f));
        g_Mod->m_EspEnabled = true;
        g_Mod->m_SkeletonEnabled = true;
        g_Mod->m_Ui.m_Tracers = true;
        Run(0.1f);
        Expect(Lines().size() == 20 && IsBoxOn(Lines(), 0, s_Npc), "before: box, tracer and skeleton (%zu lines)", Lines().size());
        for (int i = 0; i < 6; ++i) PausedFrame();
        Expect(Lines().size() == 20, "a 0.1 s hitch: still drawn");
        for (int i = 0; i < 9; ++i) PausedFrame();
        Expect(Lines().empty(), "0.25 s without a game update: nothing left on a loading screen (%zu lines)", Lines().size());
    }

    // The joints the figure's 15 lines join, as bone IDs of the headbone test's rig.
    constexpr std::pair<int, int> c_Bones[] = { { 7, 5 }, { 5, 4 }, { 4, 1 }, { 4, 25 }, { 25, 29 }, { 29, 33 }, { 4, 50 }, { 50, 54 },
        { 54, 58 }, { 1, 8 }, { 8, 12 }, { 12, 13 }, { 1, 16 }, { 16, 20 }, { 20, 21 } };

    void Skeletons() {
        for (const Posture s_Posture : { Posture::Standing, Posture::Seated }) {
            Npc& s_Npc = Add(Spot(s_Posture == Posture::Standing ? 6.f : -6.f, 12.f), s_Posture);
            g_Mod->m_EspEnabled = true;
            g_Mod->m_SkeletonEnabled = true;
            Run(0.1f);
            const auto s_Lines = Lines();
            const auto s_Joint = [&](int p_Id) { return s_Npc.WorldOf(s_Npc.ModelOf(s_Npc.RigOf(p_Id))); };
            int s_Right = 0;
            for (const auto& [s_From, s_To] : c_Bones)
                s_Right += std::any_of(s_Lines.begin(), s_Lines.end(),
                    [&](const Line& l) { return Dist(l.a, s_Joint(s_From)) < 0.001f && Dist(l.b, s_Joint(s_To)) < 0.001f; });
            Expect(s_Right == 15, "%s: %d of 15 lines between the right joints", s_Posture == Posture::Standing ? "standing" : "seated", s_Right);
            BreakBones(s_Npc, true);
            for (int i = 0; i < 3; ++i) Frame();
            Expect(Lines().size() == 19, "bones unreadable for 3 frames: figure and box still there");
            Run(0.1f);
            Expect(Lines().size() == 4, "unreadable for longer: only the box (%zu lines)", Lines().size());
            Kill(s_Npc);
            Frame();
            Expect(Lines().empty(), "dead: neither");
        }
    }

    void Tracers() {
        g_Mod->m_EspEnabled = true;
        g_Mod->m_Ui.m_Tracers = true;
        Npc& s_Npc = Add(Spot(5.f, 12.f));
        Frame();
        const auto s_Ahead = Lines();
        Expect(s_Ahead.size() == 5 && Dist(s_Ahead[4].b, s_Npc.m_World.Trans) < 0.001f, "ahead: ends at his feet");
        const SVector2 s_Start = s_Ahead.size() == 5 ? Pixel(s_Ahead[4].a) : SVector2 {};
        Expect(std::fabs(s_Start.x - g_Width / 2) < 2.f && s_Start.y > c_Height * 0.98f, "starts at the bottom middle");
        // 6 m up: above the camera, where "up" and "behind" pull the line to different halves of the screen.
        for (const auto& [s_Side, s_Height] : { std::pair { 90.f, 0.f }, { -90.f, 0.f }, { 150.f, 0.f }, { -150.f, 0.f }, { 150.f, 6.f }, { -150.f, 6.f } }) {
            MoveTo(s_Npc, Spot(s_Side, 10.f) + SVector3(0.f, 0.f, s_Height));
            Frame();
            const auto s_Lines = Lines();
            const SVector2 s_End = s_Lines.size() == 1 ? Pixel(s_Lines[0].b) : SVector2 { -1.f, -1.f };
            const bool s_OwnSide = s_Side > 0.f ? s_End.x >= 0.f && s_End.x < g_Width / 2 : s_End.x > g_Width / 2;
            Expect(s_OwnSide && s_End.y > c_Height / 2, "%.0f deg to the %s, %.0f m up: ends on his side, lower half", std::fabs(s_Side),
                s_Side > 0.f ? "left" : "right", s_Height);
        }
        Kill(s_Npc);
        Frame();
        Expect(Lines().empty(), "dead: no line");
    }

    // ---- Active track ----

    std::vector<Solid> SolidPeople() {
        std::vector<Solid> s_Solids;
        for (const Npc* s_Npc : g_People) {
            const SVector3 f = s_Npc->m_World.Trans;
            s_Solids.push_back({ { f.x - 0.3f, f.y - 0.3f, f.z }, { f.x + 0.3f, f.y + 0.3f, f.z + 1.9f }, 13, 0 });
        }
        return s_Solids;
    }

    constexpr uint32_t c_Wall = 1, c_Glass = 7; // STATIC, STATIC_TRANSPARENT

    // A post on the view line to someone's head, 60 % of the way there.
    Solid Between(const Npc& p_Npc, uint32_t p_Collidable) {
        const SVector3 f = p_Npc.m_World.Trans, c = c_CameraPosition;
        const float x = c.x + (f.x - c.x) * 0.6f, y = c.y + (f.y - c.y) * 0.6f;
        return { { x - 0.1f, y - 0.1f, 0.f }, { x + 0.1f, y + 0.1f, 3.f }, p_Collidable, 0 };
    }

    // The box colour is like neither of the chams' two. Their opacity is for the glow, so the lines must not take it.
    constexpr Color c_BoxColor { 1.f, 1.f, 1.f, 0.8f }, c_SeenColor { 0.f, 1.f, 0.f, 0.8f }, c_HiddenColor { 1.f, 0.f, 0.f, 0.8f };

    const char* NameOf(const Color& p_Color) {
        return p_Color == c_BoxColor ? "box" : p_Color == c_SeenColor ? "seen" : p_Color == c_HiddenColor ? "hidden" : "another";
    }

    ZEntitySceneContext* g_Scene = nullptr;

    // ESP, tracers and active track on, in a level that has been playing for a while.
    void StartTracking(ActiveTrack p_Track) {
        MakeCollision();
        g_Scene = static_cast<ZEntitySceneContext*>(std::calloc(1, sizeof(ZEntitySceneContext)));
        g_Scene->m_LoadingStage = ESceneLoadingStage::eLoading_ScenePlaying;
        Globals::Hitman5Module = static_cast<ZHitman5Module*>(std::calloc(1, sizeof(ZHitman5Module)));
        Globals::Hitman5Module->m_pEntitySceneContext = g_Scene;
        std::copy(c_BoxColor.begin(), c_BoxColor.end(), g_Mod->m_EspColor);
        g_Mod->m_Ui.m_ChamsColors = { { 0.f, 1.f, 0.f, 0.1f }, { 1.f, 0.f, 0.f, 0.2f } };
        g_Mod->m_EspEnabled = true;
        g_Mod->m_Ui.m_Tracers = true;
        g_Mod->m_Ui.m_ActiveTrack = p_Track;
        Run(0.5f);
    }

    // The lines from the bottom middle of the screen to someone's feet.
    std::vector<Line> TracersTo(const Npc& p_Npc) {
        const auto Near = [](const SVector2& a, const SVector2& b) { return std::hypot(a.x - b.x, a.y - b.y) < 4.f; };
        std::vector<Line> s_Lines = Lines();
        std::erase_if(s_Lines, [&](const Line& l) {
            return !Near(Pixel(l.a), { g_Width / 2.f, c_Height * 0.9975f }) || !Near(Pixel(l.b), Pixel(p_Npc.m_World.Trans));
        });
        return s_Lines;
    }

    bool HasLine(const Npc& p_Npc, const Color& p_Color, size_t p_Count = 1) {
        const auto s_Lines = TracersTo(p_Npc);
        return s_Lines.size() == p_Count && std::all_of(s_Lines.begin(), s_Lines.end(), [&](const Line& l) { return l.m_Color == p_Color; });
    }

    void ExpectLine(const Npc& p_Npc, const Color& p_Color, const char* p_What, size_t p_Count = 1) {
        const auto s_Lines = TracersTo(p_Npc);
        Expect(HasLine(p_Npc, p_Color, p_Count), "%s: %s colour (%zu lines, %s)", p_What, NameOf(p_Color), s_Lines.size(),
            s_Lines.empty() ? "none" : NameOf(s_Lines[0].m_Color));
    }

    void TrackAimed() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        Npc& s_Other = Add(Spot(-14.f, 14.f));
        StartTracking(ActiveTrack::Aimed);
        ExpectLine(s_Npc, c_BoxColor, "nobody locked");
        Expect(g_Rays == 0, "and no ray is cast");
        LockOn(s_Npc);
        ExpectLine(s_Npc, c_SeenColor, "locked, in the open");
        ExpectLine(s_Other, c_BoxColor, "somebody else in the open");

        const auto With = [&](const Solid& p_Solid) { g_Solids = { p_Solid }; Frame(); };
        With(Between(s_Npc, c_Wall));
        ExpectLine(s_Npc, c_HiddenColor, "behind a wall, one frame later");
        With(Between(s_Npc, c_Glass));
        ExpectLine(s_Npc, c_SeenColor, "behind glass");
        Solid s_Low = Between(s_Npc, c_Wall);
        s_Low.m_High.z = 1.4f;
        With(s_Low);
        ExpectLine(s_Npc, c_SeenColor, "only the body is covered");
        g_Solids.clear();

        const auto Put = [&](Npc& p_Who, float p_Side, float p_Distance) { MoveTo(p_Who, Spot(p_Side, p_Distance)); Frame(); };
        Put(s_Other, 9.f, 6.f);
        ExpectLine(s_Npc, c_HiddenColor, "somebody stands in the way");
        Put(s_Other, 14.f, 6.f);
        ExpectLine(s_Npc, c_SeenColor, "he is half a metre beside the line");
        const SVector3 s_Head = Head(s_Npc), s_Way = s_Head - c_CameraPosition;
        const float s_Behind = 0.15f / std::hypot(s_Way.x, s_Way.y);
        MoveTo(s_Other, { s_Head.x + s_Way.x * s_Behind, s_Head.y + s_Way.y * s_Behind, 0.f });
        Frame();
        const auto s_Both = TracersTo(s_Npc); // his own line may end so close that it counts
        Expect(std::ranges::any_of(s_Both, [](const Line& l) { return l.m_Color == c_SeenColor; }), "he is right behind the head: seen colour");
        Put(s_Other, -14.f, 14.f);
        Npc& s_Seated = Add(Spot(9.f, 6.f), Posture::Seated);
        Frame();
        ExpectLine(s_Npc, c_SeenColor, "somebody sits in front");
        BreakBones(s_Seated, true);
        Frame();
        ExpectLine(s_Npc, c_HiddenColor, "whose height can't be read: no guess");
        MoveTo(s_Seated, Spot(-20.f, 14.f));

        BreakBones(s_Npc, true);
        Frame();
        ExpectLine(s_Npc, c_BoxColor, "the head can't be read");
        BreakBones(s_Npc, false);
        Frame();
        ExpectLine(s_Npc, c_SeenColor, "it can again");

        MoveTo(s_Seated, Spot(180.f, 20.f));
        MoveTo(s_Other, Spot(-4.f, 14.f)); // the next target is looked for in 15 degrees around the crosshair
        g_Solids = { Between(s_Other, c_Wall) };
        Kill(s_Npc);
        Frame();
        ExpectLine(s_Other, c_BoxColor, "the locked one dies, the next isn't locked yet");
        Run(1.f);
        ExpectOn(Head(s_Other), "then the next one is");
        ExpectLine(s_Other, c_HiddenColor, "and gets his own colour");
        g_AimHeld = false;
        Run(0.05f);
        ExpectLine(s_Other, c_BoxColor, "button let go");
        Expect(g_Held == 0 && g_BadInputs == 0, "every ray had clean input, and nothing of a hit is kept");
    }

    // A crowd on an arc, every other one behind a post.
    struct Crowd {
        std::vector<Npc*> m_Npcs;
        size_t m_First = 0; // the first one behind a post

        bool IsCovered(size_t i) const { return i % 2 == m_First; }
        void PutPosts() {
            g_Solids.clear();
            for (size_t i = 0; i < m_Npcs.size(); ++i) if (IsCovered(i)) g_Solids.push_back(Between(*m_Npcs[i], c_Wall));
        }
        size_t CountRight() const {
            size_t s_Right = 0;
            for (size_t i = 0; i < m_Npcs.size(); ++i) s_Right += HasLine(*m_Npcs[i], IsCovered(i) ? c_HiddenColor : c_SeenColor);
            return s_Right;
        }
    };

    void TrackEveryone() {
        Crowd s_Crowd;
        for (int i = 0; i < 24; ++i) s_Crowd.m_Npcs.push_back(&Add(Spot(i < 13 ? 1.5f + 3.f * i : -4.5f - 3.f * (i - 13), 12.f)));
        const size_t s_Count = s_Crowd.m_Npcs.size();
        s_Crowd.PutPosts();
        StartTracking(ActiveTrack::Everyone);
        Expect(s_Crowd.CountRight() == s_Count, "a crowd: %zu of %zu lines in the right colour", s_Crowd.CountRight(), s_Count);

        for (const float s_Fps : { 30.f, 60.f, 165.f }) {
            g_Fps = s_Fps;
            Run(0.2f);
            s_Crowd.m_First = 1 - s_Crowd.m_First;
            s_Crowd.PutPosts();
            int s_Before = g_Rays, s_Most = 0;
            const int s_Updates = static_cast<int>(0.1f * s_Fps + 0.01f);
            for (int i = 0; i < s_Updates; ++i) {
                Frame();
                s_Most = std::max(s_Most, g_Rays - s_Before);
                s_Before = g_Rays;
            }
            Expect(s_Crowd.CountRight() == s_Count, "%.0f fps: all posts moved, 0.1 s later %zu of %zu are right", s_Fps, s_Crowd.CountRight(), s_Count);
            const int s_Budget = (static_cast<int>(s_Count) + s_Updates - 2) / (s_Updates - 1);
            Expect(s_Most > 0 && s_Most <= s_Budget, "%.0f fps: at most %d rays an update (%d allowed)", s_Fps, s_Most, s_Budget);
        }

        for (int i = 0; i < 30; ++i) PausedFrame();
        s_Crowd.m_First = 1 - s_Crowd.m_First;
        s_Crowd.PutPosts();
        Frame();
        Expect(s_Crowd.CountRight() == s_Count, "all posts moved in a pause: %zu of %zu are right in the first frame", s_Crowd.CountRight(), s_Count);

        g_Fps = 60.f;
        Npc& s_Locked = *s_Crowd.m_Npcs[0];
        TickAimbot();
        g_AimHeld = true;
        Run(1.f);
        ExpectOn(Head(s_Locked), "one of them is locked");
        s_Crowd.m_First = 1;
        s_Crowd.PutPosts();
        Frame();
        ExpectLine(s_Locked, c_SeenColor, "his line is thicker and right one frame later", 3);
        const auto s_Lines = TracersTo(s_Locked);
        const auto Gap = [&](size_t i, bool p_IsEnd) {
            const SVector2 a = Pixel(p_IsEnd ? s_Lines[i].b : s_Lines[i].a), b = Pixel(p_IsEnd ? s_Lines[i + 1].b : s_Lines[i + 1].a);
            return std::hypot(a.x - b.x, a.y - b.y);
        };
        bool s_IsEven = s_Lines.size() == 3;
        for (size_t i = 0; s_IsEven && i < 2; ++i) s_IsEven = std::fabs(Gap(i, false) - 1.f) < 0.05f && std::fabs(Gap(i, true) - 1.f) < 0.05f;
        Expect(s_IsEven, "three lines, one pixel apart at both ends");
        Run(0.1f);
        ExpectLine(*s_Crowd.m_Npcs[1], c_HiddenColor, "his neighbour's isn't thicker");
        Expect(g_Held == 0 && g_BadInputs == 0, "every ray had clean input, and nothing of a hit is kept");
    }

    // Median microseconds of one game update, without the made-up rays.
    double UpdateCost() {
        std::vector<double> s_Costs(600);
        for (double& s_Cost : s_Costs) {
            Tick(1.f / g_Fps);
            SGameUpdateEvent s_Event {};
            const double s_Rays = g_RayTime, s_Start = Now();
            for (auto& s_Update : g_FrameUpdates) s_Update(s_Event);
            s_Cost = Now() - s_Start - (g_RayTime - s_Rays);
        }
        std::ranges::nth_element(s_Costs, s_Costs.begin() + 300);
        return s_Costs[300];
    }

    // More people than there are lines, and the locked one is the farthest.
    void TrackCrowd() {
        for (int i = 0; i < 130; ++i) Add(Spot(120.f + 0.9f * i, 8.f + 0.1f * (i % 30)));
        Npc& s_Far = Add(Spot(3.f, 45.f));
        StartTracking(ActiveTrack::Everyone);
        Expect(TracersTo(s_Far).empty(), "130 people nearer: no line to the farthest");
        TickAimbot();
        g_AimHeld = true;
        Run(1.f);
        ExpectOn(Head(s_Far), "locked all the same");
        ExpectLine(s_Far, c_SeenColor, "then he has one", 3);
        Expect(Lines().size() <= 4 + 100 + 3, "and no more than one line over the limit (%zu)", Lines().size());

        const int s_Before = g_Rays;
        const double s_With = UpdateCost();
        const double s_Rays = (g_Rays - s_Before) / 600.;
        g_Mod->m_Ui.m_ActiveTrack = ActiveTrack::Off;
        Draw();
        printf("      one update at 60 fps: %.1f us with everyone tracked, %.1f us without, and %.1f rays\n", s_With, UpdateCost(), s_Rays);
    }

    void TrackLevel() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        Npc& s_High = Add(Spot(-9.f, 8.f) + SVector3(0.f, 0.f, 2.f));
        s_High.m_World.XAxis = s_High.m_World.XAxis * -1.f; // turned round: his head is farther away than his feet
        s_High.m_World.YAxis = s_High.m_World.YAxis * -1.f;
        MoveTo(s_High, s_High.m_World.Trans);
        StartTracking(ActiveTrack::Everyone);
        ExpectLine(s_Npc, c_SeenColor, "before");
        ExpectLine(s_High, c_SeenColor, "higher up, where the line passes his own body");

        // The next level has somebody else with the same number, behind a wall.
        Hooks::ZEntitySceneContext_ClearScene->Call(nullptr, true);
        g_People.clear();
        Npc& s_New = Add(Spot(-6.f, 10.f));
        g_Solids = { Between(s_New, c_Wall) };
        const int s_Before = g_Rays + g_ZeroRays;
        bool s_IsQuiet = true;
        for (int i = 0; i < 14; ++i) { Frame(); s_IsQuiet = s_IsQuiet && HasLine(s_New, c_BoxColor); }
        Expect(s_IsQuiet && g_Rays + g_ZeroRays == s_Before, "level cleared: box colour and no rays for 14 updates");
        g_Scene->m_LoadingStage = static_cast<ESceneLoadingStage>(3);
        Run(0.5f);
        Expect(g_Rays + g_ZeroRays == s_Before, "nor while the next one loads");
        g_Scene->m_LoadingStage = ESceneLoadingStage::eLoading_ScenePlaying;
        Run(0.5f);
        ExpectLine(s_New, c_HiddenColor, "it plays");

        g_CollisionPointer = nullptr;
        Frame();
        ExpectLine(s_New, c_BoxColor, "no collision manager, no crash");
        g_CollisionPointer = reinterpret_cast<ZCollisionManager*>(g_Collision);
        Frame();
        ExpectLine(s_New, c_HiddenColor, "it is back");
        auto** s_Slot = *reinterpret_cast<uint8_t***>(g_Collision) + 20;
        *s_Slot += 16;
        const int s_Known = g_Rays + g_ZeroRays;
        Run(0.2f);
        ExpectLine(s_New, c_BoxColor, "a ray function that isn't the known one");
        Expect(g_Rays + g_ZeroRays == s_Known, "is never called");
        *s_Slot -= 16;
        g_HasCamera = false;
        Run(0.1f);
        g_HasCamera = true;
        Frame();
        ExpectLine(s_New, c_HiddenColor, "the camera was gone and is back");
    }

    void TrackOff() {
        Npc& s_Npc = Add(Spot(9.f, 12.f));
        const auto CountRays = [] { const int s_Before = g_Rays + g_ZeroRays; Run(0.2f); return g_Rays + g_ZeroRays - s_Before; };
        StartTracking(ActiveTrack::Off);
        ExpectLine(s_Npc, c_BoxColor, "off");
        Expect(CountRays() == 0, "off: no rays");
        g_Mod->m_Ui.m_ActiveTrack = ActiveTrack::Everyone;
        Run(0.2f);
        ExpectLine(s_Npc, c_SeenColor, "everyone");
        g_Mod->m_Ui.m_ActiveTrack = ActiveTrack::Off;
        Draw();
        ExpectLine(s_Npc, c_BoxColor, "off again, at once");
        g_Mod->m_Ui.m_ActiveTrack = ActiveTrack::Everyone;
        g_Mod->m_Ui.m_Tracers = false;
        Run(0.1f);
        Expect(CountRays() == 0, "tracers off: no rays");
        g_Mod->m_Ui.m_Tracers = true;
        Run(0.2f);
        g_Mod->m_EspEnabled = false;
        Run(0.1f);
        Expect(CountRays() == 0, "ESP off: no rays");

        // Two people, so only one of them is asked in the first update.
        Npc& s_Second = Add(Spot(-9.f, 12.f));
        g_Mod->m_EspEnabled = true;
        Run(0.2f);
        g_Mod->m_EspEnabled = false;
        Run(0.1f);
        g_Solids = { Between(s_Npc, c_Wall), Between(s_Second, c_Wall) };
        g_Mod->m_EspEnabled = true;
        Frame();
        Expect(!HasLine(s_Npc, c_SeenColor) && !HasLine(s_Second, c_SeenColor), "ESP on again: nobody has the colour from before");
    }

    struct Scenario {
        const char* m_Name;
        void (*m_Run)();
        std::string m_Gain; // [gain] stored in the ini at the start, "" = none
    };

    const std::string c_StoredURef = "u1|6B128685|30|eIAKBMLookHorizontal";

    const Scenario c_Scenarios[] = {
        { "first-press", &FirstPress },
        { "moving-target", &MovingTarget },
        { "frame-rates", &FrameRates },
        { "hand-on-mouse", &HandOnMouse },
        { "target-dies", &TargetDies },
        { "target-dies-no-switch", &TargetDiesNoSwitch },
        { "dead-skipped", &DeadSkipped },
        { "no-target", &NoTarget },
        { "head-read-fails", &HeadReadFails },
        { "pause", &Pause },
        { "level-change", &LevelChange },
        { "panic-key", &PanicKey },
        { "menu-opens", &MenuOpens },
        { "no-camera", &NoCameraNoPlayer },
        { "stored-gain", &StoredGain, GainLine(c_GainYaw, c_GainPitch) },
        { "stored-gain-wrong", &StoredGainWrong, GainLine(-c_GainYaw, c_GainPitch) },
        { "stored-gain-old-build", &StoredGainRefused, GainLine(c_GainYaw, c_GainPitch, "6A000000") },
        { "stored-gain-garbage", &StoredGainRefused, "v1|6B128685|nan|-0.05816|60|eIAKBMLookHorizontal|eIAKBMLookVertical" },
        { "scope-zoom", &ScopeZoom, GainLine(c_GainYaw, c_GainPitch) },
        { "boxes", &Boxes },
        { "esp-pause", &EspPause },
        { "skeletons", &Skeletons },
        { "tracers", &Tracers },
        { "track-aimed", &TrackAimed },
        { "track-everyone", &TrackEveryone },
        { "track-crowd", &TrackCrowd },
        { "track-level", &TrackLevel },
        { "track-off", &TrackOff },
    };

    bool StartGame(const char* p_Mod, const std::string& p_Gain) {
        SetUnhandledExceptionFilter(&PrintCrash);
        FakeGameBuild();
        SetUpInterfaces();
        SetUpGame();
        MakeWorld(0);
        g_EntityType = *reinterpret_cast<ZEntityType**>(g_Player.m_Mem + 8);
        PlaceCamera();
        if (!p_Gain.empty()) {
            g_Ini["gain/stored"] = p_Gain;
            g_Ini["gain/uref"] = c_StoredURef;
        }
        return StartMod(p_Mod, &TakeClock);
    }
}

#include "picture_scenes.h"

extern "C" __declspec(dllexport) int SCENARIOS_ENTRY(int argc, char** argv) {
    const std::string_view s_Name = argc > 2 ? argv[2] : "";
    if (s_Name == "picture" && argc < 5) return PictureScenes::List();
    if (s_Name == "picture") {
        const int s_Code = StartGame(argv[1], "") ? PictureScenes::Run(argv[3], argv[4]) : 1;
        fflush(stdout);
        TerminateProcess(GetCurrentProcess(), s_Code);
    }

    const auto* s_Scenario = std::find_if(std::begin(c_Scenarios), std::end(c_Scenarios), [&](const Scenario& s) { return s_Name == s.m_Name; });
    if (s_Scenario == std::end(c_Scenarios)) {
        printf("no such scenario\n");
        return 2;
    }
    if (!StartGame(argv[1], s_Scenario->m_Gain)) return 1;

    printf("%s\n", s_Scenario->m_Name);
    s_Scenario->m_Run();
    printf("%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
