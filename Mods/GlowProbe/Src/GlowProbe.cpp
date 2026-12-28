#include "GlowProbe.h"

#include <Windows.h>

#include <algorithm>
#include <string_view>

#include "Globals.h"
#include "Hooks.h"
#include "IModSDK.h"
#include "IRenderer.h"
#include "Logging.h"
#include "Glacier/ZGameLoopManager.h"
#include "Glacier/ZModule.h"
#include "Glacier/ZScene.h"

namespace {
    // The second one is for keyboards without a number pad. Neither the game's key list, the SDK nor our other mods have them.
    constexpr std::array<int, 2> c_ChamsKeys { VK_ADD, VK_F2 };
    constexpr std::array<int, 2> c_TestKeys { VK_SUBTRACT, VK_DELETE };

    constexpr GlowLooks::Color c_Green { 0.f, 1.f, 0.f, 1.f };
    constexpr GlowLooks::Color c_Red { 1.f, 0.f, 0.f, 1.f };
    constexpr GlowLooks::Color c_Blue { 0.f, 0.2f, 1.f, 1.f };
    constexpr size_t c_MostWithTwoMarks = 31; // types that are drawn only where they are visible take two of the 63
    constexpr const char* c_VisibleOnly = "Green with a blue edge. Does the covered part glow?";
    static_assert(GlowLooks::c_FadeNear >= Chams::c_Range);

    constexpr int c_SettleUpdates = 15;            // in a row with the scene playing, after it was cleared
    constexpr std::chrono::seconds c_SignTime(8);  // after the key or a message, when chams are off
    constexpr std::chrono::seconds c_CheckTime(2); // between two lines in the log, and between tries to put colours back

    constexpr float c_SignTop = 0.12f; // of the screen's height, under the recorder's sign
    constexpr float c_LineHeight = 26.f;
    constexpr float c_LabelHeight = 2.1f; // over the feet, clear of the body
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

    // A view of our characters: the other ZString constructor allocates with the game's allocator.
    void DrawTextAt(IRenderer* p_Renderer, std::string_view p_Text, const SVector2& p_Position, const SVector4& p_Color) {
        p_Renderer->DrawText2D(ZString(p_Text), p_Position, p_Color, 0.f, 1.f, TextAlignment::Center, TextAlignment::Top);
    }

    template <size_t N, class... T>
    std::string_view Print(std::array<char, N>& p_Text, std::format_string<const T&...> p_Format, const T&... p_Values) {
        const auto s_End = std::format_to_n(p_Text.data(), p_Text.size() - 1, p_Format, p_Values...).out;
        *s_End = 0;
        return { p_Text.data(), static_cast<size_t>(s_End - p_Text.data()) };
    }

    const char* NameOf(const Chams::Label& p_Label) {
        const Sight s_Sight = p_Label.m_Sight;
        return p_Label.m_IsTest ? "test" : s_Sight == Sight::Seen ? "seen" : s_Sight == Sight::Blocked ? "blocked" : "not tested yet";
    }

    template <size_t N>
    std::string_view PrintLabel(std::array<char, N>& p_Text, const Chams::Label& p_Label) {
        using enum Chams::Status;
        const uint8_t s_Type = p_Label.m_Type;

        switch (p_Label.m_Status) {
            case Marked:
                return Print(p_Text, "{}: {} {}, marked{}{}", p_Label.m_Id, s_Type, NameOf(p_Label),
                    p_Label.m_HasDrawn && p_Label.m_Drawn.m_IsHidden ? ", hidden by the game" : "",
                    p_Label.m_HasDrawn && p_Label.m_Drawn.m_Fade == 0 ? ", not drawn" : "");
            case Refused:
                if (p_Label.m_GameType != 0) {
                    return Print(p_Text, "{}: {} {}, refused: the game has type {} on it", p_Label.m_Id, s_Type, NameOf(p_Label), p_Label.m_GameType);
                }

                return Print(p_Text, "{}: {} {}, refused: {}", p_Label.m_Id, s_Type, NameOf(p_Label), p_Label.m_Why);
            case NotTested:
                return Print(p_Text, "{}: not tested yet", p_Label.m_Id);
            case NoMarkLeft:
                return Print(p_Text, "{}: no mark left", p_Label.m_Id);
            default:
                return Print(p_Text, "{}: out of range, {:.0f} m", p_Label.m_Id, p_Label.m_Distance);
        }
    }

    // With what the renderer has for the NPC, if it has anything.
    template <size_t N>
    void PrintAimed(std::array<char, N>& p_Text, const Chams::Label* p_Label) {
        p_Text[0] = 0;

        if (!p_Label) {
            return;
        }

        std::array<char, 120> s_Label, s_Drawn {};

        if (p_Label->m_HasDrawn) {
            const GlowOverride::Drawn& d = p_Label->m_Drawn;
            Print(s_Drawn, ". Renderer: type {}, fade {}, hidden {}", d.m_Type, d.m_Fade, d.m_IsHidden ? "yes" : "no");
        }

        Print(p_Text, "At the crosshair, {:.0f} m: {}{}", p_Label->m_Distance, PrintLabel(s_Label, *p_Label), s_Drawn.data());
    }
}

const GlowProbe::Mode GlowProbe::c_Chams {
    "CHAMS", nullptr, 0, Chams::c_MostMarks, false, { { { Chams::c_SeenType, c_Green, c_Green }, { Chams::c_BlockedType, c_Red, c_Red } } }
};

const std::array<GlowProbe::Mode, 5> GlowProbe::c_Tests { {
    { "TEST 1 of 5, type 29", c_VisibleOnly, 29, c_MostWithTwoMarks, false, { { { 29, c_Green, c_Blue } } } },
    { "TEST 2 of 5, SPLIT", "Green: visible, red: covered. Does the edge follow the wall?", SplitDraw::c_WholeType, Chams::c_MostMarks, true,
        { { { SplitDraw::c_WholeType, c_Red, c_Red }, { SplitDraw::c_VisibleType, c_Green, c_Green } } } },
    { "TEST 3 of 5, type 19", c_VisibleOnly, 19, c_MostWithTwoMarks, false, { { { 19, c_Green, c_Blue } } } },
    { "TEST 4 of 5, type 20", c_VisibleOnly, 20, c_MostWithTwoMarks, false, { { { 20, c_Green, c_Blue } } } },
    { "TEST 5 of 5, type 21", c_VisibleOnly, 21, c_MostWithTwoMarks, false, { { { 21, c_Green, c_Blue } } } },
} };

bool GlowProbe::Mode::Uses(uint8_t p_Type) const {
    return std::ranges::any_of(m_Coats, [&](const Coat& c) { return c.m_Type == p_Type; });
}

template <class... T>
void GlowProbe::Say(std::format_string<const T&...> p_Format, const T&... p_Values) {
    Logger::Info("[GlowProbe] {}", Print(m_SignDraft.m_Message, p_Format, p_Values...));
    m_SignEnd = Clock::now() + c_SignTime;
}

// No call into the game here: this isn't its thread, and the level may be gone. What is changed stays until the level
// is loaded again.
GlowProbe::~GlowProbe() {
    SplitDraw::Stop();
    const ZMemberDelegate<GlowProbe, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &GlowProbe::OnPlayUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);

    if (m_Chams.HasMarks() || m_Looks.IsAnyPainted()) {
        Logger::Warn("[GlowProbe] unloaded with our glow still on NPCs: {}, our colours still in the level: {}. Load the level again to be rid of it",
            m_Chams.HasMarks(), m_Looks.IsAnyPainted());
    }
}

void GlowProbe::Init() {
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &GlowProbe::OnClearScene);
    SplitDraw::CreateHook(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))); // early, while there is memory left near the exe
}

void GlowProbe::OnEngineInitialized() {
    const auto s_ModuleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const char* s_LooksProblem = m_Looks.Init(s_ModuleBase);
    m_Problem = m_Chams.Init(s_ModuleBase);
    m_Problem = m_Problem ? m_Problem : s_LooksProblem;
    m_SplitProblem = SplitDraw::CreateHook(s_ModuleBase);

    const ZMemberDelegate<GlowProbe, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &GlowProbe::OnPlayUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);

    Logger::Info("[GlowProbe] ready, chams are off. Glow calls and colours: {}, second drawing: {}. Num + or F2 switches chams on and off, Num - or "
        "Delete steps through the tests", m_Problem ? m_Problem : "ok", m_SplitProblem ? m_SplitProblem : "ok");
}

// ---- The level ----

bool GlowProbe::IsLevelReady() {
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
void GlowProbe::OnLevelCleared() {
    if (IsOn() || m_Chams.HasMarks()) {
        Say("The level was cleared, chams are off");
    }

    SplitDraw::Stop();
    m_Mode = nullptr;
    m_NextTest = 0;
    m_Chams.Forget();
    m_Looks.OnLevelCleared();
}

// ---- The keys, game thread ----

GlowProbe::Key GlowProbe::TakePress() {
    const bool s_IsChams = std::ranges::any_of(c_ChamsKeys, IsDown);
    const bool s_IsDown = s_IsChams || std::ranges::any_of(c_TestKeys, IsDown);
    const bool s_IsPress = s_IsDown && !m_WasDown;
    m_WasDown = s_IsDown;

    if (!s_IsPress || !IsGameInFront()) {
        return Key::None;
    }

    return s_IsChams ? Key::Chams : Key::Test;
}

// A test that can't run is passed over by the next press.
void GlowProbe::OnKey(Key p_Key) {
    const size_t s_Test = m_NextTest;
    m_NextTest = 0;

    if (p_Key == Key::Chams) {
        IsOn() ? SwitchOff() : SwitchTo(c_Chams);
    }
    else if (s_Test == c_Tests.size()) {
        SwitchOff();
    }
    else {
        SwitchTo(c_Tests[s_Test]);
        m_NextTest = s_Test + 1;
    }
}

// Doesn't run in menus, in the pause and while loading.
void GlowProbe::OnPlayUpdate(const SGameUpdateEvent&) {
    const Key s_Key = TakePress();
    const bool s_IsPress = s_Key != Key::None;
    const auto s_Now = Clock::now();

    if (m_IsCleared.exchange(false)) {
        OnLevelCleared();
    }

    const bool s_IsReady = IsLevelReady();
    m_SignEnd = s_IsPress ? s_Now + c_SignTime : m_SignEnd;

    if (!s_IsPress && !IsOn() && !m_Chams.HasMarks() && !m_Looks.IsAnyPainted()) {
        m_IsSignOn = m_IsSignOn && s_Now < m_SignEnd;
        return; // off: nothing of the game is read
    }

    if (m_Problem || !s_IsReady) {
        if (s_IsPress && !m_Problem) {
            Say("The level isn't ready yet, press again in a moment");
        }

        UpdateSign(false);
        return;
    }

    if (s_IsPress) {
        OnKey(s_Key);
    }

    if (IsOn() || m_Chams.HasMarks()) {
        m_Npcs.Read();
        m_Chams.Update(m_Npcs, IsOn(), s_Now);
        m_Npcs.Clear();

        if (!IsOn() && !m_Chams.HasMarks() && !m_HasFailed) { // the reason stays on the sign
            Say("Chams are off, nothing of ours is left on an NPC");
        }
    }

    if (s_IsPress || s_Now >= m_NextCheck) {
        PutLooksBack();

        if (IsOn()) {
            Check();
        }

        m_NextCheck = s_Now + c_CheckTime;
    }

    UpdateSign(true);
}

void GlowProbe::SwitchTo(const Mode& p_Mode) {
    SplitDraw::Stop();
    const char* s_Problem = PutOn(p_Mode);
    m_Mode = s_Problem ? nullptr : &p_Mode;
    m_HasFailed = s_Problem != nullptr;

    if (&p_Mode == &c_Chams) {
        Say("{}{}", s_Problem ? "Chams stay off: " : "Chams are on. Green: seen, red: blocked", s_Problem ? s_Problem : "");
    }
    else {
        Say("{}: {}", p_Mode.m_Name, s_Problem ? s_Problem : "on");
    }
}

// All of it or nothing: a type without our colours could be invisible, and would look like a wall that hides it.
const char* GlowProbe::PutOn(const Mode& p_Mode) {
    if (const char* s_Problem = p_Mode.m_TypeForAll == 0 ? m_Chams.FindProblem() : nullptr) {
        return s_Problem;
    }

    for (const Coat& s_Coat : p_Mode.m_Coats) {
        if (s_Coat.m_Type == 0) {
            continue;
        }

        LogLook(s_Coat.m_Type);

        if (const char* s_Problem = m_Looks.Paint(s_Coat.m_Type, s_Coat.m_Body, s_Coat.m_Edge)) {
            return s_Problem;
        }
    }

    m_Chams.SetPlan(p_Mode.m_TypeForAll, p_Mode.m_MostMarks);
    return !p_Mode.m_IsSplit ? nullptr : m_SplitProblem ? m_SplitProblem : SplitDraw::Start();
}

void GlowProbe::SwitchOff() {
    SplitDraw::Stop();
    m_Mode = nullptr;
    m_HasFailed = false;
    Say("Chams are off");
}

// Those that aren't in use.
void GlowProbe::PutLooksBack() {
    m_LooksProblem = nullptr;

    for (const uint8_t s_Type : GlowLooks::c_Types) {
        if (!m_Looks.IsPainted(s_Type) || (m_Mode && m_Mode->Uses(s_Type))) {
            continue;
        }

        if (const char* s_Problem = m_Looks.PutBack(s_Type)) {
            m_LooksProblem = s_Problem;
            continue;
        }

        Logger::Info("[GlowProbe] our colours of type {} are gone", s_Type);
        LogLook(s_Type);
    }
}

void GlowProbe::Check() {
    const bool s_IsChanged = std::ranges::any_of(GlowLooks::c_Types, [&](uint8_t p_Type) { return m_Looks.HasGameChanged(p_Type); });
    m_LooksProblem = s_IsChanged ? "the game has changed them, switch off and on again" : m_LooksProblem;
    m_SightProblem = m_Mode->m_TypeForAll == 0 ? m_Chams.FindProblem() : nullptr;
    LogState();
}

// ---- The log ----

void GlowProbe::LogLook(uint8_t p_Type) const {
    GlowLook l;

    if (const char* s_Problem = m_Looks.Read(p_Type, l)) {
        Logger::Info("[GlowProbe] type {}: {}", p_Type, s_Problem);
        return;
    }

    const auto& c = l.m_Color;
    const auto& o = l.m_OutlineColor;
    Logger::Info("[GlowProbe] type {}: colour {} {} {} {}, outline {} {} {} {}, width {}, fade speed {}, vignette {} {}, near {}, far {}",
        p_Type, c[0], c[1], c[2], c[3], o[0], o[1], o[2], o[3], l.m_OutlineWidth, l.m_FadeSpeed, l.m_VignetteRadii[0],
        l.m_VignetteRadii[1], l.m_FadeNear, l.m_FadeFar);
}

void GlowProbe::LogState() const {
    const Chams::Counts& c = m_Chams.GetCounts();
    Logger::Info("[GlowProbe] {}: wanted {}, applied {} (seen {}, blocked {}), refused {}, not tested {}, no mark left {}, drawn {}, put away with ours {}. "
        "Colours: {}, sight: {}", m_Mode->m_Name, c.m_InRange, c.Marked(), c.m_Seen, c.m_Blocked, c.m_Refused, c.m_NotTested, c.m_NoMarkLeft, c.m_Drawn, c.m_Away,
        m_LooksProblem ? m_LooksProblem : "ok", m_SightProblem ? m_SightProblem : "ok");

    if (m_Mode->m_IsSplit) {
        const SplitDraw::Counts s_Split = SplitDraw::GetCounts();
        Logger::Info("[GlowProbe] second drawing: {} shapes in {} drawings, {}", s_Split.m_Shapes, s_Split.m_Drawings, s_Split.m_Problem ? s_Split.m_Problem : "ok");
    }

    if (const Chams::Label* s_Aimed = m_Chams.GetAimed()) {
        Text s_Text;
        PrintAimed(s_Text, s_Aimed);
        Logger::Info("[GlowProbe] {}", s_Text.data());
    }
}

// ---- The sign ----

// Without a level only the text, no NPCs.
void GlowProbe::UpdateSign(bool p_HasLevel) {
    Sign& s_Sign = m_SignDraft;
    const bool s_HasNpcs = p_HasLevel && IsOn();
    const auto s_Labels = m_Chams.GetLabels();

    s_Sign.m_Mode = m_Mode;
    s_Sign.m_Problem = m_Problem;
    s_Sign.m_LooksProblem = m_LooksProblem;
    s_Sign.m_SightProblem = IsOn() ? m_SightProblem : nullptr;
    s_Sign.m_Split = SplitDraw::GetCounts();
    s_Sign.m_Counts = m_Chams.GetCounts();
    s_Sign.m_LabelCount = s_HasNpcs ? s_Labels.size() : 0;
    std::ranges::copy(s_Labels.first(s_Sign.m_LabelCount), s_Sign.m_Labels.begin());
    PrintAimed(s_Sign.m_Aimed, s_HasNpcs ? m_Chams.GetAimed() : nullptr);

    {
        const std::scoped_lock s_Lock(m_SignMutex);
        m_Sign = s_Sign;
    }

    m_IsSignOn = IsOn() || Clock::now() < m_SignEnd;
}

void GlowProbe::OnDraw3D(IRenderer* p_Renderer) {
    if (!m_IsSignOn.load()) {
        return;
    }

    {
        const std::scoped_lock s_Lock(m_SignMutex);
        m_SignShown = m_Sign;
    }

    DrawSign(p_Renderer, m_SignShown);
}

void GlowProbe::DrawSign(IRenderer* p_Renderer, const Sign& p_Sign) const {
    RECT s_Window {};
    GetClientRect(GetForegroundWindow(), &s_Window);
    SVector2 s_Position(s_Window.right * 0.5f, s_Window.bottom * c_SignTop);

    Text s_Text;
    const auto DrawLine = [&](const SVector4& p_Color, std::string_view p_Line) {
        DrawTextAt(p_Renderer, p_Line, s_Position, p_Color);
        s_Position.y += c_LineHeight;
    };

    if (p_Sign.m_Problem) {
        DrawLine(c_Yellow, Print(s_Text, "CHAMS CAN'T RUN: {}", p_Sign.m_Problem));
        return;
    }

    const Chams::Counts& c = p_Sign.m_Counts;

    if (p_Sign.m_Mode && p_Sign.m_Mode != &c_Chams) {
        DrawLine(c_White, Print(s_Text, "{}: {} in range, {} marked, {} refused", p_Sign.m_Mode->m_Name, c.m_InRange, c.Marked(), c.m_Refused));
        DrawLine(c_White, p_Sign.m_Mode->m_Legend);
    }
    else if (p_Sign.m_Mode) {
        DrawLine(c_White, Print(s_Text, "CHAMS ON: {} in range, {} marked ({} seen, {} blocked), {} refused", c.m_InRange, c.Marked(), c.m_Seen,
            c.m_Blocked, c.m_Refused));
    }
    else {
        DrawLine(c_White, "CHAMS OFF");
    }

    if (p_Sign.m_Mode && p_Sign.m_Mode->m_IsSplit) {
        const SplitDraw::Counts& s = p_Sign.m_Split;
        DrawLine(s.m_Problem ? c_Yellow : c_White, Print(s_Text, "Second drawing: {} shapes in {} drawings{}{}", s.m_Shapes, s.m_Drawings, s.m_Problem ? ", " : "",
            s.m_Problem ? s.m_Problem : ""));
    }

    if (!p_Sign.m_Mode && c.m_Away > 0) {
        DrawLine(c_White, Print(s_Text, "{} NPCs get their own glow back when the game has them active again", c.m_Away));
    }

    if (p_Sign.m_LooksProblem) {
        DrawLine(c_Yellow, Print(s_Text, "Colours: {}", p_Sign.m_LooksProblem));
    }

    if (p_Sign.m_SightProblem) {
        DrawLine(c_Yellow, Print(s_Text, "Seen or blocked isn't up to date: {}", p_Sign.m_SightProblem));
    }

    for (const Text* s_Line : { &p_Sign.m_Aimed, &p_Sign.m_Message }) {
        if (s_Line->front()) {
            DrawLine(c_White, s_Line->data());
        }
    }

    for (const Chams::Label& s_Label : std::span(p_Sign.m_Labels).first(p_Sign.m_LabelCount)) {
        const SVector3 s_Top(s_Label.m_Foot.x, s_Label.m_Foot.y, s_Label.m_Foot.z + c_LabelHeight);

        if (SDK()->WorldToScreen(s_Top, s_Position)) {
            DrawTextAt(p_Renderer, PrintLabel(s_Text, s_Label), s_Position, s_Label.m_Status == Chams::Status::Marked ? c_White : c_Yellow);
        }
    }
}

// ---- Detour ----

// Any thread, before the level is taken down. Only leaves a note for the next update.
DEFINE_PLUGIN_DETOUR(GlowProbe, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene) {
    m_SettleUpdates = c_SettleUpdates;
    m_IsCleared = true;
    m_IsSignOn = false;

    return HookAction::Continue();
}

DEFINE_ZHM_PLUGIN(GlowProbe);
