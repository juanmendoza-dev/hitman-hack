#pragma once

#include <imgui.h>

// Everything the minimal menu is made of: filled rounded shapes and one soft shadow. ImGui's own rounded rectangles have
// too few points for a large corner at 4K, so these pick the number from the radius.
namespace MenuMin {
    struct Area {
        ImVec2 m_Min;
        ImVec2 m_Max;
        float Width() const { return m_Max.x - m_Min.x; }
        float Height() const { return m_Max.y - m_Min.y; }
        ImVec2 Size() const { return ImVec2(Width(), Height()); }
        ImVec2 Center() const { return ImVec2((m_Min.x + m_Max.x) * 0.5f, (m_Min.y + m_Max.y) * 0.5f); }
        Area Grown(float p_By) const {
            return { ImVec2(m_Min.x - p_By, m_Min.y - p_By), ImVec2(m_Max.x + p_By, m_Max.y + p_By) };
        }
    };

    ImVec4 Mix(const ImVec4& p_From, const ImVec4& p_To, float p_Amount);
    ImVec4 Faded(const ImVec4& p_Colour, float p_Alpha);

    void FillRound(const Area& p_Area, float p_Radius, ImU32 p_Colour);
    void FillPill(const Area& p_Area, ImU32 p_Colour);
    void FillCircle(const ImVec2& p_Center, float p_Radius, ImU32 p_Colour);
    void StrokePill(const Area& p_Area, float p_Thickness, ImU32 p_Colour);

    // From one colour to the other, left to right or top to bottom.
    void FillRoundAcross(const Area& p_Area, float p_Radius, const ImVec4& p_Left, const ImVec4& p_Right);
    void FillRoundDown(const Area& p_Area, float p_Radius, const ImVec4& p_Top, const ImVec4& p_Bottom);

    // Every hue, with the first and last one in the round ends.
    void FillHuePill(const Area& p_Area, float p_Saturation, float p_Value);

    // Outside the area only, fading out over p_Spread, so a see-through window doesn't show it.
    void Shadow(const Area& p_Area, float p_Radius, float p_Spread, float p_Drop, float p_Alpha);
}
