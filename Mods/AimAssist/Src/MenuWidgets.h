#pragma once

#include <imgui.h>

// The menu's own drawn controls. Only imgui.h, so tools/menu-preview compiles the same file. Every control sits on a real
// ImGui item: IDs, active state, keyboard navigation, BeginDisabled and item tooltips work as with the stock widgets.
//
// Two colours carry meaning: the accent is "on", solid white is "selected". Everything else is a shade of white.
namespace Menu {
    // In font sizes, like every other size here.
    constexpr float c_RowHeight = 1.75f;
    constexpr float c_ControlRounding = 0.16f;
    constexpr float c_LabelAlpha = 0.86f; // white

    struct Fonts {
        ImFont* m_Regular = nullptr;
        ImFont* m_Medium = nullptr;
        ImFont* m_Bold = nullptr;
        ImFont* m_Black = nullptr;
    };

    struct Theme {
        ImVec4 m_Accent;
        ImVec4 m_AccentHovered;
    };

    // One control's animation, 0 to 1. Jumps to its target when the control wasn't on screen the frame before.
    struct ControlAnim {
        float m_On = 0.f;
        float m_Hover = 0.f;
        int m_LastFrame = -1;
    };

    // Where a control goes, in pixels: its label at the left, the control itself from m_Control on, a number at the right.
    struct Row {
        ImVec2 m_Pos;
        float m_Width = 0.f;
        float m_Height = 0.f;
        float m_Control = 0.f; // from m_Pos.x
        float m_Value = 0.f; // width kept free for the number
        float m_LabelAlpha = c_LabelAlpha;

        float ControlX() const { return m_Pos.x + m_Control; }
        float ControlWidth() const { return m_Width - m_Control - m_Value; }
    };

    // What every control needs, set up once per frame.
    struct Painter {
        Fonts m_Fonts;
        Theme m_Theme;
        float m_Em = 0.f; // the font size in pixels; every size is a multiple of it
        float m_Step = 0.f; // seconds since the last frame, limited

        // p_Alpha multiplies the colour's own. Goes through GetColorU32, so fades and BeginDisabled apply.
        static ImU32 White(float p_Alpha);
        // Text that a white block slides under: white at p_Alpha without it, near-black when fully covered.
        static ImU32 TextOnBlock(float p_Covered, float p_Alpha);

        void Animate(ControlAnim& p_Anim, float p_Target, bool p_Hovered) const;

        // Each returns whether the user changed the value (or pressed it) this frame. Labels are ImGui labels ("Range##x").
        // The label is drawn in the current font.
        bool Toggle(const Row& p_Row, const char* p_Label, bool& p_Value, ControlAnim& p_Anim) const;
        bool Slider(
            const Row& p_Row, const char* p_Label, float& p_Value, float p_Min, float p_Max, const char* p_Format,
            ControlAnim& p_Anim
        ) const;
        bool Slider(
            const Row& p_Row, const char* p_Label, int& p_Value, int p_Min, int p_Max, const char* p_Format, ControlAnim& p_Anim
        ) const;
        bool Segmented(
            const Row& p_Row, const char* p_Label, const char* const (&p_Options)[2], const char* const (&p_Tooltips)[2],
            int& p_Selected, ControlAnim& p_Anim
        ) const;
        bool Colour(const Row& p_Row, const char* p_Label, float* p_Rgba, bool p_HasAlpha) const;
        bool Button(const ImVec2& p_Pos, const char* p_Label, ControlAnim& p_Anim) const;

        void Key(const ImVec2& p_Pos, const char* p_Key) const;
        // Text centred on one row's height.
        void Label(const ImVec2& p_Pos, float p_RowHeight, ImU32 p_Color, const char* p_Text) const;
        // Wrapped text; returns its height.
        float Note(const ImVec2& p_Pos, float p_Width, ImU32 p_Color, const char* p_Text) const;

    private:
        template<typename T>
        bool SliderOf(
            const Row& p_Row, const char* p_Label, T& p_Value, T p_Min, T p_Max, const char* p_Format, ControlAnim& p_Anim
        ) const;
    };

    // Smooth start and end for a 0 to 1 progress.
    float Ease(float p_Progress);
    float Approach(float p_Value, float p_Target, float p_Step);
}
