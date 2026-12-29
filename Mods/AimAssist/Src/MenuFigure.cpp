#include "MenuFigure.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <utility>

#include "MenuFigureMesh.h"

namespace Menu {
    namespace {
        using namespace FigureMesh;

        struct Vec3 {
            float x, y, z;
        };

        // The camera stands in front of the figure, a little above its middle, looking slightly down.
        constexpr float c_CameraDistance = 5.f;
        constexpr float c_CameraHeight = 1.25f;
        constexpr float c_LookAtHeight = 0.90f;
        constexpr float c_VisibleHeight = 2.06f; // metres that fit in the rectangle

        // In the game's box ESP (AimAssist.cpp, c_EspBoxHeight and c_EspBoxWidthRatio).
        constexpr float c_BoxHeight = 1.8f;
        constexpr float c_BoxWidthRatio = 0.45f;

        // The wall the figure stands behind while chams are on.
        constexpr float c_WallHeight = 0.80f;
        constexpr float c_WallHalfWidth = 0.42f;
        constexpr float c_WallNear = 0.42f; // towards the viewer
        constexpr float c_WallFar = 0.30f;

        constexpr float c_RingRadius = 0.50f;
        constexpr float c_NeckHeight = 1.50f; // the head bends around it
        constexpr float c_FringePixels = 1.1f;
        // The glow is a small picture of the body, blurred, stretched over the panel.
        constexpr int c_GlowColumns = 30;
        constexpr int c_GlowRows = 58;
        constexpr int c_DepthSteps = 1024;
        constexpr float c_DepthRange = 0.75f; // metres either side of the middle

        constexpr Vec3 c_Colours[MaterialCount] = {
            { 0.76f, 0.75f, 0.74f }, // Skin
            { 0.205f, 0.215f, 0.25f }, // Jacket
            { 0.27f, 0.28f, 0.32f }, // Lapel
            { 0.86f, 0.87f, 0.90f }, // Shirt
            { 0.36f, 0.37f, 0.42f }, // Tie
            { 0.18f, 0.19f, 0.22f }, // Trousers
            { 0.10f, 0.10f, 0.115f }, // Shoes
        };

        constexpr std::pair<Joint, Joint> c_SkeletonLines[] = {
            { Head, Neck }, { Neck, Chest }, { Chest, Pelvis },
            { Chest, LeftUpperArm }, { LeftUpperArm, LeftForearm }, { LeftForearm, LeftHand },
            { Chest, RightUpperArm }, { RightUpperArm, RightForearm }, { RightForearm, RightHand },
            { Pelvis, LeftThigh }, { LeftThigh, LeftCalf }, { LeftCalf, LeftFoot },
            { Pelvis, RightThigh }, { RightThigh, RightCalf }, { RightCalf, RightFoot },
        };

        // Per triangle, bit by bit: the edges where another material starts.
        constexpr auto c_Seams = [] {
            std::array<uint8_t, c_TriangleCount> s_Seams {};

            for (int i = 0; i < c_TriangleCount; ++i) {
                for (int e = 0; e < 3; ++e) {
                    const uint16_t* s_Other = c_Triangles[c_Neighbours[i][e]];

                    if (c_Vertices[c_Triangles[i][0]].m_Material != c_Vertices[s_Other[0]].m_Material) {
                        s_Seams[i] |= static_cast<uint8_t>(1 << e);
                    }
                }
            }

            return s_Seams;
        }();

        // Worked out again every frame. Fixed size, render thread only.
        struct Scratch {
            ImVec2 m_Points[c_VertexCount];
            ImVec2 m_Normal[c_VertexCount]; // on screen, not one long
            float m_Depth[c_VertexCount]; // towards the viewer
            float m_Light[c_VertexCount];
            float m_Rim[c_VertexCount];
            bool m_Front[c_TriangleCount];
            uint16_t m_Order[c_TriangleCount]; // far to near
            // Of the body being written: each vertex goes in once, when its first visible triangle comes up.
            ImDrawIdx m_Index[c_VertexCount];
            ImU32 m_Colour[c_VertexCount];
            bool m_Written[c_VertexCount];
            bool m_Drawn[c_TriangleCount];
            int m_OrderCount = 0;
            int m_SoftEdges = 0; // at most this many get a fringe
        };

        Scratch g_Scratch;

        class View {
        public:
            View(const ImVec2& p_Min, const ImVec2& p_Max, float p_Yaw) :
                m_Sin(std::sin(p_Yaw)), m_Cos(std::cos(p_Yaw)),
                m_Center((p_Min.x + p_Max.x) * 0.5f, (p_Min.y + p_Max.y) * 0.5f),
                m_Zoom((p_Max.y - p_Min.y) / c_VisibleHeight * c_CameraDistance) {
                const float s_Drop = c_CameraHeight - c_LookAtHeight;
                const float s_Length = std::sqrt(c_CameraDistance * c_CameraDistance + s_Drop * s_Drop);
                m_PitchCos = c_CameraDistance / s_Length;
                m_PitchSin = s_Drop / s_Length;
            }

            // Turns with the figure.
            Vec3 Turn(const Vec3& p) const { return { p.x * m_Cos - p.y * m_Sin, p.x * m_Sin + p.y * m_Cos, p.z }; }

            // p is already turned. Y points at the viewer, and the viewer's right is -X.
            ImVec2 Project(const Vec3& p, float& p_Depth) const {
                const float s_Up = p.z - c_LookAtHeight;
                const float s_Forward = p.y * m_PitchCos + s_Up * m_PitchSin;
                const float s_Scale = m_Zoom / (c_CameraDistance - s_Forward);
                p_Depth = s_Forward;
                return ImVec2(m_Center.x - p.x * s_Scale, m_Center.y - (s_Up * m_PitchCos - p.y * m_PitchSin) * s_Scale);
            }

            ImVec2 Project(const Vec3& p) const {
                float s_Depth;
                return Project(p, s_Depth);
            }

        private:
            float m_Sin;
            float m_Cos;
            float m_PitchSin;
            float m_PitchCos;
            ImVec2 m_Center;
            float m_Zoom;
        };

        float Saturate(float p_Value) {
            return std::clamp(p_Value, 0.f, 1.f);
        }

        ImU32 Colour(const float* p_Rgba, float p_Alpha) {
            return ImGui::GetColorU32(ImVec4(p_Rgba[0], p_Rgba[1], p_Rgba[2], p_Rgba[3] * p_Alpha));
        }

        ImU32 White(float p_Alpha) {
            return ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, p_Alpha));
        }

        // ImGui's own conversion is a call into its library, too slow for every vertex.
        ImU32 Pack(float p_R, float p_G, float p_B, float p_A) {
            const auto s_Byte = [](float p_Value) { return static_cast<ImU32>(Saturate(p_Value) * 255.f + 0.5f); };
            return s_Byte(p_R) << IM_COL32_R_SHIFT | s_Byte(p_G) << IM_COL32_G_SHIFT | s_Byte(p_B) << IM_COL32_B_SHIFT |
                s_Byte(p_A) << IM_COL32_A_SHIFT;
        }

        // Look down: the head turns around the neck, less and less towards the collar.
        void Bend(Vec3& p_Position, Vec3& p_Normal, float p_Angle) {
            const float s_Share = Saturate((p_Position.z - c_NeckHeight + 0.02f) / 0.09f);
            const float s_Sin = std::sin(p_Angle * s_Share);
            const float s_Cos = std::cos(p_Angle * s_Share);
            const float s_Y = p_Position.y;
            const float s_Z = p_Position.z - c_NeckHeight;
            const float s_NormalY = p_Normal.y;
            p_Position.y = s_Y * s_Cos + s_Z * s_Sin;
            p_Position.z = c_NeckHeight - s_Y * s_Sin + s_Z * s_Cos;
            p_Normal.y = s_NormalY * s_Cos + p_Normal.z * s_Sin;
            p_Normal.z = -s_NormalY * s_Sin + p_Normal.z * s_Cos;
        }

        void PlaceVertices(const View& p_View, float p_HeadBend) {
            // Key light from the upper left of the viewer, a weak one from the right, and a rim from behind.
            constexpr Vec3 c_Key { 0.46f, 0.62f, 0.635f };
            constexpr Vec3 c_Fill { -0.80f, 0.55f, 0.23f };

            for (int i = 0; i < c_VertexCount; ++i) {
                const Vertex& v = c_Vertices[i];
                Vec3 s_Position { v.m_Position[0] * 0.001f, v.m_Position[1] * 0.001f, v.m_Position[2] * 0.001f };
                Vec3 s_Normal { v.m_Normal[0] / 127.f, v.m_Normal[1] / 127.f, v.m_Normal[2] / 127.f };

                if (p_HeadBend > 0.f && v.m_Material == Skin && s_Position.z > c_NeckHeight - 0.02f) {
                    Bend(s_Position, s_Normal, p_HeadBend);
                }

                const Vec3 n = p_View.Turn(s_Normal);
                g_Scratch.m_Points[i] = p_View.Project(p_View.Turn(s_Position), g_Scratch.m_Depth[i]);

                g_Scratch.m_Normal[i] = ImVec2(-n.x, -n.z);

                // Creases get darker, never black.
                const float s_Open = 0.5f + 0.5f * v.m_Open / 255.f;
                const float s_Key = std::max(n.x * c_Key.x + n.y * c_Key.y + n.z * c_Key.z, 0.f);
                const float s_Fill = std::max(n.x * c_Fill.x + n.y * c_Fill.y + n.z * c_Fill.z, 0.f);
                const float s_Edge = Saturate(1.f - n.y);
                g_Scratch.m_Light[i] = s_Open * (0.30f + 0.12f * n.z + 0.85f * s_Key + 0.22f * s_Fill);
                g_Scratch.m_Rim[i] = s_Open * s_Edge * s_Edge * s_Edge * 0.30f;
            }
        }

        // Drops the triangles facing away and orders the rest by distance, with a counting sort.
        void SortTriangles() {
            static uint16_t s_Bucket[c_TriangleCount];
            int s_Starts[c_DepthSteps + 1] = {};
            g_Scratch.m_OrderCount = 0;
            g_Scratch.m_SoftEdges = 0;

            for (int i = 0; i < c_TriangleCount; ++i) {
                const uint16_t* t = c_Triangles[i];
                const ImVec2& a = g_Scratch.m_Points[t[0]];
                const ImVec2& b = g_Scratch.m_Points[t[1]];
                const ImVec2& c = g_Scratch.m_Points[t[2]];
                g_Scratch.m_Front[i] = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) < 0.f;

                if (g_Scratch.m_Front[i]) {
                    const float s_Depth =
                        (g_Scratch.m_Depth[t[0]] + g_Scratch.m_Depth[t[1]] + g_Scratch.m_Depth[t[2]]) / 3.f;
                    const float s_Step = (s_Depth + c_DepthRange) / (c_DepthRange * 2.f) * c_DepthSteps;
                    s_Bucket[i] = static_cast<uint16_t>(std::clamp(static_cast<int>(s_Step), 0, c_DepthSteps - 1));
                    ++s_Starts[s_Bucket[i] + 1];
                    ++g_Scratch.m_OrderCount;
                }
            }

            for (int i = 0; i < c_DepthSteps; ++i) {
                s_Starts[i + 1] += s_Starts[i];
            }

            for (int i = 0; i < c_TriangleCount; ++i) {
                if (g_Scratch.m_Front[i]) {
                    g_Scratch.m_Order[s_Starts[s_Bucket[i]]++] = static_cast<uint16_t>(i);

                    for (int e = 0; e < 3; ++e) {
                        const uint16_t s_Neighbour = c_Neighbours[i][e];
                        // A seam has a triangle on both sides, only one of them fades over the other.
                        const bool s_Seam = (c_Seams[i] >> e & 1) != 0 && i < s_Neighbour;
                        g_Scratch.m_SoftEdges += !g_Scratch.m_Front[s_Neighbour] || s_Seam ? 1 : 0;
                    }
                }
            }
        }

        // Thin strips that fade out: smooth edges without a texture. Along the outline, and where one material ends on
        // another that is already drawn.
        void WriteFringe(ImDrawList& p_List, const ImVec2& p_Uv, int p_Triangle) {
            for (int e = 0; e < 3; ++e) {
                const uint16_t s_Neighbour = c_Neighbours[p_Triangle][e];
                const bool s_Outline = !g_Scratch.m_Front[s_Neighbour];

                if (!s_Outline && ((c_Seams[p_Triangle] >> e & 1) == 0 || !g_Scratch.m_Drawn[s_Neighbour])) {
                    continue;
                }

                const uint16_t a = c_Triangles[p_Triangle][e];
                const uint16_t b = c_Triangles[p_Triangle][(e + 1) % 3];
                const ImVec2 s_Along(
                    g_Scratch.m_Points[b].x - g_Scratch.m_Points[a].x, g_Scratch.m_Points[b].y - g_Scratch.m_Points[a].y
                );
                const auto s_Outer = static_cast<ImDrawIdx>(p_List._VtxCurrentIdx);

                for (const uint16_t v : { a, b }) {
                    const ImVec2& p = g_Scratch.m_Points[v];
                    const ImVec2 n = s_Outline ? g_Scratch.m_Normal[v] : ImVec2(-s_Along.y, s_Along.x);
                    const float s_Scale = c_FringePixels / std::max(std::sqrt(n.x * n.x + n.y * n.y), 1e-4f);
                    p_List.PrimWriteVtx(
                        ImVec2(p.x + n.x * s_Scale, p.y + n.y * s_Scale), p_Uv, g_Scratch.m_Colour[v] & ~IM_COL32_A_MASK
                    );
                }

                const ImDrawIdx s_A = g_Scratch.m_Index[a];
                const ImDrawIdx s_B = g_Scratch.m_Index[b];

                for (const ImDrawIdx s_Index : { s_A, s_B, s_Outer, s_B, static_cast<ImDrawIdx>(s_Outer + 1), s_Outer }) {
                    p_List.PrimWriteIdx(s_Index);
                }
            }
        }

        // Colours above and below p_Split. Fades with the distance to the body, so it has no hard shapes.
        void DrawGlow(
            ImDrawList& p_List, const ImVec2& p_Min, const ImVec2& p_Max, const float* p_Seen, const float* p_Hidden, float p_Split,
            float p_Alpha
        ) {
            static float s_Cells[2][c_GlowRows][c_GlowColumns];
            const ImVec2 s_Cell(
                (p_Max.x - p_Min.x) / (c_GlowColumns - 1), (p_Max.y - p_Min.y) / (c_GlowRows - 1)
            );
            std::fill_n(&s_Cells[0][0][0], c_GlowRows * c_GlowColumns * 2, 0.f);

            // The middles of the triangles are close enough together to leave no holes.
            for (int i = 0; i < g_Scratch.m_OrderCount; ++i) {
                const uint16_t* t = c_Triangles[g_Scratch.m_Order[i]];
                const ImVec2& a = g_Scratch.m_Points[t[0]];
                const ImVec2& b = g_Scratch.m_Points[t[1]];
                const ImVec2& c = g_Scratch.m_Points[t[2]];
                const int s_Column = static_cast<int>(((a.x + b.x + c.x) / 3.f - p_Min.x) / s_Cell.x + 0.5f);
                const int s_Row = static_cast<int>(((a.y + b.y + c.y) / 3.f - p_Min.y) / s_Cell.y + 0.5f);

                if (s_Column > 1 && s_Column < c_GlowColumns - 2 && s_Row > 1 && s_Row < c_GlowRows - 2) {
                    s_Cells[0][s_Row][s_Column] = 1.f;
                }
            }

            // The outermost cells stay empty: the glow ends inside the panel.
            for (int s_Pass = 0; s_Pass < 4; ++s_Pass) {
                const auto& s_From = s_Cells[s_Pass % 2];
                auto& s_To = s_Cells[1 - s_Pass % 2];

                for (int y = 1; y < c_GlowRows - 1; ++y) {
                    for (int x = 1; x < c_GlowColumns - 1; ++x) {
                        s_To[y][x] = (
                            s_From[y][x] * 2.f + s_From[y - 1][x] + s_From[y + 1][x] + s_From[y][x - 1] + s_From[y][x + 1]
                        ) * (1.f / 6.f);
                    }
                }
            }

            const ImVec2 s_Uv = ImGui::GetFontTexUvWhitePixel();
            p_List.PrimReserve((c_GlowRows - 1) * (c_GlowColumns - 1) * 6, c_GlowRows * c_GlowColumns);
            const auto s_First = static_cast<ImDrawIdx>(p_List._VtxCurrentIdx);

            for (int y = 0; y < c_GlowRows; ++y) {
                const float s_Y = p_Min.y + s_Cell.y * static_cast<float>(y);
                const float* s_Rgba = s_Y < p_Split ? p_Seen : p_Hidden;
                const float s_Alpha = s_Rgba[3] * p_Alpha * ImGui::GetStyle().Alpha;

                for (int x = 0; x < c_GlowColumns; ++x) {
                    p_List.PrimWriteVtx(
                        ImVec2(p_Min.x + s_Cell.x * static_cast<float>(x), s_Y), s_Uv,
                        Pack(s_Rgba[0], s_Rgba[1], s_Rgba[2], s_Alpha * std::min(s_Cells[0][y][x] * 1.6f, 1.f))
                    );
                }
            }

            int s_Empty = 0;

            for (int y = 0; y < c_GlowRows - 1; ++y) {
                for (int x = 0; x < c_GlowColumns - 1; ++x) {
                    if (s_Cells[0][y][x] + s_Cells[0][y][x + 1] + s_Cells[0][y + 1][x] + s_Cells[0][y + 1][x + 1] == 0.f) {
                        ++s_Empty;
                        continue;
                    }

                    const int a = s_First + y * c_GlowColumns + x;

                    for (const int s_Index : { a, a + 1, a + c_GlowColumns, a + 1, a + c_GlowColumns + 1, a + c_GlowColumns }) {
                        p_List.PrimWriteIdx(static_cast<ImDrawIdx>(s_Index));
                    }
                }
            }

            p_List.PrimUnreserve(s_Empty * 6, 0);
        }

        // p_Chams: null for the suit alone, otherwise mixed over it.
        // Only what lies between p_Top and p_Bottom.
        void DrawBody(ImDrawList& p_List, const float* p_Chams, float p_Amount, float p_Top, float p_Bottom) {
            const float s_Alpha = ImGui::GetStyle().Alpha;
            const auto s_Shows = [&](int i) {
                const float s_Y = g_Scratch.m_Points[i].y;
                return s_Y >= p_Top && s_Y <= p_Bottom;
            };
            const auto s_ColourOf = [&](int i) {
                const Vec3& s_Base = c_Colours[c_Vertices[i].m_Material];
                const float s_Light = g_Scratch.m_Light[i];
                const float s_Rim = g_Scratch.m_Rim[i];
                Vec3 c { s_Base.x * s_Light + s_Rim * 0.80f, s_Base.y * s_Light + s_Rim * 0.88f, s_Base.z * s_Light + s_Rim };

                if (p_Chams) {
                    // Flat like the glow in the game, with just enough shape left to see the body.
                    const float s_Shape = 0.50f + 0.42f * s_Light;
                    c.x += (p_Chams[0] * s_Shape + s_Rim * 0.5f - c.x) * p_Amount;
                    c.y += (p_Chams[1] * s_Shape + s_Rim * 0.5f - c.y) * p_Amount;
                    c.z += (p_Chams[2] * s_Shape + s_Rim * 0.5f - c.z) * p_Amount;
                }

                return Pack(c.x, c.y, c.z, s_Alpha);
            };

            const int s_Indices = g_Scratch.m_OrderCount * 3 + g_Scratch.m_SoftEdges * 6;
            const int s_Vertices = c_VertexCount + g_Scratch.m_SoftEdges * 2;
            p_List.PrimReserve(s_Indices, s_Vertices);
            const ImDrawIdx* s_IndexStart = p_List._IdxWritePtr;
            const ImDrawVert* s_VertexStart = p_List._VtxWritePtr;
            const ImVec2 s_Uv = ImGui::GetFontTexUvWhitePixel();
            std::fill_n(g_Scratch.m_Written, c_VertexCount, false);
            std::fill_n(g_Scratch.m_Drawn, c_TriangleCount, false);

            for (int i = 0; i < g_Scratch.m_OrderCount; ++i) {
                const int s_Triangle = g_Scratch.m_Order[i];
                const uint16_t* t = c_Triangles[s_Triangle];

                if (!s_Shows(t[0]) && !s_Shows(t[1]) && !s_Shows(t[2])) {
                    continue;
                }

                for (const uint16_t v : c_Triangles[s_Triangle]) {
                    if (!g_Scratch.m_Written[v]) {
                        g_Scratch.m_Written[v] = true;
                        g_Scratch.m_Index[v] = static_cast<ImDrawIdx>(p_List._VtxCurrentIdx);
                        g_Scratch.m_Colour[v] = s_ColourOf(v);
                        p_List.PrimWriteVtx(g_Scratch.m_Points[v], s_Uv, g_Scratch.m_Colour[v]);
                    }

                    p_List.PrimWriteIdx(g_Scratch.m_Index[v]);
                }

                WriteFringe(p_List, s_Uv, s_Triangle);
                g_Scratch.m_Drawn[s_Triangle] = true;
            }

            p_List.PrimUnreserve(
                s_Indices - static_cast<int>(p_List._IdxWritePtr - s_IndexStart),
                s_Vertices - static_cast<int>(p_List._VtxWritePtr - s_VertexStart)
            );
        }

        // A dark patch under the feet and a ring that turns with the figure.
        void DrawGround(ImDrawList& p_List, const View& p_View, float p_Em) {
            constexpr int c_Segments = 40;
            constexpr float c_ShadowRadius = 0.40f;
            const ImVec2 s_Uv = ImGui::GetFontTexUvWhitePixel();
            const auto s_At = [&](float p_Radius, int p_Step) {
                const float s_Angle = 6.2831853f * static_cast<float>(p_Step) / c_Segments;
                return p_View.Project(p_View.Turn({ std::cos(s_Angle) * p_Radius, std::sin(s_Angle) * p_Radius, 0.f }));
            };

            p_List.PrimReserve(c_Segments * 3, c_Segments + 1);
            const auto s_First = static_cast<ImDrawIdx>(p_List._VtxCurrentIdx);
            p_List.PrimWriteVtx(p_View.Project({ 0.f, 0.f, 0.f }), s_Uv, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.7f)));

            for (int i = 0; i < c_Segments; ++i) {
                p_List.PrimWriteVtx(s_At(c_ShadowRadius, i), s_Uv, IM_COL32(0, 0, 0, 0));
                p_List.PrimWriteIdx(s_First);
                p_List.PrimWriteIdx(static_cast<ImDrawIdx>(s_First + 1 + i));
                p_List.PrimWriteIdx(static_cast<ImDrawIdx>(s_First + 1 + (i + 1) % c_Segments));
            }

            for (int i = 0; i < c_Segments; ++i) {
                p_List.PathLineTo(s_At(c_RingRadius, i));
            }

            p_List.PathStroke(White(0.16f), ImDrawFlags_Closed, 1.f);

            // Marks on the ring show it turning.
            for (int i = 0; i < c_Segments; i += 5) {
                p_List.AddLine(
                    s_At(c_RingRadius, i), s_At(c_RingRadius + 0.035f, i), White(i == 10 ? 0.7f : 0.3f), std::max(1.f, p_Em * 0.07f)
                );
            }
        }

        // See-through, so the covered part of the body stays visible behind it.
        void DrawWall(ImDrawList& p_List, const View& p_View, float p_Alpha) {
            const auto s_At = [&](float p_X, float p_Y, float p_Z) { return p_View.Project({ p_X, p_Y, p_Z }); };
            const ImVec2 s_TopLeft = s_At(c_WallHalfWidth, c_WallNear, c_WallHeight);
            const ImVec2 s_TopRight = s_At(-c_WallHalfWidth, c_WallNear, c_WallHeight);
            const ImVec2 s_BottomRight = s_At(-c_WallHalfWidth, c_WallNear, 0.f);
            const ImVec2 s_BottomLeft = s_At(c_WallHalfWidth, c_WallNear, 0.f);
            const ImVec2 s_BackLeft = s_At(c_WallHalfWidth, c_WallFar, c_WallHeight);
            const ImVec2 s_BackRight = s_At(-c_WallHalfWidth, c_WallFar, c_WallHeight);
            p_List.AddQuadFilled(s_BackLeft, s_BackRight, s_TopRight, s_TopLeft, White(0.20f * p_Alpha));
            p_List.AddRectFilledMultiColor(
                s_TopLeft, s_BottomRight, White(0.13f * p_Alpha), White(0.13f * p_Alpha), White(0.05f * p_Alpha),
                White(0.05f * p_Alpha)
            );
            p_List.AddQuad(s_TopLeft, s_TopRight, s_BottomRight, s_BottomLeft, White(0.30f * p_Alpha));
        }

        void DrawSkeleton(ImDrawList& p_List, const View& p_View, const FigureLook& p_Look) {
            const ImU32 s_Colour = Colour(p_Look.m_SkeletonColour, p_Look.m_Skeleton);
            ImVec2 s_Points[JointCount];

            for (int i = 0; i < JointCount; ++i) {
                Vec3 p { c_Joints[i][0] * 0.001f, c_Joints[i][1] * 0.001f, c_Joints[i][2] * 0.001f };

                if (i == Head) {
                    Vec3 s_Unused {};
                    Bend(p, s_Unused, p_Look.m_HeadBend);
                }

                s_Points[i] = p_View.Project(p_View.Turn(p));
            }

            for (const auto& [s_From, s_To] : c_SkeletonLines) {
                p_List.AddLine(s_Points[s_From], s_Points[s_To], s_Colour, p_Look.m_SkeletonThickness);
            }
        }

        // Goes with the head when it bends.
        void DrawAimPoint(ImDrawList& p_List, const View& p_View, const FigureLook& p_Look, float p_Em) {
            Vec3 p { 0.f, 0.f, p_Look.m_AimHeight };
            Vec3 s_Unused {};
            Bend(p, s_Unused, p_Look.m_HeadBend);
            const ImVec2 s_Point = p_View.Project(p_View.Turn(p));
            const ImVec2 s_Center(std::floor(s_Point.x) + 0.5f, std::floor(s_Point.y) + 0.5f);
            const float s_Radius = p_Em * 0.42f;
            const ImVec4& a = p_Look.m_Accent;
            const ImU32 s_Accent = ImGui::GetColorU32(ImVec4(a.x, a.y, a.z, p_Look.m_AimPoint));
            const ImU32 s_Dark = ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.55f * p_Look.m_AimPoint));
            p_List.AddCircle(s_Center, s_Radius, s_Dark, 0, 3.5f);
            p_List.AddCircle(s_Center, s_Radius, s_Accent, 0, 1.75f);
            p_List.AddCircleFilled(s_Center, std::max(1.5f, p_Em * 0.09f), White(p_Look.m_AimPoint));
        }
    }

    void DrawFigure(const ImVec2& p_Min, const ImVec2& p_Max, float p_Em, float p_Yaw, const FigureLook& p_Look) {
        ImDrawList& s_List = *ImGui::GetWindowDrawList();
        const View s_View(p_Min, p_Max, p_Yaw);
        const ImVec2 s_Foot = s_View.Project({ 0.f, 0.f, 0.f });

        PlaceVertices(s_View, p_Look.m_HeadBend);
        SortTriangles();
        DrawGround(s_List, s_View, p_Em);

        if (p_Look.m_Tracer > 0.f) {
            s_List.AddLine(ImVec2(s_Foot.x, p_Max.y), s_Foot, Colour(p_Look.m_BoxColour, p_Look.m_Tracer));
        }

        if (p_Look.m_Chams > 0.f) {
            // Two colours on one body, split where the wall's top edge covers it.
            const float s_Split = s_View.Project({ 0.f, c_WallFar, c_WallHeight }).y;
            const std::pair<const float*, ImVec4> s_Halves[] = {
                { p_Look.m_Seen, ImVec4(p_Min.x, p_Min.y, p_Max.x, s_Split) },
                { p_Look.m_Hidden, ImVec4(p_Min.x, s_Split, p_Max.x, p_Max.y) },
            };

            DrawGlow(s_List, p_Min, p_Max, p_Look.m_Seen, p_Look.m_Hidden, s_Split, 0.55f * p_Look.m_Chams);

            for (const auto& [s_Colour, s_Clip] : s_Halves) {
                s_List.PushClipRect(ImVec2(s_Clip.x, s_Clip.y), ImVec2(s_Clip.z, s_Clip.w), true);
                DrawBody(s_List, s_Colour, p_Look.m_Chams, s_Clip.y, s_Clip.w);
                s_List.PopClipRect();
            }

            DrawWall(s_List, s_View, p_Look.m_Chams);
        }
        else {
            DrawBody(s_List, nullptr, 0.f, p_Min.y, p_Max.y);
        }

        if (p_Look.m_Skeleton > 0.f) {
            DrawSkeleton(s_List, s_View, p_Look);
        }

        if (p_Look.m_Box > 0.f) {
            const ImVec2 s_Head = s_View.Project({ 0.f, 0.f, c_BoxHeight });
            const float s_Half = (s_Foot.y - s_Head.y) * c_BoxWidthRatio * 0.5f;
            s_List.AddRect(
                ImVec2(std::floor(s_Foot.x - s_Half), std::floor(s_Head.y)),
                ImVec2(std::floor(s_Foot.x + s_Half), std::floor(s_Foot.y)), Colour(p_Look.m_BoxColour, p_Look.m_Box)
            );
        }

        if (p_Look.m_AimPoint > 0.f) {
            DrawAimPoint(s_List, s_View, p_Look, p_Em);
        }
    }
}
