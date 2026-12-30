#include "MenuAltLane.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <span>
#include <utility>

#include "MenuAltShapes.h"

namespace MenuAlt {
    namespace {
        using Menu::Control;

        constexpr float c_Pi = 3.14159265f;
        constexpr float c_FadePerSecond = 6.f;
        constexpr float c_TurnBack = 9.f; // radians per second, once spin is off

        // Metres from 47. Far enough apart that the ESP boxes don't touch.
        constexpr float c_People[] = { 14.f, 28.f, 43.f, 57.f, 75.f, 98.f, 124.f, 152.f, 184.f };
        constexpr float c_LongestDistance = 200.f; // the largest range either slider has
        constexpr float c_EyeHeight = 1.65f;
        constexpr float c_HeadBoneHeight = 1.653f; // of the mannequin
        constexpr int c_NeckHeight = 1500; // millimetres; the head bends around it, as on the first menu's figure

        // In the game's box ESP (AimAssist.cpp, c_EspBoxHeight and c_EspBoxWidthRatio).
        constexpr float c_BoxHeight = 1.8f;
        constexpr float c_BoxWidthRatio = 0.45f;

        // In font sizes.
        constexpr float c_ZeroX = 2.4f; // 47's place, from the left
        constexpr float c_RightMargin = 2.2f;
        constexpr float c_RulerY = 2.1f;
        constexpr float c_FloorSpace = 1.9f; // under the feet
        constexpr float c_TallestPerson = 8.f;

        constexpr ImVec4 c_Body(0.345f, 0.369f, 0.412f, 1.f);
        constexpr ImVec4 c_BodyBoxed(0.424f, 0.451f, 0.498f, 1.f);
        constexpr ImVec4 c_BodyInRange(0.72f, 0.74f, 0.77f, 1.f);
        constexpr ImVec4 c_Player(0.92f, 0.93f, 0.945f, 1.f);

        // Pairs of joints (SkeletonJoint, BoneRead.h), as the game draws them.
        constexpr std::pair<int, int> c_Bones[] = {
            { 3, 2 }, { 2, 1 }, { 1, 0 }, { 1, 4 }, { 4, 5 }, { 5, 6 }, { 1, 7 }, { 7, 8 }, { 8, 9 },
            { 0, 10 }, { 10, 11 }, { 11, 12 }, { 0, 13 }, { 13, 14 }, { 14, 15 },
        };

        class Lane {
        public:
            Lane(const Area& p_Area, const Menu::Model& p_Model, State& p_State, const Painter& p_Painter) :
                m_Area(p_Area), m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em),
                m_List(*ImGui::GetWindowDrawList()), m_ZeroX(p_Area.m_Min.x + m_Em * c_ZeroX),
                m_PerMetre((p_Area.m_Max.x - m_Em * c_RightMargin - m_ZeroX) / c_LongestDistance),
                m_RulerY(std::round(p_Area.m_Min.y + m_Em * c_RulerY)), m_FloorY(std::round(p_Area.m_Max.y - m_Em * c_FloorSpace)),
                m_BodyScale(std::min(m_FloorY - m_RulerY - m_Em * 0.9f, m_Em * c_TallestPerson) / (c_BoxHeight * 1000.f)) {}

            void Aimbot() const;
            void Visuals() const;
            void Misc() const;

        private:
            struct Marker {
                float m_Metres;
                const char* m_Label;
                ImVec4 m_Colour;
                float m_Hover;
            };

            float X(float p_Metres) const { return m_ZeroX + p_Metres * m_PerMetre; }
            float Up(float p_Metres) const { return m_FloorY - p_Metres * 1000.f * m_BodyScale; }
            float Shows(Shown p_Part) const { return Ease(m_State.m_Shown[static_cast<int>(p_Part)]); }
            float Hover(Control p_Control) const { return m_State.m_Controls[static_cast<int>(p_Control)].m_Hover; }
            // 1 within the distance. Fades over a metre and a half, so dragging a slider doesn't flicker.
            static float Within(float p_Metres, float p_Limit) { return std::clamp((p_Limit - p_Metres) / 1.5f + 1.f, 0.f, 1.f); }

            // Turned clockwise around p_Pivot (millimetres), scaled, and moved so that the shape's origin is at p_Pos.
            void Shape(
                std::span<const Shapes::Point> p_Shape, const ImVec2& p_Pos, float p_Scale, ImU32 p_Colour, float p_Angle = 0.f,
                const ImVec2& p_Pivot = ImVec2(0.f, 0.f)
            ) const;
            void Player() const;
            void Floor() const;
            void Ruler(std::span<const Marker> p_Markers) const;
            void SpinDrawing(const Area& p_Area) const;
            void LookDownDrawing(const Area& p_Area) const;
            void Reading(const ImVec2& p_Pos, const char* p_Value, const char* p_Meaning, float p_On) const;

            const Area m_Area;
            const Menu::Model& m_Model;
            State& m_State;
            const Painter& m_Painter;
            const float m_Em;
            ImDrawList& m_List;
            const float m_ZeroX;
            const float m_PerMetre;
            const float m_RulerY;
            const float m_FloorY;
            const float m_BodyScale; // pixels per millimetre
        };

        void Lane::Shape(
            std::span<const Shapes::Point> p_Shape, const ImVec2& p_Pos, float p_Scale, ImU32 p_Colour, float p_Angle, const ImVec2& p_Pivot
        ) const {
            const float s_Sin = std::sin(p_Angle);
            const float s_Cos = std::cos(p_Angle);

            for (const Shapes::Point& s_Point : p_Shape) {
                const float s_X = static_cast<float>(s_Point.x) - p_Pivot.x;
                const float s_Y = static_cast<float>(s_Point.y) - p_Pivot.y;
                m_List.PathLineTo(ImVec2(
                    p_Pos.x + (p_Pivot.x + s_X * s_Cos - s_Y * s_Sin) * p_Scale, p_Pos.y + (p_Pivot.y + s_X * s_Sin + s_Y * s_Cos) * p_Scale
                ));
            }

            m_List.PathFillConcave(p_Colour);
        }

        void Lane::Player() const {
            const ImVec2 s_Pos(m_ZeroX, m_FloorY);
            m_List.AddLine(
                ImVec2(s_Pos.x - 5.f * m_BodyScale, Up(1.45f)), ImVec2(s_Pos.x - 5.f * m_BodyScale, Up(1.60f)), Paint(c_Player), 112.f * m_BodyScale
            );
            Shape(Shapes::c_SideBody, s_Pos, m_BodyScale, Paint(c_Player));
            Shape(Shapes::c_SideHead, s_Pos, m_BodyScale, Paint(c_Player));
        }

        void Lane::Floor() const {
            m_List.AddRectFilled(
                ImVec2(m_Area.m_Min.x + m_Em, m_FloorY), ImVec2(m_Area.m_Max.x - m_Em, m_FloorY + 1.f), Paint(Shade::c_White, 0.4f)
            );
            const char* c_Note = "Example crowd";
            m_Painter.Text(
                ImVec2(m_Area.m_Max.x - m_Em - m_Painter.TextWidth(c_Note), m_FloorY), m_Area.m_Max.y - m_FloorY,
                Paint(Shade::c_White, 0.72f), c_Note
            );
        }

        // One bar per distance, filled like a slider, and a line down to the floor where it ends.
        void Lane::Ruler(std::span<const Marker> p_Markers) const {
            const float s_Bar = std::max(2.f, std::round(m_Em * 0.26f));
            const float s_Gap = std::max(1.f, std::round(m_Em * 0.1f));
            const float s_TextY = m_Area.m_Min.y + m_Em * 0.35f;
            const float s_TextHeight = m_Em * 1.5f;
            const float s_Right = m_Area.m_Max.x - m_Em;
            std::pair<float, float> s_Taken[2]; // where the markers' names are
            int s_TakenCount = 0;
            float s_Y = m_RulerY;

            for (const Marker& s_Marker : p_Markers) {
                const float s_X = std::round(X(s_Marker.m_Metres));
                const float s_Line = std::max(1.f, std::round(m_Em * (0.07f + 0.09f * s_Marker.m_Hover)));
                m_List.AddRectFilled(ImVec2(m_ZeroX, s_Y), ImVec2(X(c_LongestDistance), s_Y + s_Bar), Paint(Shade::c_White, 0.16f));
                m_List.AddRectFilled(ImVec2(m_ZeroX, s_Y), ImVec2(s_X, s_Y + s_Bar), Paint(s_Marker.m_Colour));
                m_List.AddRectFilled(ImVec2(s_X, s_Y), ImVec2(s_X + s_Line, m_FloorY), Paint(s_Marker.m_Colour, 0.75f + 0.25f * s_Marker.m_Hover));
                s_Y += s_Bar + s_Gap;

                // The name ends or starts at its line, clear of the one before.
                char s_Text[48];
                snprintf(s_Text, sizeof(s_Text), "%s %.0f m", s_Marker.m_Label, s_Marker.m_Metres);
                const float s_Width = m_Painter.TextWidth(s_Text, m_Painter.m_Fonts.m_Bold);
                float s_TextX = std::min(s_X, s_Right - s_Width);

                if (s_TakenCount > 0) {
                    s_TextX = std::max(s_TextX, s_Taken[0].second + m_Em);
                }
                else if (p_Markers.size() > 1) {
                    s_TextX = std::max(s_X - s_Width, m_ZeroX);
                }

                s_Taken[s_TakenCount++] = { s_TextX, s_TextX + s_Width };
                m_Painter.Text(
                    ImVec2(s_TextX, s_TextY), s_TextHeight, Paint(Shade::c_White, 0.85f + 0.15f * s_Marker.m_Hover), s_Text,
                    m_Painter.m_Fonts.m_Bold
                );
            }

            for (const int s_Metres : { 0, 50, 100, 150, 200 }) {
                char s_Text[16];
                snprintf(s_Text, sizeof(s_Text), "%d m", s_Metres);
                const float s_Width = m_Painter.TextWidth(s_Text);
                const float s_X = std::min(X(static_cast<float>(s_Metres)) - s_Width * 0.5f, s_Right - s_Width);
                const bool s_Free = std::none_of(s_Taken, s_Taken + s_TakenCount, [&](const auto& p_Name) {
                    return s_X < p_Name.second + m_Em * 0.6f && s_X + s_Width > p_Name.first - m_Em * 0.6f;
                });

                if (s_Free) {
                    m_Painter.Text(ImVec2(s_X, s_TextY), s_TextHeight, Paint(Shade::c_White, 0.72f), s_Text);
                }
            }
        }

        // From the side: the cone, how far it reaches, and where on the head it aims.
        void Lane::Aimbot() const {
            const float s_On = Shows(Shown::Aim);
            const float s_Range = m_Model.m_AimRange.m_Value;
            const float s_RangeX = X(s_Range);
            const ImVec4 s_Colour = Mix(Faded(Shade::c_White, 0.55f), m_Painter.m_Theme.m_AccentOnDark, s_On);
            const ImVec2 s_Eye(m_ZeroX + 60.f * m_BodyScale, Up(c_EyeHeight));

            const float s_Spread = (s_RangeX - s_Eye.x) * std::tan(m_Model.m_AimFov.m_Value * c_Pi / 180.f);
            const float s_ConeHover = Hover(Control::AimFov);
            m_List.PushClipRect(ImVec2(s_Eye.x, m_RulerY), ImVec2(s_RangeX, m_FloorY), true);
            m_List.AddTriangleFilled(
                s_Eye, ImVec2(s_RangeX, s_Eye.y - s_Spread), ImVec2(s_RangeX, s_Eye.y + s_Spread),
                Paint(s_Colour, std::lerp(0.16f, 0.26f, s_On) + 0.16f * s_ConeHover)
            );

            for (const float s_Side : { -1.f, 1.f }) {
                m_List.AddLine(
                    s_Eye, ImVec2(s_RangeX, s_Eye.y + s_Spread * s_Side), Paint(s_Colour, 0.8f), std::max(1.f, m_Em * (0.07f + 0.07f * s_ConeHover))
                );
            }

            m_List.PopClipRect();

            const float s_AimHeight = m_Model.m_HeadBone ? c_HeadBoneHeight + m_Model.m_BoneOffset.m_Value : m_Model.m_HeadHeight.m_Value;
            const float s_AimHover = std::max(Hover(Control::BoneOffset), Hover(Control::HeadHeight));

            for (const float s_Metres : c_People) {
                const float s_Reached = Within(s_Metres, s_Range);
                Shape(Shapes::c_Front, ImVec2(X(s_Metres), m_FloorY), m_BodyScale, Paint(Mix(c_Body, c_BodyInRange, s_Reached)));
            }

            for (const float s_Metres : c_People) {
                const float s_Reached = Within(s_Metres, s_Range);

                if (s_Reached <= 0.f) {
                    break;
                }

                const ImVec2 s_Aim(std::floor(X(s_Metres)) + 0.5f, std::floor(Up(s_AimHeight)) + 0.5f);
                const float s_Radius = m_Em * 0.62f;

                // The nearest one is who it turns to.
                if (s_Metres == c_People[0] && s_On > 0.f) {
                    m_List.AddLine(
                        s_Eye, ImVec2(s_Aim.x - s_Radius, s_Aim.y), Paint(s_Colour, s_On * s_Reached), std::max(1.5f, m_Em * 0.13f)
                    );
                }

                // Around the head, so the head stays visible.
                m_List.AddCircle(
                    s_Aim, s_Radius, Paint(Mix(Shade::c_White, m_Painter.m_Theme.m_AccentOnDark, s_On), s_Reached), 0,
                    std::max(1.5f, m_Em * (0.13f + 0.08f * s_AimHover))
                );
            }

            Floor();
            Player();
            const Marker s_Marker[] = { { s_Range, "Range", s_Colour, Hover(Control::AimRange) } };
            Ruler(s_Marker);

            char s_Text[48];
            snprintf(s_Text, sizeof(s_Text), "FOV %.0f deg to each side", m_Model.m_AimFov.m_Value);
            m_Painter.Text(
                ImVec2(m_Area.m_Min.x + m_Em, m_FloorY), m_Area.m_Max.y - m_FloorY, Paint(Shade::c_White, 0.78f + 0.22f * s_ConeHover), s_Text
            );
        }

        // Who gets a box, a line and a skeleton at these distances.
        void Lane::Visuals() const {
            const float s_On = Shows(Shown::Box);
            const float s_Tracers = Shows(Shown::Tracers);
            const float s_Skeleton = Shows(Shown::Skeleton);
            const float s_Distance = m_Model.m_EspDistance.m_Value;
            const float s_SkeletonDistance = std::min(m_Model.m_SkeletonRange.m_Value, s_Distance);
            const float* s_Box = m_Model.m_BoxColour;
            const float* s_Bone = m_Model.m_SkeletonColour;
            const ImVec4 s_BoxColour(s_Box[0], s_Box[1], s_Box[2], s_Box[3]);
            const ImVec4 s_BoneColour(s_Bone[0], s_Bone[1], s_Bone[2], s_Bone[3]);
            const float s_Half = c_BoxHeight * c_BoxWidthRatio * 500.f * m_BodyScale;

            for (const float s_Metres : c_People) {
                const float s_X = std::round(X(s_Metres));
                const float s_Boxed = Within(s_Metres, s_Distance) * s_On;
                Shape(Shapes::c_Front, ImVec2(s_X, m_FloorY), m_BodyScale, Paint(Mix(c_Body, c_BodyBoxed, s_Boxed)));
            }

            Floor();

            for (const float s_Metres : c_People) {
                const float s_X = std::round(X(s_Metres));
                const float s_Boxed = Within(s_Metres, s_Distance) * s_On;

                if (s_Boxed <= 0.f) {
                    break;
                }

                // In the game the lines come from the bottom of the screen.
                if (s_Tracers > 0.f) {
                    m_List.AddLine(ImVec2(m_ZeroX, m_Area.m_Max.y), ImVec2(s_X, m_FloorY), Paint(s_BoxColour, s_Boxed * s_Tracers), 1.f);
                }

                if (const float s_Bones = Within(s_Metres, s_SkeletonDistance) * s_Skeleton; s_Bones > 0.f) {
                    for (const auto& [s_From, s_To] : c_Bones) {
                        const auto s_At = [&](int p_Joint) {
                            const Shapes::Point& s_Point = Shapes::c_Joints[p_Joint];
                            return ImVec2(s_X + static_cast<float>(s_Point.x) * m_BodyScale, m_FloorY + static_cast<float>(s_Point.y) * m_BodyScale);
                        };
                        m_List.AddLine(
                            s_At(s_From), s_At(s_To), Paint(s_BoneColour, s_Bones), static_cast<float>(m_Model.m_SkeletonThickness.m_Value)
                        );
                    }
                }

                m_List.AddRect(
                    ImVec2(std::floor(s_X - s_Half), std::floor(Up(c_BoxHeight))), ImVec2(std::floor(s_X + s_Half), m_FloorY),
                    Paint(s_BoxColour, s_Boxed)
                );
            }

            Player();
            const ImVec4 s_Off = Faded(Shade::c_White, 0.55f);
            const Marker s_Markers[] = {
                { s_SkeletonDistance, "Skeleton", Mix(s_Off, s_BoneColour, s_Skeleton), Hover(Control::SkeletonRange) },
                { s_Distance, "Boxes", Mix(s_Off, s_BoxColour, s_On), Hover(Control::EspDistance) },
            };
            Ruler(s_Markers);
        }

        void Lane::Reading(const ImVec2& p_Pos, const char* p_Value, const char* p_Meaning, float p_On) const {
            const float s_Alpha = std::lerp(0.62f, 1.f, p_On);
            m_Painter.Text(p_Pos, m_Em * 2.4f, Paint(Shade::c_White, s_Alpha), p_Value, m_Painter.m_Fonts.m_Bold, 1.95f);
            m_Painter.Text(ImVec2(p_Pos.x, p_Pos.y + m_Em * 2.5f), m_Em * 1.4f, Paint(Shade::c_White, 0.78f), p_Meaning);
        }

        // From above, turning as fast as in the game.
        void Lane::SpinDrawing(const Area& p_Area) const {
            const float s_On = Shows(Shown::Spin);
            const float s_Radius = p_Area.Height() * 0.5f - m_Em * 0.9f;
            const ImVec2 s_Center(std::round(p_Area.m_Min.x + s_Radius + m_Em * 1.4f), std::round((p_Area.m_Min.y + p_Area.m_Max.y) * 0.5f));
            const ImVec4 s_Colour = Mix(Faded(Shade::c_White, 0.55f), m_Painter.m_Theme.m_AccentOnDark, s_On);
            const float s_Scale = s_Radius * 1.45f / 580.f; // shoulder to shoulder, millimetres
            m_List.AddCircle(s_Center, s_Radius, Paint(Shade::c_White, 0.3f), 64, 1.f);

            // Where he faces.
            const float s_Angle = m_State.m_Yaw;
            const auto s_At = [&](float p_Distance, float p_Turn) {
                const float s_Direction = s_Angle + p_Turn;
                return ImVec2(s_Center.x + std::sin(s_Direction) * p_Distance, s_Center.y - std::cos(s_Direction) * p_Distance);
            };
            m_List.PathArcTo(s_Center, s_Radius, s_Angle - c_Pi * 0.5f - 0.35f, s_Angle - c_Pi * 0.5f + 0.35f, 16);
            m_List.PathStroke(Paint(s_Colour), 0, std::max(2.f, m_Em * 0.24f));
            m_List.AddLine(s_At(s_Radius * 0.52f, 0.f), s_At(s_Radius, 0.f), Paint(s_Colour), std::max(1.5f, m_Em * 0.13f));

            Shape(Shapes::c_Top, s_Center, s_Scale, Paint(Mix(c_BodyBoxed, c_BodyInRange, s_On)), s_Angle);
            m_List.AddCircleFilled(s_Center, 95.f * s_Scale, Paint(c_Player));

            const float s_DegreesPerSecond = m_Model.m_SpinSpeed.m_Value;
            char s_Value[24];
            char s_Meaning[48];
            snprintf(s_Value, sizeof(s_Value), "%.0f deg/s", s_DegreesPerSecond);
            snprintf(s_Meaning, sizeof(s_Meaning), "%.1f turns a second", s_DegreesPerSecond / 360.f);
            Reading(ImVec2(s_Center.x + s_Radius + m_Em * 1.6f, s_Center.y - m_Em * 2.f), s_Value, s_Meaning, s_On);
        }

        // From the side: straight ahead, and where the head points.
        void Lane::LookDownDrawing(const Area& p_Area) const {
            const float s_On = Shows(Shown::LookDown);
            const float s_Angle = m_Model.m_LookDownAngle.m_Value * c_Pi / 180.f;
            const float s_Bend = s_Angle * s_On;
            constexpr float c_Top = 1840.f; // millimetres that fit
            constexpr float c_Bottom = 1190.f;
            const float s_Scale = p_Area.Height() / (c_Top - c_Bottom);
            const ImVec2 s_Pos(std::round(p_Area.m_Min.x + m_Em * 3.f), p_Area.m_Min.y + c_Top * s_Scale);
            const ImVec4 s_Colour = Mix(Faded(Shade::c_White, 0.55f), m_Painter.m_Theme.m_AccentOnDark, s_On);

            m_List.PushClipRect(p_Area.m_Min, p_Area.m_Max, true);
            // The neck is a straight piece between the collar and the skull, so it holds the two together at any angle.
            const ImVec2 s_Neck(0.f, -static_cast<float>(c_NeckHeight));
            Shape(Shapes::c_SideHead, s_Pos, s_Scale, Paint(c_Player), s_Bend, s_Neck);
            constexpr float c_SkullBase = 95.f; // above the joint
            const ImVec2 s_Collar(s_Pos.x - 8.f * s_Scale, s_Pos.y + (s_Neck.y + 40.f) * s_Scale);
            const ImVec2 s_Skull(
                s_Pos.x + (c_SkullBase * std::sin(s_Bend) - 8.f * std::cos(s_Bend)) * s_Scale,
                s_Pos.y + (s_Neck.y - c_SkullBase * std::cos(s_Bend) - 8.f * std::sin(s_Bend)) * s_Scale
            );
            m_List.AddLine(s_Collar, s_Skull, Paint(c_Player), 112.f * s_Scale);
            Shape(Shapes::c_SideBody, s_Pos, s_Scale, Paint(Mix(c_BodyBoxed, c_BodyInRange, s_On)));

            // From the eyes, which move with the head.
            constexpr float c_EyeForward = 95.f;
            constexpr float c_EyeUp = 155.f; // above the neck joint
            const ImVec2 s_Eye(
                s_Pos.x + (c_EyeForward * std::cos(s_Bend) + c_EyeUp * std::sin(s_Bend)) * s_Scale,
                s_Pos.y + (s_Neck.y + c_EyeForward * std::sin(s_Bend) - c_EyeUp * std::cos(s_Bend)) * s_Scale
            );
            const float s_Reach = m_Em * 3.7f;
            const auto s_At = [&](float p_Down) {
                return ImVec2(s_Eye.x + std::cos(p_Down) * s_Reach, s_Eye.y + std::sin(p_Down) * s_Reach);
            };
            m_List.AddLine(s_Eye, s_At(0.f), Paint(Shade::c_White, 0.45f), 1.f);
            m_List.AddLine(s_Eye, s_At(s_Angle), Paint(s_Colour), std::max(1.5f, m_Em * 0.13f));

            if (s_Angle > 0.02f) {
                m_List.PathArcTo(s_Eye, s_Reach - m_Em * 0.6f, 0.f, s_Angle, 24);
                m_List.PathStroke(Paint(s_Colour), 0, std::max(2.f, m_Em * 0.24f));
            }

            m_List.PopClipRect();

            char s_Value[24];
            snprintf(s_Value, sizeof(s_Value), "%.0f deg", m_Model.m_LookDownAngle.m_Value);
            Reading(
                ImVec2(std::round(s_Pos.x + m_Em * 9.5f), (p_Area.m_Min.y + p_Area.m_Max.y) * 0.5f - m_Em * 2.f), s_Value,
                "below straight ahead", s_On
            );
        }

        void Lane::Misc() const {
            const float s_Middle = std::round(m_Area.m_Min.x + m_Area.Width() * 0.47f);
            SpinDrawing({ m_Area.m_Min, ImVec2(s_Middle, m_Area.m_Max.y) });
            m_List.AddRectFilled(
                ImVec2(s_Middle, m_Area.m_Min.y + m_Em), ImVec2(s_Middle + 1.f, m_Area.m_Max.y - m_Em), Paint(Shade::c_White, 0.2f)
            );
            LookDownDrawing({ ImVec2(s_Middle + m_Em, m_Area.m_Min.y), m_Area.m_Max });
        }

        void Update(const Menu::Model& m, State& p_State, const Painter& p_Painter) {
            const auto s_Show = [&](Shown p_Part, bool p_On) {
                float& s_Value = p_State.m_Shown[static_cast<int>(p_Part)];
                const float s_Target = p_On ? 1.f : 0.f;
                s_Value = p_Painter.m_Still ? s_Target : Approach(s_Value, s_Target, p_Painter.m_Step * c_FadePerSecond);
            };
            s_Show(Shown::Aim, m.m_Aimbot);
            s_Show(Shown::Box, m.m_Esp);
            s_Show(Shown::Tracers, m.m_Esp && m.m_Tracers);
            s_Show(Shown::Skeleton, m.m_Esp && m.m_Skeleton);
            s_Show(Shown::Spin, m.m_Spin);
            s_Show(Shown::LookDown, m.m_LookDown);

            if (p_Painter.m_Still) {
                p_State.m_Yaw = 0.f;
            }
            else if (m.m_Spin) {
                p_State.m_Yaw += m.m_SpinSpeed.m_Value * c_Pi / 180.f * p_Painter.m_Step;
                p_State.m_Yaw = std::remainder(p_State.m_Yaw, c_Pi * 2.f);
            }
            else {
                p_State.m_Yaw = Approach(p_State.m_Yaw, 0.f, c_TurnBack * p_Painter.m_Step);
            }
        }
    }

    void DrawLane(const Area& p_Area, const Menu::Model& p_Model, State& p_State, const Painter& p_Painter) {
        Update(p_Model, p_State, p_Painter);
        ImGui::PushClipRect(p_Area.m_Min, p_Area.m_Max, true);
        const Lane s_Lane(p_Area, p_Model, p_State, p_Painter);

        switch (p_Model.m_Tab) {
            case Menu::Tab::Aimbot:
                s_Lane.Aimbot();
                break;
            case Menu::Tab::Esp:
                s_Lane.Visuals();
                break;
            default:
                s_Lane.Misc();
                break;
        }

        ImGui::PopClipRect();
    }
}
