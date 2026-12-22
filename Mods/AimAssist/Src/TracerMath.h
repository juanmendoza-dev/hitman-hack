#pragma once

#include <algorithm>
#include <cmath>

// Where a tracer ends on the screen. No SDK types, so it can be tested outside the game.
namespace Tracer {
    // Lines start and end this far out from the screen centre (1 = the very edge), so the ones that run along an edge
    // stay visible and both ends pass DrawLine3D's frustum test.
    constexpr float c_ScreenInset = 0.995f;

    enum class EndKind {
        None,     // no direction to show
        OnScreen, // the foot is on screen: end the line at the foot itself
        Edge,     // end the line at (m_X, m_Y)
    };

    // m_X and m_Y are -1 to 1, x right and y up.
    struct End {
        EndKind m_Kind = EndKind::None;
        float m_X = 0.f;
        float m_Y = 0.f;
    };

    // p_Right, p_Up, p_Forward: the foot from the camera, along the camera's axes. p_Height: the same offset along world
    // Z. p_ScaleX, p_ScaleY: m11 and m22 of the projection. A point in front projects to (x, y) / p_Forward, so (x, y)
    // is its direction from the screen centre, and it still is at 90 degrees to the side and behind the camera, where
    // the division would fail or mirror it.
    inline End FindEnd(
        float p_Right, float p_Up, float p_Forward, float p_Height, float p_ScaleX, float p_ScaleY
    ) {
        // Looking up tilts the up axis backwards, which would send an NPC behind the camera to the top of the screen,
        // as if they were ahead. Behind always goes to the lower half. For feet below the camera nothing jumps at
        // p_Forward = 0: p_Up is -|p_Height| / cos(pitch) there, already the lower of the two.
        const float s_Up = p_Forward > 0.f ? p_Up : std::min(p_Up, -std::fabs(p_Height));
        const float s_X = p_Right * p_ScaleX;
        const float s_Y = s_Up * p_ScaleY;
        const float s_Largest = std::max(std::fabs(s_X), std::fabs(s_Y));

        if (!std::isfinite(s_X) || !std::isfinite(s_Y)) {
            return {};
        }

        if (p_Forward > 0.f && s_Largest <= p_Forward * c_ScreenInset) {
            return { EndKind::OnScreen };
        }

        if (!(s_Largest > 1e-4f)) {
            return {};
        }

        const float s_Scale = c_ScreenInset / s_Largest;
        return { EndKind::Edge, s_X * s_Scale, s_Y * s_Scale };
    }
}
