#pragma once

#include <imgui.h>

#include "Menu.h"
#include "MenuAltWidgets.h"

// A second design of the menu, only in the desktop preview. It takes the same Menu::Model as the one in the game and
// reports changes the same way, so either can be drawn from the same code. Only imgui.h, like the first.
//
// A wide, low window at the bottom of the screen, so the middle stays free to watch. The dark lane across it draws what the
// settings do on a scale of 0 to 200 m.
//
// Not drawn: the chams rows (Model::m_HasChams), which the game hides too.
namespace MenuAlt {
    // The parts of the lane that fade in and out.
    enum class Shown : int { Aim, Box, Tracers, Skeleton, Spin, LookDown, Count };

    // What the menu remembers between frames. Fixed size.
    struct State {
        bool m_Still = false; // set by the caller: the user asked Windows for no animations
        Menu::ControlAnim m_Controls[static_cast<int>(Menu::Control::Count)];
        Menu::ControlAnim m_Tabs[Menu::c_TabCount];
        float m_Shown[static_cast<int>(Shown::Count)] = {};
        float m_Yaw = 0.f; // of 47 in the lane, radians
        int m_LastFrame = -1;
        float m_Open = 0.f; // 0 to 1 since the menu opened
        float m_Content = 0.f; // 0 to 1 since the page changed
        float m_LaneHeight = 0.f; // font sizes, glides between the pages
        ImVec2 m_Position; // of the window, last frame
        float m_AppliedScale = 1.f; // follows the slider on release, so it doesn't move under the mouse
        bool m_ScaleHeld = false;
        bool m_PlacedOnScreen = false; // done once per launch, so the window can still be dragged anywhere
        bool m_Detached = false; // dragged out of the game window
        float m_PickedAccent[3] = { -1.f, -1.f, -1.f }; // the one m_Theme was worked out for
        Theme m_Theme;
    };

    // Render thread, only while the menu is open. Not calling it is what closes the menu.
    void Draw(Menu::Model& p_Model, State& p_State);
}
