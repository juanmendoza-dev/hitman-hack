#include "AimAssist.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string_view>

#include <imgui.h>

namespace {
    constexpr char c_UiSection[] = "ui";
    // In font sizes and widget rows, because the SDK scales the font with the resolution (16.8 px at 1080p). The
    // smallest window that shows the longest tab (Aimbot, with a two-line message) without scrolling at UI scale 1.
    constexpr float c_UiMinWidthFonts = 45.f;
    constexpr float c_UiMinHeightRows = 22.f;
    constexpr float c_UiNavWidthFonts = 7.2f;
    // White text on the accent (buttons, headers, the selected tab) stays readable between these luminances.
    constexpr float c_UiMinAccentLuminance = 0.08f;
    constexpr float c_UiMaxAccentLuminance = 0.40f;
    // The fixed set pushed around our window, popped at its end.
    constexpr int c_UiStyleColorCount = 13;

    float Luminance(const float p_Rgb[3]) {
        return 0.2126f * p_Rgb[0] + 0.7152f * p_Rgb[1] + 0.0722f * p_Rgb[2];
    }

    // Luminance is linear in RGB, so scaling toward black or mixing toward white lands on the limit exactly.
    void ClampLuminance(float p_Rgb[3]) {
        const float s_Luminance = Luminance(p_Rgb);

        if (s_Luminance > c_UiMaxAccentLuminance) {
            for (int i = 0; i < 3; ++i) {
                p_Rgb[i] *= c_UiMaxAccentLuminance / s_Luminance;
            }
        }
        else if (s_Luminance < c_UiMinAccentLuminance) {
            const float s_Mix = (c_UiMinAccentLuminance - s_Luminance) / (1.f - s_Luminance);

            for (int i = 0; i < 3; ++i) {
                p_Rgb[i] += (1.f - p_Rgb[i]) * s_Mix;
            }
        }
    }

    ImVec4 Scaled(const ImVec4& p_Color, float p_Factor) {
        return ImVec4(
            std::min(p_Color.x * p_Factor, 1.f), std::min(p_Color.y * p_Factor, 1.f), std::min(p_Color.z * p_Factor, 1.f),
            p_Color.w
        );
    }

    float ClampFinite(float p_Value, float p_Min, float p_Max, float p_Default) {
        return std::isfinite(p_Value) ? std::clamp(p_Value, p_Min, p_Max) : p_Default;
    }

    // Between Begin and End. The minimum size can push a window saved near the edge off the screen: move it back in. One
    // the user keeps on another monitor is left alone.
    void KeepOnScreen(const ImGuiViewport& p_Viewport) {
        const ImVec2 s_Pos = ImGui::GetWindowPos();
        const ImVec2 s_Size = ImGui::GetWindowSize();
        const ImVec2 s_Min = p_Viewport.WorkPos;
        const ImVec2 s_Max(s_Min.x + p_Viewport.WorkSize.x, s_Min.y + p_Viewport.WorkSize.y);

        if (s_Pos.x < s_Min.x || s_Pos.y < s_Min.y || s_Pos.x >= s_Max.x || s_Pos.y >= s_Max.y) {
            return;
        }

        ImGui::SetWindowPos(ImVec2(
            std::max(s_Min.x, std::min(s_Pos.x, s_Max.x - s_Size.x)),
            std::max(s_Min.y, std::min(s_Pos.y, s_Max.y - s_Size.y))
        ));
    }

    void TabButton(const char* p_Label, UiTab p_Tab, UiTab& p_Selected) {
        if (ImGui::Selectable(p_Label, p_Selected == p_Tab)) {
            p_Selected = p_Tab;
        }
    }
}

// Render thread, when the picker changes (or at load and reset), never per frame.
void UiState::SetAccent(const float p_Rgb[3]) {
    float s_Rgb[3];

    for (int i = 0; i < 3; ++i) {
        m_Accent[i] = ClampFinite(p_Rgb[i], 0.f, 1.f, c_UiDefaultAccent[i]);
        s_Rgb[i] = m_Accent[i];
    }

    ClampLuminance(s_Rgb);

    m_AccentColor = ImVec4(s_Rgb[0], s_Rgb[1], s_Rgb[2], 1.f);
    m_AccentHovered = Scaled(m_AccentColor, 1.25f);
    m_AccentActive = Scaled(m_AccentColor, 0.8f);
}

// Init, once. Values out of range (a hand-edited ini) fall back to the default or the nearest limit.
void AimAssist::LoadUiSettings() {
    const float s_Accent[3] = {
        static_cast<float>(GetSettingDouble(c_UiSection, "accent_r", c_UiDefaultAccent[0])),
        static_cast<float>(GetSettingDouble(c_UiSection, "accent_g", c_UiDefaultAccent[1])),
        static_cast<float>(GetSettingDouble(c_UiSection, "accent_b", c_UiDefaultAccent[2])),
    };

    m_Ui.SetAccent(s_Accent);
    m_Ui.m_Opacity = ClampFinite(
        static_cast<float>(GetSettingDouble(c_UiSection, "opacity", c_UiDefaultOpacity)), c_UiMinOpacity, c_UiMaxOpacity,
        c_UiDefaultOpacity
    );
    m_Ui.m_Scale = ClampFinite(
        static_cast<float>(GetSettingDouble(c_UiSection, "scale", c_UiDefaultScale)), c_UiMinScale, c_UiMaxScale,
        c_UiDefaultScale
    );
    m_Ui.m_AppliedScale = m_Ui.m_Scale;
    m_Ui.m_Tab = static_cast<UiTab>(std::clamp<int64>(
        GetSettingInt(c_UiSection, "tab", static_cast<int64>(UiTab::Aimbot)), static_cast<int64>(UiTab::Aimbot),
        static_cast<int64>(UiTab::Misc)
    ));
    m_Ui.m_SpinSpeed = ClampFinite(
        static_cast<float>(GetSettingDouble("spin", "speed", Spin::c_DefaultSpeed)), Spin::c_MinSpeed, Spin::c_MaxSpeed,
        Spin::c_DefaultSpeed
    );
    Spin::SetSpeed(m_Ui.m_SpinSpeed);
    m_Ui.m_LookDownAngle = ClampFinite(
        static_cast<float>(GetSettingDouble("spin", "look_down_angle", Spin::c_DefaultLookDown)), Spin::c_MinLookDown,
        Spin::c_MaxLookDown, Spin::c_DefaultLookDown
    );
    Spin::SetLookDownAngle(m_Ui.m_LookDownAngle);
    m_Ui.m_Tracers = GetSettingBool("esp", "tracers", false);
    m_Ui.m_Recoil = static_cast<int>(std::clamp<int64>(
        GetSettingInt("recoil", "amount", Recoil::c_NormalSlider), Recoil::c_MinSlider, Recoil::c_MaxSlider
    ));
    Recoil::SetSlider(m_Ui.m_Recoil);
    m_Ui.m_RecoilMode = GetSettingInt("recoil", "mode", static_cast<int64>(Recoil::Mode::AlwaysHit)) ==
        static_cast<int64>(Recoil::Mode::Wait) ? Recoil::Mode::Wait : Recoil::Mode::AlwaysHit;
    Recoil::SetMode(m_Ui.m_RecoilMode);
    m_Ui.m_Saved = UiSaved { { m_Ui.m_Accent[0], m_Ui.m_Accent[1], m_Ui.m_Accent[2] }, m_Ui.m_Opacity, m_Ui.m_Scale,
                             m_Ui.m_Tab, m_Ui.m_SpinSpeed, m_Ui.m_LookDownAngle, m_Ui.m_Tracers, m_Ui.m_Recoil,
                             m_Ui.m_RecoilMode };
}

// Render thread, once a changed value is let go of. Each SetSetting* rewrites mods/AimAssist.ini, so only the values
// that differ from the last write are written.
void AimAssist::SaveUiSettings() {
    UiState& s_Ui = m_Ui;
    UiSaved& s_Saved = s_Ui.m_Saved;
    static constexpr std::string_view c_AccentKeys[3] = { "accent_r", "accent_g", "accent_b" };

    for (int i = 0; i < 3; ++i) {
        if (s_Saved.m_Accent[i] != s_Ui.m_Accent[i]) {
            SetSettingDouble(c_UiSection, c_AccentKeys[i], s_Ui.m_Accent[i]);
            s_Saved.m_Accent[i] = s_Ui.m_Accent[i];
        }
    }

    if (s_Saved.m_Opacity != s_Ui.m_Opacity) {
        SetSettingDouble(c_UiSection, "opacity", s_Ui.m_Opacity);
        s_Saved.m_Opacity = s_Ui.m_Opacity;
    }

    if (s_Saved.m_Scale != s_Ui.m_Scale) {
        SetSettingDouble(c_UiSection, "scale", s_Ui.m_Scale);
        s_Saved.m_Scale = s_Ui.m_Scale;
    }

    if (s_Saved.m_Tab != s_Ui.m_Tab) {
        SetSettingInt(c_UiSection, "tab", static_cast<int64>(s_Ui.m_Tab));
        s_Saved.m_Tab = s_Ui.m_Tab;
    }

    if (s_Saved.m_SpinSpeed != s_Ui.m_SpinSpeed) {
        SetSettingDouble("spin", "speed", s_Ui.m_SpinSpeed);
        s_Saved.m_SpinSpeed = s_Ui.m_SpinSpeed;
    }

    if (s_Saved.m_LookDownAngle != s_Ui.m_LookDownAngle) {
        SetSettingDouble("spin", "look_down_angle", s_Ui.m_LookDownAngle);
        s_Saved.m_LookDownAngle = s_Ui.m_LookDownAngle;
    }

    if (s_Saved.m_Tracers != s_Ui.m_Tracers) {
        SetSettingBool("esp", "tracers", s_Ui.m_Tracers);
        s_Saved.m_Tracers = s_Ui.m_Tracers;
    }

    if (s_Saved.m_Recoil != s_Ui.m_Recoil) {
        SetSettingInt("recoil", "amount", s_Ui.m_Recoil);
        s_Saved.m_Recoil = s_Ui.m_Recoil;
    }

    if (s_Saved.m_RecoilMode != s_Ui.m_RecoilMode) {
        SetSettingInt("recoil", "mode", static_cast<int64>(s_Ui.m_RecoilMode));
        s_Saved.m_RecoilMode = s_Ui.m_RecoilMode;
    }

    s_Ui.m_Dirty = false;
}

// Render thread. Closed (no SDK UI focus): returns before any ImGui call. Open: one window, the selected tab only.
void AimAssist::DrawWindow(bool p_HasFocus) {
    if (!p_HasFocus) {
        return;
    }

    UiState& s_Ui = m_Ui;
    const auto s_Now = std::chrono::steady_clock::now();

    if (s_Now - s_Ui.m_StatusTime >= c_UiTextRefresh) {
        s_Ui.m_StatusTime = s_Now;
        s_Ui.m_Problem = FindAimbotProblem();
        FormatStatusLine(s_Ui.m_Status, sizeof(s_Ui.m_Status));
    }

    const ImVec4 s_Dark(0.09f, 0.09f, 0.10f, s_Ui.m_Opacity);
    const ImVec4 s_Frame(0.18f, 0.18f, 0.20f, 1.f);
    const ImVec4 s_FrameHovered(0.24f, 0.24f, 0.26f, 1.f);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, s_Dark);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, s_Dark);
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, s_Ui.m_AccentColor);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, s_Frame);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, s_FrameHovered);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, s_FrameHovered);
    ImGui::PushStyleColor(ImGuiCol_Button, s_Ui.m_AccentColor);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, s_Ui.m_AccentHovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, s_Ui.m_AccentActive);
    ImGui::PushStyleColor(ImGuiCol_Header, s_Ui.m_AccentColor);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, s_Ui.m_AccentHovered);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, s_Ui.m_AccentActive);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, s_Ui.m_AccentHovered);

    const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(s_Viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    // A minimum, not only a first size: imgui.ini remembers the older, smaller window.
    const ImVec2 s_MinSize(
        std::min(ImGui::GetFontSize() * c_UiMinWidthFonts, s_Viewport->WorkSize.x),
        std::min(ImGui::GetFrameHeightWithSpacing() * c_UiMinHeightRows, s_Viewport->WorkSize.y)
    );
    ImGui::SetNextWindowSizeConstraints(s_MinSize, ImVec2(FLT_MAX, FLT_MAX));
    ImGui::SetNextWindowSize(s_MinSize, ImGuiCond_FirstUseEver);

    // No close button and no collapse: with hide_sdk_menus the window is all there is, and Insert closes it.
    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    const bool s_IsExpanded = ImGui::Begin("HITMAN HACKS###AimAssistWindow", nullptr, ImGuiWindowFlags_NoCollapse);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    if (!s_Ui.m_PlacedOnScreen) {
        s_Ui.m_PlacedOnScreen = true;
        KeepOnScreen(*s_Viewport);
    }

    if (s_IsExpanded) {
        ImGui::SetWindowFontScale(s_Ui.m_AppliedScale);

        const float s_StatusHeight = ImGui::GetFrameHeightWithSpacing();
        const UiTab s_TabBefore = s_Ui.m_Tab;

        ImGui::BeginChild("##nav", ImVec2(ImGui::GetFontSize() * c_UiNavWidthFonts, -s_StatusHeight), ImGuiChildFlags_Borders);
        TabButton("Aimbot", UiTab::Aimbot, s_Ui.m_Tab);
        TabButton("ESP", UiTab::Esp, s_Ui.m_Tab);
        TabButton("Misc", UiTab::Misc, s_Ui.m_Tab);
        ImGui::SetCursorPosY(std::max(
            ImGui::GetCursorPosY(), ImGui::GetWindowHeight() - ImGui::GetTextLineHeightWithSpacing() * 2.f -
            ImGui::GetStyle().WindowPadding.y
        ));
        ImGui::TextDisabled("End = panic");
        ImGui::TextDisabled("(aimbot off)");
        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::BeginChild("##tab", ImVec2(0.f, -s_StatusHeight), ImGuiChildFlags_Borders);
        ImGui::PushTextWrapPos(0.f);

        switch (s_Ui.m_Tab) {
            case UiTab::Aimbot:
                DrawAimbotTab();
                break;
            case UiTab::Esp:
                DrawEspTab();
                break;
            default:
                DrawMiscTab();
                break;
        }

        ImGui::PopTextWrapPos();
        ImGui::EndChild();

        ImGui::TextUnformatted(s_Ui.m_Status);

        if (s_Ui.m_Tab != s_TabBefore) {
            s_Ui.m_Dirty = true;
        }
    }

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleColor(c_UiStyleColorCount);

    // Written once nothing is held: a slider drag or a colour pick is one write, on release.
    if (s_Ui.m_Dirty && !ImGui::IsAnyItemActive()) {
        SaveUiSettings();
    }
}

void AimAssist::DrawAimbotTab() {
    DrawAimbotControls();
    DrawRecoilControls();
}

// Both apply at once. The slider works with the aimbot off too, so neither depends on the Aimbot box.
void AimAssist::DrawRecoilControls() {
    UiState& s_Ui = m_Ui;

    ImGui::SeparatorText("Recoil");

    if (ImGui::SliderInt(
        "Recoil", &s_Ui.m_Recoil, Recoil::c_MinSlider, Recoil::c_MaxSlider, "%d", ImGuiSliderFlags_AlwaysClamp
    )) {
        Recoil::SetSlider(s_Ui.m_Recoil);
        s_Ui.m_Dirty = true;
    }

    ImGui::SetItemTooltip("0: no kick. 50: the game's own. 100: every gun kicks like a Desert Eagle.");

    if (const char* s_Problem = Recoil::SliderProblem(); *s_Problem) {
        ImGui::TextDisabled("%s", s_Problem);
    }

    const char* s_ModeProblem = Recoil::ModeProblem();
    int s_Mode = static_cast<int>(s_Ui.m_RecoilMode);

    ImGui::BeginDisabled(*s_ModeProblem != '\0');
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("While locked:");
    ImGui::SameLine();
    bool s_Changed = ImGui::RadioButton("Always hit", &s_Mode, static_cast<int>(Recoil::Mode::AlwaysHit));
    ImGui::SetItemTooltip("Every shot goes to the head, also while the view is thrown up.");
    ImGui::SameLine();
    s_Changed |= ImGui::RadioButton("Wait", &s_Mode, static_cast<int>(Recoil::Mode::Wait));
    ImGui::SetItemTooltip("A click fires once the aim is back on the head.");
    ImGui::EndDisabled();

    if (*s_ModeProblem) {
        ImGui::TextDisabled("%s", s_ModeProblem);
    }

    if (s_Changed) {
        s_Ui.m_RecoilMode = static_cast<Recoil::Mode>(s_Mode);
        Recoil::SetMode(s_Ui.m_RecoilMode);
        s_Ui.m_Dirty = true;
    }
}

void AimAssist::DrawEspTab() {
    DrawEspControls();
    DrawSkeletonControls();
}

void AimAssist::DrawMiscTab() {
    UiState& s_Ui = m_Ui;

    ImGui::SeparatorText("Anti-aim");
    ImGui::BeginDisabled(!Spin::DrawCheckbox());

    if (ImGui::SliderFloat(
        "Spin speed", &s_Ui.m_SpinSpeed, Spin::c_MinSpeed, Spin::c_MaxSpeed, "%.0f deg/s", ImGuiSliderFlags_AlwaysClamp
    )) {
        s_Ui.m_SpinSpeed = ClampFinite(s_Ui.m_SpinSpeed, Spin::c_MinSpeed, Spin::c_MaxSpeed, Spin::c_DefaultSpeed);
        Spin::SetSpeed(s_Ui.m_SpinSpeed);
        s_Ui.m_Dirty = true;
    }

    ImGui::EndDisabled();
    ImGui::BeginDisabled(!Spin::DrawLookDownCheckbox());

    if (ImGui::SliderFloat(
        "Look-down angle", &s_Ui.m_LookDownAngle, Spin::c_MinLookDown, Spin::c_MaxLookDown, "%.0f deg",
        ImGuiSliderFlags_AlwaysClamp
    )) {
        s_Ui.m_LookDownAngle = ClampFinite(
            s_Ui.m_LookDownAngle, Spin::c_MinLookDown, Spin::c_MaxLookDown, Spin::c_DefaultLookDown
        );
        Spin::SetLookDownAngle(s_Ui.m_LookDownAngle);
        s_Ui.m_Dirty = true;
    }

    ImGui::EndDisabled();
    ImGui::SeparatorText("Appearance");

    float s_Accent[3] = { s_Ui.m_Accent[0], s_Ui.m_Accent[1], s_Ui.m_Accent[2] };

    if (ImGui::ColorEdit3("Accent colour", s_Accent)) {
        s_Ui.SetAccent(s_Accent);
        s_Ui.m_Dirty = true;
    }

    ImGui::SetItemTooltip("Very light or dark colours are toned so the text stays readable.");
    ImGui::SameLine();

    if (ImGui::Button("Reset##accent")) {
        s_Ui.SetAccent(c_UiDefaultAccent);
        s_Ui.m_Dirty = true;
    }

    if (ImGui::SliderFloat(
        "Window opacity", &s_Ui.m_Opacity, c_UiMinOpacity, c_UiMaxOpacity, "%.2f", ImGuiSliderFlags_AlwaysClamp
    )) {
        s_Ui.m_Opacity = ClampFinite(s_Ui.m_Opacity, c_UiMinOpacity, c_UiMaxOpacity, c_UiDefaultOpacity);
        s_Ui.m_Dirty = true;
    }

    if (ImGui::SliderFloat("UI scale", &s_Ui.m_Scale, c_UiMinScale, c_UiMaxScale, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
        s_Ui.m_Scale = ClampFinite(s_Ui.m_Scale, c_UiMinScale, c_UiMaxScale, c_UiDefaultScale);
        s_Ui.m_Dirty = true;
    }

    // Applied on release, so the slider doesn't resize under the mouse while it's dragged.
    if (!ImGui::IsItemActive()) {
        s_Ui.m_AppliedScale = s_Ui.m_Scale;
    }

    if (ImGui::Button("Reset UI settings")) {
        s_Ui.SetAccent(c_UiDefaultAccent);
        s_Ui.m_Opacity = c_UiDefaultOpacity;
        s_Ui.m_Scale = c_UiDefaultScale;
        s_Ui.m_AppliedScale = c_UiDefaultScale;
        s_Ui.m_Tracers = false;
        s_Ui.m_Dirty = true;
    }

    ImGui::SetItemTooltip("Colour, opacity, scale and tracers go back to their defaults.");

    ImGui::SeparatorText("Keys");
    ImGui::TextUnformatted("Insert: menu");
    ImGui::TextUnformatted("F11: hide all");
    ImGui::TextUnformatted("End: panic (aimbot off)");

    ImGui::Separator();
    ImGui::TextDisabled("AimAssist built " __DATE__ " " __TIME__ ", for HITMAN 3 3.300.1.0");
}
