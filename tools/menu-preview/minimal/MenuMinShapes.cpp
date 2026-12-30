#include "MenuMinShapes.h"

#include <algorithm>
#include <cmath>

namespace MenuMin {
    namespace {
        constexpr float c_HalfPi = 1.57079633f;
        constexpr float c_MaxError = 0.06f; // pixels between the shape and the real curve

        int CornerSegments(float p_Radius) {
            const float s_Step = 2.f * std::acos(1.f - std::min(c_MaxError / std::max(p_Radius, 1.f), 1.f));
            return std::clamp(static_cast<int>(std::ceil(c_HalfPi / s_Step)), 3, 40);
        }

        float Limited(const Area& p_Area, float p_Radius) {
            return std::max(std::min(p_Radius, std::min(p_Area.Width(), p_Area.Height()) * 0.5f), 0.f);
        }

        ImVec2 CornerCenter(const Area& p_Area, float p_Radius, int p_Corner) {
            const bool s_Right = p_Corner == 1 || p_Corner == 2;
            const bool s_Lower = p_Corner >= 2;
            return ImVec2(
                s_Right ? p_Area.m_Max.x - p_Radius : p_Area.m_Min.x + p_Radius,
                s_Lower ? p_Area.m_Max.y - p_Radius : p_Area.m_Min.y + p_Radius
            );
        }

        // Clockwise from the left end of the top left corner. Where a pill's two corners meet, the point they share is only
        // added once: ImGui's edge smoothing goes wrong on doubled points.
        void PathRound(ImDrawList& p_List, const Area& p_Area, float p_Radius) {
            const float s_Radius = Limited(p_Area, p_Radius);
            const int s_Segments = CornerSegments(s_Radius);
            const auto s_Near = [](const ImVec2& p_One, const ImVec2& p_Other) {
                return std::fabs(p_One.x - p_Other.x) + std::fabs(p_One.y - p_Other.y) < 0.02f;
            };

            for (int i = 0; i < 4; ++i) {
                const ImVec2 s_Center = CornerCenter(p_Area, s_Radius, i);

                for (int j = 0; j <= s_Segments; ++j) {
                    const float s_Angle = c_HalfPi * (static_cast<float>(i) + 2.f + static_cast<float>(j) / static_cast<float>(s_Segments));
                    const ImVec2 s_Point(s_Center.x + std::cos(s_Angle) * s_Radius, s_Center.y + std::sin(s_Angle) * s_Radius);

                    if (p_List._Path.empty() || (!s_Near(p_List._Path.back(), s_Point) && !s_Near(p_List._Path.front(), s_Point))) {
                        p_List.PathLineTo(s_Point);
                    }
                }
            }
        }

        // Recolours what was drawn since p_First. The smooth outer edge is see-through already and stays so. A colour that
        // changes evenly comes out right however ImGui cut the shape into triangles.
        template<typename ColourAt>
        void Recolour(int p_First, const ColourAt& p_ColourAt) {
            ImVector<ImDrawVert>& s_Vertices = ImGui::GetWindowDrawList()->VtxBuffer;

            for (int i = p_First; i < s_Vertices.Size; ++i) {
                ImDrawVert& s_Vertex = s_Vertices[i];
                const ImU32 s_Colour = ImGui::GetColorU32(p_ColourAt(s_Vertex.pos));
                s_Vertex.col = (s_Vertex.col & IM_COL32_A_MASK) != 0 ? s_Colour : s_Colour & ~IM_COL32_A_MASK;
            }
        }

        float Between(float p_Value, float p_From, float p_To) {
            return std::clamp((p_Value - p_From) / std::max(p_To - p_From, 1.f), 0.f, 1.f);
        }
    }

    ImVec4 Mix(const ImVec4& p_From, const ImVec4& p_To, float p_Amount) {
        return ImVec4(
            std::lerp(p_From.x, p_To.x, p_Amount), std::lerp(p_From.y, p_To.y, p_Amount), std::lerp(p_From.z, p_To.z, p_Amount),
            std::lerp(p_From.w, p_To.w, p_Amount)
        );
    }

    ImVec4 Faded(const ImVec4& p_Colour, float p_Alpha) {
        return ImVec4(p_Colour.x, p_Colour.y, p_Colour.z, p_Colour.w * p_Alpha);
    }

    void FillRound(const Area& p_Area, float p_Radius, ImU32 p_Colour) {
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        PathRound(*s_List, p_Area, p_Radius);
        s_List->PathFillConvex(p_Colour);
    }

    void FillPill(const Area& p_Area, ImU32 p_Colour) {
        FillRound(p_Area, p_Area.Height() * 0.5f, p_Colour);
    }

    void FillCircle(const ImVec2& p_Center, float p_Radius, ImU32 p_Colour) {
        FillRound(Area { p_Center, p_Center }.Grown(p_Radius), p_Radius, p_Colour);
    }

    void StrokePill(const Area& p_Area, float p_Thickness, ImU32 p_Colour) {
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        PathRound(*s_List, p_Area, p_Area.Height() * 0.5f);
        s_List->PathStroke(p_Colour, ImDrawFlags_Closed, p_Thickness);
    }

    void FillRoundAcross(const Area& p_Area, float p_Radius, const ImVec4& p_Left, const ImVec4& p_Right) {
        const int s_First = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        FillRound(p_Area, p_Radius, IM_COL32_WHITE);
        Recolour(s_First, [&](const ImVec2& p_Pos) { return Mix(p_Left, p_Right, Between(p_Pos.x, p_Area.m_Min.x, p_Area.m_Max.x)); });
    }

    void FillRoundDown(const Area& p_Area, float p_Radius, const ImVec4& p_Top, const ImVec4& p_Bottom) {
        const int s_First = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        FillRound(p_Area, p_Radius, IM_COL32_WHITE);
        Recolour(s_First, [&](const ImVec2& p_Pos) { return Mix(p_Top, p_Bottom, Between(p_Pos.y, p_Area.m_Min.y, p_Area.m_Max.y)); });
    }

    void FillHuePill(const Area& p_Area, float p_Saturation, float p_Value) {
        constexpr int c_Parts = 6;
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const auto s_Hue = [&](int p_Part) {
            ImVec4 s_Colour(0.f, 0.f, 0.f, 1.f);
            ImGui::ColorConvertHSVtoRGB(
                static_cast<float>(p_Part % c_Parts) / static_cast<float>(c_Parts), p_Saturation, p_Value, s_Colour.x, s_Colour.y, s_Colour.z
            );
            return ImGui::GetColorU32(s_Colour);
        };

        // The ends are the first hue; the middle is laid over them.
        const float s_Radius = p_Area.Height() * 0.5f;
        FillPill(p_Area, s_Hue(0));
        const float s_From = std::round(p_Area.m_Min.x + s_Radius);
        const float s_Width = std::round(p_Area.m_Max.x - s_Radius) - s_From;

        for (int i = 0; i < c_Parts; ++i) {
            s_List->AddRectFilledMultiColor(
                ImVec2(s_From + s_Width * static_cast<float>(i) / c_Parts, p_Area.m_Min.y),
                ImVec2(s_From + s_Width * static_cast<float>(i + 1) / c_Parts, p_Area.m_Max.y), s_Hue(i), s_Hue(i + 1), s_Hue(i + 1), s_Hue(i)
            );
        }
    }

    void Shadow(const Area& p_Area, float p_Radius, float p_Spread, float p_Drop, float p_Alpha) {
        constexpr int c_Rings = 10;
        ImDrawList* s_List = ImGui::GetWindowDrawList();
        const float s_Radius = Limited(p_Area, p_Radius);
        const int s_Segments = CornerSegments(s_Radius + p_Spread);
        const int s_Points = 4 * (s_Segments + 1);
        const ImVec2 s_Uv = ImGui::GetFontTexUvWhitePixel();

        s_List->PushClipRectFullScreen();
        s_List->PrimReserve(c_Rings * s_Points * 6, (c_Rings + 1) * s_Points);
        const auto s_First = static_cast<ImDrawIdx>(s_List->_VtxCurrentIdx);

        for (int i = 0; i <= c_Rings; ++i) {
            const float s_Out = static_cast<float>(i) / c_Rings;
            const float s_Fade = (1.f - s_Out) * (1.f - s_Out);
            const ImU32 s_Colour = ImGui::GetColorU32(ImVec4(0.05f, 0.04f, 0.035f, p_Alpha * s_Fade));

            for (int j = 0; j < s_Points; ++j) {
                const int s_Corner = j / (s_Segments + 1);
                const ImVec2 s_Center = CornerCenter(p_Area, s_Radius, s_Corner);
                const float s_Angle = c_HalfPi *
                    (static_cast<float>(s_Corner) + 2.f + static_cast<float>(j % (s_Segments + 1)) / static_cast<float>(s_Segments));
                const float s_Reach = s_Radius + p_Spread * s_Out;
                s_List->PrimWriteVtx(
                    ImVec2(s_Center.x + std::cos(s_Angle) * s_Reach, s_Center.y + std::sin(s_Angle) * s_Reach + p_Drop * s_Out), s_Uv, s_Colour
                );
            }
        }

        for (int i = 0; i < c_Rings; ++i) {
            for (int j = 0; j < s_Points; ++j) {
                const int s_Next = (j + 1) % s_Points;

                for (const int s_Index : { i * s_Points + j, i * s_Points + s_Next, (i + 1) * s_Points + j,
                                           (i + 1) * s_Points + j, i * s_Points + s_Next, (i + 1) * s_Points + s_Next }) {
                    s_List->PrimWriteIdx(static_cast<ImDrawIdx>(s_First + s_Index));
                }
            }
        }

        s_List->PopClipRect();
    }
}
