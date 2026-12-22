#pragma once

#include <chrono>

#include <imgui.h>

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
constexpr auto c_UiCostWindow = std::chrono::seconds(1);

// UI cost per frame (OnDrawUI's DrawWindow call) over the last full second, one per state (open, closed).
struct UiCost {
    std::chrono::steady_clock::time_point m_WindowStart;
    double m_Total = 0.0;
    float m_Max = 0.f;
    int m_Frames = 0;
    // Published at the end of each second.
    float m_ShownAverage = 0.f;
    float m_ShownMax = 0.f;
    int m_ShownFrames = 0;

    void Record(float p_Micros, std::chrono::steady_clock::time_point p_Now);
};

// The values last written to (or read from) the settings file.
struct UiSaved {
    float m_Accent[3] = { c_UiDefaultAccent[0], c_UiDefaultAccent[1], c_UiDefaultAccent[2] };
    float m_Opacity = c_UiDefaultOpacity;
    float m_Scale = c_UiDefaultScale;
    UiTab m_Tab = UiTab::Aimbot;
    float m_SpinSpeed = Spin::c_DefaultSpeed;
    bool m_Tracers = false;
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
    bool m_Tracers = false; // section "esp"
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

    UiCost m_OpenCost;
    UiCost m_ClosedCost;

    void SetAccent(const float p_Rgb[3]);
};
