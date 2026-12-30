#pragma once

#include <chrono>

#include "ChamsSwitch.h"
#include "Menu.h"
#include "Recoil.h"
#include "SightTracker.h"
#include "Spin.h"

// The one AimAssist window (spec docs/specs/menu-redesign.md): what the mod keeps for the menu. Render thread only.
constexpr float c_UiDefaultAccent[3] = { 0.85f, 0.15f, 0.15f }; // red
constexpr float c_UiDefaultOpacity = 0.95f;
constexpr float c_UiMinOpacity = 0.5f;
constexpr float c_UiMaxOpacity = 1.f;
constexpr float c_UiDefaultScale = 1.f;
constexpr float c_UiMinScale = 0.75f;
constexpr float c_UiMaxScale = 1.5f;
constexpr auto c_UiTextRefresh = std::chrono::milliseconds(250);

// The values last written to (or read from) the settings file.
struct UiSaved {
    float m_Accent[3] = { c_UiDefaultAccent[0], c_UiDefaultAccent[1], c_UiDefaultAccent[2] };
    float m_Opacity = c_UiDefaultOpacity;
    float m_Scale = c_UiDefaultScale;
    Menu::Tab m_Tab = Menu::Tab::Aimbot;
    float m_SpinSpeed = Spin::c_DefaultSpeed;
    float m_LookDownAngle = Spin::c_DefaultLookDown;
    bool m_Tracers = false;
    int m_Recoil = Recoil::c_NormalSlider;
    Recoil::Mode m_RecoilMode = Recoil::Mode::AlwaysHit;
    ChamsSwitch::Colors m_ChamsColors;
    ActiveTrack m_ActiveTrack = ActiveTrack::Off;
    float m_ChamsRange = Chams::c_DefaultRange;
};

// What stops the aimbot from working. String literals, "" = nothing.
struct AimbotProblem {
    const char* m_Message = "";
    const char* m_Detail = "";
};

struct UiState {
    // Saved through the mod's settings (mods/AimAssist.ini, section "ui").
    Menu::Tab m_Tab = Menu::Tab::Aimbot;
    float m_Accent[3] = { c_UiDefaultAccent[0], c_UiDefaultAccent[1], c_UiDefaultAccent[2] }; // as picked
    float m_Opacity = c_UiDefaultOpacity;
    float m_Scale = c_UiDefaultScale;
    float m_SpinSpeed = Spin::c_DefaultSpeed; // section "spin"
    float m_LookDownAngle = Spin::c_DefaultLookDown; // section "spin"
    bool m_Tracers = false; // section "esp"
    ActiveTrack m_ActiveTrack = ActiveTrack::Off; // section "esp"
    int m_Recoil = Recoil::c_NormalSlider; // section "recoil"
    Recoil::Mode m_RecoilMode = Recoil::Mode::AlwaysHit; // section "recoil"
    ChamsSwitch::Colors m_ChamsColors; // section "chams"
    float m_ChamsRange = Chams::c_DefaultRange; // section "chams"
    bool m_Dirty = false; // a saved value changed; written once no widget is held
    UiSaved m_Saved;

    // The footer's texts, rebuilt every c_UiTextRefresh.
    std::chrono::steady_clock::time_point m_TextTime;
    char m_Fps[16] = "";
    AimbotProblem m_Problem;

    Menu::State m_Menu; // the menu's own: animations, the figure, where the window is

    void SetAccent(const float p_Rgb[3]);
    void SetChamsColors(const float p_Seen[4], const float p_Hidden[4]);
};
