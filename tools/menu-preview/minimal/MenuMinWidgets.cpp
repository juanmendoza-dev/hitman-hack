#include "MenuMinWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>

#include <imgui_internal.h>

namespace MenuMin {
    namespace {
        constexpr float c_SwitchSeconds = 0.2f;
        constexpr float c_HoverSeconds = 0.15f;
        // SliderBehavior's own padding at both ends of the track (imgui_widgets.cpp, grab_padding).
        constexpr float c_ImGuiGrabPadding = 2.f;
        constexpr int c_MaxStepMarks = 10;

        // In font sizes.
        constexpr float c_SwitchWidth = 2.2f;
        constexpr float c_SwitchHeight = 1.25f;
        constexpr float c_SwitchInset = 0.18f;
        constexpr float c_KnobSize = 1.f; // of a slider
        constexpr float c_TrackHeight = 0.34f;
        constexpr float c_ChoiceHeight = 1.7f;
        constexpr float c_ChoiceInset = 0.18f;
        constexpr float c_SampleSize = 1.5f; // of a colour
        constexpr float c_CardGap = 0.8f; // to the window
        constexpr float c_CardPadding = 1.f;
        constexpr float c_CardRadius = 1.4f;
        constexpr float c_CardTextWidth = 15.f;
        constexpr float c_ShadowSpread = 2.8f;
        constexpr float c_ShadowDrop = 0.9f;
        constexpr float c_FieldHeight = 8.5f; // of the colour picker

        constexpr float c_SmallText = 0.92f;
        constexpr float c_GreyedAmount = 0.58f;

        constexpr const char* c_ProblemIcon = "\xee\x80\x80";

        constexpr ImVec4 Hex(unsigned p_Rgb) {
            return ImVec4(
                static_cast<float>(p_Rgb >> 16 & 0xff) / 255.f, static_cast<float>(p_Rgb >> 8 & 0xff) / 255.f,
                static_cast<float>(p_Rgb & 0xff) / 255.f, 1.f
            );
        }

        // Warm greys. menu_min.exe --test checks what has to be readable on what.
        constexpr Palette c_Dark {
            .m_Window = Hex(0x2A2827), .m_Popup = Hex(0x393635), .m_Track = Hex(0x44413F), .m_Thumb = Hex(0x65605E),
            .m_Ink = Hex(0xE3E0DE), .m_Quiet = Hex(0xC0BCB9), .m_Idle = Hex(0x96908D), .m_Fill = Hex(0x89837F),
            .m_SliderKnob = Hex(0xDAD6D3), .m_Knob = Hex(0xF6F4F2), .m_Warning = Hex(0xE1B671), .m_AccentLightness = 0.625f,
            .m_AccentStrength = 0.12f, .m_Shadow = 0.26f,
        };
        constexpr Palette c_Light {
            .m_Window = Hex(0xE5E2E0), .m_Popup = Hex(0xF5F3F1), .m_Track = Hex(0xCFCBC8), .m_Thumb = Hex(0xF7F5F3),
            .m_Ink = Hex(0x3A3533), .m_Quiet = Hex(0x514C49), .m_Idle = Hex(0x746D6A), .m_Fill = Hex(0x9B9490),
            .m_SliderKnob = Hex(0x625C59), .m_Knob = Hex(0xF9F8F7), .m_Warning = Hex(0x9F6116), .m_AccentLightness = 0.575f,
            .m_AccentStrength = 0.118f, .m_Shadow = 0.18f,
        };

        const char* LabelEnd(const char* p_Label) {
            const char* s_End = p_Label;

            while (*s_End && !(s_End[0] == '#' && s_End[1] == '#')) {
                ++s_End;
            }

            return s_End;
        }

        float ToLinear(float p_Value) {
            return p_Value <= 0.04045f ? p_Value / 12.92f : std::pow((p_Value + 0.055f) / 1.055f, 2.4f);
        }

        float ToSrgb(float p_Value) {
            return std::clamp(p_Value <= 0.0031308f ? p_Value * 12.92f : 1.055f * std::pow(p_Value, 1.f / 2.4f) - 0.055f, 0.f, 1.f);
        }

        ImVec4 Opaque(const float* p_Rgb) {
            return ImVec4(p_Rgb[0], p_Rgb[1], p_Rgb[2], 1.f);
        }

        // Where the middle of the grab of ImGui's own slider goes, so ours is under the mouse.
        struct Travel {
            float m_First;
            float m_Length;
            Travel(const Area& p_Area, float p_Grab) :
                m_First(p_Area.m_Min.x + c_ImGuiGrabPadding + p_Grab * 0.5f),
                m_Length(p_Area.Width() - c_ImGuiGrabPadding * 2.f - p_Grab) {}
            float At(float p_Progress) const { return m_First + m_Length * p_Progress; }
        };
    }

    const Palette& PaletteOf(Look p_Look) {
        return p_Look == Look::Dark ? c_Dark : c_Light;
    }

    // OKLab (Björn Ottosson): the same lightness looks equally light in every hue.
    ImVec4 SoftAccent(const float* p_Rgb, const Palette& p_Palette) {
        const float r = ToLinear(p_Rgb[0]);
        const float g = ToLinear(p_Rgb[1]);
        const float b = ToLinear(p_Rgb[2]);
        const float s_Long = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
        const float s_Medium = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
        const float s_Short = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
        float s_GreenRed = 1.9779984951f * s_Long - 2.4285922050f * s_Medium + 0.4505937099f * s_Short;
        float s_BlueYellow = 0.0259040371f * s_Long + 0.7827717662f * s_Medium - 0.8086757660f * s_Short;
        const float s_Strength = std::hypot(s_GreenRed, s_BlueYellow);

        if (s_Strength > p_Palette.m_AccentStrength) {
            s_GreenRed *= p_Palette.m_AccentStrength / s_Strength;
            s_BlueYellow *= p_Palette.m_AccentStrength / s_Strength;
        }

        const auto s_Cube = [](float p_Value) { return p_Value * p_Value * p_Value; };
        const float s_Lightness = p_Palette.m_AccentLightness;
        const float l = s_Cube(s_Lightness + 0.3963377774f * s_GreenRed + 0.2158037573f * s_BlueYellow);
        const float m = s_Cube(s_Lightness - 0.1055613458f * s_GreenRed - 0.0638541728f * s_BlueYellow);
        const float s = s_Cube(s_Lightness - 0.0894841775f * s_GreenRed - 1.2914855480f * s_BlueYellow);
        return ImVec4(
            ToSrgb(4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s),
            ToSrgb(-1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s),
            ToSrgb(-0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s), 1.f
        );
    }

    float Ease(float p_Progress) {
        return p_Progress * p_Progress * (3.f - 2.f * p_Progress);
    }

    float Approach(float p_Value, float p_Target, float p_Step) {
        return p_Value < p_Target ? std::min(p_Value + p_Step, p_Target) : std::max(p_Value - p_Step, p_Target);
    }

    void Glide::Jump(float p_Target) {
        m_From = m_To = p_Target;
        m_Progress = 1.f;
    }

    void Glide::Move(float p_Target, float p_Step) {
        if (std::fabs(p_Target - m_To) > 0.01f) {
            m_From = Value();
            m_To = p_Target;
            m_Progress = 0.f;
        }

        m_Progress = Approach(m_Progress, 1.f, p_Step);
    }

    void Painter::Animate(Menu::ControlAnim& p_Anim, float p_Target, bool p_Hovered) const {
        const int s_Frame = ImGui::GetFrameCount();

        // Jumps to its target when the control wasn't on screen the frame before.
        if (p_Anim.m_LastFrame != s_Frame - 1 || m_Still) {
            p_Anim.m_On = p_Target;
            p_Anim.m_Hover = m_Still && p_Hovered ? 1.f : 0.f;
        }

        p_Anim.m_LastFrame = s_Frame;
        p_Anim.m_On = Approach(p_Anim.m_On, p_Target, m_Step / c_SwitchSeconds);
        p_Anim.m_Hover = Approach(p_Anim.m_Hover, p_Hovered ? 1.f : 0.f, m_Step / c_HoverSeconds);
    }

    ImU32 Painter::Paint(const ImVec4& p_Colour) const {
        const ImVec4 s_Pale = Mix(p_Colour, m_Palette.m_Window, c_GreyedAmount);
        return ImGui::GetColorU32(m_Greyed ? ImVec4(s_Pale.x, s_Pale.y, s_Pale.z, p_Colour.w) : p_Colour);
    }

    float Painter::Pixels(float p_Ems) const {
        return std::round(m_Em * p_Ems);
    }

    // ---- Text ----

    void Painter::Text(
        const ImVec2& p_Pos, float p_Height, const ImVec4& p_Colour, const char* p_Text, ImFont* p_Font, float p_Scale
    ) const {
        ImGui::PushFont(p_Font, ImGui::GetStyle().FontSizeBase * p_Scale);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(std::floor(p_Pos.x), std::floor(p_Pos.y + (p_Height - ImGui::GetFontSize()) * 0.5f)), Paint(p_Colour), p_Text,
            LabelEnd(p_Text)
        );
        ImGui::PopFont();
    }

    float Painter::TextWidth(const char* p_Text, ImFont* p_Font, float p_Scale) const {
        ImGui::PushFont(p_Font, ImGui::GetStyle().FontSizeBase * p_Scale);
        const float s_Width = ImGui::CalcTextSize(p_Text, LabelEnd(p_Text)).x;
        ImGui::PopFont();
        return s_Width;
    }

    void Painter::Paragraph(const char* p_Text, const ImVec4& p_Colour, float p_Width, float p_Scale) const {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * p_Scale);
        ImGui::PushStyleColor(ImGuiCol_Text, p_Colour);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + p_Width);
        ImGui::TextUnformatted(p_Text);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    void Painter::Label(const Row& p_Row, const char* p_Label, const char* p_Problem, ImFont* p_Font, float p_Scale) const {
        Text(p_Row.m_Area.m_Min, p_Row.m_Area.Height(), m_Palette.m_Ink, p_Label, p_Font, p_Scale);

        if (*p_Problem) {
            // Not greyed with the control: it says why.
            const float s_X = p_Row.m_Area.m_Min.x + TextWidth(p_Label, p_Font, p_Scale) + m_Em * 0.9f;
            const ImVec2 s_Size = ImGui::CalcTextSize(c_ProblemIcon);
            ImGui::GetWindowDrawList()->AddText(
                ImVec2(std::floor(s_X - s_Size.x * 0.5f), std::round(p_Row.m_Area.Center().y - s_Size.y * 0.5f)),
                ImGui::GetColorU32(m_Palette.m_Warning), c_ProblemIcon
            );
        }
    }

    void Painter::Icon(const ImVec2& p_Center, const char* p_Icon, const ImVec4& p_Colour, float p_Scale) const {
        // By the glyph's own outline: the SDK shifts the icons to suit text beside them.
        unsigned int s_Char = 0;
        ImTextCharFromUtf8(&s_Char, p_Icon, nullptr);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * p_Scale);
        const ImFontGlyph* s_Glyph = ImGui::GetFontBaked()->FindGlyph(static_cast<ImWchar>(s_Char));
        const ImVec2 s_Pos(
            std::round(p_Center.x - (s_Glyph->X0 + s_Glyph->X1) * 0.5f), std::round(p_Center.y - (s_Glyph->Y0 + s_Glyph->Y1) * 0.5f)
        );
        ImGui::GetWindowDrawList()->AddText(s_Pos, Paint(p_Colour), p_Icon);
        ImGui::PopFont();
    }

    // ---- What opens beside the window ----

    void Painter::Surface(const Area& p_Area, float p_Radius, const ImVec4& p_Colour, bool p_IsCard) const {
        const float s_Size = p_IsCard ? 0.5f : 1.f;
        Shadow(p_Area, p_Radius, m_Em * c_ShadowSpread * s_Size, m_Em * c_ShadowDrop * s_Size, m_Palette.m_Shadow * (p_IsCard ? 0.75f : 1.f));
        FillRound(p_Area, p_Radius, ImGui::GetColorU32(p_Colour));
    }

    bool Painter::BeginCard(float p_Y, bool p_IsTop) {
        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        const float s_Room = m_Em * (c_CardTextWidth + c_CardPadding * 2.f + c_CardGap);
        const bool s_Right = m_Window.m_Max.x + s_Room <= s_Viewport->WorkPos.x + s_Viewport->WorkSize.x;
        ImGui::SetNextWindowPos(
            ImVec2(s_Right ? m_Window.m_Max.x + m_Em * c_CardGap : m_Window.m_Min.x - m_Em * c_CardGap, std::round(p_Y)),
            ImGuiCond_Always, ImVec2(s_Right ? 0.f : 1.f, p_IsTop ? 0.f : 0.5f)
        );
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(m_Em * c_CardPadding, m_Em * c_CardPadding * 0.8f));

        if (!ImGui::BeginTooltip()) {
            ImGui::PopStyleVar();
            return false;
        }

        const ImVec2 s_Pos = ImGui::GetWindowPos();
        const ImVec2 s_Size = ImGui::GetWindowSize();
        Surface({ s_Pos, ImVec2(s_Pos.x + s_Size.x, s_Pos.y + s_Size.y) }, m_Em * c_CardRadius, m_Palette.m_Popup);
        return true;
    }

    void Painter::EndCard() {
        ImGui::EndTooltip();
        ImGui::PopStyleVar();
    }

    void Painter::Explain(float p_Y, const char* p_Help) {
        if (*p_Help && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && !ImGui::IsItemActive() && BeginCard(p_Y)) {
            Paragraph(p_Help, m_Palette.m_Ink, m_Em * c_CardTextWidth, c_SmallText);
            EndCard();
        }
    }

    void Painter::FocusRing(const Area& p_Area) const {
        if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
            const float s_Thickness = std::max(2.f, Pixels(0.12f));
            StrokePill(p_Area.Grown(s_Thickness * 0.5f + Pixels(0.16f)), s_Thickness, Paint(m_Palette.m_Ink));
        }
    }

    // ---- The controls ----

    // The whole row is the item, so it can be pressed anywhere.
    bool Painter::Switch(
        const Row& p_Row, const char* p_Label, bool& p_Value, Menu::ControlAnim& p_Anim, const char* p_Help, const char* p_Problem,
        float p_Scale
    ) {
        ImGui::SetCursorScreenPos(p_Row.m_Area.m_Min);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, p_Row.m_Area.Size(), ImGuiButtonFlags_EnableNav);

        if (s_Pressed) {
            p_Value = !p_Value;
        }

        Animate(p_Anim, p_Value ? 1.f : 0.f, ImGui::IsItemHovered());

        const ImVec2 s_Size(Pixels(c_SwitchWidth * p_Scale), Pixels(c_SwitchHeight * p_Scale));
        const ImVec2 s_Min(p_Row.m_Area.m_Max.x - s_Size.x, std::round(p_Row.m_Area.Center().y - s_Size.y * 0.5f));
        const Area s_Track { s_Min, ImVec2(s_Min.x + s_Size.x, s_Min.y + s_Size.y) };
        const float s_On = Ease(p_Anim.m_On);
        const float s_Half = s_Size.y * 0.5f;
        const ImVec4 s_Off = Mix(m_Palette.m_Track, m_Palette.m_Idle, 0.3f * p_Anim.m_Hover);
        FillPill(s_Track, Paint(Mix(s_Off, Mix(m_Accent, m_Palette.m_Ink, 0.1f * p_Anim.m_Hover), s_On)));
        FillCircle(
            ImVec2(std::lerp(s_Track.m_Min.x + s_Half, s_Track.m_Max.x - s_Half, s_On), s_Track.m_Min.y + s_Half),
            s_Half - std::max(2.f, Pixels(c_SwitchInset * p_Scale)), Paint(Mix(m_Palette.m_Idle, m_Palette.m_Knob, s_On))
        );
        FocusRing(s_Track);

        Label(p_Row, p_Label, p_Problem, p_Scale > 1.f ? m_Fonts.m_Medium : nullptr, p_Scale);
        Explain(p_Row.m_Area.Center().y, p_Help);

        return s_Pressed;
    }

    // ImGui's own slider does the work, drawn invisible: dragging, limits, rounding to the format, Ctrl+click typing,
    // arrow keys. Ours is painted over it. While a number is being typed the stock text box shows instead.
    template<typename T>
    bool Painter::SliderOf(
        const Row& p_Row, const char* p_Label, Menu::Ranged<T>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
        const char* p_Help, const char* p_Problem
    ) {
        // m_On is unused by the slider itself, so it says whether a number is being typed.
        const bool s_WasTyping = p_Anim.m_On > 0.f && p_Anim.m_LastFrame == ImGui::GetFrameCount() - 1;
        const T s_Min = p_Value.m_Min;
        const T s_Max = p_Value.m_Max;
        const float s_Knob = Pixels(c_KnobSize);
        const float s_Height = Pixels(1.6f);
        const ImVec2 s_Pos(p_Row.m_ControlX, std::round(p_Row.m_Area.Center().y - s_Height * 0.5f));
        const Area s_Area { s_Pos, ImVec2(p_Row.m_Area.m_Max.x - p_Row.m_ValueWidth, s_Pos.y + s_Height) };
        constexpr ImVec4 c_Hidden(0.f, 0.f, 0.f, 0.f);

        // One group with the label, so the explanation shows on both.
        ImGui::SetCursorScreenPos(p_Row.m_Area.m_Min);
        ImGui::BeginGroup();
        ImGui::Dummy(p_Row.m_Area.Size());
        ImGui::SetCursorScreenPos(s_Area.m_Min);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(m_Em * 0.6f, (s_Height - m_Em) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Height * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, s_Knob);

        if (!s_WasTyping) {
            for (const ImGuiCol s_Col : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                                          ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Text }) {
                ImGui::PushStyleColor(s_Col, c_Hidden);
            }
        }

        ImGui::PushID(p_Label);
        ImGui::SetNextItemWidth(s_Area.Width());

        T s_Value = p_Value.m_Value;
        bool s_Changed;

        if constexpr (std::is_same_v<T, float>) {
            s_Changed = ImGui::SliderFloat("##value", &s_Value, s_Min, s_Max, p_Format, ImGuiSliderFlags_AlwaysClamp) &&
                std::isfinite(s_Value);
        }
        else {
            s_Changed = ImGui::SliderInt("##value", &s_Value, s_Min, s_Max, p_Format, ImGuiSliderFlags_AlwaysClamp);
        }

        ImGui::PopID();

        if (!s_WasTyping) {
            ImGui::PopStyleColor(6);
        }

        ImGui::PopStyleVar(3);

        if (s_Changed) {
            p_Value.m_Value = std::clamp(s_Value, s_Min, s_Max);
        }

        const bool s_Active = ImGui::IsItemActive();
        Animate(p_Anim, 0.f, ImGui::IsItemHovered() || s_Active);
        p_Anim.m_On = s_Active && ImGui::GetIO().WantTextInput ? 1.f : 0.f;

        if (!s_WasTyping) {
            FocusRing(s_Area);
        }

        ImGui::EndGroup();
        Label(p_Row, p_Label, p_Problem);

        if (s_WasTyping) {
            return s_Changed;
        }

        Explain(p_Row.m_Area.Center().y, p_Help);

        char s_Text[32];
        snprintf(s_Text, sizeof(s_Text), p_Format, p_Value.m_Value);
        Text(
            ImVec2(p_Row.m_Area.m_Max.x - TextWidth(s_Text), p_Row.m_Area.m_Min.y), p_Row.m_Area.Height(),
            Mix(m_Palette.m_Quiet, m_Palette.m_Ink, p_Anim.m_Hover), s_Text
        );

        // Whole numbers get a grab one step wide.
        float s_Grab = s_Knob;

        if constexpr (std::is_same_v<T, int>) {
            s_Grab = std::max(s_Grab, (s_Area.Width() - c_ImGuiGrabPadding * 2.f) / static_cast<float>(s_Max - s_Min + 1));
        }

        const Travel s_Travel(s_Area, s_Grab);
        const float s_KnobX = s_Travel.At(static_cast<float>(p_Value.m_Value - s_Min) / static_cast<float>(s_Max - s_Min));

        // Both an even or both an odd number of pixels, so the knob sits in the middle of the track.
        float s_Thickness = std::max(3.f, Pixels(c_TrackHeight));
        s_Thickness += std::fmod(s_Knob - s_Thickness, 2.f) != 0.f ? 1.f : 0.f;
        const float s_KnobY = std::round(p_Row.m_Area.Center().y - s_Knob * 0.5f) + s_Knob * 0.5f;
        const Area s_Track {
            ImVec2(s_Area.m_Min.x, s_KnobY - s_Thickness * 0.5f), ImVec2(s_Area.m_Max.x, s_KnobY + s_Thickness * 0.5f)
        };
        FillPill(s_Track, Paint(m_Palette.m_Track));

        if constexpr (std::is_same_v<T, int>) {
            for (int i = 0; i <= s_Max - s_Min && s_Max - s_Min < c_MaxStepMarks; ++i) {
                FillCircle(
                    ImVec2(s_Travel.At(static_cast<float>(i) / static_cast<float>(s_Max - s_Min)), s_KnobY), s_Thickness,
                    Paint(m_Palette.m_Track)
                );
            }
        }

        FillPill({ s_Track.m_Min, ImVec2(s_KnobX, s_Track.m_Max.y) }, Paint(m_Palette.m_Fill));
        FillCircle(ImVec2(s_KnobX, s_KnobY), s_Knob * 0.8f, Paint(Faded(m_Palette.m_SliderKnob, 0.2f * p_Anim.m_Hover)));
        FillCircle(ImVec2(s_KnobX, s_KnobY), s_Knob * 0.5f, Paint(m_Palette.m_SliderKnob));

        return s_Changed;
    }

    bool Painter::Slider(
        const Row& p_Row, const char* p_Label, Menu::Ranged<float>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
        const char* p_Help, const char* p_Problem
    ) {
        return SliderOf(p_Row, p_Label, p_Value, p_Format, p_Anim, p_Help, p_Problem);
    }

    bool Painter::Slider(
        const Row& p_Row, const char* p_Label, Menu::Ranged<int>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
        const char* p_Help, const char* p_Problem
    ) {
        return SliderOf(p_Row, p_Label, p_Value, p_Format, p_Anim, p_Help, p_Problem);
    }

    bool Painter::Choice(
        const Row& p_Row, const char* p_Label, const char* const (&p_Options)[2], const char* const (&p_Helps)[2], int& p_Selected,
        Menu::ControlAnim& p_Anim, const char* p_Problem
    ) {
        const float s_Height = Pixels(c_ChoiceHeight);
        const float s_Half = std::floor((p_Row.m_Area.m_Max.x - p_Row.m_ControlX) * 0.5f);
        const ImVec2 s_Pos(p_Row.m_Area.m_Max.x - s_Half * 2.f, std::round(p_Row.m_Area.Center().y - s_Height * 0.5f));
        const Area s_Track { s_Pos, ImVec2(p_Row.m_Area.m_Max.x, s_Pos.y + s_Height) };
        const auto s_Part = [&](float p_Position) {
            const float s_X = s_Pos.x + s_Half * p_Position;
            return Area { ImVec2(s_X, s_Pos.y), ImVec2(s_X + s_Half, s_Pos.y + s_Height) }.Grown(-Pixels(c_ChoiceInset));
        };
        bool s_Changed = false;
        bool s_Hovered[2];
        int s_Focused = -1;

        ImGui::PushID(p_Label);

        for (int i = 0; i < 2; ++i) {
            ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + s_Half * static_cast<float>(i), s_Pos.y));

            if (ImGui::InvisibleButton(p_Options[i], ImVec2(s_Half, s_Height), ImGuiButtonFlags_EnableNav)) {
                s_Changed = p_Selected != i;
                p_Selected = i;
            }

            s_Hovered[i] = ImGui::IsItemHovered();
            s_Focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible ? i : s_Focused;
            Explain(p_Row.m_Area.Center().y, p_Helps[i]);
        }

        ImGui::PopID();
        Animate(p_Anim, static_cast<float>(p_Selected), s_Hovered[1 - p_Selected]);

        const float s_Position = Ease(p_Anim.m_On);
        FillPill(s_Track, Paint(m_Palette.m_Track));
        FillPill(s_Part(s_Position), Paint(m_Palette.m_Thumb));

        for (int i = 0; i < 2; ++i) {
            const float s_Covered = 1.f - std::fabs(s_Position - static_cast<float>(i));
            const Area s_Area = s_Part(static_cast<float>(i));
            Text(
                ImVec2(s_Area.Center().x - TextWidth(p_Options[i]) * 0.5f, s_Area.m_Min.y), s_Area.Height(),
                Mix(m_Palette.m_Quiet, m_Palette.m_Ink, std::max(s_Covered, p_Anim.m_Hover)), p_Options[i]
            );
        }

        if (s_Focused >= 0) {
            const float s_Thickness = std::max(2.f, Pixels(0.12f));
            StrokePill(s_Part(static_cast<float>(s_Focused)), s_Thickness, Paint(m_Palette.m_Ink));
        }

        Label(p_Row, p_Label, p_Problem);

        return s_Changed;
    }

    bool Painter::RoundButton(
        const Area& p_Area, const char* p_Label, const char* p_Icon, Menu::ControlAnim& p_Anim, const char* p_Help
    ) {
        ImGui::SetCursorScreenPos(p_Area.m_Min);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, p_Area.Size(), ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, ImGui::IsItemActive() ? 1.f : 0.f, ImGui::IsItemHovered());
        FillPill(p_Area, Paint(Mix(m_Palette.m_Track, m_Palette.m_Idle, 0.3f * p_Anim.m_Hover + 0.2f * p_Anim.m_On)));
        Icon(p_Area.Center(), p_Icon, Mix(m_Palette.m_Quiet, m_Palette.m_Ink, p_Anim.m_Hover));
        FocusRing(p_Area);
        Explain(p_Area.Center().y, p_Help);
        return s_Pressed;
    }

    bool Painter::ActionRow(const Row& p_Row, const char* p_Label, const char* p_Icon, Menu::ControlAnim& p_Anim, const char* p_Help) {
        ImGui::SetCursorScreenPos(p_Row.m_Area.m_Min);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, p_Row.m_Area.Size(), ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, ImGui::IsItemActive() ? 1.f : 0.f, ImGui::IsItemHovered());

        const float s_Size = Pixels(1.7f);
        const ImVec2 s_Min(p_Row.m_Area.m_Max.x - s_Size, std::round(p_Row.m_Area.Center().y - s_Size * 0.5f));
        const Area s_Round { s_Min, ImVec2(s_Min.x + s_Size, s_Min.y + s_Size) };
        FillPill(s_Round, Paint(Mix(m_Palette.m_Track, m_Palette.m_Idle, 0.3f * p_Anim.m_Hover + 0.2f * p_Anim.m_On)));
        Icon(s_Round.Center(), p_Icon, Mix(m_Palette.m_Quiet, m_Palette.m_Ink, p_Anim.m_Hover));
        FocusRing(s_Round);
        Label(p_Row, p_Label, "");
        Explain(p_Row.m_Area.Center().y, p_Help);
        return s_Pressed;
    }

    // ---- Colours ----

    bool Painter::Colour(
        const Row& p_Row, const char* p_Label, float* p_Rgba, bool p_HasAlpha, const ImVec4& p_Shown, float (&p_Hsv)[3],
        Menu::ControlAnim& p_Anim, const char* p_Help
    ) {
        // A button may lie on the row.
        ImGui::SetNextItemAllowOverlap();
        ImGui::SetCursorScreenPos(p_Row.m_Area.m_Min);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, p_Row.m_Area.Size(), ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, 0.f, ImGui::IsItemHovered());

        const float s_Size = Pixels(c_SampleSize);
        const ImVec2 s_Min(p_Row.m_Area.m_Max.x - s_Size, std::round(p_Row.m_Area.Center().y - s_Size * 0.5f));
        const Area s_Sample { s_Min, ImVec2(s_Min.x + s_Size, s_Min.y + s_Size) };
        // It lies in a track like everything else, so a colour close to the window still shows.
        FillPill(s_Sample, Paint(Mix(m_Palette.m_Track, m_Palette.m_Idle, 0.6f * p_Anim.m_Hover)));
        FillCircle(s_Sample.Center(), s_Size * 0.5f - std::max(2.f, Pixels(c_SwitchInset)), Paint(p_Shown));
        FocusRing(s_Sample);
        Label(p_Row, p_Label, "");

        if (!ImGui::IsPopupOpen(p_Label)) {
            Explain(p_Row.m_Area.Center().y, p_Help);
        }

        if (s_Pressed) {
            ImGui::OpenPopup(p_Label);
        }

        // Its height is known, so it can stay on the screen from its first frame.
        const float s_Padding = Pixels(c_CardPadding);
        const float s_Height = s_Padding * 2.f + Pixels(c_FieldHeight) + (Pixels(1.2f) + Pixels(0.7f)) * (p_HasAlpha ? 2.f : 1.f) +
            Pixels(0.7f) + Pixels(1.8f);
        const float s_Width = Pixels(c_CardTextWidth);
        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        const float s_Gap = m_Em * c_CardGap;
        const bool s_Right = m_Window.m_Max.x + s_Gap * 2.f + s_Width <= s_Viewport->WorkPos.x + s_Viewport->WorkSize.x;
        const float s_Lowest = std::max(s_Viewport->WorkPos.y + s_Viewport->WorkSize.y - s_Height - s_Gap, s_Viewport->WorkPos.y);
        ImGui::SetNextWindowPos(ImVec2(
            s_Right ? m_Window.m_Max.x + s_Gap : m_Window.m_Min.x - s_Gap - s_Width,
            std::round(std::clamp(p_Row.m_Area.Center().y - s_Height * 0.5f, s_Viewport->WorkPos.y, s_Lowest))
        ));
        ImGui::SetNextWindowSize(ImVec2(s_Width, s_Height));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Padding, s_Padding));
        bool s_Changed = false;

        if (ImGui::BeginPopup(p_Label, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            const ImVec2 s_Pos = ImGui::GetWindowPos();
            Surface({ s_Pos, ImVec2(s_Pos.x + s_Width, s_Pos.y + s_Height) }, m_Em * (c_CardRadius + 0.4f), m_Palette.m_Popup);
            s_Changed = Picker(p_Rgba, p_HasAlpha, p_Hsv);
            ImGui::EndPopup();
        }

        ImGui::PopStyleVar();

        return s_Changed;
    }

    // One bar of the picker: ImGui's slider from 0 to 1, invisible, and a ring where it stands. The bar is painted before.
    bool Painter::ColourPill(const char* p_Label, const Area& p_Area, float& p_Value) const {
        ImGui::SetCursorScreenPos(p_Area.m_Min);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.f, (p_Area.Height() - m_Em) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, p_Area.Height() - c_ImGuiGrabPadding * 2.f);

        for (const ImGuiCol s_Col : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab,
                                      ImGuiCol_SliderGrabActive, ImGuiCol_Text }) {
            ImGui::PushStyleColor(s_Col, ImVec4(0.f, 0.f, 0.f, 0.f));
        }

        ImGui::SetNextItemWidth(p_Area.Width());
        const bool s_Changed =
            ImGui::SliderFloat(p_Label, &p_Value, 0.f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(2);

        const float s_Half = p_Area.Height() * 0.5f;
        const float s_Thickness = std::max(2.f, Pixels(0.16f));
        const Travel s_Travel(p_Area, p_Area.Height() - c_ImGuiGrabPadding * 2.f);
        const ImVec2 s_Center(s_Travel.At(p_Value), p_Area.m_Min.y + s_Half);
        StrokePill(Area { s_Center, s_Center }.Grown(s_Half - s_Thickness), s_Thickness, Paint(m_Palette.m_Knob));
        FocusRing(p_Area);

        return s_Changed;
    }

    // ImGui's own picker is all square corners. A field for strength and brightness, a bar for the hue, one for how
    // see-through it is, and the colour's number to type.
    bool Painter::Picker(float* p_Rgba, bool p_HasAlpha, float (&p_Hsv)[3]) {
        const ImVec2 s_Origin = ImGui::GetCursorScreenPos();
        const float s_Width = ImGui::GetContentRegionAvail().x;
        const float s_Gap = Pixels(0.7f);
        const float s_BarHeight = Pixels(1.2f);
        float s_Y = s_Origin.y;
        bool s_Changed = false;

        // Changed by something else than the field and the hue bar.
        float s_Before[3];
        ImGui::ColorConvertHSVtoRGB(p_Hsv[0], p_Hsv[1], p_Hsv[2], s_Before[0], s_Before[1], s_Before[2]);

        if (std::fabs(s_Before[0] - p_Rgba[0]) + std::fabs(s_Before[1] - p_Rgba[1]) + std::fabs(s_Before[2] - p_Rgba[2]) > 0.002f) {
            const float s_Hue = p_Hsv[0];
            ImGui::ColorConvertRGBtoHSV(p_Rgba[0], p_Rgba[1], p_Rgba[2], p_Hsv[0], p_Hsv[1], p_Hsv[2]);
            p_Hsv[0] = p_Hsv[1] > 0.f ? p_Hsv[0] : s_Hue;
        }

        const Area s_Field { s_Origin, ImVec2(s_Origin.x + s_Width, s_Origin.y + Pixels(c_FieldHeight)) };
        ImGui::SetCursorScreenPos(s_Field.m_Min);
        ImGui::InvisibleButton("##field", s_Field.Size());

        if (ImGui::IsItemActive()) {
            const ImVec2 s_Mouse = ImGui::GetIO().MousePos;
            p_Hsv[1] = std::clamp((s_Mouse.x - s_Field.m_Min.x) / s_Field.Width(), 0.f, 1.f);
            p_Hsv[2] = 1.f - std::clamp((s_Mouse.y - s_Field.m_Min.y) / s_Field.Height(), 0.f, 1.f);
            s_Changed = true;
        }

        const float s_Radius = m_Em * (c_CardRadius + 0.4f - c_CardPadding);
        ImVec4 s_Pure(0.f, 0.f, 0.f, 1.f);
        ImGui::ColorConvertHSVtoRGB(p_Hsv[0], 1.f, 1.f, s_Pure.x, s_Pure.y, s_Pure.z);
        FillRoundAcross(s_Field, s_Radius, ImVec4(1.f, 1.f, 1.f, 1.f), s_Pure);
        FillRoundDown(s_Field, s_Radius, ImVec4(0.f, 0.f, 0.f, 0.f), ImVec4(0.f, 0.f, 0.f, 1.f));
        s_Y = s_Field.m_Max.y + s_Gap;

        const auto s_NextBar = [&](float p_Height) {
            const Area s_Bar { ImVec2(s_Origin.x, s_Y), ImVec2(s_Origin.x + s_Width, s_Y + p_Height) };
            s_Y = s_Bar.m_Max.y + s_Gap;
            return s_Bar;
        };

        const Area s_Hue = s_NextBar(s_BarHeight);
        FillHuePill(s_Hue, 0.72f, 0.94f);
        s_Changed |= ColourPill("##hue", s_Hue, p_Hsv[0]);

        if (s_Changed) {
            ImGui::ColorConvertHSVtoRGB(p_Hsv[0], p_Hsv[1], p_Hsv[2], p_Rgba[0], p_Rgba[1], p_Rgba[2]);
        }

        const ImVec4 s_Colour = Opaque(p_Rgba);
        // The ring stops short of the field's edges, so it doesn't leave the rounded corners.
        const float s_RingSize = Pixels(0.55f);
        const Area s_Reach = s_Field.Grown(-s_RingSize - Pixels(0.15f));
        const ImVec2 s_Ring(
            std::clamp(std::lerp(s_Field.m_Min.x, s_Field.m_Max.x, p_Hsv[1]), s_Reach.m_Min.x, s_Reach.m_Max.x),
            std::clamp(std::lerp(s_Field.m_Max.y, s_Field.m_Min.y, p_Hsv[2]), s_Reach.m_Min.y, s_Reach.m_Max.y)
        );
        FillCircle(s_Ring, s_RingSize, Paint(m_Palette.m_Knob));
        FillCircle(s_Ring, s_RingSize - std::max(2.f, Pixels(0.14f)), Paint(s_Colour));

        if (p_HasAlpha) {
            const Area s_Alpha = s_NextBar(s_BarHeight);
            FillPill(s_Alpha, Paint(m_Palette.m_Track));
            FillRoundAcross(s_Alpha, s_BarHeight * 0.5f, Faded(s_Colour, 0.f), s_Colour);
            s_Changed |= ColourPill("##alpha", s_Alpha, p_Rgba[3]);
        }

        const Area s_Number = s_NextBar(Pixels(1.8f));
        constexpr ImGuiColorEditFlags c_Flags = ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoPicker |
            ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoOptions | ImGuiColorEditFlags_NoLabel |
            ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop;
        ImGui::SetCursorScreenPos(s_Number.m_Min);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(m_Em * 0.8f, (s_Number.Height() - m_Em) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Number.Height() * 0.5f);
        ImGui::SetNextItemWidth(s_Number.Width());
        s_Changed |= p_HasAlpha ? ImGui::ColorEdit4("##number", p_Rgba, c_Flags) : ImGui::ColorEdit3("##number", p_Rgba, c_Flags);
        ImGui::PopStyleVar(2);

        return s_Changed;
    }
}
