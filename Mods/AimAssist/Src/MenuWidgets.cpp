#include "MenuWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>

namespace Menu {
    namespace {
        constexpr float c_SwitchSeconds = 0.14f;
        constexpr float c_HoverSeconds = 0.12f;
        // SliderBehavior's own padding at both ends of the track (imgui_widgets.cpp, grab_padding).
        constexpr float c_ImGuiGrabPadding = 2.f;
        constexpr int c_MaxStepDots = 10;

        const char* LabelEnd(const char* p_Label) {
            const char* s_End = p_Label;

            while (*s_End && !(s_End[0] == '#' && s_End[1] == '#')) {
                ++s_End;
            }

            return s_End;
        }

        void DrawTextAt(const ImVec2& p_Pos, ImU32 p_Color, const char* p_Text, const char* p_End = nullptr) {
            ImGui::GetWindowDrawList()->AddText(ImVec2(std::floor(p_Pos.x), std::floor(p_Pos.y)), p_Color, p_Text, p_End);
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

    ImU32 Painter::Accent(float p_Alpha) const {
        return ImGui::GetColorU32(ImVec4(m_Theme.m_Accent.x, m_Theme.m_Accent.y, m_Theme.m_Accent.z, p_Alpha));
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

    // The whole row is the item, label included.
    bool Painter::Toggle(const char* p_Label, bool& p_Value, ControlAnim& p_Anim, float p_Width) const {
        const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
        const float s_Height = m_Em * 1.95f;
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, ImVec2(p_Width, s_Height), ImGuiButtonFlags_EnableNav);

        if (s_Pressed) {
            p_Value = !p_Value;
        }

        Animate(p_Anim, p_Value ? 1.f : 0.f, ImGui::IsItemHovered());

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_On = Ease(p_Anim.m_On);
        const float s_Radius = m_Em * 0.56f;
        const ImVec2 s_Max(s_Pos.x + p_Width, s_Pos.y + s_Height * 0.5f + s_Radius);
        const ImVec2 s_Min(s_Max.x - m_Em * 2.05f, s_Max.y - s_Radius * 2.f);

        if (p_Anim.m_Hover > 0.f) {
            const float s_Glow = m_Em * 0.2f;
            s_List->AddRectFilled(
                ImVec2(s_Min.x - s_Glow, s_Min.y - s_Glow), ImVec2(s_Max.x + s_Glow, s_Max.y + s_Glow),
                p_Value ? Accent(0.25f * p_Anim.m_Hover) : White(0.07f * p_Anim.m_Hover), s_Radius + s_Glow
            );
        }

        s_List->AddRectFilled(s_Min, s_Max, White(0.16f * (1.f - s_On)), s_Radius);
        s_List->AddRectFilled(s_Min, s_Max, Accent(s_On), s_Radius);
        s_List->AddRect(s_Min, s_Max, White(c_OutlineAlpha * s_On), s_Radius);

        const float s_KnobX = s_Min.x + s_Radius + (s_Max.x - s_Min.x - s_Radius * 2.f) * s_On;
        s_List->AddCircleFilled(ImVec2(s_KnobX, s_Min.y + s_Radius), s_Radius * 0.72f, White(0.75f + 0.25f * s_On));

        DrawTextAt(
            ImVec2(s_Pos.x, s_Pos.y + (s_Height - m_Em) * 0.5f), White(0.82f + 0.18f * p_Anim.m_Hover), p_Label,
            LabelEnd(p_Label)
        );

        return s_Pressed;
    }

    // ImGui's own slider does the work, drawn invisible: dragging, limits, rounding to the format, Ctrl+click typing,
    // arrow keys. Ours is painted over it. While a number is being typed the stock text box shows instead.
    template<typename T>
    bool Painter::SliderOf(
        const char* p_Label, T& p_Value, T p_Min, T p_Max, const char* p_Format, ControlAnim& p_Anim, float p_Width
    ) const {
        // m_On is unused by the slider itself, so it says whether a number is being typed.
        const bool s_WasTyping = p_Anim.m_On > 0.f && p_Anim.m_LastFrame == ImGui::GetFrameCount() - 1;
        const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
        const float s_LabelHeight = m_Em * 1.2f;
        const float s_KnobRadius = m_Em * 0.44f;
        constexpr ImVec4 c_Hidden(0.f, 0.f, 0.f, 0.f);

        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(p_Width, s_LabelHeight));
        ImGui::SetCursorScreenPos(ImVec2(s_Pos.x, s_Pos.y + s_LabelHeight));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(m_Em * 0.4f, m_Em * 0.1f));
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, s_KnobRadius * 2.f);

        if (!s_WasTyping) {
            for (const ImGuiCol s_Col : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                                         ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Text }) {
                ImGui::PushStyleColor(s_Col, c_Hidden);
            }
        }

        ImGui::PushID(p_Label);
        ImGui::SetNextItemWidth(p_Width);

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
        ImGui::Dummy(ImVec2(0.f, 0.f)); // a little air before the next label
        ImGui::EndGroup();

        DrawTextAt(s_Pos, White(0.82f), p_Label, LabelEnd(p_Label));

        if (s_WasTyping) {
            return s_Changed;
        }

        char s_Text[32];
        snprintf(s_Text, sizeof(s_Text), p_Format, p_Value);
        DrawTextAt(ImVec2(s_Pos.x + p_Width - ImGui::CalcTextSize(s_Text).x, s_Pos.y), White(0.6f + 0.4f * p_Anim.m_Hover), s_Text);

        // Where SliderBehavior puts its grab, so the knob is under the mouse. Whole numbers get a grab one step wide.
        const float s_Track = s_Max.x - s_Min.x - c_ImGuiGrabPadding * 2.f;
        float s_Grab = s_KnobRadius * 2.f;

        if constexpr (std::is_same_v<T, int>) {
            s_Grab = std::max(s_Grab, s_Track / static_cast<float>(p_Max - p_Min + 1));
        }

        const float s_First = s_Min.x + c_ImGuiGrabPadding + s_Grab * 0.5f;
        const float s_Usable = s_Track - s_Grab;
        const float s_Progress = static_cast<float>(p_Value - p_Min) / static_cast<float>(p_Max - p_Min);
        const float s_KnobX = s_First + s_Usable * s_Progress;
        const float s_Y = (s_Min.y + s_Max.y) * 0.5f;
        const float s_Half = m_Em * 0.13f;

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        s_List->AddRectFilled(ImVec2(s_Min.x, s_Y - s_Half), ImVec2(s_Max.x, s_Y + s_Half), White(0.13f), s_Half);
        s_List->AddRectFilled(ImVec2(s_Min.x, s_Y - s_Half), ImVec2(s_KnobX, s_Y + s_Half), Accent(1.f), s_Half);

        if constexpr (std::is_same_v<T, int>) {
            if (p_Max - p_Min < c_MaxStepDots) {
                for (int i = 0; i <= p_Max - p_Min; ++i) {
                    const float s_X = s_First + s_Usable * static_cast<float>(i) / static_cast<float>(p_Max - p_Min);
                    s_List->AddCircleFilled(ImVec2(s_X, s_Y), m_Em * 0.2f, i <= p_Value - p_Min ? Accent(1.f) : White(0.3f));
                }
            }
        }

        if (p_Anim.m_Hover > 0.f) {
            s_List->AddCircleFilled(
                ImVec2(s_KnobX, s_Y), s_KnobRadius * (1.f + 0.6f * p_Anim.m_Hover), Accent(0.3f * p_Anim.m_Hover)
            );
        }

        s_List->AddCircleFilled(ImVec2(s_KnobX, s_Y), s_KnobRadius, White(1.f));

        return s_Changed;
    }

    bool Painter::Slider(
        const char* p_Label, float& p_Value, float p_Min, float p_Max, const char* p_Format, ControlAnim& p_Anim, float p_Width
    ) const {
        return SliderOf(p_Label, p_Value, p_Min, p_Max, p_Format, p_Anim, p_Width);
    }

    bool Painter::Slider(
        const char* p_Label, int& p_Value, int p_Min, int p_Max, const char* p_Format, ControlAnim& p_Anim, float p_Width
    ) const {
        return SliderOf(p_Label, p_Value, p_Min, p_Max, p_Format, p_Anim, p_Width);
    }

    bool Painter::Segmented(
        const char* p_Id, const char* const (&p_Labels)[2], const char* const (&p_Tooltips)[2], int& p_Selected,
        ControlAnim& p_Anim, float p_Width
    ) const {
        const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
        const float s_Height = m_Em * 1.8f;
        const float s_Half = p_Width * 0.5f;
        bool s_Changed = false;
        bool s_Hovered[2];

        ImGui::PushID(p_Id);
        ImGui::BeginGroup();

        for (int i = 0; i < 2; ++i) {
            ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + s_Half * static_cast<float>(i), s_Pos.y));

            if (ImGui::InvisibleButton(p_Labels[i], ImVec2(s_Half, s_Height), ImGuiButtonFlags_EnableNav)) {
                s_Changed = p_Selected != i;
                p_Selected = i;
            }

            ImGui::SetItemTooltip("%s", p_Tooltips[i]);
            s_Hovered[i] = ImGui::IsItemHovered();
        }

        ImGui::EndGroup();
        ImGui::PopID();

        Animate(p_Anim, static_cast<float>(p_Selected), s_Hovered[1 - p_Selected]);

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Rounding = m_Em * 0.45f;
        const float s_Inset = m_Em * 0.16f;
        const float s_X = s_Pos.x + s_Half * Ease(p_Anim.m_On);
        s_List->AddRectFilled(s_Pos, ImVec2(s_Pos.x + p_Width, s_Pos.y + s_Height), White(0.07f), s_Rounding);
        const ImVec2 s_Min(s_X + s_Inset, s_Pos.y + s_Inset);
        const ImVec2 s_Max(s_X + s_Half - s_Inset, s_Pos.y + s_Height - s_Inset);
        s_List->AddRectFilled(s_Min, s_Max, Accent(1.f), s_Rounding - s_Inset);
        s_List->AddRect(s_Min, s_Max, White(c_OutlineAlpha), s_Rounding - s_Inset);

        for (int i = 0; i < 2; ++i) {
            const ImVec2 s_Size = ImGui::CalcTextSize(p_Labels[i]);
            DrawTextAt(
                ImVec2(
                    s_Pos.x + s_Half * (static_cast<float>(i) + 0.5f) - s_Size.x * 0.5f, s_Pos.y + (s_Height - s_Size.y) * 0.5f
                ),
                White(i == p_Selected ? 1.f : 0.6f + 0.4f * p_Anim.m_Hover), p_Labels[i]
            );
        }

        return s_Changed;
    }

    // The swatch opens ImGui's picker, which has the number fields.
    bool Painter::Colour(const char* p_Label, float* p_Rgba, bool p_HasAlpha, float p_Width) const {
        const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
        const float s_Height = m_Em * 1.75f;
        const float s_Padding = m_Em * 0.12f;
        const float s_Swatch = m_Em + s_Padding * 2.f;
        constexpr ImGuiColorEditFlags c_Flags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel;

        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(p_Width, s_Height));
        ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + p_Width - s_Swatch, s_Pos.y + (s_Height - s_Swatch) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(s_Padding, s_Padding));
        const bool s_Changed = p_HasAlpha
            ? ImGui::ColorEdit4(p_Label, p_Rgba, c_Flags | ImGuiColorEditFlags_AlphaBar)
            : ImGui::ColorEdit3(p_Label, p_Rgba, c_Flags);
        ImGui::PopStyleVar();
        // The row keeps its height whatever the swatch did to the cursor.
        ImGui::SetCursorScreenPos(ImVec2(s_Pos.x, s_Pos.y + s_Height));
        ImGui::Dummy(ImVec2(0.f, 0.f));
        ImGui::EndGroup();

        DrawTextAt(ImVec2(s_Pos.x, s_Pos.y + (s_Height - m_Em) * 0.5f), White(0.82f), p_Label, LabelEnd(p_Label));

        return s_Changed;
    }

    bool Painter::Button(const char* p_Label, ControlAnim& p_Anim, float p_Width) const {
        const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
        const ImVec2 s_Size(p_Width, m_Em * 1.8f);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, s_Size, ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, ImGui::IsItemActive() ? 1.f : 0.f, ImGui::IsItemHovered());

        const char* s_End = LabelEnd(p_Label);
        const ImVec2 s_Text = ImGui::CalcTextSize(p_Label, s_End);
        ImGui::GetWindowDrawList()->AddRectFilled(
            s_Pos, ImVec2(s_Pos.x + s_Size.x, s_Pos.y + s_Size.y),
            White(0.08f + 0.07f * p_Anim.m_Hover + 0.08f * p_Anim.m_On), m_Em * 0.45f
        );
        DrawTextAt(
            ImVec2(s_Pos.x + (s_Size.x - s_Text.x) * 0.5f, s_Pos.y + (s_Size.y - s_Text.y) * 0.5f),
            White(0.82f + 0.18f * p_Anim.m_Hover), p_Label, s_End
        );

        return s_Pressed;
    }

    void Painter::Note(const char* p_Text, float p_Width) const {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + p_Width);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.5f));
        ImGui::TextUnformatted(p_Text);
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }

    void Painter::KeyRow(const char* p_Key, const char* p_Text) const {
        const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
        const float s_Height = m_Em * 1.45f;
        const float s_KeyWidth = ImGui::CalcTextSize(p_Key).x + m_Em * 0.8f;
        const float s_TextX = s_KeyWidth + m_Em * 0.6f;
        const float s_TextY = s_Pos.y + (s_Height - m_Em) * 0.5f;

        ImGui::Dummy(ImVec2(s_TextX + ImGui::CalcTextSize(p_Text).x, s_Height));
        ImGui::GetWindowDrawList()->AddRectFilled(
            s_Pos, ImVec2(s_Pos.x + s_KeyWidth, s_Pos.y + s_Height), White(0.1f), m_Em * 0.3f
        );
        DrawTextAt(ImVec2(s_Pos.x + m_Em * 0.4f, s_TextY), White(0.85f), p_Key);
        DrawTextAt(ImVec2(s_Pos.x + s_TextX, s_TextY), White(0.55f), p_Text);
    }

    void Painter::BeginCard(const char* p_Title, const ImVec2& p_Min) const {
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        s_List->ChannelsSplit(2);
        s_List->ChannelsSetCurrent(1);
        ImGui::SetCursorScreenPos(ImVec2(p_Min.x + CardPadding(), p_Min.y + CardPadding()));
        ImGui::BeginGroup();

        if (*p_Title) {
            ImGui::PushFont(m_Fonts.m_Bold, 0.f);
            ImGui::TextUnformatted(p_Title);
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.f, m_Em * 0.05f));
        }
    }

    float Painter::EndCard(const ImVec2& p_Min, float p_Width) const {
        ImGui::EndGroup();

        const ImVec2 s_Max(p_Min.x + p_Width, ImGui::GetItemRectMax().y + CardPadding());
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        s_List->ChannelsSetCurrent(0);
        // See-through, so the window opacity shows through the cards too.
        s_List->AddRectFilled(p_Min, s_Max, White(0.04f), m_Em * 0.6f);
        s_List->AddRect(p_Min, s_Max, White(0.05f), m_Em * 0.6f);
        s_List->ChannelsMerge();

        return s_Max.y;
    }
}
