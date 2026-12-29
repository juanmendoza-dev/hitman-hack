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

        // Shades of white.
        constexpr float c_ValueAlpha = 0.72f;
        constexpr float c_ControlAlpha = 0.14f;

        // In font sizes.
        constexpr float c_SwitchWidth = 2.15f;
        constexpr float c_SwitchHeight = 1.15f;
        constexpr float c_KnobSize = 0.78f; // of a slider
        constexpr float c_TickSize = 1.1f; // plain rows from here on
        constexpr float c_PlainRounding = 0.18f;
        constexpr float c_MarkWidth = 0.24f; // of a slider
        constexpr float c_MarkHeight = 0.36f;
        constexpr float c_PlainSegments = 9.4f; // width of a choice of two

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

        // Colours what was drawn since p_First from top to bottom. ImGui fills shapes with triangles, which blend it.
        void ShadeDown(int p_First, float p_Top, float p_Bottom, const ImVec4& p_From, const ImVec4& p_To) {
            ImVector<ImDrawVert>& s_Vertices = ImGui::GetWindowDrawList()->VtxBuffer;

            for (int i = p_First; i < s_Vertices.Size; ++i) {
                ImDrawVert& v = s_Vertices[i];

                // The outer edge of an outline is see-through already and stays so.
                if ((v.col & IM_COL32_A_MASK) != 0) {
                    const float s_Down = std::clamp((v.pos.y - p_Top) / std::max(p_Bottom - p_Top, 1.f), 0.f, 1.f);
                    v.col = ImGui::GetColorU32(Mix(p_From, p_To, s_Down));
                }
            }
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

    void Painter::Label(const ImVec2& p_Pos, float p_RowHeight, ImU32 p_Color, const char* p_Text) const {
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(std::floor(p_Pos.x), std::floor(p_Pos.y + (p_RowHeight - ImGui::GetFontSize()) * 0.5f)), p_Color, p_Text,
            LabelEnd(p_Text)
        );
    }

    void Painter::Glass(const ImVec2& p_Min, const ImVec2& p_Max, float p_Rounding, float p_Opacity) const {
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const ImU32 s_Solid = IM_COL32_WHITE;
        int s_First = s_List->VtxBuffer.Size;
        s_List->AddRectFilled(p_Min, p_Max, s_Solid, p_Rounding);
        ShadeDown(
            s_First, p_Min.y, p_Max.y, ImVec4(0.100f, 0.106f, 0.122f, p_Opacity), ImVec4(0.040f, 0.043f, 0.052f, p_Opacity)
        );

        // The streak: two strips that fade out to both sides.
        const float s_Slant = (p_Max.y - p_Min.y) * 0.55f;
        const float s_Half = m_Em * 5.f;
        const float s_Middle = p_Min.x + (p_Max.x - p_Min.x) * 0.62f;
        const ImVec2 s_Uv = ImGui::GetFontTexUvWhitePixel();
        s_List->PushClipRect(p_Min, p_Max, true);
        s_List->PrimReserve(12, 6);
        const auto s_Vertex = static_cast<ImDrawIdx>(s_List->_VtxCurrentIdx);

        for (int i = 0; i < 3; ++i) {
            const float s_X = s_Middle + s_Half * static_cast<float>(i - 1);
            const ImU32 s_Color = White(i == 1 ? 0.045f : 0.f);
            s_List->PrimWriteVtx(ImVec2(s_X + s_Slant * 0.5f, p_Min.y + 1.f), s_Uv, s_Color);
            s_List->PrimWriteVtx(ImVec2(s_X - s_Slant * 0.5f, p_Max.y - 1.f), s_Uv, s_Color);
        }

        for (const int i : { 0, 1, 2, 2, 1, 3, 2, 3, 4, 4, 3, 5 }) {
            s_List->PrimWriteIdx(static_cast<ImDrawIdx>(s_Vertex + i));
        }

        s_List->PopClipRect();

        s_First = s_List->VtxBuffer.Size;
        s_List->AddRect(p_Min, p_Max, s_Solid, p_Rounding);
        ShadeDown(s_First, p_Min.y, p_Max.y, ImVec4(1.f, 1.f, 1.f, 0.24f), ImVec4(1.f, 1.f, 1.f, 0.07f));
    }

    void Painter::RowPane(const Row& p_Row, float p_Hover) const {
        if (!p_Row.m_Pane) {
            return;
        }

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const ImVec2 s_Max(p_Row.m_Pos.x + p_Row.m_Width, p_Row.m_Pos.y + p_Row.m_Height);
        const float s_Rounding = m_Em * c_RowRounding;
        s_List->AddRectFilled(p_Row.m_Pos, s_Max, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.34f)), s_Rounding);

        if (p_Hover > 0.f) {
            s_List->AddRectFilled(p_Row.m_Pos, s_Max, White(0.05f * p_Hover), s_Rounding);
        }

        s_List->AddRect(p_Row.m_Pos, s_Max, White(0.07f + 0.08f * p_Hover), s_Rounding);
    }

    // The whole row is the item, so it can be pressed anywhere.
    bool Painter::Toggle(const Row& p_Row, const char* p_Label, bool& p_Value, ControlAnim& p_Anim) const {
        const float s_Start = p_Row.m_Pos.x + p_Row.m_Indent;
        ImGui::SetCursorScreenPos(ImVec2(s_Start, p_Row.m_Pos.y));
        const bool s_Pressed = ImGui::InvisibleButton(
            p_Label, ImVec2(p_Row.m_Pos.x + p_Row.m_Width - s_Start, p_Row.m_Height), ImGuiButtonFlags_EnableNav
        );

        if (s_Pressed) {
            p_Value = !p_Value;
        }

        Animate(p_Anim, p_Value ? 1.f : 0.f, ImGui::IsItemHovered());
        RowPane(p_Row, p_Anim.m_Hover);

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_On = Ease(p_Anim.m_On);

        if (p_Row.Plain()) {
            const float s_Box = std::round(m_Em * c_TickSize);
            const ImVec2 s_Corner(std::floor(s_Start), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Box) * 0.5f));
            const ImVec2 s_End(s_Corner.x + s_Box, s_Corner.y + s_Box);
            const auto s_At = [&](float x, float y) { return ImVec2(s_Corner.x + s_Box * x, s_Corner.y + s_Box * y); };
            const ImVec2 s_Tick[] = { s_At(0.24f, 0.52f), s_At(0.43f, 0.70f), s_At(0.77f, 0.31f) };
            s_List->AddRectFilled(s_Corner, s_End, Accent(s_On), m_Em * c_PlainRounding);
            s_List->AddRect(
                s_Corner, s_End, White(std::lerp(0.45f + 0.35f * p_Anim.m_Hover, 0.25f, s_On)), m_Em * c_PlainRounding
            );
            s_List->AddPolyline(s_Tick, 3, White(s_On), 0, std::max(1.5f, m_Em * 0.13f));
            Label(
                ImVec2(p_Row.LabelX(), p_Row.m_Pos.y), p_Row.m_Height,
                White(std::lerp(c_LabelAlpha, 1.f, std::max(p_Anim.m_Hover, s_On))), p_Label
            );

            return s_Pressed;
        }

        const ImVec2 s_Size(std::round(m_Em * c_SwitchWidth), std::round(m_Em * c_SwitchHeight));
        const ImVec2 s_Min(
            std::floor(p_Row.Right() - s_Size.x), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Size.y) * 0.5f)
        );
        const ImVec2 s_Max(s_Min.x + s_Size.x, s_Min.y + s_Size.y);
        const float s_Rounding = s_Size.y * 0.5f;

        // A soft glow around a switch that is on.
        for (int i = 3; i > 0 && s_On > 0.f; --i) {
            const float s_Grow = m_Em * 0.13f * static_cast<float>(i);
            s_List->AddRectFilled(
                ImVec2(s_Min.x - s_Grow, s_Min.y - s_Grow), ImVec2(s_Max.x + s_Grow, s_Max.y + s_Grow), Accent(0.07f * s_On),
                s_Rounding + s_Grow
            );
        }

        const ImVec4 s_Off(1.f, 1.f, 1.f, c_ControlAlpha + 0.08f * p_Anim.m_Hover);
        const ImVec4 s_Accent = Mix(m_Theme.m_Accent, m_Theme.m_AccentHovered, p_Anim.m_Hover);
        s_List->AddRectFilled(s_Min, s_Max, ImGui::GetColorU32(Mix(s_Off, s_Accent, s_On)), s_Rounding);
        // A very dark accent still stands out from the window.
        s_List->AddRect(s_Min, s_Max, White(0.16f), s_Rounding);

        const float s_Radius = s_Rounding - std::max(1.5f, m_Em * 0.16f);
        const float s_KnobX = std::lerp(s_Min.x + s_Rounding, s_Max.x - s_Rounding, s_On);
        s_List->AddCircleFilled(ImVec2(s_KnobX, s_Min.y + s_Rounding), s_Radius, White(0.62f + 0.38f * s_On));

        Label(
            ImVec2(p_Row.LabelX(), p_Row.m_Pos.y), p_Row.m_Height,
            White(std::lerp(c_LabelAlpha, 1.f, std::max(p_Anim.m_Hover, s_On))), p_Label
        );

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
        const float s_HandleWidth = std::round(m_Em * (p_Row.Plain() ? c_MarkWidth : c_KnobSize));
        const float s_FramePadding = p_Row.Plain() ? (p_Row.m_Height - m_Em) * 0.5f : m_Em * 0.25f;
        constexpr ImVec4 c_Hidden(0.f, 0.f, 0.f, 0.f);

        // Before the item: the text box is drawn by ImGui.
        RowPane(p_Row, p_Anim.m_Hover);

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

        // The text box covers a plain row.
        if (s_WasTyping && p_Row.Plain()) {
            return s_Changed;
        }

        const float s_TextHeight = p_Row.m_Height - (p_Row.Plain() ? m_Em * 0.12f : 0.f);
        Label(
            ImVec2(p_Row.LabelX(), p_Row.m_Pos.y), s_TextHeight, White(std::lerp(c_LabelAlpha, 1.f, p_Anim.m_Hover)), p_Label
        );

        if (s_WasTyping) {
            return s_Changed;
        }

        char s_Text[32];
        snprintf(s_Text, sizeof(s_Text), p_Format, p_Value);
        Label(
            ImVec2(p_Row.Right() - ImGui::CalcTextSize(s_Text).x, p_Row.m_Pos.y), s_TextHeight,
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
        const float s_KnobX = s_First + s_Usable * s_Progress;

        if (p_Row.Plain()) {
            ImDrawList* s_Lines = ImGui::GetWindowDrawList();
            const float s_Line = std::max(1.f, std::round(m_Em * 0.1f));
            const float s_Bottom = std::floor(p_Row.m_Pos.y + p_Row.m_Height);
            const float s_Mark = std::round(s_KnobX - s_HandleWidth * 0.5f);
            s_Lines->AddRectFilled(ImVec2(s_Min.x, s_Bottom - s_Line), ImVec2(s_Max.x, s_Bottom), White(0.16f));
            s_Lines->AddRectFilled(
                ImVec2(s_Min.x, s_Bottom - s_Line), ImVec2(s_Mark, s_Bottom), White(0.5f + 0.35f * p_Anim.m_Hover)
            );
            s_Lines->AddRectFilled(
                ImVec2(s_Mark, s_Bottom - std::round(m_Em * (c_MarkHeight + 0.12f * p_Anim.m_Hover))),
                ImVec2(s_Mark + s_HandleWidth, s_Bottom),
                ImGui::GetColorU32(Mix(m_Theme.m_Accent, m_Theme.m_AccentHovered, p_Anim.m_Hover))
            );

            return s_Changed;
        }

        const float s_Thickness = std::max(2.f, std::round(m_Em * 0.17f));
        const float s_Top = std::round((s_Min.y + s_Max.y - s_Thickness) * 0.5f);
        const float s_Middle = s_Top + s_Thickness * 0.5f;
        const float s_MarkHalf = std::round(m_Em * 0.24f);
        const float s_Rounding = s_Thickness * 0.5f;

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        s_List->AddRectFilled(
            ImVec2(s_Min.x, s_Top), ImVec2(s_Max.x, s_Top + s_Thickness), White(c_ControlAlpha), s_Rounding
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
            ImVec2(s_Min.x, s_Top), ImVec2(s_KnobX, s_Top + s_Thickness),
            ImGui::GetColorU32(Mix(m_Theme.m_Accent, m_Theme.m_AccentHovered, p_Anim.m_Hover)), s_Rounding
        );
        const ImVec2 s_Knob(s_KnobX, s_Middle);
        s_List->AddCircleFilled(s_Knob, s_HandleWidth * (0.5f + 0.32f * p_Anim.m_Hover), White(0.13f * p_Anim.m_Hover));
        s_List->AddCircleFilled(s_Knob, s_HandleWidth * 0.5f, White(0.95f));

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
        const float s_Left = p_Row.Plain() ? p_Row.Right() - m_Em * c_PlainSegments : p_Row.ControlX();
        const float s_Half = std::floor((p_Row.Right() - s_Left) * 0.5f);
        const ImVec2 s_Pos(std::floor(s_Left), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Height) * 0.5f));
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
        RowPane(p_Row, 0.f);

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Rounding = p_Row.Plain() ? m_Em * c_PlainRounding : s_Height * 0.5f;
        const float s_Position = Ease(p_Anim.m_On);
        const float s_X = std::round(s_Pos.x + s_Half * s_Position);
        s_List->AddRectFilled(s_Pos, ImVec2(s_Pos.x + s_Half * 2.f, s_Pos.y + s_Height), White(0.09f), s_Rounding);
        s_List->AddRectFilled(ImVec2(s_X, s_Pos.y), ImVec2(s_X + s_Half, s_Pos.y + s_Height), Accent(1.f), s_Rounding);
        s_List->AddRect(ImVec2(s_X, s_Pos.y), ImVec2(s_X + s_Half, s_Pos.y + s_Height), White(0.16f), s_Rounding);

        for (int i = 0; i < 2; ++i) {
            const float s_Covered = 1.f - std::fabs(s_Position - static_cast<float>(i));
            const float s_Center = s_Pos.x + s_Half * (static_cast<float>(i) + 0.5f);
            Label(
                ImVec2(s_Center - ImGui::CalcTextSize(p_Options[i]).x * 0.5f, s_Pos.y), s_Height,
                White(std::lerp(c_ValueAlpha, 1.f, std::max(s_Covered, p_Anim.m_Hover))), p_Options[i]
            );
        }

        Label(ImVec2(p_Row.LabelX(), p_Row.m_Pos.y), p_Row.m_Height, White(c_LabelAlpha), p_Label);

        return s_Changed;
    }

    // The swatch opens ImGui's picker, which has the number fields.
    bool Painter::Colour(const Row& p_Row, const char* p_Label, float* p_Rgba, bool p_HasAlpha) const {
        const float s_Padding = m_Em * 0.09f;
        const float s_Swatch = m_Em + s_Padding * 2.f;
        const ImVec2 s_Pos(
            std::floor(p_Row.Plain() ? p_Row.Left() + p_Row.m_Indent : p_Row.Right() - s_Swatch),
            std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Swatch) * 0.5f)
        );
        constexpr ImGuiColorEditFlags c_Flags = ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel;

        RowPane(p_Row, 0.f);
        ImGui::SetCursorScreenPos(p_Row.m_Pos);
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(p_Row.m_Width, p_Row.m_Height));
        ImGui::SetCursorScreenPos(s_Pos);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(s_Padding, s_Padding));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, m_Em * (p_Row.Plain() ? c_PlainRounding : 0.3f));
        const bool s_Changed = p_HasAlpha
            ? ImGui::ColorEdit4(p_Label, p_Rgba, c_Flags | ImGuiColorEditFlags_AlphaBar)
            : ImGui::ColorEdit3(p_Label, p_Rgba, c_Flags);
        ImGui::PopStyleVar(2);
        ImGui::EndGroup();

        // A ring around it, so a colour close to the glass still shows.
        const float s_Gap = p_Row.Plain() ? 0.f : std::round(m_Em * 0.14f);
        ImGui::GetWindowDrawList()->AddRect(
            ImVec2(s_Pos.x - s_Gap, s_Pos.y - s_Gap), ImVec2(s_Pos.x + s_Swatch + s_Gap, s_Pos.y + s_Swatch + s_Gap),
            White(p_Row.Plain() ? 0.45f : 0.32f), m_Em * (p_Row.Plain() ? c_PlainRounding : 0.36f)
        );
        Label(ImVec2(p_Row.LabelX(), p_Row.m_Pos.y), p_Row.m_Height, White(c_LabelAlpha), p_Label);

        return s_Changed;
    }

    bool Painter::Button(const Row& p_Row, float p_Right, const char* p_Label, ControlAnim& p_Anim) const {
        const float s_Padding = m_Em * 0.8f;
        const ImVec2 s_Size(
            std::round(ImGui::CalcTextSize(p_Label, LabelEnd(p_Label)).x + s_Padding * 2.f), std::round(m_Em * 1.5f)
        );
        const ImVec2 s_Pos(std::floor(p_Right - s_Size.x), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Size.y) * 0.5f));

        ImGui::SetCursorScreenPos(s_Pos);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, s_Size, ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, ImGui::IsItemActive() ? 1.f : 0.f, ImGui::IsItemHovered());

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const ImVec2 s_Max(s_Pos.x + s_Size.x, s_Pos.y + s_Size.y);
        const float s_Rounding = p_Row.Plain() ? m_Em * c_PlainRounding : s_Size.y * 0.5f;
        s_List->AddRectFilled(s_Pos, s_Max, White(0.09f + 0.08f * p_Anim.m_Hover + 0.1f * p_Anim.m_On), s_Rounding);
        s_List->AddRect(s_Pos, s_Max, White(0.14f + 0.1f * p_Anim.m_Hover), s_Rounding);
        Label(
            ImVec2(s_Pos.x + s_Padding, s_Pos.y), s_Size.y, White(c_LabelAlpha + (1.f - c_LabelAlpha) * p_Anim.m_Hover), p_Label
        );

        return s_Pressed;
    }

    bool Painter::IconButton(
        const ImVec2& p_Pos, float p_Size, const char* p_Id, const char* p_Icon, bool p_On, ControlAnim& p_Anim
    ) const {
        ImGui::SetCursorScreenPos(p_Pos);
        const bool s_Pressed = ImGui::InvisibleButton(p_Id, ImVec2(p_Size, p_Size), ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, p_On ? 1.f : 0.f, ImGui::IsItemHovered());

        const float s_IconSize = ImGui::CalcTextSize(p_Icon).x;
        ImGui::GetWindowDrawList()->AddRectFilled(
            p_Pos, ImVec2(p_Pos.x + p_Size, p_Pos.y + p_Size), White(0.1f * std::max(p_Anim.m_Hover, p_Anim.m_On)), p_Size * 0.3f
        );
        Label(
            ImVec2(p_Pos.x + (p_Size - s_IconSize) * 0.5f, p_Pos.y), p_Size,
            White(std::lerp(0.55f, 1.f, std::max(p_Anim.m_Hover, p_Anim.m_On))), p_Icon
        );

        return s_Pressed;
    }

    bool Painter::Pill(
        const ImVec2& p_Pos, float p_Height, const char* p_Label, bool p_Selected, ControlAnim& p_Anim, float& p_Width
    ) const {
        const float s_Padding = m_Em * 1.05f;
        p_Width = std::round(ImGui::CalcTextSize(p_Label, LabelEnd(p_Label)).x + s_Padding * 2.f);
        ImGui::SetCursorScreenPos(p_Pos);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, ImVec2(p_Width, p_Height), ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, p_Selected ? 1.f : 0.f, ImGui::IsItemHovered());

        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const ImVec2 s_Max(p_Pos.x + p_Width, p_Pos.y + p_Height);
        const float s_On = Ease(p_Anim.m_On);
        s_List->AddRectFilled(p_Pos, s_Max, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.36f)), p_Height * 0.5f);
        s_List->AddRectFilled(p_Pos, s_Max, White(0.06f * p_Anim.m_Hover), p_Height * 0.5f);
        s_List->AddRectFilled(p_Pos, s_Max, Accent(s_On), p_Height * 0.5f);
        s_List->AddRect(p_Pos, s_Max, White(0.1f + 0.1f * std::max(s_On, p_Anim.m_Hover)), p_Height * 0.5f);
        Label(
            ImVec2(p_Pos.x + s_Padding, p_Pos.y), p_Height, White(std::lerp(0.75f, 1.f, std::max(s_On, p_Anim.m_Hover))), p_Label
        );

        return s_Pressed;
    }

    bool Painter::TextTab(
        const ImVec2& p_Pos, float p_Height, const char* p_Label, bool p_Selected, ControlAnim& p_Anim, float& p_Width
    ) const {
        p_Width = std::round(ImGui::CalcTextSize(p_Label, LabelEnd(p_Label)).x);
        ImGui::SetCursorScreenPos(p_Pos);
        const bool s_Pressed = ImGui::InvisibleButton(p_Label, ImVec2(p_Width, p_Height), ImGuiButtonFlags_EnableNav);
        Animate(p_Anim, p_Selected ? 1.f : 0.f, ImGui::IsItemHovered());

        const float s_On = Ease(p_Anim.m_On);
        const float s_LineY = std::round(p_Pos.y + (p_Height + m_Em) * 0.5f + m_Em * 0.18f);
        Label(p_Pos, p_Height, White(std::lerp(0.62f, 1.f, std::max(s_On, p_Anim.m_Hover))), p_Label);
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(p_Pos.x, s_LineY), ImVec2(p_Pos.x + p_Width, s_LineY + std::max(2.f, std::round(m_Em * 0.12f))), Accent(s_On)
        );

        return s_Pressed;
    }

    void Painter::Key(const Row& p_Row, float p_Right, const char* p_Key) const {
        const float s_Padding = m_Em * 0.55f;
        const float s_Height = std::round(m_Em * 1.35f);
        const float s_Width = std::round(ImGui::CalcTextSize(p_Key).x + s_Padding * 2.f);
        const ImVec2 s_Min(std::floor(p_Right - s_Width), std::floor(p_Row.m_Pos.y + (p_Row.m_Height - s_Height) * 0.5f));
        const ImVec2 s_Max(s_Min.x + s_Width, s_Min.y + s_Height);

        ImGui::GetWindowDrawList()->AddRectFilled(s_Min, s_Max, White(0.08f), m_Em * 0.35f);
        ImGui::GetWindowDrawList()->AddRect(s_Min, s_Max, White(0.28f), m_Em * 0.35f);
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
