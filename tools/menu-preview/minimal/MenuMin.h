#pragma once

#include <imgui.h>

#include "Menu.h"
#include "MenuMinWidgets.h"

// A minimal, rounded design of the menu, only in the desktop preview. It takes the same Menu::Model as the one in the game
// and reports changes the same way, so either can be drawn from the same code. Only imgui.h, like the first.
//
// One narrow window with one column of controls, as tall as the open page. What is wrong stands in a card beside it.
//
// Not drawn: the chams rows (Model::m_HasChams), which the game hides too.
namespace MenuMin {
    // What the menu remembers between frames. Fixed size.
    struct State {
        Look m_Look = Look::Dark; // set by the caller
        bool m_Still = false; // set by the caller: the user asked Windows for no animations
        Menu::ControlAnim m_Controls[static_cast<int>(Menu::Control::Count)];
        Menu::ControlAnim m_Tabs[Menu::c_TabCount];
        Menu::ControlAnim m_Keys;
        // In font sizes, so the UI scale doesn't move them.
        Glide m_Height; // of the window
        Glide m_TabLeft; // the pill behind the open page's name
        Glide m_TabWidth;
        float m_PageHeight = 0.f; // of the open page, last frame
        int m_LastFrame = -1;
        int m_OpenFrames = 0;
        float m_Open = 0.f; // 0 to 1 since the menu opened
        float m_Content = 0.f; // 0 to 1 since the page changed
        float m_Notice = 0.f; // 0 to 1 since something went wrong
        float m_Hsv[3] = {}; // of the open colour picker
        ImVec2 m_Position; // of the window, last frame
        ImVec2 m_Size;
        float m_AppliedScale = 1.f; // follows the slider on release, so it doesn't move under the mouse
        bool m_ScaleHeld = false;
        bool m_PlacedOnScreen = false; // done once per launch, so the window can still be dragged anywhere
        bool m_Detached = false; // dragged out of the game window
    };

    // How solid the window is drawn at a picked opacity. At a real 0.50 small text isn't readable over a bright scene.
    float WindowAlpha(float p_Opacity);

    // Render thread, only while the menu is open. Not calling it is what closes the menu.
    void Draw(Menu::Model& p_Model, State& p_State);
}
