#include "AimAssist.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

#include <imgui.h>

namespace {
    constexpr char c_UiSection[] = "ui";
    constexpr char c_ChamsSection[] = "chams";
    constexpr std::string_view c_SeenKeys[4] = { "seen_r", "seen_g", "seen_b", "seen_a" };
    constexpr std::string_view c_HiddenKeys[4] = { "hidden_r", "hidden_g", "hidden_b", "hidden_a" };

    float ClampFinite(float p_Value, float p_Min, float p_Max, float p_Default) {
        return std::isfinite(p_Value) ? std::clamp(p_Value, p_Min, p_Max) : p_Default;
    }

    ActiveTrack ToActiveTrack(int64 p_Saved) {
        const bool s_IsKnown = p_Saved >= 0 && p_Saved <= static_cast<int64>(ActiveTrack::Everyone);
        return s_IsKnown ? static_cast<ActiveTrack>(p_Saved) : ActiveTrack::Off;
    }
}

// At load, when the picker changes and at reset, never per frame. The menu keeps what it draws readable itself.
void UiState::SetAccent(const float p_Rgb[3]) {
    for (int i = 0; i < 3; ++i) {
        m_Accent[i] = ClampFinite(p_Rgb[i], 0.f, 1.f, c_UiDefaultAccent[i]);
    }
}

// At load and when a picker changes. What isn't a number becomes the default.
void UiState::SetChamsColors(const float p_Seen[4], const float p_Hidden[4]) {
    constexpr ChamsSwitch::Colors c_Default;

    for (int i = 0; i < 4; ++i) {
        m_ChamsColors.m_Seen[i] = ClampFinite(p_Seen[i], 0.f, 1.f, c_Default.m_Seen[i]);
        m_ChamsColors.m_Hidden[i] = ClampFinite(p_Hidden[i], 0.f, 1.f, c_Default.m_Hidden[i]);
    }
}

// At load, when the slider moves and at reset. What isn't a number becomes the default.
void AimAssist::SetChamsRange(float p_Range) {
    m_Ui.m_ChamsRange = ClampFinite(p_Range, Chams::c_MinRange, Chams::c_MaxRange, Chams::c_DefaultRange);
    m_Chams.SetRange(m_Ui.m_ChamsRange);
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
    m_Ui.m_Tab = static_cast<Menu::Tab>(std::clamp<int64>(
        GetSettingInt(c_UiSection, "tab", static_cast<int64>(Menu::Tab::Aimbot)), static_cast<int64>(Menu::Tab::Aimbot),
        static_cast<int64>(Menu::Tab::Misc)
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
    m_Ui.m_ActiveTrack = ToActiveTrack(GetSettingInt("esp", "active_track", 0));
    m_Ui.m_Recoil = static_cast<int>(std::clamp<int64>(
        GetSettingInt("recoil", "amount", Recoil::c_NormalSlider), Recoil::c_MinSlider, Recoil::c_MaxSlider
    ));
    Recoil::SetSlider(m_Ui.m_Recoil);
    m_Ui.m_RecoilMode = GetSettingInt("recoil", "mode", static_cast<int64>(Recoil::Mode::AlwaysHit)) ==
        static_cast<int64>(Recoil::Mode::Wait) ? Recoil::Mode::Wait : Recoil::Mode::AlwaysHit;
    Recoil::SetMode(m_Ui.m_RecoilMode);

    const ChamsSwitch::Colors s_Default;
    float s_Seen[4], s_Hidden[4];

    for (int i = 0; i < 4; ++i) {
        s_Seen[i] = static_cast<float>(GetSettingDouble(c_ChamsSection, c_SeenKeys[i], s_Default.m_Seen[i]));
        s_Hidden[i] = static_cast<float>(GetSettingDouble(c_ChamsSection, c_HiddenKeys[i], s_Default.m_Hidden[i]));
    }

    m_Ui.SetChamsColors(s_Seen, s_Hidden);
    m_Chams.SetColors(m_Ui.m_ChamsColors);
    SetChamsRange(static_cast<float>(GetSettingDouble(c_ChamsSection, "range", Chams::c_DefaultRange)));
    m_Ui.m_Saved = UiSaved { { m_Ui.m_Accent[0], m_Ui.m_Accent[1], m_Ui.m_Accent[2] }, m_Ui.m_Opacity, m_Ui.m_Scale,
                             m_Ui.m_Tab, m_Ui.m_SpinSpeed, m_Ui.m_LookDownAngle, m_Ui.m_Tracers, m_Ui.m_Recoil,
                             m_Ui.m_RecoilMode, m_Ui.m_ChamsColors, m_Ui.m_ActiveTrack, m_Ui.m_ChamsRange };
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

    if (s_Saved.m_ActiveTrack != s_Ui.m_ActiveTrack) {
        SetSettingInt("esp", "active_track", static_cast<int64>(s_Ui.m_ActiveTrack));
        s_Saved.m_ActiveTrack = s_Ui.m_ActiveTrack;
    }

    if (s_Saved.m_Recoil != s_Ui.m_Recoil) {
        SetSettingInt("recoil", "amount", s_Ui.m_Recoil);
        s_Saved.m_Recoil = s_Ui.m_Recoil;
    }

    if (s_Saved.m_RecoilMode != s_Ui.m_RecoilMode) {
        SetSettingInt("recoil", "mode", static_cast<int64>(s_Ui.m_RecoilMode));
        s_Saved.m_RecoilMode = s_Ui.m_RecoilMode;
    }

    SaveColor(c_ChamsSection, c_SeenKeys, s_Ui.m_ChamsColors.m_Seen, s_Saved.m_ChamsColors.m_Seen);
    SaveColor(c_ChamsSection, c_HiddenKeys, s_Ui.m_ChamsColors.m_Hidden, s_Saved.m_ChamsColors.m_Hidden);

    if (s_Saved.m_ChamsRange != s_Ui.m_ChamsRange) {
        SetSettingDouble(c_ChamsSection, "range", s_Ui.m_ChamsRange);
        s_Saved.m_ChamsRange = s_Ui.m_ChamsRange;
    }

    s_Ui.m_Dirty = false;
}

void AimAssist::SaveColor(
    std::string_view p_Section, const std::string_view (&p_Keys)[4], const GlowLooks::Color& p_Color, GlowLooks::Color& p_Saved
) {
    for (int i = 0; i < 4; ++i) {
        if (p_Saved[i] != p_Color[i]) {
            SetSettingDouble(p_Section, p_Keys[i], p_Color[i]);
            p_Saved[i] = p_Color[i];
        }
    }
}

// Render thread. Closed (no SDK UI focus): returns before any ImGui call. Open: the menu draws a fresh copy of the current
// values, and only what the user changed goes back. Writing all of it back could tick the aimbot again after the panic key.
void AimAssist::DrawWindow(bool p_HasFocus) {
    if (!p_HasFocus) {
        return;
    }

    RefreshMenuTexts();

    // Their notes have to live until Draw returns.
    const Spin::BoxState s_Spin = Spin::ReadBox(Spin::Box::Spin);
    const Spin::BoxState s_LookDown = Spin::ReadBox(Spin::Box::LookDown);
    const ChamsSwitch::MenuState s_Chams = m_Chams.ReadMenu();
    Menu::Model s_Model;
    s_Model.m_Fonts = {
        SDK()->GetImGuiRegularFont(), SDK()->GetImGuiMediumFont(), SDK()->GetImGuiBoldFont(), SDK()->GetImGuiBlackFont()
    };
    s_Model.m_Tab = m_Ui.m_Tab;
    s_Model.m_Fps = m_Ui.m_Fps;
    s_Model.m_Build = "AimAssist built " __DATE__ " " __TIME__ ", for HITMAN 3 3.300.1.0";
    FillAimbotPage(s_Model);
    FillRecoil(s_Model);
    FillVisualsPage(s_Model, s_Chams);
    FillMiscPage(s_Model, s_Spin, s_LookDown);

    Menu::Draw(s_Model, m_Ui.m_Menu);

    if (s_Model.Changed(Menu::Control::Tab)) {
        m_Ui.m_Tab = s_Model.m_Tab;
        m_Ui.m_Dirty = true;
    }

    ApplyAimbotPage(s_Model);
    ApplyRecoil(s_Model);
    ApplyVisualsPage(s_Model);
    ApplyMiscPage(s_Model);

    // Written once nothing is held: a slider drag or a colour pick is one write, on release.
    if (m_Ui.m_Dirty && !ImGui::IsAnyItemActive()) {
        SaveUiSettings();
    }
}

void AimAssist::RefreshMenuTexts() {
    const auto s_Now = std::chrono::steady_clock::now();

    if (s_Now - m_Ui.m_TextTime < c_UiTextRefresh) {
        return;
    }

    m_Ui.m_TextTime = s_Now;
    m_Ui.m_Problem = FindAimbotProblem();
    snprintf(m_Ui.m_Fps, sizeof(m_Ui.m_Fps), "%.0f fps", ImGui::GetIO().Framerate);
}

// On the Aimbot page. The slider works with the aimbot off too, so neither depends on the Aimbot box.
void AimAssist::FillRecoil(Menu::Model& p_Model) {
    p_Model.m_Recoil = { m_Ui.m_Recoil, Recoil::c_MinSlider, Recoil::c_MaxSlider };
    p_Model.m_RecoilProblem = Recoil::SliderProblem();
    p_Model.m_RecoilMode = static_cast<int>(m_Ui.m_RecoilMode);
    p_Model.m_RecoilModeProblem = Recoil::ModeProblem();
}

void AimAssist::ApplyRecoil(const Menu::Model& p_Model) {
    if (p_Model.Changed(Menu::Control::Recoil)) {
        m_Ui.m_Recoil = std::clamp(p_Model.m_Recoil.m_Value, Recoil::c_MinSlider, Recoil::c_MaxSlider);
        Recoil::SetSlider(m_Ui.m_Recoil);
        m_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Menu::Control::RecoilMode)) {
        m_Ui.m_RecoilMode = static_cast<Recoil::Mode>(p_Model.m_RecoilMode);
        Recoil::SetMode(m_Ui.m_RecoilMode);
        m_Ui.m_Dirty = true;
    }
}

void AimAssist::FillMiscPage(Menu::Model& p_Model, const Spin::BoxState& p_Spin, const Spin::BoxState& p_LookDown) {
    p_Model.m_CanTickSpin = p_Spin.m_CanTick;
    p_Model.m_Spin = p_Spin.m_IsTicked;
    p_Model.m_SpinNote = p_Spin.m_Note;
    p_Model.m_SpinSpeed = { m_Ui.m_SpinSpeed, Spin::c_MinSpeed, Spin::c_MaxSpeed };
    p_Model.m_LookDown = p_LookDown.m_IsTicked;
    p_Model.m_LookDownNote = p_LookDown.m_Note;
    p_Model.m_LookDownAngle = { m_Ui.m_LookDownAngle, Spin::c_MinLookDown, Spin::c_MaxLookDown };
    std::ranges::copy(m_Ui.m_Accent, p_Model.m_Accent);
    p_Model.m_Opacity = { m_Ui.m_Opacity, c_UiMinOpacity, c_UiMaxOpacity };
    p_Model.m_Scale = { m_Ui.m_Scale, c_UiMinScale, c_UiMaxScale };
}

void AimAssist::ApplyMiscPage(const Menu::Model& p_Model) {
    using Menu::Control;

    UiState& s_Ui = m_Ui;

    // Not kept here: a tick can fail and untick both, and the next frame reads them again.
    if (p_Model.Changed(Control::Spin)) {
        Spin::TickBox(Spin::Box::Spin, p_Model.m_Spin);
    }

    if (p_Model.Changed(Control::LookDown)) {
        Spin::TickBox(Spin::Box::LookDown, p_Model.m_LookDown);
    }

    if (p_Model.Changed(Control::SpinSpeed)) {
        s_Ui.m_SpinSpeed = ClampFinite(
            p_Model.m_SpinSpeed.m_Value, Spin::c_MinSpeed, Spin::c_MaxSpeed, Spin::c_DefaultSpeed
        );
        Spin::SetSpeed(s_Ui.m_SpinSpeed);
        s_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Control::LookDownAngle)) {
        s_Ui.m_LookDownAngle = ClampFinite(
            p_Model.m_LookDownAngle.m_Value, Spin::c_MinLookDown, Spin::c_MaxLookDown, Spin::c_DefaultLookDown
        );
        Spin::SetLookDownAngle(s_Ui.m_LookDownAngle);
        s_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Control::Accent)) {
        s_Ui.SetAccent(p_Model.m_Accent);
        s_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Control::ResetAccent)) {
        s_Ui.SetAccent(c_UiDefaultAccent);
        s_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Control::Opacity)) {
        s_Ui.m_Opacity = ClampFinite(p_Model.m_Opacity.m_Value, c_UiMinOpacity, c_UiMaxOpacity, c_UiDefaultOpacity);
        s_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Control::Scale)) {
        s_Ui.m_Scale = ClampFinite(p_Model.m_Scale.m_Value, c_UiMinScale, c_UiMaxScale, c_UiDefaultScale);
        s_Ui.m_Dirty = true;
    }

    if (p_Model.Changed(Control::ResetUi)) {
        s_Ui.SetAccent(c_UiDefaultAccent);
        s_Ui.m_Opacity = c_UiDefaultOpacity;
        s_Ui.m_Scale = c_UiDefaultScale;
        s_Ui.m_Tracers = false;
        s_Ui.m_ActiveTrack = ActiveTrack::Off;
        SetChamsRange(Chams::c_DefaultRange);
        s_Ui.m_Dirty = true;
    }
}
