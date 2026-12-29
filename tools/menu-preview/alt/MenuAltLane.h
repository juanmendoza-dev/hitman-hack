#pragma once

#include "MenuAlt.h"

// The dark lane: what the open page's settings do, drawn with flat figures of our own mannequin (MenuAltShapes.h). No
// textures, a few thousand points at most.
namespace MenuAlt {
    void DrawLane(const Area& p_Area, const Menu::Model& p_Model, State& p_State, const Painter& p_Painter);
}
