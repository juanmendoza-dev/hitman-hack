#pragma once

#include <imgui.h>

// The menu's own drawn controls. Only imgui.h, so tools/menu-preview compiles the same file. Every control sits on a real
// ImGui item: IDs, active state, keyboard navigation, BeginDisabled and item tooltips work as with the stock widgets.
//
// The accent marks what is on or set: switches, slider fills, the open page. Everything else is a shade of white on glass.
namespace Menu {
    // In font sizes, like every other size here.
    constexpr float c_RowHeight = 2.1f;
    constexpr float c_RowRounding = 0.5f;
    constexpr float c_RowPadding = 0.8f; // left and right, inside a row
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
        float m_Padding = 0.f; // left and right
        float m_Control = 0.f; // from the label's left edge
        float m_Value = 0.f; // width kept free for the number
        bool m_Pane = true; // a rounded dark strip behind it
        float m_Indent = 0.f; // of the label, for a button in front of it

        // Plain rows, when above 0: nothing around the row, the tick or colour in a slot this wide in front of the label,
        // and a slider as a line under its text.
        float m_Slot = 0.f;

        bool Plain() const { return m_Slot > 0.f; }
        float LabelX() const { return Left() + m_Indent + m_Slot; }
        float Left() const { return m_Pos.x + m_Padding; }
        float Right() const { return m_Pos.x + m_Width - m_Padding; }
        float ControlX() const { return Left() + m_Control; }
        float ControlWidth() const { return Right() - m_Value - ControlX(); }
    };

    // What every control needs, set up once per frame.
    struct Painter {
        Fonts m_Fonts;
        Theme m_Theme;
        float m_Em = 0.f; // the font size in pixels; every size is a multiple of it
        float m_Step = 0.f; // seconds since the last frame, limited

        // p_Alpha multiplies the colour's own. Goes through GetColorU32, so fades and BeginDisabled apply.
        static ImU32 White(float p_Alpha);
        ImU32 Accent(float p_Alpha) const;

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
        // p_Right is the button's right edge.
        bool Button(const Row& p_Row, float p_Right, const char* p_Label, ControlAnim& p_Anim) const;
        // One icon, p_Size square. p_On: drawn as selected.
        bool IconButton(const ImVec2& p_Pos, float p_Size, const char* p_Id, const char* p_Icon, bool p_On, ControlAnim& p_Anim) const;
        // A rounded tab as wide as its text; p_Width gets that width.
        bool Pill(
            const ImVec2& p_Pos, float p_Height, const char* p_Label, bool p_Selected, ControlAnim& p_Anim, float& p_Width
        ) const;

        // A page's name as plain text, underlined when open; p_Width gets its width.
        bool TextTab(
            const ImVec2& p_Pos, float p_Height, const char* p_Label, bool p_Selected, ControlAnim& p_Anim, float& p_Width
        ) const;

        // Faked glass: a see-through dark gradient, a soft streak of light and a thin bright edge. Nothing is blurred.
        void Glass(const ImVec2& p_Min, const ImVec2& p_Max, float p_Rounding, float p_Opacity) const;
        void RowPane(const Row& p_Row, float p_Hover) const;
        // Its right edge is at p_Right.
        void Key(const Row& p_Row, float p_Right, const char* p_Key) const;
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
