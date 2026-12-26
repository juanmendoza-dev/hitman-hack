#include "Recorder.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <string_view>

#include "Globals.h"
#include "Hooks.h"
#include "IRenderer.h"
#include "Logging.h"
#include "Glacier/ZGameLoopManager.h"
#include "Glacier/ZGameTime.h"
#include "Glacier/ZModule.h"
#include "Glacier/ZRender.h"
#include "Glacier/ZScene.h"
#include "RecordHeader.h"

using namespace Record;

namespace {
    // Order of Recorder::Key. The game's own key list has F1, F3 and F4, the SDK F11, FreeCam F9.
    constexpr std::array<int, 4> c_Keys { VK_F5, VK_F6, VK_F7, VK_F8 };

    constexpr std::string_view c_LookX = "eIAKBMLookHorizontal";
    constexpr std::string_view c_LookY = "eIAKBMLookVertical";

    constexpr uint64_t c_MarkMaxAge = 500'000;  // microseconds a mark waits for a frame, in a pause none comes
    constexpr uint64_t c_RenderMaxAge = 250'000;
    constexpr int c_SettleUpdates = 15;        // in a row with the scene playing, after it was cleared
    constexpr int c_BoneWarningFrames = 120;    // in a row with NPCs near and not one skeleton
    constexpr float c_FarMark = 3.f;            // degrees off the crosshair, over that it may be the wrong NPC. An estimate
    constexpr std::chrono::seconds c_ResultTime(8); // the sign stays after the stop

    constexpr float c_SignTop = 0.03f; // of the screen's height
    constexpr float c_LineHeight = 26.f;
    const SVector4 c_White(1.f, 1.f, 1.f, 1.f);
    const SVector4 c_Red(1.f, 0.25f, 0.2f, 1.f);
    const SVector4 c_Yellow(1.f, 0.85f, 0.2f, 1.f);

    bool IsGameInFront() {
        DWORD s_Process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &s_Process);
        return s_Process == GetCurrentProcessId();
    }

    bool IsDown(int p_Key) {
        return (GetAsyncKeyState(p_Key) & 0x8000) != 0;
    }

    uint8_t ReadLoadingStage() {
        const ZHitman5Module* s_Module = Globals::Hitman5Module;
        return s_Module && s_Module->m_pEntitySceneContext
            ? static_cast<uint8_t>(s_Module->m_pEntitySceneContext->m_LoadingStage) : 0xFF;
    }

    bool IsScenePlaying() {
        return ReadLoadingStage() == static_cast<uint8_t>(ESceneLoadingStage::eLoading_ScenePlaying);
    }

    std::filesystem::path GameFolder() {
        std::array<wchar_t, 1024> s_Path {};
        GetModuleFileNameW(nullptr, s_Path.data(), static_cast<DWORD>(s_Path.size() - 1));
        return std::filesystem::path(s_Path.data()).parent_path();
    }

    std::string BoneFailNames() {
        std::string s_Names;

        for (size_t i = 0; i < static_cast<size_t>(BoneFail::Count); ++i) {
            std::string s_Name = BoneFailName(static_cast<BoneFail>(i));
            std::ranges::replace(s_Name, ',', ' ');
            s_Names += (i ? "," : "") + s_Name;
        }

        return s_Names;
    }

    const char* MarkName(MarkKind p_Kind) {
        switch (p_Kind) {
            case MarkKind::Visible: return "VISIBLE";
            case MarkKind::Hidden: return "HIDDEN";
            case MarkKind::Partly: return "PARTLY";
        }

        return "?";
    }

    uint16_t Clamp16(uint64_t p_Value) {
        return static_cast<uint16_t>(std::min<uint64_t>(p_Value, 0xFFFF));
    }

    template <class T>
    Vec3 ToVec3(const T& p) {
        return { p.x, p.y, p.z };
    }

    // A view of our characters: the other ZString constructor allocates with the game's allocator.
    void DrawTextAt(IRenderer* p_Renderer, std::string_view p_Text, const SVector2& p_Position, const SVector4& p_Color) {
        p_Renderer->DrawText2D(ZString(p_Text), p_Position, p_Color, 0.f, 1.f, TextAlignment::Center, TextAlignment::Top);
    }
}

Recorder::~Recorder() {
    const ZMemberDelegate<Recorder, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &Recorder::OnPlayUpdate);
    const ZMemberDelegate<Recorder, void(const SGameUpdateEvent&)> s_Update(this, &Recorder::OnUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_Update, 1, EUpdateMode::eUpdateAlways);

    m_IsRecording = false;
    m_Writer.StopAndWait(EndReason::ModUnloaded);
}

void Recorder::Init() {
    Hooks::ZInputAction_Analog->AddDetour(this, &Recorder::OnAnalog);
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &Recorder::OnClearScene);
}

void Recorder::OnEngineInitialized() {
    m_Capture.Init(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));

    const ZMemberDelegate<Recorder, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &Recorder::OnPlayUpdate);
    const ZMemberDelegate<Recorder, void(const SGameUpdateEvent&)> s_Update(this, &Recorder::OnUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Update, 1, EUpdateMode::eUpdateAlways);

    const char* s_Problem = m_Capture.Reset();
    Logger::Info(
        "[Recorder] ready, off. Game build {:08X}, rays: {}. F5 start/stop, F6 visible, F7 hidden, F8 partly visible",
        m_Capture.GameTimestamp(), s_Problem ? s_Problem : "ok"
    );
}

// ---- Keys and marks, game thread ----

bool Recorder::TakePress(Key p_Key) {
    const bool s_IsDown = IsDown(c_Keys[p_Key]);
    const bool s_IsPress = s_IsDown && !m_WasDown[p_Key];
    m_WasDown[p_Key] = s_IsDown;

    return s_IsPress && IsGameInFront();
}

void Recorder::Start() {
    if (m_Writer.GetState() == Writer::State::Finishing) {
        return; // the last one is still being saved, the sign says so
    }

    SYSTEMTIME t;
    GetLocalTime(&t);
    HeaderInfo s_Info;
    const char* s_RaysProblem = m_Capture.Reset();
    s_Info.m_Started = std::format("{}-{:02}-{:02} {:02}:{:02}:{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    s_Info.m_GameTimestamp = m_Capture.GameTimestamp();
    s_Info.m_RaysProblem = s_RaysProblem ? s_RaysProblem : "";
    s_Info.m_BoneFailNames = BoneFailNames();
    s_Info.m_LayerMasks = m_Capture.ReadLayerMasks();
    s_Info.m_HasAimAssist = GetModuleHandleW(L"AimAssist.dll") != nullptr;
    s_Info.m_NpcRange = Capture::c_NpcRange;
    s_Info.m_RayRange = Capture::c_RayRange;
    s_Info.m_MarkAngle = Capture::c_MarkAngle;
    s_Info.m_AmbiguousAngle = Capture::c_AmbiguousAngle;

    const auto s_File = GameFolder() / "mods" / "recordings" / std::format(
        "{}-{:02}-{:02}_{:02}-{:02}-{:02}-{:03}.hmrec", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds
    );

    if (!m_Writer.Start(s_File, MakeHeader(s_Info))) {
        return;
    }

    m_SignDraft = {};
    m_SignDraft.m_RaysProblem = s_RaysProblem;
    m_StartTime = Clock::now();
    m_MarkCount = 0;
    m_HasCapture = false;
    m_FramesWithoutBones = 0;
    m_Target = {};
    m_LookReadsX = m_LookReadsY = 0;
    m_IsRecording = true;
}

void Recorder::Finish() {
    m_IsRecording = false;
    m_Writer.Stop(EndReason::Key);
    m_SignEnd = Clock::now() + c_ResultTime;
}

void Recorder::AddMark(MarkKind p_Kind) {
    if (m_MarkCount == m_Marks.size()) {
        return;
    }

    PendingMark& s_Pending = m_Marks[m_MarkCount++];
    s_Pending = {};
    s_Pending.m_Mark.m_Kind = p_Kind;
    s_Pending.m_Mark.m_PressMicros = MicrosSinceStart();
}

// Marks nobody was picked for, because the game is paused or loading.
void Recorder::DropOldMarks() {
    const uint64_t s_Now = MicrosSinceStart();
    const auto s_End = m_Marks.begin() + m_MarkCount;
    const auto s_Kept = std::remove_if(m_Marks.begin(), s_End, [&](const PendingMark& p) {
        return !p.m_HasTarget && s_Now - p.m_Mark.m_PressMicros > c_MarkMaxAge;
    });

    if (s_Kept != s_End) {
        m_SignDraft.m_LastMark = {};
        std::format_to_n(m_SignDraft.m_LastMark.data(), m_SignDraft.m_LastMark.size() - 1, "NO MARK: the game is not running");
    }

    m_MarkCount = s_Kept - m_Marks.begin();
}

void Recorder::AddMarksToFrame(const Capture::Target& p_Target) {
    for (size_t i = 0; i < m_MarkCount; ++i) {
        Mark& s_Mark = m_Marks[i].m_Mark;

        if (!m_Marks[i].m_HasTarget) {
            const bool s_HasNpc = p_Target.m_Npc != c_NoNpc;
            const bool s_IsClose = p_Target.m_RunnerUp != c_NoNpc && p_Target.m_RunnerUpAngle - p_Target.m_Angle < Capture::c_AmbiguousAngle;
            s_Mark.m_State = !s_HasNpc ? MarkState::NoNpc : s_IsClose ? MarkState::Ambiguous : MarkState::Ok;
            s_Mark.m_Npc = p_Target.m_Npc;
            s_Mark.m_Angle = p_Target.m_Angle;
            s_Mark.m_Distance = p_Target.m_Distance;
            s_Mark.m_RunnerUp = p_Target.m_RunnerUp;
            s_Mark.m_RunnerUpAngle = p_Target.m_RunnerUpAngle;
            m_Marks[i].m_HasTarget = true;
        }

        m_Frame.m_Marks[i] = s_Mark;
    }

    m_Frame.m_Head.m_MarkCount = static_cast<uint8_t>(m_MarkCount);
}

// The frame that was just kept has the first m_MarkCount of its head. A press since then stays for the next one.
void Recorder::ForgetKeptMarks() {
    const size_t s_Kept = m_Frame.m_Head.m_MarkCount;

    if (s_Kept == 0) {
        return;
    }

    TellLastMark(m_Frame.m_Marks[s_Kept - 1]);
    std::move(m_Marks.begin() + s_Kept, m_Marks.begin() + m_MarkCount, m_Marks.begin());
    m_MarkCount -= s_Kept;
}

void Recorder::TellLastMark(const Mark& p_Mark) {
    auto& s_Text = m_SignDraft.m_LastMark;
    const char* s_Kind = MarkName(p_Mark.m_Kind);
    s_Text = {};

    switch (p_Mark.m_State) {
        case MarkState::Ok:
            std::format_to_n(s_Text.data(), s_Text.size() - 1, "{}: NPC {}, {:.0f} m, {:.1f} deg off{}", s_Kind, p_Mark.m_Npc, p_Mark.m_Distance,
                p_Mark.m_Angle, p_Mark.m_Angle <= c_FarMark ? "" : ". FAR OFF, mark again");
            break;
        case MarkState::Ambiguous:
            std::format_to_n(s_Text.data(), s_Text.size() - 1, "{}: NPC {} or {}? Too close together, mark again", s_Kind, p_Mark.m_Npc, p_Mark.m_RunnerUp);
            break;
        case MarkState::NoNpc:
            std::format_to_n(s_Text.data(), s_Text.size() - 1, "{}: nobody near the crosshair", s_Kind);
            break;
    }
}

// ---- Frames, game thread ----

uint64_t Recorder::MicrosSinceStart() const {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - m_StartTime).count();
}

// Everything that is there in a menu or a loading screen too.
void Recorder::BeginFrame(const SGameUpdateEvent& p_Event) {
    m_Frame = {};
    FrameHead& s_Head = m_Frame.m_Head;
    s_Head.m_TimeMicros = MicrosSinceStart();
    s_Head.m_GameTicks = p_Event.m_GameTimeCurrent.m_nTicks;
    s_Head.m_GameDelta = static_cast<float>(p_Event.m_GameTimeDelta.ToSeconds());
    s_Head.m_RealDelta = static_cast<float>(p_Event.m_RealTimeDelta.ToSeconds());
    s_Head.m_Scene = m_Scene.load();
    s_Head.m_LoadingStage = ReadLoadingStage();
    s_Head.m_LookReadsX = Clamp16(m_LookReadsX.exchange(0));
    s_Head.m_LookReadsY = Clamp16(m_LookReadsY.exchange(0));
    s_Head.m_LookX = s_Head.m_LookReadsX ? m_LookX.load() : 0.f;
    s_Head.m_LookY = s_Head.m_LookReadsY ? m_LookY.load() : 0.f;

    const bool s_IsPaused = Globals::GameTimeManager && Globals::GameTimeManager->m_bPaused;
    s_Head.m_Flags |= s_IsPaused ? FrameFlag::Paused : 0u;
    s_Head.m_Flags |= IsGameInFront() ? FrameFlag::Foreground : 0u;
    s_Head.m_Flags |= IsDown(VK_RBUTTON) ? FrameFlag::AimButton : 0u;
    s_Head.m_Flags |= IsDown(VK_LBUTTON) ? FrameFlag::FireButton : 0u;

    RenderView s_View;
    {
        const std::scoped_lock s_Lock(m_SharedMutex);
        s_View = m_RenderView;
    }

    const auto s_Age = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - s_View.m_Time).count();

    if (s_View.m_Frame != 0 && s_Age < static_cast<int64_t>(c_RenderMaxAge)) {
        s_Head.m_Flags |= FrameFlag::Render;
        s_Head.m_Render = s_View.m_Camera;
        s_Head.m_ProjectionX = s_View.m_ProjectionX;
        s_Head.m_ProjectionY = s_View.m_ProjectionY;
        s_Head.m_RenderFrame = s_View.m_Frame;
        s_Head.m_RenderAgeMicros = static_cast<uint32_t>(std::max<int64_t>(s_Age, 0));
    }
}

// Doesn't run in menus, in the pause and while loading.
void Recorder::OnPlayUpdate(const SGameUpdateEvent& p_Event) {
    if (!m_IsRecording.load() || m_SettleUpdates.load() > 0 || !IsScenePlaying()) {
        return;
    }

    if (m_HasCapture) {
        PushFrame(); // the other update didn't run in between
    }

    const auto s_Start = Clock::now();
    BeginFrame(p_Event);
    m_Frame.m_Head.m_Flags |= FrameFlag::Playing;
    m_Target = m_Capture.ReadWorld(m_Frame);
    AddMarksToFrame(m_Target);

    std::array<uint16_t, c_MaxMarks> s_Marked {};

    for (size_t i = 0; i < m_MarkCount; ++i) {
        s_Marked[i] = m_Marks[i].m_Mark.m_Npc;
    }

    const auto s_RayStart = Clock::now();
    m_Capture.CastRays(m_Frame, std::span(s_Marked).first(m_MarkCount));
    const auto s_End = Clock::now();

    const auto Micros = [](Clock::duration p) { return Clamp16(std::chrono::duration_cast<std::chrono::microseconds>(p).count()); };
    m_Frame.m_Head.m_RayMicros = Micros(s_End - s_RayStart);
    m_Frame.m_Head.m_CaptureMicros = Micros(s_End - s_Start);
    m_HasCapture = true;
}

// Always runs, in menus and while loading too. Without a recording it only looks at the start key.
void Recorder::OnUpdate(const SGameUpdateEvent& p_Event) {
    if (TakePress(StartStop)) {
        m_IsRecording.load() ? Finish() : Start();
    }

    if (!m_IsRecording.load()) {
        if (m_IsSignOn.load()) {
            UpdateSign();
        }

        return;
    }

    constexpr std::array c_MarkKeys { std::pair { MarkVisible, MarkKind::Visible }, std::pair { MarkHidden, MarkKind::Hidden }, std::pair { MarkPartly, MarkKind::Partly } };

    for (const auto& [s_Key, s_Kind] : c_MarkKeys) {
        if (TakePress(s_Key)) {
            AddMark(s_Kind);
        }
    }

    if (!m_HasCapture) {
        BeginFrame(p_Event);
        m_Target = {};
    }

    PushFrame();
    DropOldMarks();

    // The loading stage can still say "playing" while a cleared scene is being taken down.
    if (!IsScenePlaying()) {
        m_SettleUpdates = c_SettleUpdates;
    }
    else if (m_SettleUpdates.load() > 0) {
        --m_SettleUpdates;
    }

    if (m_Writer.GetState() != Writer::State::Recording) {
        Finish(); // disk full or another error
    }

    UpdateSign();
}

void Recorder::PushFrame() {
    m_HasCapture = false;

    if (!m_Writer.Push(m_Frame)) {
        return; // counted by the writer, the marks stay for the next frame
    }

    m_Capture.OnFrameKept(m_Frame);
    ForgetKeptMarks();

    const FrameHead& s_Head = m_Frame.m_Head;
    const auto s_NpcEnd = m_Frame.m_Npcs.begin() + s_Head.m_NpcCount;
    const bool s_IsFailing = s_Head.m_NpcCount > 0 &&
        std::none_of(m_Frame.m_Npcs.begin(), s_NpcEnd, [](const Npc& n) { return n.m_Joints != 0; });
    m_FramesWithoutBones = s_IsFailing ? m_FramesWithoutBones + 1 : 0;
}

void Recorder::UpdateSign() {
    const bool s_IsRecording = m_IsRecording.load();
    m_SignDraft.m_IsRecording = s_IsRecording;
    m_SignDraft.m_Seconds = s_IsRecording ? MicrosSinceStart() / 1e6f : m_SignDraft.m_Seconds;
    m_SignDraft.m_Bytes = m_Writer.BytesWritten();
    m_SignDraft.m_Dropped = m_Writer.FramesDropped();
    m_SignDraft.m_State = m_Writer.GetState();
    m_SignDraft.m_ErrorCode = m_Writer.ErrorCode();
    m_SignDraft.m_AreBonesFailing = m_FramesWithoutBones >= c_BoneWarningFrames;
    m_SignDraft.m_Target = m_Target.m_Npc;
    m_SignDraft.m_TargetPosition = m_Target.m_Position;

    {
        const std::scoped_lock s_Lock(m_SharedMutex);
        m_Sign = m_SignDraft;
    }

    m_IsSignOn = s_IsRecording || Clock::now() < m_SignEnd;
}

// ---- Render thread ----

// The constants WorldToScreen projects with, see AimAssist's ReadRenderCameraAxes.
Recorder::RenderView Recorder::ReadRenderView() const {
    RenderView s_View;

    if (!Globals::RenderManager || !Globals::RenderManager->m_pDevice) {
        return s_View;
    }

    const auto& s_Constants = Globals::RenderManager->m_pDevice->m_Constants;
    s_View.m_Camera = {
        ToVec3(s_Constants.cameraRight), ToVec3(s_Constants.cameraUp), ToVec3(s_Constants.cameraFwd), ToVec3(s_Constants.cameraPos)
    };
    s_View.m_ProjectionX = s_Constants.cameraViewToClip.m11;
    s_View.m_ProjectionY = s_Constants.cameraViewToClip.m22;
    s_View.m_Time = Clock::now();

    return s_View;
}

void Recorder::OnDraw3D(IRenderer* p_Renderer) {
    if (!m_IsSignOn.load()) {
        return;
    }

    RenderView s_View = ReadRenderView();
    Sign s_Sign;

    {
        const std::scoped_lock s_Lock(m_SharedMutex);
        s_View.m_Frame = m_RenderView.m_Frame + 1;
        m_RenderView = s_View;
        s_Sign = m_Sign;
    }

    DrawSign(p_Renderer, s_Sign);
}

void Recorder::DrawSign(IRenderer* p_Renderer, const Sign& p_Sign) const {
    RECT s_Window {};
    GetClientRect(GetForegroundWindow(), &s_Window);
    SVector2 s_Position(s_Window.right * 0.5f, s_Window.bottom * c_SignTop);

    std::array<char, 160> s_Text;
    const auto DrawLine = [&]<class... T>(const SVector4& p_Color, std::format_string<const T&...> p_Format, const T&... p_Values) {
        const auto s_End = std::format_to_n(s_Text.data(), s_Text.size() - 1, p_Format, p_Values...).out;
        *s_End = 0;
        DrawTextAt(p_Renderer, { s_Text.data(), static_cast<size_t>(s_End - s_Text.data()) }, s_Position, p_Color);
        s_Position.y += c_LineHeight;
    };

    const int s_Seconds = static_cast<int>(p_Sign.m_Seconds);
    const int s_Minutes = s_Seconds / 60, s_Rest = s_Seconds % 60;
    const double s_Megabytes = p_Sign.m_Bytes / 1e6;

    if (p_Sign.m_IsRecording) {
        DrawLine(c_Red, "REC {:02}:{:02}  {:.1f} MB", s_Minutes, s_Rest, s_Megabytes);
    }
    else if (p_Sign.m_State == Writer::State::Finishing) {
        DrawLine(c_White, "Saving {:.1f} MB", s_Megabytes);
    }
    else if (p_Sign.m_State == Writer::State::Idle) {
        DrawLine(c_White, "Saved {:02}:{:02}  {:.1f} MB", s_Minutes, s_Rest, s_Megabytes);
    }

    switch (p_Sign.m_State) {
        case Writer::State::OpenFailed:
            DrawLine(c_Yellow, "RECORDING STOPPED: can't make the file (error {})", p_Sign.m_ErrorCode);
            break;
        case Writer::State::DiskFull:
            DrawLine(c_Yellow, "RECORDING STOPPED: disk full, {:.1f} MB saved", s_Megabytes);
            break;
        case Writer::State::WriteFailed:
            DrawLine(c_Yellow, "RECORDING STOPPED: can't write (error {}), {:.1f} MB saved", p_Sign.m_ErrorCode, s_Megabytes);
            break;
        default:
            break;
    }

    if (p_Sign.m_LastMark[0]) {
        const char* s_LastMark = p_Sign.m_LastMark.data();
        DrawLine(c_White, "{}", s_LastMark);
    }

    if (p_Sign.m_RaysProblem) {
        DrawLine(c_Yellow, "NO RAYS: {}", p_Sign.m_RaysProblem);
    }

    if (p_Sign.m_AreBonesFailing) {
        DrawTextAt(p_Renderer, "NO SKELETONS", s_Position, c_Yellow);
        s_Position.y += c_LineHeight;
    }

    if (p_Sign.m_Dropped > 0) {
        DrawLine(c_Yellow, "{} frames dropped", p_Sign.m_Dropped);
    }

    // The NPC a mark goes to, so a hidden one can be told from the one next to it.
    if (!p_Sign.m_IsRecording || p_Sign.m_Target == c_NoNpc) {
        return;
    }

    const Vec3& s_Head = p_Sign.m_TargetPosition;

    if (SDK()->WorldToScreen(SVector3(s_Head.x, s_Head.y, s_Head.z + 0.35f), s_Position)) {
        DrawLine(c_White, "{}", p_Sign.m_Target);
    }
}

// ---- Detours ----

// Any thread. Asks the game for the value it is about to get and lets the call go on untouched. Asking twice gives the
// same value: the function only reads the state of the last input poll.
DEFINE_PLUGIN_DETOUR(Recorder, float, OnAnalog, ZInputAction* th, int32_t p_ControllerId) {
    if (!m_IsRecording.load(std::memory_order_relaxed) || !th || !th->m_szName) {
        return HookAction::Continue();
    }

    if (c_LookX == th->m_szName) {
        m_LookX = p_Hook->CallOriginal(th, p_ControllerId);
        ++m_LookReadsX;
    }
    else if (c_LookY == th->m_szName) {
        m_LookY = p_Hook->CallOriginal(th, p_ControllerId);
        ++m_LookReadsY;
    }

    return HookAction::Continue();
}

DEFINE_PLUGIN_DETOUR(Recorder, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene) {
    m_SettleUpdates = c_SettleUpdates;
    ++m_Scene;

    return HookAction::Continue();
}

DEFINE_ZHM_PLUGIN(Recorder);
