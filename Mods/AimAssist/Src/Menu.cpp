#include "Menu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "MenuFigure.h"

namespace Menu {
    namespace {
        constexpr float c_OpenSeconds = 0.18f;
        constexpr float c_ContentSeconds = 0.15f;
        constexpr float c_FigureFade = 5.f; // per second
        constexpr float c_MaxStep = 0.05f; // a hitch, or the menu back after F11, doesn't skip an animation
        constexpr float c_MinAlpha = 0.02f; // ImGui skips a window at 0

        constexpr float c_TurnSpeed = 0.42f; // radians per second, the figure by itself
        constexpr float c_TurnPerPixel = 0.011f;
        constexpr float c_TurnRest = 1.5f; // seconds after a drag
        constexpr float c_Pi = 3.14159265f;
        constexpr float c_HeadBoneHeight = 1.65f; // of the figure

        // In font sizes. The SDK scales the font with the resolution, so the window follows.
        constexpr float c_Rounding = 0.9f;
        constexpr float c_PopupRounding = 0.6f;
        constexpr float c_SidebarWidth = 4.f;
        constexpr float c_Padding = 1.2f;
        constexpr float c_HeaderHeight = 3.6f;
        constexpr float c_FooterHeight = 2.5f;
        constexpr float c_TitleHeight = 2.f;
        constexpr float c_LabelWidth = 8.6f;
        constexpr float c_ValueWidth = 4.9f;
        constexpr float c_SlideDistance = 0.5f;
        constexpr float c_WindowWidth = 68.f; // with the figure
        constexpr float c_WindowHeight = 33.f;
        constexpr float c_FigureWidth = 16.5f; // of its panel
        constexpr float c_PanelGap = 0.7f;
        constexpr float c_ColumnGap = 0.9f;
        constexpr float c_RowGap = 0.32f;

        constexpr float c_QuietAlpha = 0.66f; // white text that steps back
        constexpr ImVec4 c_Amber(1.f, 0.72f, 0.25f, 1.f); // something is wrong

        // The white knob on the accent stays visible between these luminances.
        constexpr float c_MinAccentLuminance = 0.08f;
        constexpr float c_MaxAccentLuminance = 0.40f;

        // Material icons, merged into every SDK font.
        constexpr const char* c_TabNames[c_TabCount] = { "Aimbot", "Visuals", "Misc" };
        constexpr const char* c_TabIcons[c_TabCount] = { "\xee\x86\xb3", "\xee\xa3\xb4", "\xee\x90\xa9" };
        constexpr const char* c_WarningIcon = "\xee\x80\x82";

        // Luminance is linear in RGB, so scaling toward black or mixing toward white lands on the limit exactly.
        void ClampLuminance(float p_Rgb[3]) {
            const float s_Luminance = 0.2126f * p_Rgb[0] + 0.7152f * p_Rgb[1] + 0.0722f * p_Rgb[2];

            if (s_Luminance > c_MaxAccentLuminance) {
                for (int i = 0; i < 3; ++i) {
                    p_Rgb[i] *= c_MaxAccentLuminance / s_Luminance;
                }
            }
            else if (s_Luminance < c_MinAccentLuminance) {
                const float s_Mix = (c_MinAccentLuminance - s_Luminance) / (1.f - s_Luminance);

                for (int i = 0; i < 3; ++i) {
                    p_Rgb[i] += (1.f - p_Rgb[i]) * s_Mix;
                }
            }
        }

        // Only does the maths when the picked colour changed.
        void UpdateTheme(const float p_Accent[3], State& p_State) {
            if (std::equal(p_Accent, p_Accent + 3, p_State.m_PickedAccent)) {
                return;
            }

            float s_Rgb[3];

            for (int i = 0; i < 3; ++i) {
                p_State.m_PickedAccent[i] = p_Accent[i];
                s_Rgb[i] = p_Accent[i];
            }

            ClampLuminance(s_Rgb);
            p_State.m_Theme.m_Accent = ImVec4(s_Rgb[0], s_Rgb[1], s_Rgb[2], 1.f);
            p_State.m_Theme.m_AccentHovered = ImVec4(
                std::min(s_Rgb[0] * 1.25f, 1.f), std::min(s_Rgb[1] * 1.25f, 1.f), std::min(s_Rgb[2] * 1.25f, 1.f), 1.f
            );
        }

        // Where the window goes so that all of it shows. One the user keeps on another monitor is left alone.
        ImVec2 KeepOnScreen(const ImVec2& p_Pos, const ImVec2& p_Size, const ImGuiViewport& p_Viewport) {
            const ImVec2 s_Min = p_Viewport.WorkPos;
            const ImVec2 s_Max(s_Min.x + p_Viewport.WorkSize.x, s_Min.y + p_Viewport.WorkSize.y);

            if (p_Pos.x < s_Min.x || p_Pos.y < s_Min.y || p_Pos.x >= s_Max.x || p_Pos.y >= s_Max.y) {
                return p_Pos;
            }

            return ImVec2(
                std::max(s_Min.x, std::min(p_Pos.x, s_Max.x - p_Size.x)), std::max(s_Min.y, std::min(p_Pos.y, s_Max.y - p_Size.y))
            );
        }

        // One frame of the open menu: the model's values through the painter's controls, in columns of rows.
        class Frame {
        public:
            Frame(Model& p_Model, State& p_State, const Painter& p_Painter) :
                m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em) {}

            void Draw(const ImVec2& p_Min, const ImVec2& p_Max);

        private:
            void DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawHeader(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawContent(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawFooter(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawFigurePanel(const ImVec2& p_Min, const ImVec2& p_Max);

            // The figure's own button and everything it shows.
            FigureLook UpdateFigure(const ImVec2& p_Min, const ImVec2& p_Max);

            void DrawColumns();

            // The rows, by subject.
            void TargetingRows();
            void MovementRows();
            void WeaponRows();
            void EspRows();
            void SkeletonRows();
            void ChamsRows();
            void AntiAimRows();
            void AppearanceRows();
            void KeyRows();
            void BuildText();

            void BeginColumn(float p_X, float p_Width);
            void Title(const char* p_Text);

            ControlAnim& Anim(Control p_Control) { return m_State.m_Controls[static_cast<int>(p_Control)]; }

            void Report(Control p_Control, bool p_Changed) {
                if (p_Changed) {
                    m_Model.MarkChanged(p_Control);
                }
            }

            Row NextRow() {
                const Row s_Row {
                    ImVec2(m_X, m_Y), m_Width, std::round(m_Em * c_RowHeight), m_Em * c_RowPadding, m_Em * c_LabelWidth,
                    m_Em * c_ValueWidth
                };
                m_Y += s_Row.m_Height + std::round(m_Em * c_RowGap);
                m_Bottom = std::max(m_Bottom, m_Y);
                return s_Row;
            }

            void Toggle(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Tooltip) {
                Report(p_Control, m_Painter.Toggle(NextRow(), p_Label, p_Value, Anim(p_Control)));
                Tooltip(p_Tooltip);
            }

            template<typename T>
            void Slider(
                Control p_Control, const char* p_Label, Ranged<T>& p_Value, const char* p_Format, const char* p_Tooltip = ""
            ) {
                Report(p_Control, m_Painter.Slider(
                    NextRow(), p_Label, p_Value.m_Value, p_Value.m_Min, p_Value.m_Max, p_Format, Anim(p_Control)
                ));
                Tooltip(p_Tooltip);
            }

            void Colour(Control p_Control, const char* p_Label, float* p_Rgba) {
                Report(p_Control, m_Painter.Colour(NextRow(), p_Label, p_Rgba, true));
            }

            static void Tooltip(const char* p_Text) {
                if (*p_Text) {
                    ImGui::SetItemTooltip("%s", p_Text);
                }
            }

            // What is wrong with the row above.
            void Note(const char* p_Text) {
                if (*p_Text) {
                    const float s_Padding = m_Em * c_RowPadding;
                    m_Y += m_Painter.Note(
                        ImVec2(m_X + s_Padding, m_Y), m_Width - s_Padding, ImGui::GetColorU32(c_Amber), p_Text
                    ) + m_Em * 0.45f;
                    m_Bottom = std::max(m_Bottom, m_Y);
                }
            }

            void KeyRow(const char* p_Key, const char* p_Text) {
                const Row s_Row = NextRow();
                m_Painter.RowPane(s_Row, 0.f);
                m_Painter.Label(ImVec2(s_Row.Left(), s_Row.m_Pos.y), s_Row.m_Height, Painter::White(c_LabelAlpha), p_Text);
                m_Painter.Key(s_Row, s_Row.Right(), p_Key);
            }

            Model& m_Model;
            State& m_State;
            const Painter& m_Painter;
            const float m_Em;

            ImVec2 m_Origin; // top left of the page
            float m_PageWidth = 0.f;
            float m_X = 0.f; // the column
            float m_Width = 0.f;
            float m_Y = 0.f; // where the next row goes
            float m_Bottom = 0.f; // of the longest column
        };

        void Frame::Draw(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Rounding = ImGui::GetStyle().WindowRounding;
            const float s_Opacity = m_Model.m_Opacity.m_Value;
            const float s_FigureX = std::round(p_Max.x - m_Em * c_FigureWidth);
            const float s_MainRight = std::round(s_FigureX - m_Em * c_PanelGap);

            if (m_State.m_Detached) {
                // Its own OS window has no see-through parts.
                s_List->AddRectFilled(p_Min, p_Max, IM_COL32(10, 10, 12, 255));
            }

            m_Painter.Glass(p_Min, ImVec2(s_MainRight, p_Max.y), s_Rounding, s_Opacity);
            m_Painter.Glass(ImVec2(s_FigureX, p_Min.y), p_Max, s_Rounding, s_Opacity);

            const float s_Left = p_Min.x + m_Em * c_SidebarWidth;
            const float s_Right = s_MainRight - m_Em * c_Padding;
            const float s_ContentY = std::round(p_Min.y + m_Em * c_HeaderHeight);
            const float s_FooterY = std::round(p_Max.y - m_Em * c_FooterHeight);

            DrawSidebar(p_Min, ImVec2(s_Left, p_Max.y));
            DrawHeader(ImVec2(s_Left, p_Min.y), ImVec2(s_Right, s_ContentY));
            DrawContent(ImVec2(s_Left, s_ContentY), ImVec2(s_Right, s_FooterY));
            DrawFooter(ImVec2(s_Left, s_FooterY), ImVec2(s_Right, p_Max.y));
            DrawFigurePanel(ImVec2(s_FigureX, p_Min.y), p_Max);
        }

        // Icons in a dark capsule. The page's name is in the tooltip and in the header.
        void Frame::DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Size = std::round(m_Em * 2.3f);
            const float s_Gap = std::round(m_Em * 0.35f);
            const float s_Inset = std::round(m_Em * 0.25f);
            const float s_X = std::round((p_Min.x + p_Max.x - s_Size) * 0.5f);
            const float s_Y = std::round(p_Min.y + m_Em * c_HeaderHeight);

            ImGui::PushFont(m_Painter.m_Fonts.m_Black, ImGui::GetStyle().FontSizeBase * 1.35f);
            const float s_LogoWidth = ImGui::CalcTextSize("HH").x;
            m_Painter.Label(
                ImVec2((p_Min.x + p_Max.x - s_LogoWidth) * 0.5f, p_Min.y), m_Em * c_HeaderHeight, Painter::White(0.95f), "HH"
            );
            ImGui::PopFont();

            const ImVec2 s_CapsuleMin(s_X - s_Inset, s_Y);
            const ImVec2 s_CapsuleMax(
                s_X + s_Size + s_Inset, s_Y + s_Inset * 2.f + s_Size * c_TabCount + s_Gap * (c_TabCount - 1)
            );
            const float s_Rounding = (s_CapsuleMax.x - s_CapsuleMin.x) * 0.5f;
            s_List->AddRectFilled(s_CapsuleMin, s_CapsuleMax, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.34f)), s_Rounding);
            s_List->AddRect(s_CapsuleMin, s_CapsuleMax, Painter::White(0.09f), s_Rounding);

            for (int i = 0; i < c_TabCount; ++i) {
                const ImVec2 s_Pos(s_X, s_Y + s_Inset + (s_Size + s_Gap) * static_cast<float>(i));
                ControlAnim& s_Anim = m_State.m_Tabs[i];
                const float s_On = Ease(s_Anim.m_On);
                const ImVec2 s_Center(s_Pos.x + s_Size * 0.5f, s_Pos.y + s_Size * 0.5f);
                s_List->AddCircleFilled(s_Center, s_Size * 0.5f, m_Painter.Accent(s_On));

                ImGui::SetCursorScreenPos(s_Pos);

                if (ImGui::InvisibleButton(c_TabNames[i], ImVec2(s_Size, s_Size), ImGuiButtonFlags_EnableNav) &&
                    static_cast<int>(m_Model.m_Tab) != i) {
                    m_Model.m_Tab = static_cast<Tab>(i);
                    m_Model.MarkChanged(Control::Tab);
                    m_State.m_Content = 0.f;
                }

                Tooltip(c_TabNames[i]);
                m_Painter.Animate(s_Anim, static_cast<int>(m_Model.m_Tab) == i ? 1.f : 0.f, ImGui::IsItemHovered());
                m_Painter.Label(
                    ImVec2(s_Center.x - ImGui::CalcTextSize(c_TabIcons[i]).x * 0.5f, s_Pos.y), s_Size,
                    Painter::White(std::lerp(0.6f, 1.f, std::max(s_On, s_Anim.m_Hover))), c_TabIcons[i]
                );
            }
        }

        void Frame::DrawHeader(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImGui::PushFont(m_Painter.m_Fonts.m_Black, ImGui::GetStyle().FontSizeBase * 1.35f);
            m_Painter.Label(p_Min, p_Max.y - p_Min.y, Painter::White(0.97f), c_TabNames[static_cast<int>(m_Model.m_Tab)]);
            ImGui::PopFont();
        }

        void Frame::DrawContent(const ImVec2& p_Min, const ImVec2& p_Max) {
            // Flattened: the keyboard moves from the sidebar straight to the controls. A little wider than the rows, so the
            // glow of a switch at the edge isn't cut.
            const float s_Bleed = std::round(m_Em * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(p_Min.x - s_Bleed, p_Min.y));
            ImGui::BeginChild(
                "##tab", ImVec2(p_Max.x - p_Min.x + s_Bleed * 2.f, p_Max.y - p_Min.y), ImGuiChildFlags_NavFlattened,
                ImGuiWindowFlags_NoBackground
            );

            const int s_FirstVertex = ImGui::GetWindowDrawList()->VtxBuffer.Size;

            if (m_State.m_Content == 0.f) {
                ImGui::SetScrollY(0.f);
            }

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * std::max(Ease(m_State.m_Content), c_MinAlpha));

            m_Origin = ImGui::GetCursorScreenPos();
            m_Origin.x += s_Bleed;
            m_PageWidth = p_Max.x - p_Min.x;
            m_Bottom = m_Origin.y;

            DrawColumns();

            // For the scroll range.
            ImGui::SetCursorScreenPos(ImVec2(m_Origin.x, m_Bottom));
            ImGui::Dummy(ImVec2(0.f, 0.f));
            ImGui::PopStyleVar();

            // Only when the menu opens. Moves what was drawn, not the layout, so sliding in can't bring up a scroll bar or
            // change the controls.
            if (const float s_Slide = std::round((1.f - Ease(m_State.m_Open)) * m_Em * c_SlideDistance); s_Slide > 0.f) {
                ImVector<ImDrawVert>& s_Vertices = ImGui::GetWindowDrawList()->VtxBuffer;

                for (int i = s_FirstVertex; i < s_Vertices.Size; ++i) {
                    s_Vertices[i].pos.y += s_Slide;
                }
            }

            ImGui::EndChild();
        }

        // What is on, how fast the game runs, and what is wrong.
        void Frame::DrawFooter(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Height = p_Max.y - p_Min.y;
            const float s_Radius = m_Em * 0.22f;
            float s_X = p_Min.x;

            const auto s_DrawPart = [&](const char* p_Text, const ImU32 p_Color) {
                m_Painter.Label(ImVec2(s_X, p_Min.y), s_Height, p_Color, p_Text);
                s_X += ImGui::CalcTextSize(p_Text).x + m_Em * 1.1f;
            };
            const auto s_DrawState = [&](const char* p_Text, bool p_On) {
                const ImVec2 s_Center(s_X + s_Radius, p_Min.y + s_Height * 0.5f);
                s_List->AddCircleFilled(s_Center, s_Radius, p_On ? m_Painter.Accent(1.f) : Painter::White(0.16f));
                s_List->AddCircle(s_Center, s_Radius, Painter::White(p_On ? 0.25f : 0.35f));
                s_X += m_Em * 0.8f;
                s_DrawPart(p_Text, Painter::White(p_On ? 0.95f : c_QuietAlpha));
            };

            s_List->PushClipRect(p_Min, p_Max, true);
            s_DrawState(m_Model.m_Aimbot ? "Aimbot on" : "Aimbot off", m_Model.m_Aimbot);
            s_DrawState(m_Model.m_Esp ? "ESP on" : "ESP off", m_Model.m_Esp);
            s_DrawPart(m_Model.m_Fps, Painter::White(c_QuietAlpha));

            if (*m_Model.m_Problem) {
                char s_Text[256];
                snprintf(
                    s_Text, sizeof(s_Text), "%s%s%s", m_Model.m_Problem, *m_Model.m_ProblemDetail ? "\n" : "",
                    m_Model.m_ProblemDetail
                );
                const ImU32 s_Color = ImGui::GetColorU32(c_Amber);
                m_Painter.Label(ImVec2(s_X, p_Min.y), s_Height, s_Color, c_WarningIcon);
                s_X += m_Em * 1.5f;
                // Two lines fit in the footer when they are a little smaller.
                ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.86f);
                const float s_TextHeight = ImGui::CalcTextSize(s_Text).y;
                s_List->AddText(ImVec2(std::floor(s_X), std::floor(p_Min.y + (s_Height - s_TextHeight) * 0.5f)), s_Color, s_Text);
                ImGui::PopFont();
            }
            else {
                const char* c_Hint = "aimbot off";
                const Row s_Row { p_Min, p_Max.x - p_Min.x, s_Height };
                const float s_HintX = p_Max.x - ImGui::CalcTextSize(c_Hint).x;
                m_Painter.Label(ImVec2(s_HintX, p_Min.y), s_Height, Painter::White(c_QuietAlpha), c_Hint);
                m_Painter.Key(s_Row, s_HintX - m_Em * 0.5f, "End");
            }

            s_List->PopClipRect();
        }

        FigureLook Frame::UpdateFigure(const ImVec2& p_Min, const ImVec2& p_Max) {
            Model& m = m_Model;
            const float s_Step = m_Painter.m_Step;

            ImGui::SetCursorScreenPos(p_Min);
            ImGui::InvisibleButton("##figure", ImVec2(p_Max.x - p_Min.x, p_Max.y - p_Min.y));

            if (ImGui::IsItemActive()) {
                m_State.m_Yaw += ImGui::GetIO().MouseDelta.x * c_TurnPerPixel;
                m_State.m_YawRest = c_TurnRest;
            }
            else if (m.m_Spin) {
                m_State.m_Yaw += m.m_SpinSpeed.m_Value * c_Pi / 180.f * s_Step;
            }
            else {
                m_State.m_YawRest = std::max(m_State.m_YawRest - s_Step, 0.f);
                m_State.m_Yaw += m_State.m_YawRest > 0.f ? 0.f : c_TurnSpeed * s_Step;
            }

            m_State.m_Yaw = std::remainder(m_State.m_Yaw, c_Pi * 2.f);

            const auto s_Show = [&](Shown p_Part, bool p_On) {
                float& s_Value = m_State.m_Figure[static_cast<int>(p_Part)];
                s_Value = Approach(s_Value, p_On ? 1.f : 0.f, s_Step * c_FigureFade);
                return Ease(s_Value);
            };

            FigureLook s_Look;
            s_Look.m_Chams = s_Show(Shown::Chams, m.m_HasChams && m.m_Chams);
            s_Look.m_Seen = m.m_ChamsSeen;
            s_Look.m_Hidden = m.m_ChamsHidden;
            s_Look.m_Box = s_Show(Shown::Box, m.m_Esp);
            s_Look.m_Tracer = s_Show(Shown::Tracer, m.m_Esp && m.m_Tracers);
            s_Look.m_BoxColour = m.m_BoxColour;
            s_Look.m_Skeleton = s_Show(Shown::Skeleton, m.m_Esp && m.m_Skeleton);
            s_Look.m_SkeletonColour = m.m_SkeletonColour;
            s_Look.m_SkeletonThickness = static_cast<float>(m.m_SkeletonThickness.m_Value);
            s_Look.m_HeadBend = s_Show(Shown::HeadBend, m.m_LookDown) * m.m_LookDownAngle.m_Value * c_Pi / 180.f;
            s_Look.m_AimPoint = s_Show(Shown::AimPoint, m.m_Aimbot && m.m_Tab == Tab::Aimbot);
            s_Look.m_AimHeight = m.m_HeadBone ? c_HeadBoneHeight + m.m_BoneOffset.m_Value : m.m_HeadHeight.m_Value;
            s_Look.m_Accent = m_Painter.m_Theme.m_Accent;

            return s_Look;
        }

        // The turning figure in its brackets. It wears what the visuals do; dragging turns it by hand.
        void Frame::DrawFigurePanel(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const ImVec2 s_FrameMin(std::round(p_Min.x + m_Em * 1.3f), std::round(p_Min.y + m_Em * 2.6f));
            const ImVec2 s_FrameMax(std::round(p_Max.x - m_Em * 1.3f), std::round(p_Max.y - m_Em * 2.6f));
            const FigureLook s_Look = UpdateFigure(s_FrameMin, s_FrameMax);

            // Light behind the figure, so a dark suit stands out from the dark glass.
            constexpr int c_Segments = 32;
            const ImVec2 s_Center((s_FrameMin.x + s_FrameMax.x) * 0.5f, std::lerp(s_FrameMin.y, s_FrameMax.y, 0.42f));
            const ImVec2 s_Radius((p_Max.x - p_Min.x) * 0.5f, (s_FrameMax.y - s_FrameMin.y) * 0.56f);
            const ImVec2 s_Uv = ImGui::GetFontTexUvWhitePixel();
            s_List->PrimReserve(c_Segments * 3, c_Segments + 1);
            const auto s_First = static_cast<ImDrawIdx>(s_List->_VtxCurrentIdx);
            s_List->PrimWriteVtx(s_Center, s_Uv, ImGui::GetColorU32(ImVec4(0.72f, 0.80f, 1.f, 0.17f)));

            for (int i = 0; i < c_Segments; ++i) {
                const float s_Angle = c_Pi * 2.f * static_cast<float>(i) / c_Segments;
                s_List->PrimWriteVtx(
                    ImVec2(s_Center.x + std::cos(s_Angle) * s_Radius.x, s_Center.y + std::sin(s_Angle) * s_Radius.y), s_Uv,
                    IM_COL32(184, 204, 255, 0)
                );
                s_List->PrimWriteIdx(s_First);
                s_List->PrimWriteIdx(static_cast<ImDrawIdx>(s_First + 1 + i));
                s_List->PrimWriteIdx(static_cast<ImDrawIdx>(s_First + 1 + (i + 1) % c_Segments));
            }

            DrawFigure(s_FrameMin, s_FrameMax, m_Em, m_State.m_Yaw, s_Look);

            const float s_Arm = m_Em * 2.3f;
            const float s_Thickness = std::max(1.f, std::round(m_Em * 0.1f));
            const ImU32 s_Bracket = Painter::White(0.75f);

            for (const float s_X : { s_FrameMin.x, s_FrameMax.x }) {
                for (const float s_Y : { s_FrameMin.y, s_FrameMax.y }) {
                    const float s_DirX = s_X == s_FrameMin.x ? 1.f : -1.f;
                    const float s_DirY = s_Y == s_FrameMin.y ? 1.f : -1.f;
                    const auto s_Bar = [&](float p_Width, float p_Height) {
                        const ImVec2 s_End(s_X + p_Width * s_DirX, s_Y + p_Height * s_DirY);
                        s_List->AddRectFilled(
                            ImVec2(std::min(s_X, s_End.x), std::min(s_Y, s_End.y)),
                            ImVec2(std::max(s_X, s_End.x), std::max(s_Y, s_End.y)), s_Bracket
                        );
                    };
                    s_Bar(s_Arm, s_Thickness);
                    s_Bar(s_Thickness, s_Arm * 1.35f);
                }
            }

            const auto s_Caption = [&](const char* p_Text, float p_Y, float p_Height, float p_Alpha) {
                m_Painter.Label(
                    ImVec2((p_Min.x + p_Max.x - ImGui::CalcTextSize(p_Text).x) * 0.5f, p_Y), p_Height, Painter::White(p_Alpha), p_Text
                );
            };
            ImGui::PushFont(m_Painter.m_Fonts.m_Bold, 0.f);
            s_Caption("Preview", p_Min.y, s_FrameMin.y - p_Min.y, 0.95f);
            ImGui::PopFont();
            s_Caption("drag to turn", s_FrameMax.y, p_Max.y - s_FrameMax.y, c_QuietAlpha);
        }

        void Frame::BeginColumn(float p_X, float p_Width) {
            m_X = std::round(p_X);
            m_Width = std::round(p_Width);
            m_Y = m_Origin.y;
        }

        void Frame::Title(const char* p_Text) {
            if (m_Y > m_Origin.y) {
                m_Y += std::round(m_Em * 0.5f);
            }

            ImGui::PushFont(m_Painter.m_Fonts.m_Bold, 0.f);
            m_Painter.Label(ImVec2(m_X, m_Y), m_Em * (c_TitleHeight - 0.4f), Painter::White(0.95f), p_Text);
            ImGui::PopFont();
            m_Y += std::round(m_Em * c_TitleHeight);
        }

        void Frame::DrawColumns() {
            const float s_Gap = m_Em * c_ColumnGap;
            const float s_Width = (m_PageWidth - s_Gap) * 0.5f;
            const float s_Second = m_Origin.x + s_Width + s_Gap;

            BeginColumn(m_Origin.x, s_Width);

            switch (m_Model.m_Tab) {
                case Tab::Aimbot:
                    Title("Targeting");
                    TargetingRows();
                    BeginColumn(s_Second, s_Width);
                    Title("Movement");
                    MovementRows();
                    Title("Weapon");
                    WeaponRows();
                    break;
                case Tab::Esp:
                    Title("ESP");
                    EspRows();
                    BeginColumn(s_Second, s_Width);
                    Title("Skeleton");
                    SkeletonRows();

                    if (m_Model.m_HasChams) {
                        Title("Chams");
                        ChamsRows();
                    }

                    break;
                default:
                    Title("Anti-aim");
                    AntiAimRows();
                    BuildText();
                    BeginColumn(s_Second, s_Width);
                    Title("Appearance");
                    AppearanceRows();
                    Title("Keys");
                    KeyRows();
                    break;
            }
        }

        // ---- The rows ----

        void Frame::TargetingRows() {
            ImGui::BeginDisabled(!m_Model.m_Aimbot && !m_Model.m_CanTickAimbot);
            Toggle(
                Control::Aimbot, "Aimbot", m_Model.m_Aimbot,
                "Hold right mouse to lock on. Changed settings apply from the next press."
            );
            ImGui::EndDisabled();
            Slider(Control::AimFov, "FOV", m_Model.m_AimFov, "%.0f deg", "How far from the crosshair a target can be.");
            Slider(Control::AimRange, "Range##aimbot", m_Model.m_AimRange, "%.0f m", "How far from 47 a target can be.");
            Toggle(
                Control::HeadBone, "Use head bone", m_Model.m_HeadBone,
                "Aims at the real head, also on seated and crouched NPCs."
            );
            ImGui::BeginDisabled(!m_Model.m_HeadBone);
            Slider(
                Control::BoneOffset, "Aim offset up", m_Model.m_BoneOffset, "%.2f m", "Raises the aim point above the head bone."
            );
            ImGui::EndDisabled();
            Slider(
                Control::HeadHeight, "Head height", m_Model.m_HeadHeight, "%.2f m",
                "Height above the feet. Used when the head bone is off or can't be read."
            );
            Toggle(
                Control::AutoSwitch, "Auto switch target", m_Model.m_AutoSwitch,
                "Locks the next target when this one dies or is lost."
            );
            ImGui::BeginDisabled(!m_Model.m_AutoSwitch);
            Slider(
                Control::RetargetDelay, "Retarget delay", m_Model.m_RetargetDelay, "%.2f s",
                "How long your mouse is free before the next lock."
            );
            ImGui::EndDisabled();
        }

        void Frame::MovementRows() {
            Slider(
                Control::LockSpeed, "Lock speed", m_Model.m_LockSpeed, "%.0f deg/s", "The fastest the aimbot turns the camera."
            );
            Slider(Control::Strength, "Strength", m_Model.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m_Model.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            Toggle(Control::HardLock, "Hard lock", m_Model.m_HardLock, "Ignores your mouse while locked.");
        }

        void Frame::WeaponRows() {
            Slider(
                Control::Recoil, "Recoil", m_Model.m_Recoil, "%d",
                "0: no kick. 50: the game's own. 100: every gun kicks like a Desert Eagle."
            );
            Note(m_Model.m_RecoilProblem);
            ImGui::BeginDisabled(*m_Model.m_RecoilModeProblem != '\0');
            Report(Control::RecoilMode, m_Painter.Segmented(
                NextRow(), "While locked", { "Always hit", "Wait" },
                {
                    "Every shot goes to the head, also while the view is thrown up.",
                    "A click fires once the aim is back on the head.",
                },
                m_Model.m_RecoilMode, Anim(Control::RecoilMode)
            ));
            ImGui::EndDisabled();
            Note(m_Model.m_RecoilModeProblem);
        }

        void Frame::EspRows() {
            Toggle(Control::Esp, "ESP", m_Model.m_Esp, "A box around every NPC in range.");
            ImGui::BeginDisabled(!m_Model.m_Esp);
            Toggle(
                Control::Tracers, "Tracers", m_Model.m_Tracers,
                "Lines from the bottom of the screen to each NPC, in the box colour unless Active track is on."
            );
            ImGui::BeginDisabled(!m_Model.m_Tracers);
            Report(Control::ActiveTrack, m_Painter.Segmented(
                NextRow(), "Active track", { "Off", "Aimed", "Everyone" },
                {
                    "Every line in the box colour.",
                    "The locked NPC's line shows whether the head is open: the chams' Colour seen, else Colour hidden.",
                    "Every line shows whether the head is open: the chams' Colour seen, else Colour hidden. The locked NPC's is thicker.",
                },
                m_Model.m_ActiveTrack, Anim(Control::ActiveTrack)
            ));
            ImGui::EndDisabled();
            Slider(Control::EspDistance, "Max distance", m_Model.m_EspDistance, "%.0f m");
            Colour(Control::BoxColour, "Box colour", m_Model.m_BoxColour);
            ImGui::EndDisabled();
        }

        void Frame::SkeletonRows() {
            ImGui::BeginDisabled(!m_Model.m_Esp);
            Toggle(Control::Skeleton, "Skeleton ESP", m_Model.m_Skeleton, "");
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!m_Model.m_Esp || !m_Model.m_Skeleton);
            Colour(Control::SkeletonColour, "Colour##skeleton", m_Model.m_SkeletonColour);
            Slider(Control::SkeletonThickness, "Thickness##skeleton", m_Model.m_SkeletonThickness, "%d px");
            Slider(
                Control::SkeletonRange, "Range##skeleton", m_Model.m_SkeletonRange, "%.0f m", "Never further than Max distance."
            );
            ImGui::EndDisabled();
        }

        void Frame::ChamsRows() {
            ImGui::BeginDisabled(!m_Model.m_CanTickChams);
            Toggle(Control::Chams, "Chams", m_Model.m_Chams, "Colours the whole body, also through walls.");
            ImGui::EndDisabled();
            Note(m_Model.m_ChamsNote);
            ImGui::BeginDisabled(!m_Model.m_Chams);
            Colour(Control::ChamsSeen, "Colour seen", m_Model.m_ChamsSeen);
            Tooltip("Where nothing is in front. It is drawn over the hidden colour, which shows through with less opacity.");
            Colour(Control::ChamsHidden, "Colour hidden", m_Model.m_ChamsHidden);
            Slider(
                Control::ChamsRange, "Range##chams", m_Model.m_ChamsRange, "%.0f m",
                "How far from the camera NPCs are coloured. Max distance doesn't change it."
            );
            ImGui::EndDisabled();
        }

        void Frame::AntiAimRows() {
            ImGui::BeginDisabled(!m_Model.m_CanTickSpin);
            Toggle(Control::Spin, "Spin", m_Model.m_Spin, "47's body turns in place, only on screen.");
            ImGui::EndDisabled();
            Note(m_Model.m_SpinNote);
            ImGui::BeginDisabled(!m_Model.m_Spin);
            Slider(Control::SpinSpeed, "Spin speed", m_Model.m_SpinSpeed, "%.0f deg/s");
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!m_Model.m_CanTickSpin);
            Toggle(Control::LookDown, "Look down", m_Model.m_LookDown, "47's head bends to the floor, only on screen.");
            ImGui::EndDisabled();
            Note(m_Model.m_LookDownNote);
            ImGui::BeginDisabled(!m_Model.m_LookDown);
            Slider(Control::LookDownAngle, "Look-down angle", m_Model.m_LookDownAngle, "%.0f deg");
            ImGui::EndDisabled();
        }

        void Frame::AppearanceRows() {
            const Row s_Accent = NextRow();
            Report(Control::Accent, m_Painter.Colour(s_Accent, "Accent colour", m_Model.m_Accent, false));
            Tooltip("Marks what is on. Very light or dark colours are toned so the switches stay readable.");
            Report(Control::ResetAccent, m_Painter.Button(
                s_Accent, s_Accent.Right() - m_Em * 1.9f, "Reset colour", Anim(Control::ResetAccent)
            ));
            Slider(Control::Opacity, "Window opacity", m_Model.m_Opacity, "%.2f");
            Slider(Control::Scale, "UI scale", m_Model.m_Scale, "%.2f");
            m_State.m_ScaleHeld = ImGui::IsItemActive();
            const Row s_Reset = NextRow();
            m_Painter.RowPane(s_Reset, 0.f);
            m_Painter.Label(
                ImVec2(s_Reset.Left(), s_Reset.m_Pos.y), s_Reset.m_Height, Painter::White(c_LabelAlpha), "Defaults"
            );
            Report(Control::ResetUi, m_Painter.Button(s_Reset, s_Reset.Right(), "Reset UI settings", Anim(Control::ResetUi)));
            Tooltip("Colour, opacity, scale, tracers, active track and the chams' range go back to their defaults.");
        }

        void Frame::KeyRows() {
            KeyRow("Insert", "Menu");
            KeyRow("F11", "Hide all");
            KeyRow("End", "Panic (aimbot off)");
        }

        void Frame::BuildText() {
            m_Y += m_Em * 0.4f;
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.86f);
            m_Y += m_Painter.Note(
                ImVec2(m_X, m_Y), m_Width, Painter::White(c_QuietAlpha), m_Model.m_Build
            );
            ImGui::PopFont();
            m_Bottom = std::max(m_Bottom, m_Y);
        }
    }

    void Draw(Model& p_Model, State& p_State) {
        const int s_Frame = ImGui::GetFrameCount();
        const float s_Step = std::min(ImGui::GetIO().DeltaTime, c_MaxStep);

        p_Model.m_Changes = 0;
        UpdateTheme(p_Model.m_Accent, p_State);

        if (p_State.m_LastFrame != s_Frame - 1) {
            p_State.m_Open = 0.f;
            p_State.m_Content = 0.f;
            p_State.m_ScaleHeld = false;
        }

        p_State.m_LastFrame = s_Frame;
        p_State.m_Open = Approach(p_State.m_Open, 1.f, s_Step / c_OpenSeconds);
        p_State.m_Content = Approach(p_State.m_Content, 1.f, s_Step / c_ContentSeconds);

        const bool s_Rescaled = !p_State.m_ScaleHeld && p_State.m_AppliedScale != p_Model.m_Scale.m_Value;

        if (s_Rescaled) {
            p_State.m_AppliedScale = p_Model.m_Scale.m_Value;
        }

        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        const Fonts& s_Fonts = p_Model.m_Fonts;
        const Theme& s_Theme = p_State.m_Theme;

        // The UI scale goes into the font size, which child windows, tooltips and the colour picker all follow.
        // Never so large that the window is bigger than the game: a big UI scale on a small screen.
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize);
        const float s_Fit = std::min(
            s_Viewport->WorkSize.x / c_WindowWidth, s_Viewport->WorkSize.y / c_WindowHeight
        ) / ImGui::GetFontSize();
        ImGui::PopFont();
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize * std::min(p_State.m_AppliedScale, s_Fit));
        const float s_Em = ImGui::GetFontSize();

        const std::pair<ImGuiCol, ImVec4> s_Colors[] = {
            { ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f) }, // the glass is ours
            { ImGuiCol_PopupBg, ImVec4(0.075f, 0.080f, 0.094f, 0.98f) },
            { ImGuiCol_Border, ImVec4(1.f, 1.f, 1.f, 0.14f) },
            { ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.88f) },
            { ImGuiCol_TextDisabled, ImVec4(1.f, 1.f, 1.f, 0.6f) },
            { ImGuiCol_FrameBg, ImVec4(1.f, 1.f, 1.f, 0.08f) },
            { ImGuiCol_FrameBgHovered, ImVec4(1.f, 1.f, 1.f, 0.13f) },
            { ImGuiCol_FrameBgActive, ImVec4(1.f, 1.f, 1.f, 0.13f) },
            { ImGuiCol_Button, ImVec4(1.f, 1.f, 1.f, 0.08f) },
            { ImGuiCol_ButtonHovered, ImVec4(1.f, 1.f, 1.f, 0.18f) },
            { ImGuiCol_ButtonActive, ImVec4(1.f, 1.f, 1.f, 0.25f) },
            { ImGuiCol_Header, ImVec4(1.f, 1.f, 1.f, 0.14f) },
            { ImGuiCol_HeaderHovered, ImVec4(1.f, 1.f, 1.f, 0.2f) },
            { ImGuiCol_HeaderActive, ImVec4(1.f, 1.f, 1.f, 0.25f) },
            { ImGuiCol_CheckMark, ImVec4(1.f, 1.f, 1.f, 0.9f) },
            { ImGuiCol_NavCursor, ImVec4(1.f, 1.f, 1.f, 0.9f) },
            { ImGuiCol_ScrollbarBg, ImVec4(0.f, 0.f, 0.f, 0.f) },
            { ImGuiCol_ScrollbarGrab, ImVec4(1.f, 1.f, 1.f, 0.15f) },
        };

        for (const auto& [s_Col, s_Value] : s_Colors) {
            ImGui::PushStyleColor(s_Col, s_Value);
        }

        // A detached window is its own OS window without see-through corners.
        const float s_Rounding = p_State.m_Detached ? 0.f : s_Em * c_Rounding;
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(Ease(p_State.m_Open), c_MinAlpha));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, s_Rounding);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, s_Em * c_PopupRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Em * 0.3f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, s_Em * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, s_Em * 0.25f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(s_Em * 0.5f, s_Em * 0.3f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Em * 0.6f, s_Em * 0.5f)); // tooltips and the colour picker
        constexpr int c_StyleVarCount = 9;

        ImGui::SetNextWindowPos(s_Viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        const ImVec2 s_Size(
            std::round(std::min(s_Em * c_WindowWidth, s_Viewport->WorkSize.x)),
            std::round(std::min(s_Em * c_WindowHeight, s_Viewport->WorkSize.y))
        );
        ImGui::SetNextWindowSize(s_Size);

        // The window grows with the UI scale. Moved before Begin, so it never reaches past the edge.
        if (s_Rescaled && p_State.m_PlacedOnScreen) {
            ImGui::SetNextWindowPos(KeepOnScreen(p_State.m_Position, s_Size, *s_Viewport));
        }

        // Only for the window itself: the sidebar reaches its edges.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));

        // No close button and no collapse: with hide_sdk_menus the window is all there is, and Insert closes it. The ID is
        // the old window's, so its saved position still counts.
        const bool s_Visible = ImGui::Begin(
            "HITMAN HACKS###AimAssistWindow", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
        );
        ImGui::PopStyleVar();

        if (!p_State.m_PlacedOnScreen) {
            p_State.m_PlacedOnScreen = true;
            ImGui::SetWindowPos(KeepOnScreen(ImGui::GetWindowPos(), s_Size, *s_Viewport));
        }

        p_State.m_Position = ImGui::GetWindowPos();

        p_State.m_Detached = ImGui::GetWindowViewport() != s_Viewport;

        if (s_Visible) {
            const Painter s_Painter { s_Fonts, s_Theme, s_Em, s_Step };
            const ImVec2 s_Min = ImGui::GetWindowPos();
            const ImVec2 s_Max(s_Min.x + ImGui::GetWindowWidth(), s_Min.y + ImGui::GetWindowHeight());
            Frame(p_Model, p_State, s_Painter).Draw(s_Min, s_Max);
        }

        ImGui::End();
        ImGui::PopStyleVar(c_StyleVarCount);
        ImGui::PopStyleColor(IM_ARRAYSIZE(s_Colors));
        ImGui::PopFont();
    }
}
