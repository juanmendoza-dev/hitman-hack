#pragma once

#include <imgui.h>

// The menu's turning mannequin: our own model (MenuFigureMesh.h), drawn as plain triangles, so it needs no texture and no
// SDK change. Shows what the visuals do, in the colours chosen. Only imgui.h, like the rest of the menu.
namespace Menu {
    // What is on, 0 to 1 each, so switching fades. Colours are RGBA.
    struct FigureLook {
        float m_Chams = 0.f;
        const float* m_Seen = nullptr;
        const float* m_Hidden = nullptr;
        float m_Box = 0.f;
        float m_BoxGhost = 0.f; // a faint dark box while the real one is off
        float m_Tracer = 0.f;
        const float* m_BoxColour = nullptr;
        float m_Skeleton = 0.f;
        const float* m_SkeletonColour = nullptr;
        float m_SkeletonThickness = 1.f; // pixels, as in the game
        float m_HeadBend = 0.f; // radians, forward
        float m_AimPoint = 0.f;
        float m_AimHeight = 0.f; // metres above the feet
        ImVec4 m_Accent;
    };

    // Where parts of the figure are on screen, for lines from the settings to what they change.
    struct FigurePoints {
        ImVec2 m_Aim;
        ImVec2 m_Hand; // the one further left
        ImVec2 m_Elbow; // the one further right
        ImVec2 m_Knee; // the one further right
        ImVec2 m_BoxCorner; // top right
        ImVec2 m_Ring; // at the front right
    };

    // p_Yaw in radians, 0 faces the viewer. p_Em is the font size. The figure stands in the middle of the rectangle, the
    // tracer comes from its bottom edge.
    FigurePoints DrawFigure(const ImVec2& p_Min, const ImVec2& p_Max, float p_Em, float p_Yaw, const FigureLook& p_Look);
}
