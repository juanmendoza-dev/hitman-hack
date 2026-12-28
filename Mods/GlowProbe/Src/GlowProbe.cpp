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
    // Order of GlowProbe::Key. The second one is for keyboards without a number pad. Neither the game's key list, the SDK
    // nor our other mods have any of them.
    constexpr std::array<std::array<int, 2>, 4> c_Keys { { { VK_ADD, VK_F2 }, { VK_SUBTRACT, VK_DELETE }, { VK_MULTIPLY, VK_SCROLL }, { VK_DIVIDE, VK_PAUSE } } };

    constexpr int c_SettleUpdates = 15;           // in a row with the scene playing, after it was cleared
    constexpr std::chrono::seconds c_SignTime(8); // after the last key, when nothing is changed any more

    constexpr float c_SignTop = 0.12f; // of the screen's height, under the recorder's sign
    constexpr float c_LineHeight = 26.f;
    constexpr float c_MarkerHeight = 2.1f; // over the feet, clear of the body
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

    uint8_t TypeAfter(uint8_t p_Type) {
        const auto s_Found = std::ranges::find(GlowLooks::c_Types, p_Type);
        const size_t s_Next = s_Found - GlowLooks::c_Types.begin() + 1;
        return GlowLooks::c_Types[s_Next % GlowLooks::c_Types.size()];
    }

    // These settings alone keep the glow from showing.
    bool CanHide(const GlowLook& p_Look, float p_Distance) {
        return p_Look.m_FadeSpeed <= 0 || p_Look.m_OutlineWidth <= 0.f || p_Look.m_FadeFar <= p_Distance;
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
}

template <class... T>
void GlowProbe::Say(std::format_string<const T&...> p_Format, const T&... p_Values) {
    Logger::Info("[GlowProbe] {}", Print(m_SignDraft.m_Message, p_Format, p_Values...));
}

// No call into the game here: this isn't its thread, and the level may be gone. What is changed stays until the level
// is loaded again.
GlowProbe::~GlowProbe() {
    const ZMemberDelegate<GlowProbe, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &GlowProbe::OnPlayUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);

    if (m_ChangedCount > 0 || m_Looks.IsAnyBright()) {
        Logger::Warn("[GlowProbe] unloaded with {} NPCs changed, colours changed: {}. Load the level again to be rid of it",
            m_ChangedCount, m_Looks.IsAnyBright());
    }
}

void GlowProbe::Init() {
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &GlowProbe::OnClearScene);
}

void GlowProbe::OnEngineInitialized() {
    const auto s_ModuleBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    m_Problem = m_Override.Init(s_ModuleBase);
    m_LooksProblem = m_Looks.Init(s_ModuleBase);

    const ZMemberDelegate<GlowProbe, void(const SGameUpdateEvent&)> s_PlayUpdate(this, &GlowProbe::OnPlayUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_PlayUpdate, 1, EUpdateMode::eUpdatePlayMode);

    Logger::Info("[GlowProbe] ready, nothing changed. Glow calls: {}, colours: {}. Num + next type, Num - put NPCs back, "
        "Num * bright, Num / old colours", m_Problem ? m_Problem : "ok", m_LooksProblem ? m_LooksProblem : "ok");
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

// The NPCs and their models went with the level, and our override with them.
void GlowProbe::OnLevelCleared() {
    if (m_ChangedCount > 0) {
        Say("The level was cleared, changed NPCs that went with it: {}", m_ChangedCount);
    }

    m_ChangedCount = 0;
    m_LastNpc = {};
    m_IsNewLevel = true;
    m_AreLooksLogged = false;
}

void GlowProbe::OnLevelReady() {
    m_IsNewLevel = false;

    if (m_Looks.IsAnyBright()) {
        m_Looks.ForgetReplaced();
        Say("New level, {}", m_Looks.IsAnyBright() ? "the bright colours are still on" : "it has the game's own colours again");
    }
}

// ---- Keys, game thread ----

bool GlowProbe::TakePress(Key p_Key) {
    const bool s_IsDown = std::ranges::any_of(c_Keys[p_Key], IsDown);
    const bool s_IsPress = s_IsDown && !m_WasDown[p_Key];
    m_WasDown[p_Key] = s_IsDown;

    return s_IsPress && IsGameInFront();
}

// Doesn't run in menus, in the pause and while loading.
void GlowProbe::OnPlayUpdate(const SGameUpdateEvent&) {
    std::array<bool, KeyCount> s_Presses {};

    for (size_t i = 0; i < KeyCount; ++i) {
        s_Presses[i] = TakePress(static_cast<Key>(i));
    }

    if (m_IsCleared.exchange(false)) {
        OnLevelCleared();
    }

    const bool s_IsPress = std::ranges::find(s_Presses, true) != s_Presses.end();
    const bool s_IsReady = IsLevelReady();

    if (s_IsPress) {
        m_SignEnd = Clock::now() + c_SignTime;
    }

    if (m_ChangedCount == 0 && !m_Looks.IsAnyBright() && Clock::now() >= m_SignEnd) {
        m_IsSignOn = false;
        return; // off: nothing of the game is read
    }

    if (m_Problem || !s_IsReady) {
        if (s_IsPress && !m_Problem) {
            Say("The level isn't ready yet, press again in a moment");
        }

        UpdateSign(nullptr);
        return;
    }

    if (m_IsNewLevel) {
        OnLevelReady();
    }

    NpcList s_Npcs;
    s_Npcs.Read();
    CheckChanged(s_Npcs);

    if (s_IsPress) {
        HandleKeys(s_Presses, s_Npcs);
        ReadLook();
    }

    PutLeavingBack(s_Npcs);
    UpdateSign(&s_Npcs);
}

void GlowProbe::HandleKeys(const std::array<bool, KeyCount>& p_Presses, const NpcList& p_Npcs) {
    if (!m_AreLooksLogged) {
        std::ranges::for_each(GlowLooks::c_Types, [&](uint8_t p_Type) { LogLook(p_Type); });
        LogLook(GlowLooks::c_ReferenceType);
        m_AreLooksLogged = true;
    }

    if (p_Presses[NextType]) {
        if (const NpcSight* s_Npc = p_Npcs.FindAimed()) {
            StepType(*s_Npc);
        }
        else {
            Say("Nobody near the crosshair");
        }
    }

    if (p_Presses[BrightLook]) {
        MakeBright();
    }

    if (p_Presses[OldLook]) {
        PutLooksBack();
    }

    if (p_Presses[PutNpcsBack]) {
        const auto s_All = std::span(m_Changed).first(m_ChangedCount);
        const auto s_Here = std::ranges::count_if(s_All, [&](const Changed& c) { return p_Npcs.Find(c.m_Key) != nullptr; });
        Say("NPCs to put back: {} now, {} when the game has them active again", s_Here, m_ChangedCount - s_Here);

        for (Changed& s_Changed : s_All) {
            s_Changed.m_IsLeaving = true;
        }
    }
}

// ---- The override on NPCs ----

GlowProbe::Changed* GlowProbe::Find(const NpcKey& p_Key) {
    const auto s_All = std::span(m_Changed).first(m_ChangedCount);
    const auto s_Found = std::ranges::find(s_All, p_Key, &Changed::m_Key);
    return s_Found == s_All.end() ? nullptr : &*s_Found;
}

void GlowProbe::Forget(size_t p_Index) {
    m_Changed[p_Index] = m_Changed[--m_ChangedCount];
}

size_t GlowProbe::StayingCount() const {
    return std::ranges::count(std::span(m_Changed).first(m_ChangedCount), false, &Changed::m_IsLeaving);
}

// An NPC whose model was replaced: the old one may be gone already, so nothing is called on it.
void GlowProbe::CheckChanged(const NpcList& p_Npcs) {
    for (size_t i = m_ChangedCount; i-- > 0;) {
        const NpcSight* s_Npc = p_Npcs.Find(m_Changed[i].m_Key);

        if (s_Npc && s_Npc->m_Model != m_Changed[i].m_Model) {
            Say("NPC {} has another model now, our type went with the old one", s_Npc->m_Key.m_Id);
            Forget(i);
        }
    }
}

void GlowProbe::StepType(const NpcSight& p_Npc) {
    const int32_t s_Id = p_Npc.m_Key.m_Id;
    GlowOverride::State s_Before, s_After;

    if (const char* s_Problem = m_Override.Read(p_Npc.m_Model, s_Before)) {
        Say("NPC {} left alone: {}. Kind {:X}", s_Id, s_Problem, m_Override.ReadKind(p_Npc.m_ModelPointer));
        Logger::Info("[GlowProbe] NPC {}: model pointer {:X}, model entity {:X}", s_Id, p_Npc.m_ModelPointer, p_Npc.m_ModelEntity);
        return;
    }

    Changed* s_Changed = Find(p_Npc.m_Key);
    const bool s_IsOurs = s_Changed && s_Before.m_IsOn && s_Before.m_Type == s_Changed->m_Type;

    if (s_Before.m_IsOn && !s_IsOurs) {
        Say("NPC {} left alone: the game has its own type {} on it", s_Id, s_Before.m_Type);
        return; // ours would take the game's place, and putting back would then end the game's
    }

    if (!s_Changed && m_ChangedCount == m_Changed.size()) {
        Say("{} NPCs are changed already, put them back first", m_ChangedCount);
        return;
    }

    const uint8_t s_Type = s_IsOurs ? TypeAfter(s_Changed->m_Type) : GlowLooks::c_Types.front();

    if (const char* s_Problem = m_Override.Set(p_Npc.m_Model, s_Type)) {
        Say("NPC {} left alone: {}", s_Id, s_Problem);
        return;
    }

    if (!s_Changed) {
        s_Changed = &m_Changed[m_ChangedCount++];
    }

    *s_Changed = { p_Npc.m_Key, p_Npc.m_Model, s_Type };
    m_LastNpc = p_Npc.m_Key;
    m_LastType = s_Type;

    const bool s_IsSet = !m_Override.Read(p_Npc.m_Model, s_After) && s_After.m_IsOn && s_After.m_Type == s_Type;
    Say("NPC {}{}: type {} -> {}, {}. {:.0f} m, {:.1f} deg off", s_Id, p_Npc.m_IsAlive ? "" : " (dead)", s_Before.m_Type, s_Type,
        s_IsSet ? "done" : "BUT IT DIDN'T TAKE", p_Npc.m_Distance, p_Npc.m_Angle);
}

// False when it could not even be looked at.
bool GlowProbe::PutBack(const Changed& p_Changed) {
    const int32_t s_Id = p_Changed.m_Key.m_Id;
    GlowOverride::State s_Before, s_After;
    const char* s_Problem = m_Override.Read(p_Changed.m_Model, s_Before);

    if (!s_Problem && (!s_Before.m_IsOn || s_Before.m_Type != p_Changed.m_Type)) {
        s_Problem = "the game has changed it since";
    }

    if (!s_Problem) {
        s_Problem = m_Override.Clear(p_Changed.m_Model);
    }

    if (s_Problem) {
        Say("NPC {} left alone: {}", s_Id, s_Problem);
        return false;
    }

    const bool s_IsBack = !m_Override.Read(p_Changed.m_Model, s_After) && !s_After.m_IsOn && s_After.m_Type == s_Before.m_TypeBelow;
    Say("NPC {}: type {} -> {}, {}", s_Id, s_Before.m_Type, s_After.m_Type, s_IsBack ? "put back" : "BUT IT DIDN'T TAKE");
    return s_IsBack;
}

void GlowProbe::PutLeavingBack(const NpcList& p_Npcs) {
    size_t s_Back = 0, s_Failed = 0;

    for (size_t i = m_ChangedCount; i-- > 0;) {
        if (!m_Changed[i].m_IsLeaving || !p_Npcs.Find(m_Changed[i].m_Key)) {
            continue;
        }

        PutBack(m_Changed[i]) ? ++s_Back : ++s_Failed;
        Forget(i);
    }

    if (s_Back + s_Failed > 0) {
        Say("NPCs put back: {}, left alone: {}, waiting: {}", s_Back, s_Failed, m_ChangedCount - StayingCount());
        m_SignEnd = Clock::now() + c_SignTime;
    }
}

// ---- Colours and distances ----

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

void GlowProbe::MakeBright() {
    const char* s_Problem = m_Looks.MakeBright(m_LastType);

    if (s_Problem) {
        Say("Type {} not made bright: {}", m_LastType, s_Problem);
        return;
    }

    LogLook(m_LastType);
    Say("Type {} is bright now: magenta, green edge, 200 m", m_LastType);
}

void GlowProbe::PutLooksBack() {
    if (!m_Looks.IsAnyBright()) {
        Say("No colours to put back");
        return;
    }

    for (const uint8_t s_Type : GlowLooks::c_Types) {
        if (m_Looks.IsBright(s_Type)) {
            const char* s_Problem = m_Looks.PutBack(s_Type);
            Say("Colours of type {}: {}", s_Type, s_Problem ? s_Problem : "put back");
            LogLook(s_Type);
        }
    }
}

void GlowProbe::ReadLook() {
    m_SignDraft.m_LookProblem = m_Looks.Read(m_LastType, m_SignDraft.m_Look);
}

// ---- The sign ----

// Without a list only the text, no NPCs.
void GlowProbe::UpdateSign(const NpcList* p_Npcs) {
    Sign& s_Sign = m_SignDraft;
    s_Sign.m_IsOn = true;
    s_Sign.m_Problem = m_Problem;
    s_Sign.m_ChangedCount = m_ChangedCount;
    s_Sign.m_Type = m_LastType;
    s_Sign.m_IsBright = m_Looks.IsBright(m_LastType);
    s_Sign.m_MarkerCount = 0;
    s_Sign.m_NpcId = m_LastNpc.m_Id;

    const NpcSight* s_Last = p_Npcs && Find(m_LastNpc) ? p_Npcs->Find(m_LastNpc) : nullptr;
    s_Sign.m_IsInList = s_Last != nullptr;
    s_Sign.m_Distance = s_Last ? s_Last->m_Distance : 0.f;

    if (p_Npcs) {
        for (const Changed& s_Changed : std::span(m_Changed).first(m_ChangedCount)) {
            if (const NpcSight* s_Npc = p_Npcs->Find(s_Changed.m_Key)) {
                s_Sign.m_Markers[s_Sign.m_MarkerCount++] = { s_Npc->m_Foot, s_Changed.m_Type };
            }
        }

        const NpcSight* s_Aimed = p_Npcs->FindAimed();

        if (s_Aimed && !Find(s_Aimed->m_Key)) {
            s_Sign.m_Markers[s_Sign.m_MarkerCount++] = { s_Aimed->m_Foot, 0 };
        }
    }

    {
        const std::scoped_lock s_Lock(m_SignMutex);
        m_Sign = s_Sign;
    }

    m_IsSignOn = true;
}

void GlowProbe::OnDraw3D(IRenderer* p_Renderer) {
    if (!m_IsSignOn.load()) {
        return;
    }

    Sign s_Sign;

    {
        const std::scoped_lock s_Lock(m_SignMutex);
        s_Sign = m_Sign;
    }

    DrawSign(p_Renderer, s_Sign);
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
        DrawLine(c_Yellow, Print(s_Text, "GLOW PROBE OFF: {}", p_Sign.m_Problem));
        return;
    }

    if (p_Sign.m_IsInList) {
        DrawLine(c_White, Print(s_Text, "GLOW PROBE: NPC {}, type {}, {:.0f} m, {} changed", p_Sign.m_NpcId, p_Sign.m_Type, p_Sign.m_Distance,
            p_Sign.m_ChangedCount));
    }
    else {
        DrawLine(c_White, Print(s_Text, "GLOW PROBE: changed NPCs: {}", p_Sign.m_ChangedCount));
    }

    if (p_Sign.m_LookProblem) {
        DrawLine(c_Yellow, Print(s_Text, "No colours: {}", p_Sign.m_LookProblem));
    }
    else {
        DrawLine(c_White, Print(s_Text, "Type {}{}: seen to {:.0f} m, width {:.2f}, speed {}", p_Sign.m_Type, p_Sign.m_IsBright ? " BRIGHT" : "",
            p_Sign.m_Look.m_FadeFar, p_Sign.m_Look.m_OutlineWidth, p_Sign.m_Look.m_FadeSpeed));

        if (CanHide(p_Sign.m_Look, p_Sign.m_Distance)) {
            DrawLine(c_Yellow, "These settings can hide it: press Num * for bright");
        }
    }

    if (p_Sign.m_Message[0]) {
        DrawLine(c_White, p_Sign.m_Message.data());
    }

    DrawLine(c_White, p_Sign.m_ChangedCount == 0 ? "Aim at an NPC, then Num +" :
        "Num + next type   Num * bright   Num / old colours   Num - put NPCs back");

    for (size_t i = 0; i < p_Sign.m_MarkerCount; ++i) {
        const Marker& s_Marker = p_Sign.m_Markers[i];
        const SVector3 s_Top(s_Marker.m_Foot.x, s_Marker.m_Foot.y, s_Marker.m_Foot.z + c_MarkerHeight);

        if (SDK()->WorldToScreen(s_Top, s_Position)) {
            DrawTextAt(p_Renderer, s_Marker.m_Type == 0 ? "+" : Print(s_Text, "{}", s_Marker.m_Type), s_Position,
                s_Marker.m_Type == 0 ? c_White : c_Yellow);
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
