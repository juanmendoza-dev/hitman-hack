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
        constexpr float c_HeadingSize = 1.25f; // of a group in the Body layout
        constexpr float c_LeaderDot = 0.3f;

        // The Body layout: suit cloth on both sides, a photo studio's grey behind the figure. On a middle grey a dark suit,
        // white lines and any chams colour all show.
        constexpr ImVec4 c_Cloth(0.169f, 0.188f, 0.220f, 1.f);
        constexpr ImVec4 c_StudioTop(0.655f, 0.675f, 0.700f, 1.f);
        constexpr ImVec4 c_StudioBottom(0.505f, 0.527f, 0.555f, 1.f);

        // Per layout.
        struct Measures {
            float m_Width; // of the whole window, with the figure
            float m_Height;
            float m_Figure; // width of its panel
            float m_Gap; // between the panels, 0 = one panel
            float m_ColumnGap;
            float m_RowHeight;
            float m_RowGap;
            bool m_Sidebar;
            float m_Slot = 0.f; // plain rows, see Row
        };

        constexpr Measures c_Measures[] = {
            { 68.f, 31.f, 16.5f, 0.7f, 0.9f, c_RowHeight, 0.32f, true },
            { 62.f, 31.5f, 16.5f, 0.7f, 2.4f, c_RowHeight, 0.f, false },
            { 47.f, 25.6f, 15.f, 0.f, 0.f, 2.4f, 0.36f, true },
            { 59.f, 38.6f, 19.f, 0.f, 0.f, 1.6f, 0.15f, false, 1.75f },
        };

        constexpr float c_QuietAlpha = 0.66f; // white text that steps back
        constexpr ImVec4 c_Amber(1.f, 0.72f, 0.25f, 1.f); // something is wrong

        // The white knob on the accent stays visible between these luminances.
        constexpr float c_MinAccentLuminance = 0.08f;
        constexpr float c_MaxAccentLuminance = 0.40f;

        // Material icons, merged into every SDK font.
        constexpr const char* c_TabNames[c_TabCount] = { "Aimbot", "Visuals", "Misc" };
        constexpr const char* c_TabIcons[c_TabCount] = { "\xee\x86\xb3", "\xee\xa3\xb4", "\xee\x90\xa9" };
        constexpr const char* c_WarningIcon = "\xee\x80\x82";
        constexpr const char* c_GearIcon = "\xee\xa2\xb8";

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
                m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em),
                m_Size(c_Measures[static_cast<int>(p_State.m_Layout)]) {}

            void Draw(const ImVec2& p_Min, const ImVec2& p_Max);

        private:
            void DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawHeader(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawContent(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawFooter(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawFigurePanel(const ImVec2& p_Min, const ImVec2& p_Max);

            // The figure's own button and everything it shows.
            FigureLook UpdateFigure(const ImVec2& p_Min, const ImVec2& p_Max);

            // One group of the Body layout, from its heading to its last row.
            struct Group {
                float m_Left; // of the heading, with its tick
                float m_Right;
                float m_Y;
                float m_Bottom;
                bool m_On;
            };

            void DrawBody(const ImVec2& p_Min, const ImVec2& p_Max);
            Group BodyHeading(const char* p_Text); // a heading without a switch
            // p_Switch draws the group's switch as its heading, p_Rows the rest.
            template<typename Switch, typename Rows>
            Group BodyGroup(bool p_On, const Switch& p_Switch, const Rows& p_Rows);
            void DrawLeader(const Group& p_Group, float p_EdgeX, const ImVec2& p_Target, bool p_Dot);

            void DrawColumns();
            void DrawGears();
            void DrawPills();

            // The rows, by subject. A layout decides where they go.
            void AimbotToggle();
            void TargetRows();
            void HeadRows();
            void MovementRows();
            void SwitchingRows();
            void WeaponRows();
            void EspToggle();
            void TracerRow();
            void BoxRows();
            void SkeletonToggle();
            void SkeletonRows();
            void ChamsToggle();
            void ChamsRows();
            void SpinToggle();
            void SpinRows();
            void LookDownToggle();
            void LookDownRows();
            void AppearanceRows();
            void KeyRows();
            void BuildText();

            void BeginColumn(float p_X, float p_Width);
            void Title(const char* p_Text);

            // The rows in p_Rows open in a small window beside a gear in the next row.
            template<typename Rows>
            void Gear(Control p_Control, const char* p_Id, const Rows& p_Rows);

            ControlAnim& Anim(Control p_Control) { return m_State.m_Controls[static_cast<int>(p_Control)]; }

            void Report(Control p_Control, bool p_Changed) {
                if (p_Changed) {
                    m_Model.MarkChanged(p_Control);
                }
            }

            Row MakeRow() const {
                if (m_Size.m_Slot > 0.f) {
                    Row s_Plain { ImVec2(m_X, m_Y), m_Width, std::floor(m_Em * m_Size.m_RowHeight) };
                    s_Plain.m_Pane = false;
                    s_Plain.m_Slot = m_Em * m_Size.m_Slot;
                    s_Plain.m_Control = s_Plain.m_Slot;
                    return s_Plain;
                }

                const bool s_Pane = m_Size.m_RowGap > 0.f && !m_InPopup;
                return {
                    ImVec2(m_X, m_Y), m_Width, std::round(m_Em * m_Size.m_RowHeight), s_Pane ? m_Em * c_RowPadding : 0.f,
                    m_Em * c_LabelWidth, m_Em * c_ValueWidth, s_Pane
                };
            }

            Row NextRow() {
                Row s_Row = MakeRow();
                s_Row.m_Indent = std::exchange(m_Indent, 0.f);
                m_Y += s_Row.m_Height + std::round(m_Em * m_Size.m_RowGap);
                m_Bottom = std::max(m_Bottom, m_Y);
                return s_Row;
            }

            void Toggle(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Tooltip) {
                const bool s_Heading = std::exchange(m_Heading, false);

                if (s_Heading) {
                    ImGui::PushFont(m_Painter.m_Fonts.m_Medium, ImGui::GetStyle().FontSizeBase * c_HeadingSize);
                    m_HeadingWidth = ImGui::CalcTextSize(p_Label, nullptr, true).x;
                }

                Report(p_Control, m_Painter.Toggle(NextRow(), p_Label, p_Value, Anim(p_Control)));

                if (s_Heading) {
                    ImGui::PopFont();
                }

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
                    const float s_X = MakeRow().LabelX();
                    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * (m_Size.m_Slot > 0.f ? 0.86f : 1.f));
                    m_Y += m_Painter.Note(
                        ImVec2(s_X, m_Y), m_X + m_Width - s_X, ImGui::GetColorU32(c_Amber), p_Text
                    ) + m_Em * 0.45f;
                    ImGui::PopFont();
                    m_Bottom = std::max(m_Bottom, m_Y);
                }
            }

            void KeyRow(const char* p_Key, const char* p_Text) {
                const Row s_Row = NextRow();
                m_Painter.RowPane(s_Row, 0.f);
                m_Painter.Label(ImVec2(s_Row.LabelX(), s_Row.m_Pos.y), s_Row.m_Height, Painter::White(c_LabelAlpha), p_Text);
                m_Painter.Key(s_Row, s_Row.Right(), p_Key);
            }

            Model& m_Model;
            State& m_State;
            const Painter& m_Painter;
            const float m_Em;
            const Measures& m_Size;

            ImVec2 m_Origin; // top left of the page
            float m_PageWidth = 0.f;
            float m_X = 0.f; // the column
            float m_Width = 0.f;
            float m_Y = 0.f; // where the next row goes
            float m_Bottom = 0.f; // of the longest column
            float m_Indent = 0.f; // of the next row
            bool m_InPopup = false;
            bool m_Heading = false; // the next switch is a group's heading
            float m_HeadingWidth = 0.f; // of its text
        };

        void Frame::Draw(const ImVec2& p_Min, const ImVec2& p_Max) {
            if (m_State.m_Layout == Layout::Body) {
                DrawBody(p_Min, p_Max);
                return;
            }

            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Rounding = ImGui::GetStyle().WindowRounding;
            const float s_Opacity = m_Model.m_Opacity.m_Value;
            const float s_FigureX = std::round(p_Max.x - m_Em * m_Size.m_Figure);
            const float s_MainRight = m_Size.m_Gap > 0.f ? std::round(s_FigureX - m_Em * m_Size.m_Gap) : p_Max.x;

            if (m_State.m_Detached) {
                // Its own OS window has no see-through parts.
                s_List->AddRectFilled(p_Min, p_Max, IM_COL32(10, 10, 12, 255));
            }

            m_Painter.Glass(p_Min, ImVec2(s_MainRight, p_Max.y), s_Rounding, s_Opacity);

            if (m_Size.m_Gap > 0.f) {
                m_Painter.Glass(ImVec2(s_FigureX, p_Min.y), p_Max, s_Rounding, s_Opacity);
            }

            const float s_Padding = m_Em * c_Padding;
            const float s_Left = p_Min.x + (m_Size.m_Sidebar ? m_Em * c_SidebarWidth : s_Padding);
            const float s_Right = (m_Size.m_Gap > 0.f ? s_MainRight : s_FigureX) - s_Padding;
            const float s_ContentY = std::round(p_Min.y + m_Em * c_HeaderHeight);
            const float s_FooterY = std::round(p_Max.y - m_Em * c_FooterHeight);

            if (m_Size.m_Sidebar) {
                DrawSidebar(p_Min, ImVec2(s_Left, p_Max.y));
            }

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
                    m_State.m_Section = 0;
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
            constexpr const char* c_Sections[c_TabCount][3] = {
                { "Targeting", "Movement", "Weapon" }, { "Boxes", "Skeleton", "Chams" }, { "Anti-aim", "Appearance", "Keys" },
            };
            const float s_Height = p_Max.y - p_Min.y;
            const float s_PillHeight = std::round(m_Em * 1.8f);
            const float s_PillY = std::round(p_Min.y + (s_Height - s_PillHeight) * 0.5f);
            float s_X = p_Min.x;
            float s_PillWidth;

            if (m_State.m_Layout == Layout::Pills) {
                for (int i = 0; i < 3; ++i) {
                    const bool s_Open = m_State.m_Section == i;

                    if (m_Painter.Pill(
                            ImVec2(s_X, s_PillY), s_PillHeight, c_Sections[static_cast<int>(m_Model.m_Tab)][i], s_Open,
                            m_State.m_Sections[i], s_PillWidth
                        ) &&
                        !s_Open) {
                        m_State.m_Section = i;
                        m_State.m_Content = 0.f;
                    }

                    s_X += s_PillWidth + m_Em * 0.5f;
                }

                return;
            }

            const char* s_Title = m_Size.m_Sidebar ? c_TabNames[static_cast<int>(m_Model.m_Tab)] : "HITMAN HACKS";
            ImGui::PushFont(m_Painter.m_Fonts.m_Black, ImGui::GetStyle().FontSizeBase * 1.35f);
            m_Painter.Label(ImVec2(s_X, p_Min.y), s_Height, Painter::White(0.97f), s_Title);
            s_X += ImGui::CalcTextSize(s_Title).x + m_Em * 1.6f;
            ImGui::PopFont();

            if (m_State.m_Layout == Layout::Gears) {
                constexpr std::pair<const char*, Tab> c_Pages[] = { { "Main", Tab::Aimbot }, { "Menu", Tab::Misc } };

                for (int i = 0; i < 2; ++i) {
                    const bool s_Open = (m_Model.m_Tab == Tab::Misc) == (c_Pages[i].second == Tab::Misc);

                    if (m_Painter.Pill(
                            ImVec2(s_X, s_PillY), s_PillHeight, c_Pages[i].first, s_Open, m_State.m_Sections[i], s_PillWidth
                        ) &&
                        !s_Open) {
                        m_Model.m_Tab = c_Pages[i].second;
                        m_Model.MarkChanged(Control::Tab);
                        m_State.m_Content = 0.f;
                    }

                    s_X += s_PillWidth + m_Em * 0.5f;
                }
            }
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

            switch (m_State.m_Layout) {
                case Layout::Columns:
                    DrawColumns();
                    break;
                case Layout::Gears:
                    DrawGears();
                    break;
                default:
                    DrawPills();
                    break;
            }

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
            s_Look.m_Chams = s_Show(Shown::Chams, m.m_Chams);
            s_Look.m_Seen = m.m_ChamsSeen;
            s_Look.m_Hidden = m.m_ChamsHidden;
            s_Look.m_Box = s_Show(Shown::Box, m.m_Esp);
            s_Look.m_Tracer = s_Show(Shown::Tracer, m.m_Esp && m.m_Tracers);
            s_Look.m_BoxColour = m.m_BoxColour;
            s_Look.m_Skeleton = s_Show(Shown::Skeleton, m.m_Esp && m.m_Skeleton);
            s_Look.m_SkeletonColour = m.m_SkeletonColour;
            s_Look.m_SkeletonThickness = static_cast<float>(m.m_SkeletonThickness.m_Value);
            s_Look.m_HeadBend = s_Show(Shown::HeadBend, m.m_LookDown) * m.m_LookDownAngle.m_Value * c_Pi / 180.f;
            s_Look.m_AimPoint = s_Show(Shown::AimPoint, m.m_Aimbot && (m.m_Tab == Tab::Aimbot || (m_State.m_Layout == Layout::Body && m.m_Tab != Tab::Misc)));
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

        // ---- The Body layout ----

        Frame::Group Frame::BodyHeading(const char* p_Text) {
            m_Y += m_Y > m_Origin.y ? std::round(m_Em * 0.55f) : 0.f;
            const Row s_Row = NextRow();
            ImGui::PushFont(m_Painter.m_Fonts.m_Medium, ImGui::GetStyle().FontSizeBase * c_HeadingSize);
            m_Painter.Label(ImVec2(s_Row.LabelX(), s_Row.m_Pos.y), s_Row.m_Height, Painter::White(1.f), p_Text);
            const float s_TextEnd = s_Row.LabelX() + ImGui::CalcTextSize(p_Text).x;
            ImGui::PopFont();

            return { s_Row.LabelX(), s_TextEnd, s_Row.m_Pos.y + s_Row.m_Height * 0.5f, 0.f, true };
        }

        template<typename Switch, typename Rows>
        Frame::Group Frame::BodyGroup(bool p_On, const Switch& p_Switch, const Rows& p_Rows) {
            m_Y += m_Y > m_Origin.y ? std::round(m_Em * 0.55f) : 0.f;
            const Row s_Row = MakeRow();
            m_Heading = true;
            p_Switch();
            p_Rows();

            return { s_Row.Left(), s_Row.LabelX() + m_HeadingWidth, s_Row.m_Pos.y + s_Row.m_Height * 0.5f, m_Y, p_On };
        }

        // From a heading to the part of the figure its settings change. Follows the part as the figure turns, and stands out
        // while the mouse is on the group.
        void Frame::DrawLeader(const Group& p_Group, float p_EdgeX, const ImVec2& p_Target, bool p_Dot) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const bool s_FromLeft = m_X < p_EdgeX;
            const bool s_Hovered = ImGui::IsMouseHoveringRect(
                ImVec2(m_X, p_Group.m_Y - m_Em), ImVec2(m_X + m_Width, p_Group.m_Bottom), false
            );
            const float s_Side = s_FromLeft ? 1.f : -1.f;
            const float s_Y = std::floor(p_Group.m_Y) + 0.5f;
            const float s_Thickness = std::max(1.f, std::round(m_Em * (s_Hovered ? 0.13f : 0.07f)));
            const float s_Radius = std::round(m_Em * (p_Dot ? c_LeaderDot : 0.52f));
            const ImVec2 s_Start(s_FromLeft ? p_Group.m_Right + m_Em * 0.7f : p_Group.m_Left - m_Em * 0.45f, s_Y);
            const ImVec2 s_Edge(p_EdgeX, s_Y);
            const ImVec2 s_Bend(p_EdgeX + s_Side * m_Em * 1.1f, s_Y);
            const ImVec2 s_Way(p_Target.x - s_Bend.x, p_Target.y - s_Bend.y);
            const float s_Length = std::max(std::sqrt(s_Way.x * s_Way.x + s_Way.y * s_Way.y), 1.f);
            const float s_Reach = std::max(s_Length - s_Radius, 0.f) / s_Length;
            const ImU32 s_Ink = ImGui::GetColorU32(ImVec4(c_Cloth.x, c_Cloth.y, c_Cloth.z, s_Hovered ? 1.f : 0.75f));

            s_List->AddLine(s_Start, s_Edge, Painter::White(s_Hovered ? 0.7f : 0.28f), s_Thickness);
            const ImVec2 s_Path[] = { s_Edge, s_Bend, ImVec2(s_Bend.x + s_Way.x * s_Reach, s_Bend.y + s_Way.y * s_Reach) };
            s_List->AddPolyline(s_Path, 3, s_Ink, 0, s_Thickness);

            if (p_Dot) {
                s_List->AddCircleFilled(p_Target, s_Radius, p_Group.m_On ? m_Painter.Accent(1.f) : Painter::White(0.35f));
                s_List->AddCircle(p_Target, s_Radius, Painter::White(0.95f), 0, std::max(1.f, m_Em * 0.09f));
            }
        }

        void Frame::DrawBody(const ImVec2& p_Min, const ImVec2& p_Max) {
            constexpr float c_Side = 1.3f; // empty, on both sides of a column
            constexpr float c_Top = 0.9f;
            constexpr float c_Bottom = 2.7f;

            // One child for everything, so the keyboard goes through it in order.
            ImGui::SetCursorScreenPos(p_Min);
            ImGui::BeginChild(
                "##tab", ImVec2(p_Max.x - p_Min.x, p_Max.y - p_Min.y), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground
            );

            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Studio = std::round(m_Em * m_Size.m_Figure);
            const float s_StudioLeft = std::round((p_Min.x + p_Max.x - s_Studio) * 0.5f);
            const float s_StudioRight = s_StudioLeft + s_Studio;
            const float s_Rounding = ImGui::GetStyle().WindowRounding;
            const float s_Opacity = m_Model.m_Opacity.m_Value;
            const auto s_Fill = [&](const ImVec4& p_Color) {
                return ImGui::GetColorU32(ImVec4(p_Color.x, p_Color.y, p_Color.z, s_Opacity));
            };
            s_List->AddRectFilled(p_Min, ImVec2(s_StudioLeft, p_Max.y), s_Fill(c_Cloth), s_Rounding, ImDrawFlags_RoundCornersLeft);
            s_List->AddRectFilled(ImVec2(s_StudioRight, p_Min.y), p_Max, s_Fill(c_Cloth), s_Rounding, ImDrawFlags_RoundCornersRight);
            s_List->AddRectFilledMultiColor(
                ImVec2(s_StudioLeft, p_Min.y), ImVec2(s_StudioRight, p_Max.y), s_Fill(c_StudioTop), s_Fill(c_StudioTop),
                s_Fill(c_StudioBottom), s_Fill(c_StudioBottom)
            );

            const ImVec2 s_FigureMin(s_StudioLeft, p_Min.y + m_Em * 0.8f);
            const ImVec2 s_FigureMax(s_StudioRight, p_Max.y - m_Em * 0.8f);
            FigureLook s_Look = UpdateFigure(s_FigureMin, s_FigureMax);
            s_Look.m_BoxGhost = m_Model.m_Tab == Tab::Misc ? 0.f : 0.22f * (1.f - s_Look.m_Box);
            Tooltip("Drag to turn.");
            const FigurePoints s_Points = DrawFigure(s_FigureMin, s_FigureMax, m_Em, m_State.m_Yaw, s_Look);

            const float s_Side = std::round(m_Em * c_Side);
            const float s_Width = s_StudioLeft - p_Min.x - s_Side * 2.f;
            const float s_Second = s_StudioRight + s_Side;
            const bool s_MenuPage = m_Model.m_Tab == Tab::Misc;
            m_Origin = ImVec2(p_Min.x + s_Side, std::round(p_Min.y + m_Em * c_Top) - ImGui::GetScrollY());
            m_Bottom = m_Origin.y;

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * std::max(Ease(m_State.m_Content), c_MinAlpha));
            BeginColumn(m_Origin.x, s_Width);

            if (s_MenuPage) {
                BodyHeading("Appearance");
                AppearanceRows();
                BeginColumn(s_Second, s_Width);
                BodyHeading("Keys");
                KeyRows();
                BuildText();
            }
            else {
                const Group s_Aimbot = BodyGroup(m_Model.m_Aimbot, [&] { AimbotToggle(); }, [&] {
                    TargetRows();
                    MovementRows();
                    SwitchingRows();
                    HeadRows();
                });
                Group s_Weapon = BodyHeading("Weapon");
                WeaponRows();
                s_Weapon.m_Bottom = m_Y;

                // What keeps the aimbot from working, at a fixed place: it comes and goes, and the rows stay where they are.
                if (*m_Model.m_Problem) {
                    char s_Text[256];
                    snprintf(
                        s_Text, sizeof(s_Text), "%s%s%s", m_Model.m_Problem, *m_Model.m_ProblemDetail ? "\n" : "",
                        m_Model.m_ProblemDetail
                    );
                    const float s_X = MakeRow().LabelX();
                    const float s_TextWidth = m_X + m_Width - s_X;
                    const ImU32 s_Amber = ImGui::GetColorU32(c_Amber);
                    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.86f);
                    const float s_Height = ImGui::CalcTextSize(s_Text, nullptr, false, s_TextWidth).y;
                    const float s_Y = p_Max.y - m_Em * c_Bottom - s_Height;
                    m_Painter.Label(ImVec2(m_X, s_Y), ImGui::GetFontSize(), s_Amber, c_WarningIcon);
                    m_Painter.Note(ImVec2(s_X, s_Y), s_TextWidth, s_Amber, s_Text);
                    ImGui::PopFont();
                    m_Bottom = std::max(m_Bottom, m_Y + s_Height);
                }

                DrawLeader(s_Aimbot, s_StudioLeft, s_Points.m_Aim, !m_Model.m_Aimbot);
                DrawLeader(s_Weapon, s_StudioLeft, s_Points.m_Hand, true);

                BeginColumn(s_Second, s_Width);
                const Group s_Esp = BodyGroup(m_Model.m_Esp, [&] { EspToggle(); }, [&] {
                    TracerRow();
                    BoxRows();
                });
                const Group s_Skeleton = BodyGroup(
                    m_Model.m_Esp && m_Model.m_Skeleton, [&] { SkeletonToggle(); }, [&] { SkeletonRows(); }
                );
                const Group s_Chams = BodyGroup(m_Model.m_Chams, [&] { ChamsToggle(); }, [&] { ChamsRows(); });
                Group s_AntiAim = BodyHeading("Anti-aim");
                SpinToggle();
                SpinRows();
                LookDownToggle();
                LookDownRows();
                s_AntiAim.m_Bottom = m_Y;
                s_AntiAim.m_On = m_Model.m_Spin || m_Model.m_LookDown;
                DrawLeader(s_Esp, s_StudioRight, s_Points.m_BoxCorner, true);
                DrawLeader(s_Skeleton, s_StudioRight, s_Points.m_Elbow, true);
                DrawLeader(s_Chams, s_StudioRight, s_Points.m_Knee, true);
                DrawLeader(s_AntiAim, s_StudioRight, s_Points.m_Ring, true);
            }

            ImGui::PopStyleVar();

            // Below the columns: the two pages at the left, the frame rate and the panic key at the right.
            constexpr const char* c_Hint = "Stop aimbot";
            constexpr std::pair<const char*, Tab> c_Pages[] = { { "Hacks", Tab::Aimbot }, { "Menu", Tab::Misc } };
            const float s_BarHeight = std::round(m_Em * (c_Bottom - 0.5f));
            const float s_BarY = std::round(p_Max.y - m_Em * 0.25f - s_BarHeight);
            float s_X = p_Min.x + s_Side;

            for (int i = 0; i < 2; ++i) {
                const bool s_Open = s_MenuPage == (c_Pages[i].second == Tab::Misc);
                float s_TabWidth;

                if (m_Painter.TextTab(
                        ImVec2(s_X, s_BarY), s_BarHeight, c_Pages[i].first, s_Open, m_State.m_Sections[i], s_TabWidth
                    ) &&
                    !s_Open) {
                    m_Model.m_Tab = c_Pages[i].second;
                    m_Model.MarkChanged(Control::Tab);
                    m_State.m_Content = 0.f;
                }

                s_X += s_TabWidth + m_Em * 1.3f;
            }

            const float s_HintX = s_Second + s_Width - ImGui::CalcTextSize(c_Hint).x;
            m_Painter.Label(ImVec2(s_Second, s_BarY), s_BarHeight, Painter::White(c_QuietAlpha), m_Model.m_Fps);
            m_Painter.Label(ImVec2(s_HintX, s_BarY), s_BarHeight, Painter::White(c_QuietAlpha), c_Hint);
            m_Painter.Key(Row { ImVec2(s_Second, s_BarY), s_Width, s_BarHeight }, s_HintX - m_Em * 0.5f, "End");

            // For the scroll range.
            ImGui::SetCursorScreenPos(ImVec2(p_Min.x, m_Bottom + m_Em * c_Bottom));
            ImGui::Dummy(ImVec2(0.f, 0.f));
            ImGui::EndChild();
        }

        // ---- The layouts ----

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

        template<typename Rows>
        void Frame::Gear(Control p_Control, const char* p_Id, const Rows& p_Rows) {
            const Row s_Row = MakeRow();
            const float s_Size = std::round(m_Em * 1.5f);
            const ImVec2 s_Pos(s_Row.Left(), std::floor(s_Row.m_Pos.y + (s_Row.m_Height - s_Size) * 0.5f));

            ImGui::PushID(p_Id);

            if (m_Painter.IconButton(
                    s_Pos, s_Size, "##gear", c_GearIcon, ImGui::IsPopupOpen("settings"),
                    m_State.m_Gears[static_cast<int>(p_Control)]
                )) {
                ImGui::OpenPopup("settings");
            }

            const float s_Padding = m_Em * 0.9f;
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Padding, s_Padding * 0.6f));
            ImGui::SetNextWindowPos(ImVec2(s_Pos.x + s_Size + m_Em * 0.4f, s_Pos.y - m_Em * 0.2f), ImGuiCond_Appearing);

            if (ImGui::BeginPopup("settings")) {
                const float s_X = m_X, s_Y = m_Y, s_Width = m_Width, s_Bottom = m_Bottom;
                const ImVec2 s_Start = ImGui::GetCursorScreenPos();
                m_InPopup = true;
                m_X = s_Start.x;
                m_Y = s_Start.y;
                m_Width = m_Em * 20.f;
                p_Rows();
                ImGui::SetCursorScreenPos(s_Start);
                ImGui::Dummy(ImVec2(m_Width, m_Y - s_Start.y));
                m_InPopup = false;
                m_X = s_X;
                m_Y = s_Y;
                m_Width = s_Width;
                m_Bottom = s_Bottom;
                ImGui::EndPopup();
            }

            ImGui::PopStyleVar();
            ImGui::PopID();
            m_Indent = s_Size + m_Em * 0.4f;
        }

        void Frame::DrawColumns() {
            const float s_Gap = m_Em * m_Size.m_ColumnGap;
            const float s_Width = (m_PageWidth - s_Gap) * 0.5f;
            const float s_Second = m_Origin.x + s_Width + s_Gap;

            BeginColumn(m_Origin.x, s_Width);

            switch (m_Model.m_Tab) {
                case Tab::Aimbot:
                    Title("Targeting");
                    AimbotToggle();
                    TargetRows();
                    HeadRows();
                    SwitchingRows();
                    BeginColumn(s_Second, s_Width);
                    Title("Movement");
                    MovementRows();
                    Title("Weapon");
                    WeaponRows();
                    break;
                case Tab::Esp:
                    Title("ESP");
                    EspToggle();
                    TracerRow();
                    BoxRows();
                    BeginColumn(s_Second, s_Width);
                    Title("Skeleton");
                    SkeletonToggle();
                    SkeletonRows();
                    Title("Chams");
                    ChamsToggle();
                    ChamsRows();
                    break;
                default:
                    Title("Anti-aim");
                    SpinToggle();
                    SpinRows();
                    LookDownToggle();
                    LookDownRows();
                    BuildText();
                    BeginColumn(s_Second, s_Width);
                    Title("Appearance");
                    AppearanceRows();
                    Title("Keys");
                    KeyRows();
                    break;
            }
        }

        void Frame::DrawGears() {
            const float s_Gap = m_Em * m_Size.m_ColumnGap;
            const float s_Width = (m_PageWidth - s_Gap) * 0.5f;
            const float s_Second = m_Origin.x + s_Width + s_Gap;

            BeginColumn(m_Origin.x, s_Width);

            if (m_Model.m_Tab == Tab::Misc) {
                Title("Appearance");
                AppearanceRows();
                BeginColumn(s_Second, s_Width);
                Title("Keys");
                KeyRows();
                BuildText();
                return;
            }

            Title("Aimbot");
            Gear(Control::Aimbot, "aimbot settings", [&] { HeadRows(); });
            AimbotToggle();
            Gear(Control::AutoSwitch, "switch settings", [&] {
                ImGui::BeginDisabled(!m_Model.m_AutoSwitch);
                Slider(
                    Control::RetargetDelay, "Retarget delay", m_Model.m_RetargetDelay, "%.2f s",
                    "How long your mouse is free before the next lock."
                );
                ImGui::EndDisabled();
            });
            Toggle(
                Control::AutoSwitch, "Auto switch target", m_Model.m_AutoSwitch,
                "Locks the next target when this one dies or is lost."
            );
            Toggle(Control::HardLock, "Hard lock", m_Model.m_HardLock, "Ignores your mouse while locked.");
            TargetRows();
            Slider(
                Control::LockSpeed, "Lock speed", m_Model.m_LockSpeed, "%.0f deg/s", "The fastest the aimbot turns the camera."
            );
            Slider(Control::Strength, "Strength", m_Model.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m_Model.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            WeaponRows();

            BeginColumn(s_Second, s_Width);
            Title("Visuals");
            Gear(Control::Esp, "esp settings", [&] { BoxRows(); });
            EspToggle();
            TracerRow();
            Gear(Control::Skeleton, "skeleton settings", [&] { SkeletonRows(); });
            SkeletonToggle();
            Gear(Control::Chams, "chams settings", [&] { ChamsRows(); });
            ChamsToggle();
            Title("Anti-aim");
            Gear(Control::Spin, "spin settings", [&] { SpinRows(); });
            SpinToggle();
            Gear(Control::LookDown, "look settings", [&] { LookDownRows(); });
            LookDownToggle();
        }

        void Frame::DrawPills() {
            BeginColumn(m_Origin.x, m_PageWidth);

            switch (static_cast<int>(m_Model.m_Tab) * 3 + m_State.m_Section) {
                case 0:
                    AimbotToggle();
                    TargetRows();
                    HeadRows();
                    break;
                case 1:
                    MovementRows();
                    SwitchingRows();
                    break;
                case 2:
                    WeaponRows();
                    break;
                case 3:
                    EspToggle();
                    TracerRow();
                    BoxRows();
                    break;
                case 4:
                    SkeletonToggle();
                    SkeletonRows();
                    break;
                case 5:
                    ChamsToggle();
                    ChamsRows();
                    break;
                case 6:
                    SpinToggle();
                    SpinRows();
                    LookDownToggle();
                    LookDownRows();
                    break;
                case 7:
                    AppearanceRows();
                    break;
                default:
                    KeyRows();
                    BuildText();
                    break;
            }
        }

        // ---- The rows ----

        void Frame::AimbotToggle() {
            ImGui::BeginDisabled(!m_Model.m_Aimbot && !m_Model.m_CanTickAimbot);
            Toggle(
                Control::Aimbot, "Aimbot", m_Model.m_Aimbot,
                "Hold right mouse to lock on. Changed settings apply from the next press."
            );
            ImGui::EndDisabled();
        }

        void Frame::TargetRows() {
            Slider(Control::AimFov, "FOV", m_Model.m_AimFov, "%.0f deg", "How far from the crosshair a target can be.");
            Slider(Control::AimRange, "Range##aimbot", m_Model.m_AimRange, "%.0f m", "How far from 47 a target can be.");
        }

        void Frame::HeadRows() {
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
        }

        void Frame::MovementRows() {
            Slider(
                Control::LockSpeed, "Lock speed", m_Model.m_LockSpeed, "%.0f deg/s", "The fastest the aimbot turns the camera."
            );
            Slider(Control::Strength, "Strength", m_Model.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m_Model.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            Toggle(Control::HardLock, "Hard lock", m_Model.m_HardLock, "Ignores your mouse while locked.");
        }

        void Frame::SwitchingRows() {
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

        void Frame::EspToggle() {
            Toggle(Control::Esp, "ESP", m_Model.m_Esp, "A box around every NPC in range.");
        }

        void Frame::TracerRow() {
            ImGui::BeginDisabled(!m_Model.m_Esp);
            Toggle(
                Control::Tracers, "Tracers", m_Model.m_Tracers,
                "Lines from the bottom of the screen to each NPC, in the box colour."
            );
            ImGui::EndDisabled();
        }

        void Frame::BoxRows() {
            ImGui::BeginDisabled(!m_Model.m_Esp);
            Slider(Control::EspDistance, "Max distance", m_Model.m_EspDistance, "%.0f m");
            Colour(Control::BoxColour, "Box colour", m_Model.m_BoxColour);
            ImGui::EndDisabled();
        }

        void Frame::SkeletonToggle() {
            ImGui::BeginDisabled(!m_Model.m_Esp);
            Toggle(Control::Skeleton, "Skeleton ESP", m_Model.m_Skeleton, "");
            ImGui::EndDisabled();
        }

        void Frame::SkeletonRows() {
            ImGui::BeginDisabled(!m_Model.m_Esp || !m_Model.m_Skeleton);
            Colour(Control::SkeletonColour, "Colour##skeleton", m_Model.m_SkeletonColour);
            Slider(Control::SkeletonThickness, "Thickness##skeleton", m_Model.m_SkeletonThickness, "%d px");
            Slider(
                Control::SkeletonRange, "Range##skeleton", m_Model.m_SkeletonRange, "%.0f m", "Never further than Max distance."
            );
            ImGui::EndDisabled();
        }

        void Frame::ChamsToggle() {
            Toggle(Control::Chams, "Chams", m_Model.m_Chams, "Colours the whole body, also through walls.");
        }

        void Frame::ChamsRows() {
            ImGui::BeginDisabled(!m_Model.m_Chams);
            Colour(Control::ChamsSeen, "Colour seen", m_Model.m_ChamsSeen);
            Colour(Control::ChamsHidden, "Colour hidden", m_Model.m_ChamsHidden);
            ImGui::EndDisabled();
        }

        void Frame::SpinToggle() {
            ImGui::BeginDisabled(!m_Model.m_CanTickSpin);
            Toggle(Control::Spin, "Spin", m_Model.m_Spin, "47's body turns in place, only on screen.");
            ImGui::EndDisabled();
            Note(m_Model.m_SpinNote);
        }

        void Frame::SpinRows() {
            ImGui::BeginDisabled(!m_Model.m_Spin);
            Slider(Control::SpinSpeed, "Spin speed", m_Model.m_SpinSpeed, "%.0f deg/s");
            ImGui::EndDisabled();
        }

        void Frame::LookDownToggle() {
            ImGui::BeginDisabled(!m_Model.m_CanTickSpin);
            Toggle(Control::LookDown, "Look down", m_Model.m_LookDown, "47's head bends to the floor, only on screen.");
            ImGui::EndDisabled();
            Note(m_Model.m_LookDownNote);
        }

        void Frame::LookDownRows() {
            ImGui::BeginDisabled(!m_Model.m_LookDown);
            Slider(Control::LookDownAngle, "Look-down angle", m_Model.m_LookDownAngle, "%.0f deg");
            ImGui::EndDisabled();
        }

        void Frame::AppearanceRows() {
            const Row s_Accent = NextRow();
            Report(Control::Accent, m_Painter.Colour(s_Accent, "Accent colour", m_Model.m_Accent, false));
            Tooltip("Marks what is on. Very light or dark colours are toned so the switches stay readable.");
            Report(Control::ResetAccent, m_Painter.Button(
                s_Accent, s_Accent.Right() - (s_Accent.Plain() ? 0.f : m_Em * 1.9f), "Reset colour", Anim(Control::ResetAccent)
            ));
            Slider(Control::Opacity, "Window opacity", m_Model.m_Opacity, "%.2f");
            Slider(Control::Scale, "UI scale", m_Model.m_Scale, "%.2f");
            m_State.m_ScaleHeld = ImGui::IsItemActive();
            const Row s_Reset = NextRow();
            m_Painter.RowPane(s_Reset, 0.f);
            m_Painter.Label(
                ImVec2(s_Reset.LabelX(), s_Reset.m_Pos.y), s_Reset.m_Height, Painter::White(c_LabelAlpha), "Defaults"
            );
            Report(Control::ResetUi, m_Painter.Button(s_Reset, s_Reset.Right(), "Reset UI settings", Anim(Control::ResetUi)));
            Tooltip("Colour, opacity, scale and tracers go back to their defaults.");
        }

        void Frame::KeyRows() {
            KeyRow("Insert", "Menu");
            KeyRow("F11", "Hide all");
            KeyRow("End", "Panic (aimbot off)");
        }

        void Frame::BuildText() {
            const float s_X = m_Size.m_Slot > 0.f ? MakeRow().LabelX() : m_X;
            m_Y += m_Em * 0.4f;
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.86f);
            m_Y += m_Painter.Note(
                ImVec2(s_X, m_Y), m_X + m_Width - s_X, Painter::White(c_QuietAlpha), m_Model.m_Build
            );
            ImGui::PopFont();
            m_Bottom = std::max(m_Bottom, m_Y);
        }
    }

    void Draw(Model& p_Model, State& p_State) {
        const int s_Frame = ImGui::GetFrameCount();
        const float s_Step = std::min(ImGui::GetIO().DeltaTime, c_MaxStep);
        const Measures& s_Measures = c_Measures[static_cast<int>(p_State.m_Layout)];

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
            s_Viewport->WorkSize.x / s_Measures.m_Width, s_Viewport->WorkSize.y / s_Measures.m_Height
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
        const float s_Rounding = p_State.m_Detached ? 0.f : s_Em * (p_State.m_Layout == Layout::Body ? 0.35f : c_Rounding);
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
            std::round(std::min(s_Em * s_Measures.m_Width, s_Viewport->WorkSize.x)),
            std::round(std::min(s_Em * s_Measures.m_Height, s_Viewport->WorkSize.y))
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
