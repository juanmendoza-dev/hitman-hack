#pragma once

#include <chrono>

#include <imgui.h>

#include "Recoil.h"
#include "Spin.h"

// The one AimAssist window (spec docs/specs/custom-ui.md). Render thread only.
enum class UiTab : int {
    Aimbot = 0,
    Esp = 1,
    Misc = 2,
};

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
    UiTab m_Tab = UiTab::Aimbot;
    float m_SpinSpeed = Spin::c_DefaultSpeed;
    float m_LookDownAngle = Spin::c_DefaultLookDown;
    bool m_Tracers = false;
    int m_Recoil = Recoil::c_NormalSlider;
    Recoil::Mode m_RecoilMode = Recoil::Mode::AlwaysHit;
};

// What stops the aimbot from working. String literals, "" = nothing.
struct AimbotProblem {
    const char* m_Message = "";
    const char* m_Detail = "";
};

struct UiState {
    // Saved through the mod's settings (mods/AimAssist.ini, section "ui").
    UiTab m_Tab = UiTab::Aimbot;
    float m_Accent[3] = { c_UiDefaultAccent[0], c_UiDefaultAccent[1], c_UiDefaultAccent[2] }; // as picked
    float m_Opacity = c_UiDefaultOpacity;
    float m_Scale = c_UiDefaultScale; // the slider's value
    float m_AppliedScale = c_UiDefaultScale; // follows m_Scale on release, so the slider doesn't move under the mouse
    float m_SpinSpeed = Spin::c_DefaultSpeed; // section "spin"
    float m_LookDownAngle = Spin::c_DefaultLookDown; // section "spin"
    bool m_Tracers = false; // section "esp"
    int m_Recoil = Recoil::c_NormalSlider; // section "recoil"
    Recoil::Mode m_RecoilMode = Recoil::Mode::AlwaysHit; // section "recoil"
    bool m_Dirty = false; // a saved value changed; written once no widget is held
    UiSaved m_Saved;

    // Derived from m_Accent when it changes, clamped so white text stays readable.
    ImVec4 m_AccentColor;
    ImVec4 m_AccentHovered;
    ImVec4 m_AccentActive;

    // Status bar and the line under the Aimbot toggle, rebuilt every c_UiTextRefresh.
    std::chrono::steady_clock::time_point m_StatusTime;
    char m_Status[256] = "";
    AimbotProblem m_Problem;

    bool m_PlacedOnScreen = false; // done once per launch, so the window can still be dragged anywhere

    void SetAccent(const float p_Rgb[3]);
};
