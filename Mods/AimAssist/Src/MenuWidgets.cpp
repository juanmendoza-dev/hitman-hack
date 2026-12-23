#include "MenuWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>

namespace Menu {
    namespace {
        constexpr float c_SwitchSeconds = 0.12f;
        constexpr float c_HoverSeconds = 0.1f;
        // SliderBehavior's own padding at both ends of the track (imgui_widgets.cpp, grab_padding).
        constexpr float c_ImGuiGrabPadding = 2.f;
        constexpr int c_MaxStepMarks = 10;

        // Shades of white. The dimmest text is still over 4.5:1 on the window at its default opacity.
        constexpr float c_ValueAlpha = 0.72f;
        constexpr float c_ControlAlpha = 0.14f;
        constexpr float c_BlockAlpha = 0.94f;

        ImVec4 Mix(const ImVec4& p_From, const ImVec4& p_To, float p_Amount) {
            return ImVec4(
                p_From.x + (p_To.x - p_From.x) * p_Amount, p_From.y + (p_To.y - p_From.y) * p_Amount,
                p_From.z + (p_To.z - p_From.z) * p_Amount, p_From.w + (p_To.w - p_From.w) * p_Amount
            );
        }

        const char* LabelEnd(const char* p_Label) {
            const char* s_End = p_Label;

            while (*s_End && !(s_End[0] == '#' && s_End[1] == '#')) {
                ++s_End;
            }

            return s_End;
        }
    }

    float Ease(float p_Progress) {
        return p_Progress * p_Progress * (3.f - 2.f * p_Progress);
    }

    float Approach(float p_Value, float p_Target, float p_Step) {
        return p_Value < p_Target ? std::min(p_Value + p_Step, p_Target) : std::max(p_Value - p_Step, p_Target);
    }

    ImU32 Painter::White(float p_Alpha) {
        return ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, p_Alpha));
    }

    ImU32 Painter::TextOnBlock(float p_Covered, float p_Alpha) {
        return ImGui::GetColorU32(Mix(ImVec4(1.f, 1.f, 1.f, p_Alpha), ImVec4(0.05f, 0.05f, 0.06f, 1.f), p_Covered));
    }

    void Painter::Animate(ControlAnim& p_Anim, float p_Target, bool p_Hovered) const {
        const int s_Frame = ImGui::GetFrameCount();

        if (p_Anim.m_LastFrame != s_Frame - 1) {
            p_Anim.m_On = p_Target;
            p_Anim.m_Hover = 0.f;
        }

        p_Anim.m_LastFrame = s_Frame;
        p_Anim.m_On = Approach(p_Anim.m_On, p_Target, m_Step / c_SwitchSeconds);
        p_Anim.m_Hover = Approach(p_Anim.m_Hover, p_Hovered ? 1.f : 0.f, m_Step / c_HoverSeconds);
    }

    void Painter::Label(const ImVec2& p_Pos, float p_RowHeight, ImU32 p_Color, const char* p_Text) const {
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(std::floor(p_Pos.x), std::floor(p_Pos.y + (p_RowHeight - ImGui::GetFontSize()) * 0.5f)), p_Color, p_Text,
            LabelEnd(p_Text)
        );
    }

    // The item is the label and the switch.
    bool Painter::Toggle(const Row& p_Row, const char* p_Label, bool& p_Value, ControlAnim& p_Anim) const {
        const float s_Width = m_Em * 2.1f;
        const float s_Height = m_Em * 1.05f;

        ImGui::SetCursorScreenPos(p_Row.m_Pos);
        const bool s_Pressed = ImGui::InvisibleButton(
            p_Label, ImVec2(p_Row.m_Control + s_Width, p_Row.m_Height), ImGuiButtonFlags_EnableNav
        );

        if (s_Pressed) {
            p_Value = !p_Value;
        }

        Animate(p_Anim, p_Value ? 1.f : 0.f, ImGui::IsItemHovered());

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_On = Ease(p_Anim.m_On);
        const float s_Rounding = m_Em * c_ControlRounding;
        const float s_Inset = std::max(1.f, std::round(m_Em * 0.14f));
        const ImVec2 s_Min(std::floor(p_Row.ControlX()), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Height) * 0.5f));
        const ImVec2 s_Max(s_Min.x + std::round(s_Width), s_Min.y + std::round(s_Height));
        const ImVec4 s_Off(1.f, 1.f, 1.f, c_ControlAlpha + 0.1f * p_Anim.m_Hover);
        const ImVec4 s_Accent = Mix(m_Theme.m_Accent, m_Theme.m_AccentHovered, p_Anim.m_Hover);
        s_List->AddRectFilled(s_Min, s_Max, ImGui::GetColorU32(Mix(s_Off, s_Accent, s_On)), s_Rounding);
        // A very dark accent still stands out from the window.
        s_List->AddRect(s_Min, s_Max, White(0.22f), s_Rounding);

        const float s_Knob = s_Max.y - s_Min.y - s_Inset * 2.f;
        const float s_KnobX = s_Min.x + s_Inset + (s_Max.x - s_Min.x - s_Inset * 2.f - s_Knob) * s_On;
        s_List->AddRectFilled(
            ImVec2(s_KnobX, s_Min.y + s_Inset), ImVec2(s_KnobX + s_Knob, s_Min.y + s_Inset + s_Knob),
            White(0.6f + 0.4f * s_On), s_Rounding * 0.5f
        );

        Label(p_Row.m_Pos, p_Row.m_Height, White(std::lerp(p_Row.m_LabelAlpha, 1.f, p_Anim.m_Hover)), p_Label);

        return s_Pressed;
    }

    // ImGui's own slider does the work, drawn invisible: dragging, limits, rounding to the format, Ctrl+click typing,
    // arrow keys. Ours is painted over it. While a number is being typed the stock text box shows instead.
    template<typename T>
    bool Painter::SliderOf(
        const Row& p_Row, const char* p_Label, T& p_Value, T p_Min, T p_Max, const char* p_Format, ControlAnim& p_Anim
    ) const {
        // m_On is unused by the slider itself, so it says whether a number is being typed.
        const bool s_WasTyping = p_Anim.m_On > 0.f && p_Anim.m_LastFrame == ImGui::GetFrameCount() - 1;
        const float s_HandleWidth = std::round(m_Em * 0.5f);
        const float s_FramePadding = m_Em * 0.25f;
        constexpr ImVec4 c_Hidden(0.f, 0.f, 0.f, 0.f);

        // One group with the label, so the tooltip shows on both.
        ImGui::SetCursorScreenPos(p_Row.m_Pos);
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(p_Row.m_Width, p_Row.m_Height));
        ImGui::SetCursorScreenPos(
            ImVec2(p_Row.ControlX(), p_Row.m_Pos.y + (p_Row.m_Height - m_Em) * 0.5f - s_FramePadding)
        );
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(m_Em * 0.4f, s_FramePadding));
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, s_HandleWidth);

        if (!s_WasTyping) {
            for (const ImGuiCol s_Col : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                                         ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Text }) {
                ImGui::PushStyleColor(s_Col, c_Hidden);
            }
        }

        ImGui::PushID(p_Label);
        ImGui::SetNextItemWidth(p_Row.ControlWidth());

        T s_Value = p_Value;
        bool s_Changed;

        if constexpr (std::is_same_v<T, float>) {
            s_Changed = ImGui::SliderFloat("##value", &s_Value, p_Min, p_Max, p_Format, ImGuiSliderFlags_AlwaysClamp) &&
                std::isfinite(s_Value);
        }
        else {
            s_Changed = ImGui::SliderInt("##value", &s_Value, p_Min, p_Max, p_Format, ImGuiSliderFlags_AlwaysClamp);
        }

        ImGui::PopID();

        if (!s_WasTyping) {
            ImGui::PopStyleColor(6);
        }

        ImGui::PopStyleVar(2);

        if (s_Changed) {
            p_Value = std::clamp(s_Value, p_Min, p_Max);
        }

        const bool s_Active = ImGui::IsItemActive();
        const bool s_Typing = s_Active && ImGui::GetIO().WantTextInput;
        const ImVec2 s_Min = ImGui::GetItemRectMin();
        const ImVec2 s_Max = ImGui::GetItemRectMax();
        Animate(p_Anim, 0.f, ImGui::IsItemHovered() || s_Active);
        p_Anim.m_On = s_Typing ? 1.f : 0.f;
        ImGui::EndGroup();

        Label(p_Row.m_Pos, p_Row.m_Height, White(std::lerp(p_Row.m_LabelAlpha, 1.f, p_Anim.m_Hover)), p_Label);

        if (s_WasTyping) {
            return s_Changed;
        }

        char s_Text[32];
        snprintf(s_Text, sizeof(s_Text), p_Format, p_Value);
        Label(
            ImVec2(p_Row.m_Pos.x + p_Row.m_Width - ImGui::CalcTextSize(s_Text).x, p_Row.m_Pos.y), p_Row.m_Height,
            White(c_ValueAlpha + (1.f - c_ValueAlpha) * p_Anim.m_Hover), s_Text
        );

        // Where SliderBehavior puts its grab, so the handle is under the mouse. Whole numbers get a grab one step wide.
        const float s_Track = s_Max.x - s_Min.x - c_ImGuiGrabPadding * 2.f;
        float s_Grab = s_HandleWidth;

        if constexpr (std::is_same_v<T, int>) {
            s_Grab = std::max(s_Grab, s_Track / static_cast<float>(p_Max - p_Min + 1));
        }

        const float s_First = s_Min.x + c_ImGuiGrabPadding + s_Grab * 0.5f;
        const float s_Usable = s_Track - s_Grab;
        const float s_Progress = static_cast<float>(p_Value - p_Min) / static_cast<float>(p_Max - p_Min);
        const float s_HandleX = std::round(s_First + s_Usable * s_Progress - s_HandleWidth * 0.5f);
        const float s_Thickness = std::max(2.f, std::round(m_Em * 0.18f));
        const float s_Top = std::round((s_Min.y + s_Max.y - s_Thickness) * 0.5f);
        const float s_Middle = s_Top + s_Thickness * 0.5f;
        const float s_HandleHalf = std::round(m_Em * 0.45f);
        const float s_MarkHalf = std::round(m_Em * 0.24f);

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        s_List->AddRectFilled(ImVec2(s_Min.x, s_Top), ImVec2(s_Max.x, s_Top + s_Thickness), White(c_ControlAlpha));
        s_List->AddRectFilled(
            ImVec2(s_Min.x, s_Top), ImVec2(s_HandleX, s_Top + s_Thickness), White(0.42f + 0.3f * p_Anim.m_Hover)
        );

        if constexpr (std::is_same_v<T, int>) {
            if (p_Max - p_Min < c_MaxStepMarks) {
                for (int i = 0; i <= p_Max - p_Min; ++i) {
                    const float s_X = std::round(
                        s_First + s_Usable * static_cast<float>(i) / static_cast<float>(p_Max - p_Min) - s_Thickness * 0.5f
                    );
                    s_List->AddRectFilled(
                        ImVec2(s_X, s_Middle - s_MarkHalf), ImVec2(s_X + s_Thickness, s_Middle + s_MarkHalf), White(0.35f)
                    );
                }
            }
        }

        s_List->AddRectFilled(
            ImVec2(s_HandleX, s_Middle - s_HandleHalf), ImVec2(s_HandleX + s_HandleWidth, s_Middle + s_HandleHalf),
            White(0.9f + 0.1f * p_Anim.m_Hover), m_Em * c_ControlRounding * 0.5f
        );

        return s_Changed;
    }

    bool Painter::Slider(
        const Row& p_Row, const char* p_Label, float& p_Value, float p_Min, float p_Max, const char* p_Format,
        ControlAnim& p_Anim
    ) const {
        return SliderOf(p_Row, p_Label, p_Value, p_Min, p_Max, p_Format, p_Anim);
    }

    bool Painter::Slider(
        const Row& p_Row, const char* p_Label, int& p_Value, int p_Min, int p_Max, const char* p_Format, ControlAnim& p_Anim
    ) const {
        return SliderOf(p_Row, p_Label, p_Value, p_Min, p_Max, p_Format, p_Anim);
    }

    bool Painter::Segmented(
        const Row& p_Row, const char* p_Label, const char* const (&p_Options)[2], const char* const (&p_Tooltips)[2],
        int& p_Selected, ControlAnim& p_Anim
    ) const {
        const float s_Height = std::round(m_Em * 1.5f);
        const float s_Half = std::floor(p_Row.ControlWidth() * 0.5f);
        const ImVec2 s_Pos(std::floor(p_Row.ControlX()), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Height) * 0.5f));
        bool s_Changed = false;
        bool s_Hovered[2];

        ImGui::PushID(p_Label);

        for (int i = 0; i < 2; ++i) {
            ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + s_Half * static_cast<float>(i), s_Pos.y));

            if (ImGui::InvisibleButton(p_Options[i], ImVec2(s_Half, s_Height), ImGuiButtonFlags_EnableNav)) {
                s_Changed = p_Selected != i;
                p_Selected = i;
            }

            ImGui::SetItemTooltip("%s", p_Tooltips[i]);
            s_Hovered[i] = ImGui::IsItemHovered();
        }

        ImGui::PopID();
        Animate(p_Anim, static_cast<float>(p_Selected), s_Hovered[1 - p_Selected]);

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Rounding = m_Em * c_ControlRounding;
        const float s_Position = Ease(p_Anim.m_On);
        const float s_X = std::round(s_Pos.x + s_Half * s_Position);
        s_List->AddRectFilled(s_Pos, ImVec2(s_Pos.x + s_Half * 2.f, s_Pos.y + s_Height), White(c_ControlAlpha), s_Rounding);
        s_List->AddRectFilled(ImVec2(s_X, s_Pos.y), ImVec2(s_X + s_Half, s_Pos.y + s_Height), White(c_BlockAlpha), s_Rounding);

        for (int i = 0; i < 2; ++i) {
            const float s_Covered = 1.f - std::fabs(s_Position - static_cast<float>(i));
            const float s_Center = s_Pos.x + s_Half * (static_cast<float>(i) + 0.5f);
            Label(
                ImVec2(s_Center - ImGui::CalcTextSize(p_Options[i]).x * 0.5f, s_Pos.y), s_Height,
                TextOnBlock(s_Covered, c_ValueAlpha + (1.f - c_ValueAlpha) * p_Anim.m_Hover), p_Options[i]
            );
        }

        Label(p_Row.m_Pos, p_Row.m_Height, White(p_Row.m_LabelAlpha), p_Label);

        return s_Changed;
    }

    // The swatch opens ImGui's picker, which has the number fields.
    bool Painter::Colour(const Row& p_Row, const char* p_Label, float* p_Rgba, bool p_HasAlpha) const {
        const float s_Padding = m_Em * 0.1f;
        const float s_Swatch = m_Em + s_Padding * 2.f;
        constexpr ImGuiColorEditFlags c_Flags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel;

        ImGui::SetCursorScreenPos(p_Row.m_Pos);
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(p_Row.m_Control, p_Row.m_Height));
        ImGui::SetCursorScreenPos(ImVec2(p_Row.ControlX(), p_Row.m_Pos.y + (p_Row.m_Height - s_Swatch) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(s_Padding, s_Padding));
        const bool s_Changed = p_HasAlpha
            ? ImGui::ColorEdit4(p_Label, p_Rgba, c_Flags | ImGuiColorEditFlags_AlphaBar)
            : ImGui::ColorEdit3(p_Label, p_Rgba, c_Flags);
        ImGui::PopStyleVar();
        ImGui::EndGroup();

        Label(p_Row.m_Pos, p_Row.m_Height, White(p_Row.m_LabelAlpha), p_Label);

        return s_Changed;
    }

    // As wide as its text.
    bool Painter::Button(const ImVec2& p_Pos, const char* p_Label, ControlAnim& p_Anim) const {
        const float s_Padding = m_Em * 0.75f;
        const float s_RowHeight = m_Em * c_RowHeight;
        const ImVec2 s_Size(
            std::round(ImGui::CalcTextSize(p_Label, LabelEnd(p_Label)).x + s_Padding * 2.f), std::round(m_Em * 1.5f)
        );
        const ImVec2 s_Pos(std::floor(p_Pos.x), std::floor(p_Pos.y + (s_RowHeight - s_Size.y) * 0.5f));

        ImGui::SetCursorScreenPos(s_Pos);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, s_Size, ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, ImGui::IsItemActive() ? 1.f : 0.f, ImGui::IsItemHovered());

        ImGui::GetWindowDrawList()->AddRectFilled(
            s_Pos, ImVec2(s_Pos.x + s_Size.x, s_Pos.y + s_Size.y),
            White(c_ControlAlpha + 0.1f * p_Anim.m_Hover + 0.1f * p_Anim.m_On), m_Em * c_ControlRounding
        );
        Label(
            ImVec2(s_Pos.x + s_Padding, s_Pos.y), s_Size.y, White(c_LabelAlpha + (1.f - c_LabelAlpha) * p_Anim.m_Hover), p_Label
        );

        return s_Pressed;
    }

    void Painter::Key(const ImVec2& p_Pos, const char* p_Key) const {
        const float s_Padding = m_Em * 0.4f;
        const float s_Height = std::round(m_Em * 1.3f);
        const ImVec2 s_Min(std::floor(p_Pos.x), std::floor(p_Pos.y + (m_Em * c_RowHeight - s_Height) * 0.5f));
        const ImVec2 s_Max(s_Min.x + std::round(ImGui::CalcTextSize(p_Key).x + s_Padding * 2.f), s_Min.y + s_Height);

        ImGui::GetWindowDrawList()->AddRect(s_Min, s_Max, White(0.4f), m_Em * c_ControlRounding);
        Label(ImVec2(s_Min.x + s_Padding, s_Min.y), s_Height, White(c_LabelAlpha), p_Key);
    }

    float Painter::Note(const ImVec2& p_Pos, float p_Width, ImU32 p_Color, const char* p_Text) const {
        ImGui::GetWindowDrawList()->AddText(
            ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(std::floor(p_Pos.x), std::floor(p_Pos.y)), p_Color, p_Text, nullptr,
            p_Width
        );

        return ImGui::CalcTextSize(p_Text, nullptr, false, p_Width).y;
    }
}
