#include "ChamsSwitch.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <string_view>

#include "Globals.h"
#include "IModSDK.h"
#include "IRenderer.h"
#include "Logging.h"
#include "SplitDraw.h"
#include "Glacier/ZGameLoopManager.h"
#include "Glacier/ZModule.h"
#include "Glacier/ZScene.h"

namespace {
    // The second one is for keyboards without a number pad. Neither the game's key list, the SDK nor our other mods have them.
    constexpr std::array<int, 2> c_Keys { VK_ADD, VK_F2 };

    static_assert(GlowLooks::c_FadeNear >= Chams::c_MaxRange);

    constexpr int c_SettleUpdates = 15; // in a row with the scene playing, after it was cleared
    constexpr std::chrono::seconds c_MessageTime(4);
    constexpr std::chrono::seconds c_CheckTime(2); // between two lines in the log, and between tries to put colours back
    constexpr std::chrono::milliseconds c_NoteDelay(250); // a change takes a frame or two, that needs no note

    constexpr float c_SignTop = 0.12f; // of the screen's height, under the recorder's sign
    constexpr float c_LineHeight = 26.f;
    const SVector4 c_White(1.f, 1.f, 1.f, 1.f);
    const SVector4 c_Yellow(1.f, 0.85f, 0.2f, 1.f);

    bool IsGameInFront() {
        DWORD s_Process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &s_Process);
        return s_Process == GetCurrentProcessId();
    }

    bool IsDown(int p_Key) {
        return (GetAsyncKeyState(p_Key) & 0x8000) != 0;
    }

    bool IsScenePlaying() {
        const ZHitman5Module* s_Module = Globals::Hitman5Module;
        return s_Module && s_Module->m_pEntitySceneContext &&
            s_Module->m_pEntitySceneContext->m_LoadingStage == ESceneLoadingStage::eLoading_ScenePlaying;
    }

    const char* OrOk(const char* p_Problem) {
        return p_Problem ? p_Problem : "ok";
    }

    template <size_t N, class... T>
    std::string_view Print(std::array<char, N>& p_Text, std::format_string<const T&...> p_Format, const T&... p_Values) {
        const auto s_End = std::format_to_n(p_Text.data(), p_Text.size() - 1, p_Format, p_Values...).out;
        *s_End = 0;
        return { p_Text.data(), static_cast<size_t>(s_End - p_Text.data()) };
    }
}

template <class... T>
void ChamsSwitch::Say(std::format_string<const T&...> p_Format, const T&... p_Values) {
    Logger::Info("[Chams] {}", Print(m_SignDraft.m_Message, p_Format, p_Values...));
    m_MessageEnd = Clock::now() + c_MessageTime;
}

void ChamsSwitch::CreateHookEarly(uintptr_t p_ModuleBase) {
    SplitDraw::CreateHook(p_ModuleBase);
}

void ChamsSwitch::Stop() {
    SplitDraw::Stop();
    const ZMemberDelegate<ChamsSwitch, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &ChamsSwitch::OnPlayUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);

    if (m_Chams.HasMarks() || m_Looks.IsAnyPainted()) {
        Logger::Warn("[Chams] unloaded with our glow still on NPCs: {}, our colours still in the level: {}. Load the level again to be rid of it",
            m_Chams.HasMarks(), m_Looks.IsAnyPainted());
    }
}

void ChamsSwitch::Start(uintptr_t p_ModuleBase) {
    const char* const s_ChamsProblem = m_Chams.Init(p_ModuleBase);
    const char* const s_LooksProblem = m_Looks.Init(p_ModuleBase);
    const char* const s_HookProblem = SplitDraw::CreateHook(p_ModuleBase);
    m_ModuleBase = p_ModuleBase;
    m_Problem = s_ChamsProblem ? s_ChamsProblem : s_LooksProblem;
    m_Failure = s_HookProblem;

    const ZMemberDelegate<ChamsSwitch, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &ChamsSwitch::OnPlayUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);

    Logger::Info("[Chams] ready, chams are off. Glow calls: {}, colours: {}, drawing: {}. F2 or Num + switches them on and off",
        OrOk(s_ChamsProblem), OrOk(s_LooksProblem), OrOk(s_HookProblem));
}

// ---- The menu, render thread ----

ChamsSwitch::MenuState ChamsSwitch::ReadMenu() {
    const char* const s_Problem = m_Problem.load();
    const char* const s_Failure = m_Failure.load();
    const auto s_Now = Clock::now();
    MenuState s_State;
    s_State.m_CanTick = s_Problem == nullptr;
    s_State.m_IsTicked = m_IsWanted.load();

    if (s_State.m_IsTicked == m_IsOn.load()) {
        m_InStepTime = s_Now;
    }

    if (s_Problem) {
        snprintf(s_State.m_Note, sizeof(s_State.m_Note), "unavailable: %s", s_Problem);
    }
    else if (s_Now - m_InStepTime > c_NoteDelay) {
        snprintf(s_State.m_Note, sizeof(s_State.m_Note), "waiting for the game to go on");
    }
    else if (s_Failure && !s_State.m_IsTicked) {
        snprintf(s_State.m_Note, sizeof(s_State.m_Note), "not working, tick to try again: %s", s_Failure);
    }

    return s_State;
}

// ---- The level ----

// The drawing is left alone from here on, the rest is for the next update. Chams go off with the level, but a tick in the
// menu after this counts for the next one. The pause comes after m_IsCleared, see PutOn.
void ChamsSwitch::OnClearScene() {
    m_IsWanted = false;
    m_SettleUpdates = c_SettleUpdates;
    m_IsCleared = true;
    SplitDraw::Pause();
    m_IsSignOn = false;
}

bool ChamsSwitch::IsLevelReady() {
    if (!IsScenePlaying()) {
        m_SettleUpdates = c_SettleUpdates;
    }
    else if (m_SettleUpdates.load() > 0) {
        --m_SettleUpdates;
    }

    return m_SettleUpdates.load() == 0;
}

// The NPCs and their models went with the level, and our types with them. The colours may have stayed: they are put back
// once the new level is ready.
void ChamsSwitch::OnLevelCleared() {
    if (m_IsOn || m_Chams.HasMarks()) {
        Say("The level was cleared, chams are off");
    }

    SplitDraw::Stop();
    m_IsOn = false;
    m_Chams.Forget();
    m_Looks.OnLevelCleared();
}

// ---- The key, game thread ----

bool ChamsSwitch::TakePress() {
    const bool s_IsDown = std::ranges::any_of(c_Keys, IsDown);
    const bool s_IsPress = s_IsDown && !m_WasDown;
    m_WasDown = s_IsDown;
    return s_IsPress && IsGameInFront();
}

void ChamsSwitch::OnPress(bool p_IsReady) {
    if (m_IsWanted) {
        m_IsWanted = false;
    }
    else if (const char* s_Problem = m_Problem.load()) {
        Say("Chams can't run: {}", s_Problem);
    }
    else if (!p_IsReady) {
        Say("The level isn't ready yet, press again in a moment");
    }
    else {
        m_IsWanted = true;
    }
}

// ---- The colours, game thread ----

ChamsSwitch::Colors ChamsSwitch::TakeColors() {
    std::scoped_lock s_Lock(m_ColorsMutex);
    m_HasNewColors = false;
    return m_Colors;
}

void ChamsSwitch::Recolor() {
    const Colors s_Colors = TakeColors();
    const char* const s_HiddenProblem = m_Looks.Recolor(SplitDraw::c_CoveredType, s_Colors.m_Hidden);
    const char* const s_SeenProblem = m_Looks.Recolor(SplitDraw::c_VisibleType, s_Colors.m_Seen);
    m_LooksProblem = s_HiddenProblem ? s_HiddenProblem : s_SeenProblem;

    if (m_LooksProblem) {
        m_HasNewColors = true; // another try in the next update
    }
}

// ---- The update, game thread ----

// Doesn't run in menus, in the pause and while loading.
void ChamsSwitch::OnPlayUpdate(const SGameUpdateEvent&) {
    const bool s_IsPress = TakePress();
    const auto s_Now = Clock::now();

    if (m_IsCleared.exchange(false)) {
        OnLevelCleared();
    }

    const bool s_IsReady = IsLevelReady();

    if (s_IsPress) {
        OnPress(s_IsReady);
    }

    const bool s_IsWanted = m_IsWanted;

    if (!s_IsPress && !s_IsWanted && !m_IsOn && !m_Chams.HasMarks() && !m_Looks.IsAnyPainted()) {
        m_IsSignOn = m_IsSignOn && s_Now < m_MessageEnd;
        return; // off: nothing of the game is read
    }

    if (m_Problem.load() || !s_IsReady) {
        UpdateSign();
        return;
    }

    const bool s_IsChange = s_IsWanted != m_IsOn;

    if (s_IsChange) {
        s_IsWanted ? SwitchOn() : SwitchOff();
    }
    else if (m_IsOn && m_HasNewColors) {
        Recolor();
    }

    if (m_IsOn || m_Chams.HasMarks()) {
        m_Npcs.Read();
        m_Chams.Update(m_Npcs, m_IsOn, m_Range, s_Now);
        m_Npcs.Clear();

        if (!m_IsOn && !m_Chams.HasMarks()) {
            Logger::Info("[Chams] nothing of ours is left on an NPC");
        }
    }

    if (s_IsChange || s_Now >= m_NextCheck) {
        m_IsOn ? LogState() : PutLooksBack();
        m_NextCheck = s_Now + c_CheckTime;
    }

    UpdateSign();
}

void ChamsSwitch::SwitchOn() {
    const char* s_Problem = PutOn();
    m_IsOn = s_Problem == nullptr;
    m_LooksProblem = nullptr;
    m_Failure = s_Problem;

    if (s_Problem) {
        m_IsWanted = false;
        SplitDraw::Stop();
        Say("Chams stay off: {}", s_Problem);
    }
    else {
        Say("Chams on");
    }
}

// All of it or nothing: a type without our colours could be invisible, and would look like a wall that hides it.
const char* ChamsSwitch::PutOn() {
    // Another try when it failed at the start.
    if (const char* s_Problem = SplitDraw::CreateHook(m_ModuleBase)) {
        return s_Problem;
    }

    for (const uint8_t s_Type : GlowLooks::c_Types) {
        LogLook(s_Type);
    }

    const Colors s_Colors = TakeColors();

    if (const char* s_Problem = m_Looks.Paint(SplitDraw::c_CoveredType, s_Colors.m_Hidden, s_Colors.m_Hidden)) {
        return s_Problem;
    }

    if (const char* s_Problem = m_Looks.Paint(SplitDraw::c_VisibleType, s_Colors.m_Seen, s_Colors.m_Seen)) {
        return s_Problem;
    }

    if (const char* s_Problem = m_Looks.Hide(SplitDraw::c_SilentType)) {
        return s_Problem;
    }

    const char* const s_Problem = SplitDraw::Start();

    // Start ended the pause of a level that is being cleared right now.
    if (m_IsCleared) {
        SplitDraw::Pause();
    }

    return s_Problem;
}

void ChamsSwitch::SwitchOff() {
    SplitDraw::Stop();
    m_IsOn = false;
    Say("Chams off");
}

void ChamsSwitch::PutLooksBack() {
    m_LooksProblem = nullptr;

    for (const uint8_t s_Type : GlowLooks::c_Types) {
        if (!m_Looks.IsPainted(s_Type)) {
            continue;
        }

        if (const char* s_Problem = m_Looks.PutBack(s_Type)) {
            m_LooksProblem = s_Problem;
            continue;
        }

        Logger::Info("[Chams] our colours of type {} are gone", s_Type);
        LogLook(s_Type);
    }
}

const char* ChamsSwitch::FindWarning() const {
    if (!m_IsOn || m_LooksProblem) {
        return m_LooksProblem;
    }

    if (const char* s_Problem = SplitDraw::GetProblem()) {
        return s_Problem; // everybody is in the hidden colour then
    }

    return m_Looks.HasGameChangedAny() ? "the game has changed the colours, switch off and on again" : nullptr;
}

// ---- The log ----

void ChamsSwitch::LogLook(uint8_t p_Type) const {
    GlowLook l;

    if (const char* s_Problem = m_Looks.Read(p_Type, l)) {
        Logger::Info("[Chams] type {}: {}", p_Type, s_Problem);
        return;
    }

    const auto& c = l.m_Color;
    const auto& o = l.m_OutlineColor;
    Logger::Info("[Chams] type {}: colour {} {} {} {}, outline {} {} {} {}, width {}, fade speed {}, vignette {} {}, near {}, far {}",
        p_Type, c[0], c[1], c[2], c[3], o[0], o[1], o[2], o[3], l.m_OutlineWidth, l.m_FadeSpeed, l.m_VignetteRadii[0],
        l.m_VignetteRadii[1], l.m_FadeNear, l.m_FadeFar);
}

void ChamsSwitch::LogState() const {
    const Chams::Counts& c = m_Chams.GetCounts();
    const SplitDraw::Counts s = SplitDraw::GetCounts();
    const SplitDraw::DepthFacts d = SplitDraw::GetDepthFacts();

    Logger::Info("[Chams] range {:.0f} m, NPCs: {} in range, {} marked, {} refused, {} up in the renderer, {} put away with ours. {}",
        m_Range.load(), c.m_InRange, c.m_Marked, c.m_Refused, c.m_Drawn, c.m_Away, OrOk(FindWarning()));
    Logger::Info("[Chams] drawing: {} NPCs in view, {} split, {} shapes ({} loose) in {} drawings, at most {:.2f} ms", s.m_Bodies, s.m_Drawn, s.m_Shapes,
        s.m_Loose, s.m_Drawings, s.m_WorstTime);
    Logger::Info("[Chams] picture {} x {}, depth {} x {} before upscaling, upscaler {} ({}), shifted up to {:.2f} x {:.2f} pixels", d.m_Size[0],
        d.m_Size[1], d.m_DepthSize[0], d.m_DepthSize[1], d.m_Upscaler[0], d.m_Upscaler[1], d.m_Shift[0], d.m_Shift[1]);

    if (const Chams::Aimed* a = m_Chams.GetAimed()) {
        Logger::Info("[Chams] at the crosshair: {}, {:.0f} m, {}, {}. Renderer: {}, type {}, fade {}, hidden {}", a->m_Id, a->m_Distance,
            a->m_IsMarked ? "marked" : "not marked", OrOk(a->m_Refusal), a->m_HasDrawn ? "has it" : "nothing", a->m_Drawn.m_Type, a->m_Drawn.m_Fade,
            a->m_Drawn.m_IsHidden);
    }
}

// ---- The sign ----

void ChamsSwitch::UpdateSign() {
    const char* const s_Warning = m_Problem.load() ? nullptr : FindWarning();
    const bool s_HasMessage = Clock::now() < m_MessageEnd;
    m_SignDraft.m_Message[0] = s_HasMessage ? m_SignDraft.m_Message[0] : 0;
    m_SignDraft.m_Warning[0] = 0;

    if (s_Warning) {
        Print(m_SignDraft.m_Warning, "Chams: {}", s_Warning);
    }

    {
        const std::scoped_lock s_Lock(m_SignMutex);
        m_Sign = m_SignDraft;
    }

    m_IsSignOn = s_HasMessage || s_Warning;
}

void ChamsSwitch::DrawSign(IRenderer* p_Renderer) {
    if (!m_IsSignOn.load()) {
        return;
    }

    Sign s_Sign;

    {
        const std::scoped_lock s_Lock(m_SignMutex);
        s_Sign = m_Sign;
    }

    RECT s_Window {};
    GetClientRect(GetForegroundWindow(), &s_Window);
    SVector2 s_Position(s_Window.right * 0.5f, s_Window.bottom * c_SignTop);

    for (const auto& [s_Line, s_Color] : { std::pair(&s_Sign.m_Message, &c_White), std::pair(&s_Sign.m_Warning, &c_Yellow) }) {
        if (s_Line->front()) {
            // A view of our characters: the other ZString constructor allocates with the game's allocator.
            p_Renderer->DrawText2D(ZString(std::string_view(s_Line->data())), s_Position, *s_Color, 0.f, 1.f, TextAlignment::Center, TextAlignment::Top);
            s_Position.y += c_LineHeight;
        }
    }
}
