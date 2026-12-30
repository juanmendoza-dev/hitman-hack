#include "MenuAltWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>

namespace MenuAlt {
    namespace {
        constexpr float c_SwitchSeconds = 0.15f;
        constexpr float c_HoverSeconds = 0.1f;
        // SliderBehavior's own padding at both ends of the track (imgui_widgets.cpp, grab_padding).
        constexpr float c_ImGuiGrabPadding = 2.f;
        constexpr int c_MaxCells = 10; // a whole-number slider with up to this many values fills cell by cell

        // In font sizes.
        constexpr float c_Rounding = 0.18f;
        constexpr float c_Padding = 0.7f;
        constexpr float c_MasterPadding = 1.f;
        constexpr float c_MasterScale = 1.95f;
        constexpr float c_CompactScale = 1.25f;

        constexpr const char* c_PowerIcon = "\xee\xa2\xac";

        const char* LabelEnd(const char* p_Label) {
            const char* s_End = p_Label;

            while (*s_End && !(s_End[0] == '#' && s_End[1] == '#')) {
                ++s_End;
            }

            return s_End;
        }

        // WCAG relative luminance.
        float Luminance(const float* p_Rgb) {
            const auto s_Linear = [](float p_Value) {
                return p_Value <= 0.04045f ? p_Value / 12.92f : std::pow((p_Value + 0.055f) / 1.055f, 2.4f);
            };
            return 0.2126f * s_Linear(p_Rgb[0]) + 0.7152f * s_Linear(p_Rgb[1]) + 0.0722f * s_Linear(p_Rgb[2]);
        }

        // The part of the area that is filled. Its right end is only round when it reaches the bar's.
        void FillTo(const Area& p_Area, float p_Edge, ImU32 p_Colour, float p_Rounding) {
            if (p_Edge > p_Area.m_Min.x) {
                ImGui::GetWindowDrawList()->AddRectFilled(
                    p_Area.m_Min, ImVec2(std::min(p_Edge, p_Area.m_Max.x), p_Area.m_Max.y), p_Colour, p_Rounding,
                    p_Edge >= p_Area.m_Max.x - 0.5f ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersLeft
                );
            }
        }

        // Something to press, not filled.
        ImVec4 Raised(float p_Hover) {
            return Mix(Shade::c_Sheet, Shade::c_White, 0.45f + 0.55f * p_Hover);
        }

        ImVec4 Opaque(const float* p_Rgb) {
            return ImVec4(p_Rgb[0], p_Rgb[1], p_Rgb[2], 1.f);
        }
    }

    ImVec4 ReadableOn(const float* p_Rgb) {
        // Where black and white reach the same contrast.
        constexpr float c_Even = 0.179f;
        return Luminance(p_Rgb) > c_Even ? ImVec4(0.f, 0.f, 0.f, 1.f) : ImVec4(1.f, 1.f, 1.f, 1.f);
    }

    Theme MakeTheme(const float* p_Accent) {
        constexpr float c_MinLuminance = 0.16f; // 3.4:1 on the lane
        float s_Light[3] = { p_Accent[0], p_Accent[1], p_Accent[2] };

        for (int i = 0; i < 20 && Luminance(s_Light) < c_MinLuminance; ++i) {
            for (float& s_Channel : s_Light) {
                s_Channel += (1.f - s_Channel) * 0.05f;
            }
        }

        return { Opaque(p_Accent), ReadableOn(p_Accent), Opaque(s_Light) };
    }

    float Ease(float p_Progress) {
        return p_Progress * p_Progress * (3.f - 2.f * p_Progress);
    }

    float Approach(float p_Value, float p_Target, float p_Step) {
        return p_Value < p_Target ? std::min(p_Value + p_Step, p_Target) : std::max(p_Value - p_Step, p_Target);
    }

    ImVec4 Mix(const ImVec4& p_From, const ImVec4& p_To, float p_Amount) {
        return ImVec4(
            std::lerp(p_From.x, p_To.x, p_Amount), std::lerp(p_From.y, p_To.y, p_Amount), std::lerp(p_From.z, p_To.z, p_Amount),
            std::lerp(p_From.w, p_To.w, p_Amount)
        );
    }

    ImVec4 Faded(const ImVec4& p_Colour, float p_Alpha) {
        return ImVec4(p_Colour.x, p_Colour.y, p_Colour.z, p_Colour.w * p_Alpha);
    }

    ImU32 Paint(const ImVec4& p_Colour, float p_Alpha) {
        return ImGui::GetColorU32(Faded(p_Colour, p_Alpha));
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

    // ---- Text ----

    void Painter::Text(
        const ImVec2& p_Pos, float p_Height, ImU32 p_Colour, const char* p_Text, ImFont* p_Font, float p_Scale
    ) const {
        ImGui::PushFont(p_Font, ImGui::GetStyle().FontSizeBase * p_Scale);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(std::floor(p_Pos.x), std::floor(p_Pos.y + (p_Height - ImGui::GetFontSize()) * 0.5f)), p_Colour, p_Text,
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

    void Painter::BarText(
        const Area& p_Area, float p_Edge, const ImVec4& p_Left, const ImVec4& p_Right, const char* p_Label, const char* p_Value
    ) const {
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Padding = m_Em * c_Padding;
        const float s_ValueX = p_Area.m_Max.x - s_Padding - TextWidth(p_Value, m_Fonts.m_Bold);
        const auto s_Draw = [&](float p_From, float p_To, const ImVec4& p_Colour) {
            if (p_To > p_From) {
                s_List->PushClipRect(ImVec2(p_From, p_Area.m_Min.y), ImVec2(p_To, p_Area.m_Max.y), true);
                Text(ImVec2(p_Area.m_Min.x + s_Padding, p_Area.m_Min.y), p_Area.Height(), Paint(p_Colour), p_Label);
                Text(ImVec2(s_ValueX, p_Area.m_Min.y), p_Area.Height(), Paint(p_Colour), p_Value, m_Fonts.m_Bold);
                s_List->PopClipRect();
            }
        };
        const float s_Edge = std::clamp(p_Edge, p_Area.m_Min.x, p_Area.m_Max.x);
        s_Draw(p_Area.m_Min.x, s_Edge, OnSurface(p_Left));
        s_Draw(s_Edge, p_Area.m_Max.x, OnSurface(p_Right));
    }

    // ---- What every control does ----

    void Painter::Explain(const char* p_Help) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) || ImGui::IsItemActive() ||
            (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)) {
            m_Help = p_Help;
        }
    }

    bool Painter::Press(const Area& p_Area, const char* p_Label, const char* p_Help) {
        ImGui::SetCursorScreenPos(p_Area.m_Min);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, p_Area.Size(), ImGuiButtonFlags_EnableNav);
        Explain(p_Help);
        return s_Pressed;
    }

    // Inside the control, so its neighbours can't cover it. ImGui's own ring is switched off.
    void Painter::FocusRing(const Area& p_Area, const ImVec4& p_Colour) const {
        if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
            const float s_Thickness = std::max(2.f, std::round(m_Em * 0.14f));
            const float s_Inset = s_Thickness * 0.5f + std::round(m_Em * 0.12f);
            ImGui::GetWindowDrawList()->AddRect(
                ImVec2(p_Area.m_Min.x + s_Inset, p_Area.m_Min.y + s_Inset), ImVec2(p_Area.m_Max.x - s_Inset, p_Area.m_Max.y - s_Inset),
                Paint(p_Colour), m_Em * c_Rounding, 0, s_Thickness
            );
        }
    }

    void Painter::Outline(const Area& p_Area, float p_Hover) const {
        ImGui::GetWindowDrawList()->AddRect(
            p_Area.m_Min, p_Area.m_Max, Paint(Shade::c_Ink, m_Greyed ? 0.3f : 0.55f + 0.45f * p_Hover), m_Em * c_Rounding, 0,
            std::max(1.f, std::round(m_Em * 0.07f))
        );
    }

    // ---- The controls ----

    bool Painter::Master(
        const Area& p_Area, const char* p_Label, bool& p_Value, const char* p_Hint, Menu::ControlAnim& p_Anim, const char* p_Help
    ) {
        const bool s_Pressed = Press(p_Area, p_Label, p_Help);

        if (s_Pressed) {
            p_Value = !p_Value;
        }

        Animate(p_Anim, p_Value ? 1.f : 0.f, ImGui::IsItemHovered());

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Edge = std::round(p_Area.m_Min.x + p_Area.Width() * Ease(p_Anim.m_On));
        // Hovering moves the colour towards the text's opposite, so the text only gets easier to read.
        const ImVec4 s_Away = m_Theme.m_OnAccent.x > 0.5f ? ImVec4(0.f, 0.f, 0.f, 1.f) : Shade::c_White;
        const ImVec4 s_On = Mix(m_Theme.m_Accent, s_Away, 0.14f * p_Anim.m_Hover);
        const ImVec4 s_Off = m_Greyed ? Shade::c_Lane : Mix(Shade::c_MasterOff, Shade::c_White, 0.07f * p_Anim.m_Hover);
        s_List->AddRectFilled(p_Area.m_Min, p_Area.m_Max, Paint(s_Off));
        s_List->AddRectFilled(p_Area.m_Min, ImVec2(s_Edge, p_Area.m_Max.y), Paint(s_On));

        const bool s_Compact = *p_Hint == '\0';
        const float s_Scale = s_Compact ? c_CompactScale : c_MasterScale;
        const float s_Padding = m_Em * c_MasterPadding;
        const float s_Line = m_Em * s_Scale * 1.2f;
        const char* s_State = p_Value ? "On" : "Off";
        const float s_IconScale = s_Compact ? c_CompactScale : c_MasterScale;

        const auto s_Draw = [&](float p_From, float p_To, const ImVec4& p_Colour) {
            if (p_To <= p_From) {
                return;
            }

            s_List->PushClipRect(ImVec2(p_From, p_Area.m_Min.y), ImVec2(p_To, p_Area.m_Max.y), true);
            const float s_IconX = p_Area.m_Max.x - s_Padding - TextWidth(c_PowerIcon, nullptr, s_IconScale);

            if (s_Compact) {
                Text(ImVec2(p_Area.m_Min.x + s_Padding, p_Area.m_Min.y), p_Area.Height(), Paint(p_Colour), p_Label, m_Fonts.m_Bold, s_Scale);
                Text(
                    ImVec2(s_IconX - m_Em * 0.5f - TextWidth(s_State, nullptr, s_Scale), p_Area.m_Min.y), p_Area.Height(),
                    Paint(p_Colour), s_State, nullptr, s_Scale
                );
                Text(ImVec2(s_IconX, p_Area.m_Min.y), p_Area.Height(), Paint(p_Colour), c_PowerIcon, nullptr, s_IconScale);
            }
            else {
                const float s_Top = p_Area.m_Min.y + m_Em * 0.9f;
                Text(ImVec2(p_Area.m_Min.x + s_Padding, s_Top), s_Line, Paint(p_Colour), p_Label, m_Fonts.m_Bold, s_Scale);
                Text(ImVec2(p_Area.m_Min.x + s_Padding, s_Top + s_Line), s_Line, Paint(p_Colour), s_State, nullptr, s_Scale);
                Text(ImVec2(s_IconX, s_Top), s_Line, Paint(p_Colour), c_PowerIcon, nullptr, s_IconScale);
                Text(ImVec2(p_Area.m_Min.x + s_Padding, p_Area.m_Max.y - m_Em * 1.9f), m_Em * 1.2f, Paint(p_Colour), p_Hint);
            }

            s_List->PopClipRect();
        };
        s_Draw(p_Area.m_Min.x, s_Edge, m_Theme.m_OnAccent);
        s_Draw(s_Edge, p_Area.m_Max.x, Faded(Shade::c_White, m_Greyed ? 0.55f : 1.f));
        FocusRing(p_Area, p_Value ? m_Theme.m_OnAccent : Shade::c_White);

        return s_Pressed;
    }

    bool Painter::Switch(const Area& p_Area, const char* p_Label, bool& p_Value, Menu::ControlAnim& p_Anim, const char* p_Help) {
        const bool s_Pressed = Press(p_Area, p_Label, p_Help);

        if (s_Pressed) {
            p_Value = !p_Value;
        }

        Animate(p_Anim, p_Value ? 1.f : 0.f, ImGui::IsItemHovered());

        const float s_Edge = std::round(p_Area.m_Min.x + p_Area.Width() * Ease(p_Anim.m_On));
        const float s_Rounding = m_Em * c_Rounding;
        ImGui::GetWindowDrawList()->AddRectFilled(
            p_Area.m_Min, p_Area.m_Max, Paint(Surface(Raised(p_Anim.m_Hover))), s_Rounding
        );
        FillTo(p_Area, s_Edge, Paint(Surface(Mix(Shade::c_Ink, Shade::c_White, 0.14f * p_Anim.m_Hover))), s_Rounding);
        Outline(p_Area, p_Anim.m_Hover);
        BarText(p_Area, s_Edge, Shade::c_White, Shade::c_Ink, p_Label, p_Value ? "On" : "Off");
        FocusRing(p_Area, p_Value ? Shade::c_White : Shade::c_Ink);

        return s_Pressed;
    }

    // ImGui's own slider does the work, drawn invisible over the whole bar: dragging, limits, rounding to the format,
    // Ctrl+click typing, arrow keys. Ours is painted over it. While a number is being typed the stock text box shows.
    template<typename T>
    bool Painter::SliderOf(
        const Area& p_Area, const char* p_Label, Menu::Ranged<T>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
        const char* p_Help
    ) {
        // m_On is unused by the slider itself, so it says whether a number is being typed.
        const bool s_WasTyping = p_Anim.m_On > 0.f && p_Anim.m_LastFrame == ImGui::GetFrameCount() - 1;
        const T s_Min = p_Value.m_Min;
        const T s_Max = p_Value.m_Max;
        constexpr ImVec4 c_Hidden(0.f, 0.f, 0.f, 0.f);

        ImGui::SetCursorScreenPos(p_Area.m_Min);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(m_Em * c_Padding, (p_Area.Height() - m_Em) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m_Em * c_Rounding);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 1.f);

        if (!s_WasTyping) {
            for (const ImGuiCol s_Col : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                                          ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Text }) {
                ImGui::PushStyleColor(s_Col, c_Hidden);
            }
        }

        ImGui::PushID(p_Label);
        ImGui::SetNextItemWidth(p_Area.Width());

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
        Explain(p_Help);
        Animate(p_Anim, 0.f, ImGui::IsItemHovered() || s_Active);
        p_Anim.m_On = s_Active && ImGui::GetIO().WantTextInput ? 1.f : 0.f;

        if (s_WasTyping) {
            // The label moves out of the text box's way.
            Text(
                ImVec2(p_Area.m_Max.x - m_Em * c_Padding - TextWidth(p_Label), p_Area.m_Min.y), p_Area.Height(),
                Paint(Shade::c_Ink, 0.7f), p_Label
            );
            Outline(p_Area, 1.f);
            return s_Changed;
        }

        // Where SliderBehavior puts its grab, so the edge is under the mouse. Empty at the least, full at the most.
        const float s_Track = p_Area.Width() - c_ImGuiGrabPadding * 2.f;
        const float s_Left = p_Area.m_Min.x + c_ImGuiGrabPadding;
        const float s_Progress = static_cast<float>(p_Value.m_Value - s_Min) / static_cast<float>(s_Max - s_Min);
        float s_Edge = s_Left + s_Track * s_Progress;
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Rounding = m_Em * c_Rounding;

        s_List->AddRectFilled(p_Area.m_Min, p_Area.m_Max, Paint(Surface(Mix(Shade::c_Track, Shade::c_White, 0.35f * p_Anim.m_Hover))), s_Rounding);

        const int s_Cells = std::is_same_v<T, int> ? static_cast<int>(s_Max - s_Min) + 1 : 0;

        if (s_Cells > 0 && s_Cells <= c_MaxCells) {
            s_Edge = s_Left + s_Track * static_cast<float>(p_Value.m_Value - s_Min + 1) / static_cast<float>(s_Cells);
        }
        else if (s_Progress <= 0.f) {
            s_Edge = p_Area.m_Min.x;
        }

        if (s_Progress >= 1.f) {
            s_Edge = p_Area.m_Max.x;
        }

        FillTo(p_Area, std::round(s_Edge), Paint(Surface(Mix(Shade::c_Fill, Shade::c_Ink, 0.25f * p_Anim.m_Hover))), s_Rounding);

        for (int i = 1; i < s_Cells && s_Cells <= c_MaxCells; ++i) {
            const float s_X = std::round(s_Left + s_Track * static_cast<float>(i) / static_cast<float>(s_Cells));
            s_List->AddRectFilled(ImVec2(s_X, p_Area.m_Max.y - m_Em * 0.4f), ImVec2(s_X + 1.f, p_Area.m_Max.y), Paint(Shade::c_Ink, m_Greyed ? 0.3f : 0.7f));
        }

        char s_Text[32];
        snprintf(s_Text, sizeof(s_Text), p_Format, p_Value.m_Value);
        BarText(p_Area, std::round(s_Edge), Shade::c_White, Shade::c_Ink, p_Label, s_Text);
        FocusRing(p_Area, Shade::c_Ink);

        return s_Changed;
    }

    bool Painter::Slider(
        const Area& p_Area, const char* p_Label, Menu::Ranged<float>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
        const char* p_Help
    ) {
        return SliderOf(p_Area, p_Label, p_Value, p_Format, p_Anim, p_Help);
    }

    bool Painter::Slider(
        const Area& p_Area, const char* p_Label, Menu::Ranged<int>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
        const char* p_Help
    ) {
        return SliderOf(p_Area, p_Label, p_Value, p_Format, p_Anim, p_Help);
    }

    bool Painter::Choice(
        const Area& p_Area, const char* p_Label, const char* const (&p_Options)[2], const char* const (&p_Helps)[2],
        int& p_Selected, Menu::ControlAnim& p_Anim
    ) {
        const float s_X = std::round(p_Area.m_Min.x + TextWidth(p_Label) + m_Em * c_Padding * 2.f);
        const float s_Half = std::floor((p_Area.m_Max.x - s_X) * 0.5f);
        const Area s_Both { ImVec2(s_X, p_Area.m_Min.y), ImVec2(s_X + s_Half * 2.f, p_Area.m_Max.y) };
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        bool s_Changed = false;
        bool s_Hovered = false;
        int s_Focused = -1;

        ImGui::PushID(p_Label);

        for (int i = 0; i < 2; ++i) {
            const float s_Left = s_X + s_Half * static_cast<float>(i);

            if (Press({ ImVec2(s_Left, p_Area.m_Min.y), ImVec2(s_Left + s_Half, p_Area.m_Max.y) }, p_Options[i], p_Helps[i])) {
                s_Changed = p_Selected != i;
                p_Selected = i;
            }

            s_Hovered |= ImGui::IsItemHovered();

            if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
                s_Focused = i;
            }
        }

        ImGui::PopID();
        Animate(p_Anim, static_cast<float>(p_Selected), s_Hovered);

        const float s_Rounding = m_Em * c_Rounding;
        const float s_Position = Ease(p_Anim.m_On);
        const Area s_Chosen {
            ImVec2(std::round(s_X + s_Half * s_Position), p_Area.m_Min.y), ImVec2(std::round(s_X + s_Half * (s_Position + 1.f)), p_Area.m_Max.y)
        };
        s_List->AddRectFilled(s_Both.m_Min, s_Both.m_Max, Paint(Surface(Raised(p_Anim.m_Hover))), s_Rounding);
        s_List->AddRectFilled(s_Chosen.m_Min, s_Chosen.m_Max, Paint(Surface(Shade::c_Ink)), s_Rounding);
        Outline(s_Both, p_Anim.m_Hover);

        for (int i = 0; i < 2; ++i) {
            const float s_TextX = s_X + s_Half * (static_cast<float>(i) + 0.5f) - TextWidth(p_Options[i]) * 0.5f;
            const auto s_Draw = [&](float p_From, float p_To, const ImVec4& p_Colour) {
                if (p_To > p_From) {
                    s_List->PushClipRect(ImVec2(p_From, p_Area.m_Min.y), ImVec2(p_To, p_Area.m_Max.y), true);
                    Text(ImVec2(s_TextX, p_Area.m_Min.y), p_Area.Height(), Paint(OnSurface(p_Colour)), p_Options[i]);
                    s_List->PopClipRect();
                }
            };
            s_Draw(s_Both.m_Min.x, s_Chosen.m_Min.x, Shade::c_Ink);
            s_Draw(s_Chosen.m_Min.x, s_Chosen.m_Max.x, Shade::c_White);
            s_Draw(s_Chosen.m_Max.x, s_Both.m_Max.x, Shade::c_Ink);
        }

        if (s_Focused >= 0) {
            const float s_Left = s_X + s_Half * static_cast<float>(s_Focused);
            const float s_Inset = std::round(m_Em * 0.2f);
            s_List->AddRect(
                ImVec2(s_Left + s_Inset, p_Area.m_Min.y + s_Inset), ImVec2(s_Left + s_Half - s_Inset, p_Area.m_Max.y - s_Inset),
                Paint(s_Focused == p_Selected ? Shade::c_White : Shade::c_Ink), s_Rounding, 0, std::max(2.f, std::round(m_Em * 0.14f))
            );
        }

        Text(p_Area.m_Min, p_Area.Height(), Paint(OnSurface(Shade::c_Ink)), p_Label);

        return s_Changed;
    }

    // Filled as far as the colour is opaque. A press opens ImGui's picker, which has the number fields.
    bool Painter::Colour(
        const Area& p_Area, const char* p_Label, float* p_Rgba, bool p_HasAlpha, Menu::ControlAnim& p_Anim, const char* p_Help
    ) {
        const bool s_Pressed = Press(p_Area, p_Label, p_Help);
        Animate(p_Anim, 0.f, ImGui::IsItemHovered());

        const float s_Rounding = m_Em * c_Rounding;
        const float s_Edge = p_HasAlpha ? std::round(p_Area.m_Min.x + p_Area.Width() * std::clamp(p_Rgba[3], 0.f, 1.f)) : p_Area.m_Max.x;
        char s_Hex[16];
        const auto s_Byte = [](float p_Value) { return static_cast<int>(std::clamp(p_Value, 0.f, 1.f) * 255.f + 0.5f); };
        snprintf(s_Hex, sizeof(s_Hex), "#%02X%02X%02X", s_Byte(p_Rgba[0]), s_Byte(p_Rgba[1]), s_Byte(p_Rgba[2]));
        ImGui::GetWindowDrawList()->AddRectFilled(p_Area.m_Min, p_Area.m_Max, Paint(Surface(Shade::c_Track)), s_Rounding);
        FillTo(p_Area, s_Edge, Paint(Surface(Opaque(p_Rgba))), s_Rounding);
        Outline(p_Area, p_Anim.m_Hover);
        BarText(p_Area, s_Edge, ReadableOn(p_Rgba), Shade::c_Ink, p_Label, s_Hex);
        FocusRing(p_Area, ReadableOn(p_Rgba));

        ImGui::PushID(p_Label);

        if (s_Pressed) {
            ImGui::OpenPopup("##picker");
        }

        // Above the bar when there is more room there, so it doesn't cover the bar or leave the screen.
        const ImGuiViewport* s_Viewport = ImGui::GetWindowViewport();
        const float s_Gap = m_Em * 0.4f;
        const bool s_Above = p_Area.m_Min.y - s_Viewport->WorkPos.y > s_Viewport->WorkPos.y + s_Viewport->WorkSize.y - p_Area.m_Max.y;
        ImGui::SetNextWindowPos(
            s_Above ? ImVec2(p_Area.m_Min.x, p_Area.m_Min.y - s_Gap) : ImVec2(p_Area.m_Min.x, p_Area.m_Max.y + s_Gap),
            ImGuiCond_Always, ImVec2(0.f, s_Above ? 1.f : 0.f)
        );
        bool s_Changed = false;

        if (ImGui::BeginPopup("##picker")) {
            constexpr ImGuiColorEditFlags c_Flags = ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoLabel;
            ImGui::SetNextItemWidth(m_Em * 15.f);
            s_Changed = p_HasAlpha ? ImGui::ColorPicker4(p_Label, p_Rgba, c_Flags | ImGuiColorEditFlags_AlphaBar)
                                   : ImGui::ColorPicker3(p_Label, p_Rgba, c_Flags);
            ImGui::EndPopup();
        }

        ImGui::PopID();

        return s_Changed;
    }

    bool Painter::Button(const Area& p_Area, const char* p_Label, Menu::ControlAnim& p_Anim, const char* p_Help) {
        const bool s_Pressed = Press(p_Area, p_Label, p_Help);
        Animate(p_Anim, ImGui::IsItemActive() ? 1.f : 0.f, ImGui::IsItemHovered());

        ImGui::GetWindowDrawList()->AddRectFilled(
            p_Area.m_Min, p_Area.m_Max, Paint(Mix(Raised(p_Anim.m_Hover), Shade::c_Track, p_Anim.m_On)), m_Em * c_Rounding
        );
        Outline(p_Area, p_Anim.m_Hover);
        Text(
            ImVec2(p_Area.m_Min.x + (p_Area.Width() - TextWidth(p_Label)) * 0.5f, p_Area.m_Min.y), p_Area.Height(),
            Paint(Shade::c_Ink), p_Label
        );
        FocusRing(p_Area, Shade::c_Ink);

        return s_Pressed;
    }

    bool Painter::PageTab(
        const Area& p_Area, const char* p_Label, const char* p_State, bool p_Open, Menu::ControlAnim& p_Anim, const char* p_Help
    ) {
        const bool s_Pressed = Press(p_Area, p_Label, p_Help);
        Animate(p_Anim, p_Open ? 1.f : 0.f, ImGui::IsItemHovered());

        const float s_On = Ease(p_Anim.m_On);
        const ImVec4 s_Text = Mix(Mix(Faded(Shade::c_White, 0.78f), Shade::c_White, p_Anim.m_Hover), Shade::c_Ink, s_On);
        ImGui::GetWindowDrawList()->AddRectFilled(
            p_Area.m_Min, p_Area.m_Max, Paint(Mix(Faded(Shade::c_White, 0.12f * p_Anim.m_Hover), Shade::c_Sheet, s_On)), m_Em * c_Rounding
        );
        const float s_X = p_Area.m_Min.x + m_Em * 0.8f;
        Text(ImVec2(s_X, p_Area.m_Min.y), p_Area.Height(), Paint(s_Text), p_Label, m_Fonts.m_Bold);

        if (*p_State) {
            Text(
                ImVec2(s_X + TextWidth(p_Label, m_Fonts.m_Bold) + m_Em * 0.4f, p_Area.m_Min.y), p_Area.Height(), Paint(s_Text), p_State
            );
        }

        FocusRing(p_Area, s_Text);

        return s_Pressed;
    }

    float Painter::KeyCap(const ImVec2& p_Pos, float p_Height, const char* p_Key, const ImVec4& p_Colour) const {
        const float s_Padding = m_Em * 0.5f;
        const float s_CapHeight = std::round(m_Em * 1.45f);
        const float s_Width = std::round(TextWidth(p_Key) + s_Padding * 2.f);
        const ImVec2 s_Min(std::floor(p_Pos.x), std::floor(p_Pos.y + (p_Height - s_CapHeight) * 0.5f));
        ImGui::GetWindowDrawList()->AddRect(
            s_Min, ImVec2(s_Min.x + s_Width, s_Min.y + s_CapHeight), Paint(p_Colour, 0.6f), m_Em * c_Rounding, 0,
            std::max(1.f, std::round(m_Em * 0.07f))
        );
        Text(ImVec2(s_Min.x + s_Padding, s_Min.y), s_CapHeight, Paint(p_Colour), p_Key);
        return s_Width;
    }
}
