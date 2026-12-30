#pragma once

#include <imgui.h>

#include "Menu.h"
#include "MenuMinShapes.h"

// The controls of the minimal menu design. One shape for all of them: a round knob or pill lying in a longer pill. The
// accent has one meaning, "this is on". What a control does, its colours and what is wrong with it open beside the window,
// so nothing covers the controls and no row ever moves.
//
// Every control sits on a real ImGui item, as in the menu in the game (MenuWidgets.h): IDs, active state, keyboard, typing
// and BeginDisabled work as with the stock widgets.
namespace MenuMin {
    enum class Look : int { Dark, Light };

    struct Palette {
        ImVec4 m_Window;
        ImVec4 m_Popup; // what opens beside the window
        ImVec4 m_Track; // the pill something lies in
        ImVec4 m_Thumb; // the chosen one of two
        ImVec4 m_Ink; // text
        ImVec4 m_Quiet; // values, the pages that aren't open
        ImVec4 m_Idle; // the knob of a switch that is off
        ImVec4 m_Fill; // of a slider, up to its knob
        ImVec4 m_SliderKnob;
        ImVec4 m_Knob; // on the accent
        ImVec4 m_Warning;
        float m_AccentLightness; // OKLab
        float m_AccentStrength; // the most colourful it gets, OKLab chroma
        float m_Shadow;
    };

    const Palette& PaletteOf(Look p_Look);

    // The picked accent's hue at a lightness and strength that is easy on the eyes. Any pick stays visible.
    ImVec4 SoftAccent(const float* p_Rgb, const Palette& p_Palette);

    float Ease(float p_Progress); // smooth start and end for a 0 to 1 progress
    float Approach(float p_Value, float p_Target, float p_Step);

    // A size that slides to its new value instead of jumping.
    struct Glide {
        float m_From = 0.f;
        float m_To = 0.f;
        float m_Progress = 1.f;

        float Value() const { return m_From + (m_To - m_From) * Ease(m_Progress); }
        void Jump(float p_Target);
        void Move(float p_Target, float p_Step); // p_Step: of the progress
    };

    // One line of the menu, in pixels: a label at the left, the control right of it.
    struct Row {
        Area m_Area;
        float m_ControlX = 0.f;
        float m_ValueWidth = 0.f; // right of a slider
    };

    class Painter {
    public:
        Painter(
            const Menu::Fonts& p_Fonts, const Palette& p_Palette, const ImVec4& p_Accent, const Area& p_Window, float p_Step, bool p_Still
        ) :
            m_Fonts(p_Fonts), m_Palette(p_Palette), m_Accent(p_Accent), m_Window(p_Window), m_Em(ImGui::GetFontSize()), m_Step(p_Step),
            m_Still(p_Still) {}

        const Menu::Fonts& m_Fonts;
        const Palette& m_Palette;
        const ImVec4 m_Accent;
        const Area m_Window;
        const float m_Em; // the font size in pixels; every size is a multiple of it
        const float m_Step; // seconds since the last frame, limited
        const bool m_Still; // the user asked Windows for no animations

        // Greys the controls drawn while it lives. Solid colours instead of ImGui's see-through ones, which let a slider's
        // track show through its knob.
        class Greyed {
        public:
            Greyed(Painter& p_Painter, bool p_Greyed) : m_Painter(p_Painter), m_Before(p_Painter.m_Greyed) {
                m_Painter.m_Greyed |= p_Greyed;
                ImGui::BeginDisabled(p_Greyed);
            }

            ~Greyed() {
                ImGui::EndDisabled();
                m_Painter.m_Greyed = m_Before;
            }

            Greyed(const Greyed&) = delete;
            Greyed& operator=(const Greyed&) = delete;

        private:
            Painter& m_Painter;
            const bool m_Before;
        };

        void Animate(Menu::ControlAnim& p_Anim, float p_Target, bool p_Hovered) const;

        // Each returns whether the user changed the value (or pressed it) this frame. Labels are ImGui labels ("Range##x").
        // p_Problem marks the row when it isn't empty; the menu shows its text. p_Scale: a page's own switch is larger.
        bool Switch(
            const Row& p_Row, const char* p_Label, bool& p_Value, Menu::ControlAnim& p_Anim, const char* p_Help,
            const char* p_Problem = "", float p_Scale = 1.f
        );
        bool Slider(
            const Row& p_Row, const char* p_Label, Menu::Ranged<float>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
            const char* p_Help, const char* p_Problem = ""
        );
        bool Slider(
            const Row& p_Row, const char* p_Label, Menu::Ranged<int>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
            const char* p_Help, const char* p_Problem = ""
        );
        bool Choice(
            const Row& p_Row, const char* p_Label, const char* const (&p_Options)[2], const char* const (&p_Helps)[2],
            int& p_Selected, Menu::ControlAnim& p_Anim, const char* p_Problem = ""
        );
        // p_Hsv belongs to the open picker: black and grey have no hue of their own to come back to. p_Shown: what the round
        // sample shows.
        bool Colour(
            const Row& p_Row, const char* p_Label, float* p_Rgba, bool p_HasAlpha, const ImVec4& p_Shown, float (&p_Hsv)[3],
            Menu::ControlAnim& p_Anim, const char* p_Help
        );
        // The whole row is the button, with a round icon at its right end.
        bool ActionRow(const Row& p_Row, const char* p_Label, const char* p_Icon, Menu::ControlAnim& p_Anim, const char* p_Help);
        bool RoundButton(const Area& p_Area, const char* p_Label, const char* p_Icon, Menu::ControlAnim& p_Anim, const char* p_Help);

        // A rounded card beside the window. p_Y: its middle, or its top. Draw into it until EndCard, if it returned true.
        bool BeginCard(float p_Y, bool p_IsTop = false);
        void EndCard();

        // What the last item does, in a card. Not while it is being dragged.
        void Explain(float p_Y, const char* p_Help);

        // The surface of the ImGui window being drawn: soft shadow and rounded fill. A card's shadow is smaller, so it doesn't
        // darken the window next to it.
        void Surface(const Area& p_Area, float p_Radius, const ImVec4& p_Colour, bool p_IsCard = true) const;

        // Goes through GetColorU32, so fades apply, and through Greyed.
        ImU32 Paint(const ImVec4& p_Colour) const;
        // One line of text, centred on p_Height.
        void Text(
            const ImVec2& p_Pos, float p_Height, const ImVec4& p_Colour, const char* p_Text, ImFont* p_Font = nullptr, float p_Scale = 1.f
        ) const;
        float TextWidth(const char* p_Text, ImFont* p_Font = nullptr, float p_Scale = 1.f) const;
        // Wrapped, at the ImGui cursor.
        void Paragraph(const char* p_Text, const ImVec4& p_Colour, float p_Width, float p_Scale = 1.f) const;
        void FocusRing(const Area& p_Area) const; // around it, while the last item has the keyboard

    private:
        template<typename T>
        bool SliderOf(
            const Row& p_Row, const char* p_Label, Menu::Ranged<T>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
            const char* p_Help, const char* p_Problem
        );
        void Label(const Row& p_Row, const char* p_Label, const char* p_Problem, ImFont* p_Font = nullptr, float p_Scale = 1.f) const;
        void Icon(const ImVec2& p_Center, const char* p_Icon, const ImVec4& p_Colour, float p_Scale = 1.f) const;
        bool Picker(float* p_Rgba, bool p_HasAlpha, float (&p_Hsv)[3]);
        bool ColourPill(const char* p_Label, const Area& p_Area, float& p_Value) const;
        float Pixels(float p_Ems) const;

        bool m_Greyed = false;
    };
}
