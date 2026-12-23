#pragma once

#include <imgui.h>

// The menu's own drawn controls. Only imgui.h, so tools/menu-preview compiles the same file. Every control sits on a real
// ImGui item: IDs, active state, keyboard navigation, BeginDisabled and item tooltips work as with the stock widgets.
namespace Menu {
    // Around everything filled with the accent, so a very dark accent still stands out from the window.
    constexpr float c_OutlineAlpha = 0.16f;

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
        bool Toggle(const char* p_Label, bool& p_Value, ControlAnim& p_Anim, float p_Width) const;
        bool Slider(
            const char* p_Label, float& p_Value, float p_Min, float p_Max, const char* p_Format, ControlAnim& p_Anim,
            float p_Width
        ) const;
        bool Slider(
            const char* p_Label, int& p_Value, int p_Min, int p_Max, const char* p_Format, ControlAnim& p_Anim, float p_Width
        ) const;
        bool Segmented(
            const char* p_Id, const char* const (&p_Labels)[2], const char* const (&p_Tooltips)[2], int& p_Selected,
            ControlAnim& p_Anim, float p_Width
        ) const;
        bool Colour(const char* p_Label, float* p_Rgba, bool p_HasAlpha, float p_Width) const;
        bool Button(const char* p_Label, ControlAnim& p_Anim, float p_Width) const;

        void Note(const char* p_Text, float p_Width) const;
        void KeyRow(const char* p_Key, const char* p_Text) const;

        // The card's background goes under what is drawn between the two calls. EndCard returns the card's bottom.
        void BeginCard(const char* p_Title, const ImVec2& p_Min) const;
        float EndCard(const ImVec2& p_Min, float p_Width) const;

        float CardPadding() const { return m_Em * 0.85f; }

    private:
        template<typename T>
        bool SliderOf(
            const char* p_Label, T& p_Value, T p_Min, T p_Max, const char* p_Format, ControlAnim& p_Anim, float p_Width
        ) const;
    };

    // Smooth start and end for a 0 to 1 progress.
    float Ease(float p_Progress);
    float Approach(float p_Value, float p_Target, float p_Step);
}
