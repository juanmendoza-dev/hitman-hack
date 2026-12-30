#pragma once

#include <imgui.h>

#include "Menu.h"

// The controls of the second menu design. One idea for all of them: a control is a flat bar, and what is set fills it. A
// slider fills up to its value, a switch that is on is filled whole, a colour's bar is filled with the colour. Bars with an
// outline are pressed, bars without one are dragged.
//
// Every control sits on a real ImGui item, as in the first design (MenuWidgets.h): IDs, active state, keyboard, typing and
// BeginDisabled work as with the stock widgets.
namespace MenuAlt {
    // Shades. The accent isn't here: it only marks a main switch that is on, and what that does in the lane.
    namespace Shade {
        constexpr ImVec4 c_Ink(0.071f, 0.078f, 0.094f, 1.f); // text on the sheet, a switch that is on
        constexpr ImVec4 c_White(1.f, 1.f, 1.f, 1.f);
        constexpr ImVec4 c_Header(0.055f, 0.059f, 0.071f, 1.f);
        constexpr ImVec4 c_Lane(0.106f, 0.114f, 0.133f, 1.f);
        constexpr ImVec4 c_MasterOff(0.196f, 0.208f, 0.235f, 1.f);
        constexpr ImVec4 c_Sheet(0.906f, 0.914f, 0.925f, 1.f);
        constexpr ImVec4 c_Track(0.808f, 0.820f, 0.839f, 1.f);
        constexpr ImVec4 c_Fill(0.400f, 0.431f, 0.482f, 1.f); // of a slider, with white on it
        constexpr ImVec4 c_Warning(1.f, 0.745f, 0.239f, 1.f); // with ink on it
    }

    struct Theme {
        ImVec4 m_Accent; // as picked
        ImVec4 m_OnAccent; // black or white, whichever reads better on it
        ImVec4 m_AccentOnDark; // for lines in the lane: lightened until it stands out there
    };

    struct Area {
        ImVec2 m_Min;
        ImVec2 m_Max;
        float Width() const { return m_Max.x - m_Min.x; }
        float Height() const { return m_Max.y - m_Min.y; }
        ImVec2 Size() const { return ImVec2(Width(), Height()); }
    };

    // Black or white, whichever reads better on the colour: at least 4.5:1 on any.
    ImVec4 ReadableOn(const float* p_Rgb);
    Theme MakeTheme(const float* p_Accent);

    float Ease(float p_Progress); // smooth start and end for a 0 to 1 progress
    float Approach(float p_Value, float p_Target, float p_Step);
    ImVec4 Mix(const ImVec4& p_From, const ImVec4& p_To, float p_Amount);
    ImVec4 Faded(const ImVec4& p_Colour, float p_Alpha);
    // Goes through GetColorU32, so fades and BeginDisabled apply.
    ImU32 Paint(const ImVec4& p_Colour, float p_Alpha = 1.f);

    class Painter {
    public:
        Painter(const Menu::Fonts& p_Fonts, const Theme& p_Theme, float p_Step, bool p_Still) :
            m_Fonts(p_Fonts), m_Theme(p_Theme), m_Em(ImGui::GetFontSize()), m_Step(p_Step), m_Still(p_Still) {}

        const Menu::Fonts& m_Fonts;
        const Theme& m_Theme;
        const float m_Em; // the font size in pixels; every size is a multiple of it
        const float m_Step; // seconds since the last frame, limited
        const bool m_Still; // the user asked Windows for no animations

        // Greys the controls drawn while it lives. Solid colours instead of ImGui's see-through ones, which made a label on a
        // filled bar unreadable and let the game show through.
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

        // What the control under the mouse or the keyboard focus does. "" = none.
        const char* Help() const { return m_Help; }

        void Animate(Menu::ControlAnim& p_Anim, float p_Target, bool p_Hovered) const;

        // Each returns whether the user changed the value (or pressed it) this frame. Labels are ImGui labels ("Range##x").
        // The page's own switch, large and in the accent. p_Hint stands at its bottom. Without one it is a single line.
        bool Master(
            const Area& p_Area, const char* p_Label, bool& p_Value, const char* p_Hint, Menu::ControlAnim& p_Anim, const char* p_Help
        );
        bool Switch(const Area& p_Area, const char* p_Label, bool& p_Value, Menu::ControlAnim& p_Anim, const char* p_Help);
        bool Slider(
            const Area& p_Area, const char* p_Label, Menu::Ranged<float>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
            const char* p_Help
        );
        bool Slider(
            const Area& p_Area, const char* p_Label, Menu::Ranged<int>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
            const char* p_Help
        );
        // The label at the left, two choices of which one is filled.
        bool Choice(
            const Area& p_Area, const char* p_Label, const char* const (&p_Options)[2], const char* const (&p_Helps)[2],
            int& p_Selected, Menu::ControlAnim& p_Anim
        );
        bool Colour(
            const Area& p_Area, const char* p_Label, float* p_Rgba, bool p_HasAlpha, Menu::ControlAnim& p_Anim, const char* p_Help
        );
        bool Button(const Area& p_Area, const char* p_Label, Menu::ControlAnim& p_Anim, const char* p_Help);
        bool PageTab(const Area& p_Area, const char* p_Label, const char* p_State, bool p_Open, Menu::ControlAnim& p_Anim, const char* p_Help);

        // Returns its width.
        float KeyCap(const ImVec2& p_Pos, float p_Height, const char* p_Key, const ImVec4& p_Colour) const;

        // One line of text, centred on p_Height. p_Bold: another weight, p_Scale: of the font size.
        void Text(
            const ImVec2& p_Pos, float p_Height, ImU32 p_Colour, const char* p_Text, ImFont* p_Font = nullptr, float p_Scale = 1.f
        ) const;
        float TextWidth(const char* p_Text, ImFont* p_Font = nullptr, float p_Scale = 1.f) const;

    private:
        template<typename T>
        bool SliderOf(
            const Area& p_Area, const char* p_Label, Menu::Ranged<T>& p_Value, const char* p_Format, Menu::ControlAnim& p_Anim,
            const char* p_Help
        );

        bool Press(const Area& p_Area, const char* p_Label, const char* p_Help);
        void Explain(const char* p_Help); // of the last item
        void FocusRing(const Area& p_Area, const ImVec4& p_Colour) const; // of the last item
        void Outline(const Area& p_Area, float p_Hover) const;
        // Label left and value right. What lies left of p_Edge gets the first colour, the rest the second.
        void BarText(
            const Area& p_Area, float p_Edge, const ImVec4& p_Left, const ImVec4& p_Right, const char* p_Label, const char* p_Value
        ) const;

        // A bar's colour and its text's, paler while greyed.
        ImVec4 Surface(const ImVec4& p_Colour) const { return m_Greyed ? Mix(p_Colour, Shade::c_Sheet, 0.62f) : p_Colour; }
        ImVec4 OnSurface(const ImVec4& p_Colour) const { return m_Greyed ? Faded(Shade::c_Ink, 0.66f) : p_Colour; }

        const char* m_Help = "";
        bool m_Greyed = false;
    };
}
