#include "MenuAlt.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "MenuAltLane.h"

namespace MenuAlt {
    using Menu::Control;
    using Menu::ControlAnim;
    using Menu::Model;
    using Menu::Tab;

    namespace {
        constexpr float c_OpenSeconds = 0.18f;
        constexpr float c_ContentSeconds = 0.18f;
        constexpr float c_LaneSeconds = 0.2f; // from one page's height to the other's
        constexpr float c_MaxStep = 0.05f; // a hitch, or the menu back after F11, doesn't skip an animation
        constexpr float c_MinAlpha = 0.02f; // ImGui skips a window at 0

        // In font sizes. The SDK scales the font with the resolution, so the window follows. At the largest UI scale, 1.5,
        // it still fits a 16:9 screen, which is 114 x 64.
        constexpr float c_WindowWidth = 76.f;
        constexpr float c_HeaderHeight = 2.8f;
        constexpr float c_LaneHeight = 9.4f;
        constexpr float c_VisualsLaneHeight = 14.5f; // two rows of settings instead of four
        constexpr float c_TopPadding = 0.8f;
        constexpr float c_TitleHeight = 1.7f;
        constexpr float c_RowHeight = 2.15f;
        constexpr float c_RowPitch = 2.55f;
        constexpr float c_HelpHeight = 2.f;
        constexpr float c_WindowHeight = c_HeaderHeight + c_LaneHeight + c_TopPadding + c_TitleHeight + c_RowPitch * 4.f + 0.4f + c_HelpHeight;
        constexpr float c_MasterWidth = 15.f;
        constexpr float c_SidePadding = 1.2f;
        constexpr float c_ColumnGap = 1.2f;
        constexpr float c_BottomMargin = 1.2f; // between the window and the edge of the screen
        constexpr float c_SeeThrough = 0.5f; // of what the opacity setting leaves open: small text stays readable at its least
        constexpr float c_WindowRounding = 0.35f;
        constexpr float c_PopupRounding = 0.3f;

        constexpr const char* c_WarningIcon = "\xee\x80\x82";
        constexpr const char* c_TabNames[Menu::c_TabCount] = { "Aimbot", "Visuals", "Misc" };
        constexpr const char* c_TabHelp[Menu::c_TabCount] = {
            "Changed settings apply from the next press of right mouse.",
            "ESP draws a box around every NPC in range.",
            "Spin and look down turn 47 only on your screen.",
        };

        float LaneHeight(Tab p_Tab) {
            return p_Tab == Tab::Esp ? c_VisualsLaneHeight : c_LaneHeight;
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

        // One frame of the open menu: header, main switch and lane, settings, help line.
        class Frame {
        public:
            Frame(Model& p_Model, State& p_State, Painter& p_Painter) :
                m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em) {}

            void Draw(const Area& p_Window);

        private:
            void DrawHeader(const Area& p_Area);
            float DrawProblem(const Area& p_Area, float p_Left) const;
            void DrawMasters(const Area& p_Area);
            void DrawSettings(const Area& p_Area);
            void DrawHelp(const Area& p_Area) const;

            void AimbotPage();
            void VisualsPage();
            void MiscPage();

            // Widths and gaps in font sizes. The next rows go below each other there.
            void Column(float p_Width, const char* p_Title);

            Area NextRow() {
                const float s_Y = std::round(m_Y);
                m_Y += m_Em * c_RowPitch;
                return { ImVec2(m_X, s_Y), ImVec2(m_X + m_Width, s_Y + std::round(m_Em * c_RowHeight)) };
            }

            ControlAnim& Anim(Control p_Control) { return m_State.m_Controls[static_cast<int>(p_Control)]; }

            void Report(Control p_Control, bool p_Changed) {
                if (p_Changed) {
                    m_Model.MarkChanged(p_Control);
                }
            }

            void Switch(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Help) {
                Report(p_Control, m_Painter.Switch(NextRow(), p_Label, p_Value, Anim(p_Control), p_Help));
            }

            template<typename T>
            void Slider(
                Control p_Control, const char* p_Label, Menu::Ranged<T>& p_Value, const char* p_Format, const char* p_Help,
                bool p_Greyed = false
            ) {
                const Painter::Greyed s_Greyed(m_Painter, p_Greyed);
                Report(p_Control, m_Painter.Slider(NextRow(), p_Label, p_Value, p_Format, Anim(p_Control), p_Help));
            }

            void Colour(Control p_Control, const char* p_Label, float* p_Rgba, bool p_HasAlpha, const char* p_Help) {
                Report(p_Control, m_Painter.Colour(NextRow(), p_Label, p_Rgba, p_HasAlpha, Anim(p_Control), p_Help));
            }

            // What is wrong with the column's controls, below them so that none of them moves.
            void Warnings(const std::pair<const char*, const char*> (&p_Warnings)[2]);
            void KeyRow(const char* p_Key, const char* p_Text);

            Model& m_Model;
            State& m_State;
            Painter& m_Painter;
            const float m_Em;

            ImVec2 m_Origin; // top left of the first column
            float m_X = 0.f; // the column
            float m_Width = 0.f;
            float m_NextX = 0.f;
            float m_Y = 0.f; // where the next row goes
        };

        void Frame::Draw(const Area& p_Window) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const ImVec2& s_Min = p_Window.m_Min;
            const ImVec2& s_Max = p_Window.m_Max;
            const float s_Opacity = 1.f - (1.f - m_Model.m_Opacity.m_Value) * c_SeeThrough;
            const float s_Rounding = ImGui::GetStyle().WindowRounding;
            const float s_LaneY = std::round(s_Min.y + m_Em * c_HeaderHeight);
            const float s_SheetY = std::round(s_LaneY + m_Em * m_State.m_LaneHeight);
            const float s_HelpY = std::round(s_Max.y - m_Em * c_HelpHeight);
            const float s_LaneX = std::round(s_Min.x + m_Em * c_MasterWidth);

            if (m_State.m_Detached) {
                // Its own OS window has no see-through parts.
                s_List->AddRectFilled(s_Min, s_Max, Paint(Shade::c_Header));
            }

            // Only the surfaces are see-through, never a control.
            s_List->AddRectFilled(s_Min, ImVec2(s_Max.x, s_LaneY), Paint(Shade::c_Header, s_Opacity), s_Rounding, ImDrawFlags_RoundCornersTop);
            s_List->AddRectFilled(ImVec2(s_LaneX, s_LaneY), ImVec2(s_Max.x, s_SheetY), Paint(Shade::c_Lane, s_Opacity));
            s_List->AddRectFilled(ImVec2(s_Min.x, s_SheetY), ImVec2(s_Max.x, s_HelpY), Paint(Shade::c_Sheet, s_Opacity));
            s_List->AddRectFilled(ImVec2(s_Min.x, s_HelpY), s_Max, Paint(Shade::c_Track, s_Opacity), s_Rounding, ImDrawFlags_RoundCornersBottom);

            DrawHeader({ s_Min, ImVec2(s_Max.x, s_LaneY) });

            const float s_Alpha = ImGui::GetStyle().Alpha;
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, s_Alpha * std::max(Ease(m_State.m_Content), c_MinAlpha));
            DrawMasters({ ImVec2(s_Min.x, s_LaneY), ImVec2(s_LaneX, s_SheetY) });
            DrawLane({ ImVec2(s_LaneX, s_LaneY), ImVec2(s_Max.x, s_SheetY) }, m_Model, m_State, m_Painter);
            DrawSettings({ ImVec2(s_Min.x, s_SheetY), ImVec2(s_Max.x, s_HelpY) });
            ImGui::PopStyleVar();

            DrawHelp({ ImVec2(s_Min.x, s_HelpY), s_Max });
        }

        // ---- Around the page ----

        void Frame::DrawHeader(const Area& p_Area) {
            m_Painter.Text(
                ImVec2(p_Area.m_Min.x + m_Em, p_Area.m_Min.y), p_Area.Height(), Paint(Shade::c_White), "HITMAN HACKS",
                m_Painter.m_Fonts.m_Bold, 1.25f
            );

            const float s_Height = std::round(m_Em * 2.f);
            const float s_Y = std::round(p_Area.m_Min.y + (p_Area.Height() - s_Height) * 0.5f);
            float s_X = std::round(p_Area.m_Min.x + m_Em * c_MasterWidth);

            for (int i = 0; i < Menu::c_TabCount; ++i) {
                const Tab s_Tab = static_cast<Tab>(i);
                const char* s_State = s_Tab == Tab::Aimbot ? (m_Model.m_Aimbot ? "on" : "off")
                    : s_Tab == Tab::Esp ? (m_Model.m_Esp ? "on" : "off") : "";
                // As wide with "on" as with "off".
                const float s_Width = std::round(
                    m_Painter.TextWidth(c_TabNames[i], m_Painter.m_Fonts.m_Bold) + m_Em * 1.6f +
                    (*s_State ? m_Em * 0.4f + m_Painter.TextWidth("off") : 0.f)
                );

                if (m_Painter.PageTab(
                    { ImVec2(s_X, s_Y), ImVec2(s_X + s_Width, s_Y + s_Height) }, c_TabNames[i], s_State, m_Model.m_Tab == s_Tab,
                    m_State.m_Tabs[i], c_TabHelp[i]
                ) && m_Model.m_Tab != s_Tab) {
                    m_Model.m_Tab = s_Tab;
                    m_Model.MarkChanged(Control::Tab);
                    m_State.m_Content = 0.f;
                }

                s_X += s_Width + std::round(m_Em * 0.4f);
            }

            // From the right: what is wrong or the panic key, then the frame rate.
            const float s_FpsWidth = m_Painter.TextWidth(m_Model.m_Fps);
            float s_Right;

            if (*m_Model.m_Problem) {
                s_Right = DrawProblem(p_Area, s_X + s_FpsWidth + m_Em * 1.2f);
            }
            else {
                const char* c_Hint = "turns aimbot off";
                const float s_HintX = p_Area.m_Max.x - m_Em * c_SidePadding - m_Painter.TextWidth(c_Hint);
                s_Right = s_HintX - m_Em * 0.5f - m_Painter.TextWidth("End") - m_Em;
                m_Painter.Text(ImVec2(s_HintX, p_Area.m_Min.y), p_Area.Height(), Paint(Shade::c_White, 0.78f), c_Hint);
                m_Painter.KeyCap(ImVec2(s_Right, p_Area.m_Min.y), p_Area.Height(), "End", Shade::c_White);
            }

            m_Painter.Text(
                ImVec2(s_Right - m_Em * 1.2f - s_FpsWidth, p_Area.m_Min.y), p_Area.Height(), Paint(Shade::c_White, 0.78f), m_Model.m_Fps
            );
        }

        // Why the aimbot doesn't work, on every page. Returns its left edge.
        float Frame::DrawProblem(const Area& p_Area, float p_Left) const {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            char s_Text[256];
            snprintf(
                s_Text, sizeof(s_Text), "%s%s%s", m_Model.m_Problem, *m_Model.m_ProblemDetail ? "\n" : "", m_Model.m_ProblemDetail
            );
            const ImVec2 s_TextSize = ImGui::CalcTextSize(s_Text);
            const float s_Icon = m_Em * 2.2f;
            const float s_X = std::max(p_Left, std::round(p_Area.m_Max.x - s_TextSize.x - s_Icon - m_Em * 1.f));
            const ImVec2 s_Min(s_X, p_Area.m_Min.y);
            s_List->AddRectFilled(
                s_Min, p_Area.m_Max, Paint(Shade::c_Warning), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTopRight
            );
            m_Painter.Text(ImVec2(s_X + m_Em * 0.7f, s_Min.y), p_Area.Height(), Paint(Shade::c_Ink), c_WarningIcon);
            s_List->PushClipRect(s_Min, p_Area.m_Max, true);
            s_List->AddText(
                ImVec2(std::floor(s_X + s_Icon), std::floor(s_Min.y + (p_Area.Height() - s_TextSize.y) * 0.5f)), Paint(Shade::c_Ink), s_Text
            );
            s_List->PopClipRect();
            return s_X;
        }

        // The page's own switches, next to what they do in the lane.
        void Frame::DrawMasters(const Area& p_Area) {
            ImGui::PushID("main");

            switch (m_Model.m_Tab) {
                case Tab::Aimbot: {
                    const Painter::Greyed s_Greyed(m_Painter, !m_Model.m_Aimbot && !m_Model.m_CanTickAimbot);
                    Report(Control::Aimbot, m_Painter.Master(
                        p_Area, "Aimbot", m_Model.m_Aimbot, m_Model.m_CanTickAimbot ? "Hold right mouse to lock" : "Aim key not bound",
                        Anim(Control::Aimbot),
                        "Hold right mouse to lock on. Changed settings apply from the next press."
                    ));
                    break;
                }
                case Tab::Esp:
                    Report(Control::Esp, m_Painter.Master(
                        p_Area, "ESP", m_Model.m_Esp, "F11 hides everything", Anim(Control::Esp), "A box around every NPC in range."
                    ));
                    break;
                default: {
                    const float s_Middle = std::round((p_Area.m_Min.y + p_Area.m_Max.y) * 0.5f);
                    const float s_Gap = std::max(1.f, std::round(m_Em * 0.12f));
                    ImGui::GetWindowDrawList()->AddRectFilled(
                        ImVec2(p_Area.m_Min.x, s_Middle - s_Gap), ImVec2(p_Area.m_Max.x, s_Middle), Paint(Shade::c_Lane)
                    );
                    const Painter::Greyed s_Greyed(m_Painter, !m_Model.m_CanTickSpin);
                    Report(Control::Spin, m_Painter.Master(
                        { p_Area.m_Min, ImVec2(p_Area.m_Max.x, s_Middle - s_Gap) }, "Spin", m_Model.m_Spin, "", Anim(Control::Spin),
                        "47's body turns in place, only on screen."
                    ));
                    Report(Control::LookDown, m_Painter.Master(
                        { ImVec2(p_Area.m_Min.x, s_Middle), p_Area.m_Max }, "Look down", m_Model.m_LookDown, "", Anim(Control::LookDown),
                        "47's head bends to the floor, only on screen."
                    ));
                    break;
                }
            }

            ImGui::PopID();
        }

        void Frame::DrawSettings(const Area& p_Area) {
            // Flattened: the keyboard moves from the main switch straight to the settings.
            ImGui::SetCursorScreenPos(p_Area.m_Min);
            ImGui::BeginChild("##tab", p_Area.Size(), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);

            if (m_State.m_Content == 0.f) {
                ImGui::SetScrollY(0.f);
            }

            m_Origin = ImGui::GetCursorScreenPos();
            m_NextX = std::round(m_Origin.x + m_Em * c_SidePadding);

            switch (m_Model.m_Tab) {
                case Tab::Aimbot:
                    AimbotPage();
                    break;
                case Tab::Esp:
                    VisualsPage();
                    break;
                default:
                    MiscPage();
                    break;
            }

            ImGui::EndChild();
        }

        // Fixed place for the explanations, so none of them covers a control.
        void Frame::DrawHelp(const Area& p_Area) const {
            const char* s_Help = *m_Painter.Help() ? m_Painter.Help() : c_TabHelp[static_cast<int>(m_Model.m_Tab)];
            const char* c_Tip = "Ctrl+click a bar to type a number";
            const float s_Padding = m_Em * c_SidePadding;
            m_Painter.Text(ImVec2(p_Area.m_Min.x + s_Padding, p_Area.m_Min.y), p_Area.Height(), Paint(Shade::c_Ink), s_Help);
            m_Painter.Text(
                ImVec2(p_Area.m_Max.x - s_Padding - m_Painter.TextWidth(c_Tip), p_Area.m_Min.y), p_Area.Height(), Paint(Shade::c_Ink, 0.85f), c_Tip
            );
        }

        // ---- The settings ----

        void Frame::Column(float p_Width, const char* p_Title) {
            m_X = m_NextX;
            m_Width = std::round(m_Em * p_Width);
            m_NextX = std::round(m_X + m_Width + m_Em * c_ColumnGap);
            m_Y = m_Origin.y + m_Em * c_TopPadding;
            m_Painter.Text(ImVec2(m_X, m_Y), m_Em * (c_TitleHeight - 0.45f), Paint(Shade::c_Ink), p_Title, m_Painter.m_Fonts.m_Bold);
            m_Y += m_Em * c_TitleHeight;
        }

        void Frame::Warnings(const std::pair<const char*, const char*> (&p_Warnings)[2]) {
            char s_Text[384];
            int s_Length = 0;
            s_Text[0] = '\0';

            for (const auto& [s_Name, s_Problem] : p_Warnings) {
                if (*s_Problem && s_Length < static_cast<int>(sizeof(s_Text))) {
                    s_Length += snprintf(
                        s_Text + s_Length, sizeof(s_Text) - s_Length, "%s%s: %s", s_Length > 0 ? "\n" : "", s_Name, s_Problem
                    );
                }
            }

            if (s_Length == 0) {
                return;
            }

            const float s_Left = m_Em * 2.f;
            const float s_Pad = m_Em * 0.3f;
            const float s_Wrap = m_Width - s_Left - m_Em * 0.5f;
            const float s_TextHeight = ImGui::CalcTextSize(s_Text, nullptr, false, s_Wrap).y;
            const float s_Height = std::round(s_TextHeight + s_Pad * 2.f);
            ImGui::SetCursorScreenPos(ImVec2(m_X, m_Y));
            ImGui::Dummy(ImVec2(m_Width, s_Height)); // for the scroll range
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            s_List->AddRectFilled(ImVec2(m_X, m_Y), ImVec2(m_X + m_Width, m_Y + s_Height), Paint(Shade::c_Warning), m_Em * 0.18f);
            m_Painter.Text(ImVec2(m_X + m_Em * 0.5f, m_Y + s_Pad), m_Em * 1.1f, Paint(Shade::c_Ink), c_WarningIcon);
            s_List->AddText(
                ImGui::GetFont(), m_Em, ImVec2(std::floor(m_X + s_Left), std::floor(m_Y + s_Pad)), Paint(Shade::c_Ink), s_Text, nullptr, s_Wrap
            );
            m_Y += s_Height;
        }

        void Frame::KeyRow(const char* p_Key, const char* p_Text) {
            const Area s_Row = NextRow();
            m_Painter.KeyCap(s_Row.m_Min, s_Row.Height(), p_Key, Shade::c_Ink);
            m_Painter.Text(ImVec2(s_Row.m_Min.x + m_Em * 4.4f, s_Row.m_Min.y), s_Row.Height(), Paint(Shade::c_Ink), p_Text);
        }

        void Frame::AimbotPage() {
            Column(16.5f, "Target");
            Slider(Control::AimFov, "FOV", m_Model.m_AimFov, "%.0f deg", "How far from the crosshair a target can be.");
            Slider(Control::AimRange, "Range##aimbot", m_Model.m_AimRange, "%.0f m", "How far from 47 a target can be.");
            Switch(
                Control::AutoSwitch, "Auto switch target", m_Model.m_AutoSwitch, "Locks the next target when this one dies or is lost."
            );
            Slider(
                Control::RetargetDelay, "Retarget delay", m_Model.m_RetargetDelay, "%.2f s",
                "How long your mouse is free before the next lock.", !m_Model.m_AutoSwitch
            );

            Column(16.5f, "Aim point");
            Switch(
                Control::HeadBone, "Use head bone", m_Model.m_HeadBone, "Aims at the real head, also on seated and crouched NPCs."
            );
            Slider(
                Control::BoneOffset, "Aim offset up", m_Model.m_BoneOffset, "%.2f m", "Raises the aim point above the head bone.",
                !m_Model.m_HeadBone
            );
            Slider(
                Control::HeadHeight, "Head height", m_Model.m_HeadHeight, "%.2f m",
                "Height above the feet. Used when the head bone is off or can't be read."
            );

            Column(16.5f, "Movement");
            Slider(
                Control::LockSpeed, "Lock speed", m_Model.m_LockSpeed, "%.0f deg/s", "The fastest the aimbot turns the camera."
            );
            Slider(Control::Strength, "Strength", m_Model.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m_Model.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            Switch(Control::HardLock, "Hard lock", m_Model.m_HardLock, "Ignores your mouse while locked.");

            Column(20.5f, "Weapon");
            Slider(
                Control::Recoil, "Recoil", m_Model.m_Recoil, "%d",
                "0: no kick. 50: the game's own. 100: every gun kicks like a Desert Eagle."
            );
            {
                const Painter::Greyed s_Greyed(m_Painter, *m_Model.m_RecoilModeProblem != '\0');
                Report(Control::RecoilMode, m_Painter.Choice(
                    NextRow(), "While locked", { "Always hit", "Wait" },
                    {
                        "Every shot goes to the head, also while the view is thrown up.",
                        "A click fires once the aim is back on the head.",
                    },
                    m_Model.m_RecoilMode, Anim(Control::RecoilMode)
                ));
            }
            Warnings({ { "Recoil", m_Model.m_RecoilProblem }, { "While locked", m_Model.m_RecoilModeProblem } });
        }

        void Frame::VisualsPage() {
            const Painter::Greyed s_NoEsp(m_Painter, !m_Model.m_Esp);
            Column(17.5f, "Boxes");
            Slider(Control::EspDistance, "Max distance", m_Model.m_EspDistance, "%.0f m", "NPCs further away get no box, line or skeleton.");
            Switch(
                Control::Tracers, "Tracers", m_Model.m_Tracers, "Lines from the bottom of the screen to each NPC, in the box colour."
            );
            Column(17.5f, "");
            Colour(Control::BoxColour, "Box colour", m_Model.m_BoxColour, true, "For the boxes and the tracers. Click to change it.");

            Column(17.5f, "Skeleton");
            Switch(Control::Skeleton, "Skeleton ESP", m_Model.m_Skeleton, "The bones of every NPC in the skeleton's range.");
            const Painter::Greyed s_NoSkeleton(m_Painter, !m_Model.m_Skeleton);
            Slider(
                Control::SkeletonRange, "Range##skeleton", m_Model.m_SkeletonRange, "%.0f m", "Never further than Max distance."
            );
            Column(17.5f, "");
            Colour(Control::SkeletonColour, "Colour##skeleton", m_Model.m_SkeletonColour, true, "Click to change it.");
            Slider(Control::SkeletonThickness, "Thickness##skeleton", m_Model.m_SkeletonThickness, "%d px", "How thick the bones' lines are.");
        }

        void Frame::MiscPage() {
            Column(22.f, "Anti-aim");
            Slider(Control::SpinSpeed, "Spin speed", m_Model.m_SpinSpeed, "%.0f deg/s", "How fast 47 turns.", !m_Model.m_Spin);
            Slider(
                Control::LookDownAngle, "Look-down angle", m_Model.m_LookDownAngle, "%.0f deg", "How far 47's head bends.",
                !m_Model.m_LookDown
            );
            Warnings({ { "Spin", m_Model.m_SpinNote }, { "Look down", m_Model.m_LookDownNote } });

            Column(28.f, "Appearance");
            Colour(
                Control::Accent, "Accent colour", m_Model.m_Accent, false,
                "Fills a main switch that is on, and marks what it does. Click to change it."
            );
            Slider(Control::Opacity, "Window opacity", m_Model.m_Opacity, "%.2f", "How much of the game shows through the menu.");
            Slider(Control::Scale, "UI scale", m_Model.m_Scale, "%.2f", "The menu changes size when you let go.");
            m_State.m_ScaleHeld = ImGui::IsItemActive();
            const Area s_Row = NextRow();
            const float s_Split = std::round(s_Row.m_Min.x + s_Row.Width() * 0.44f);
            Report(Control::ResetAccent, m_Painter.Button(
                { s_Row.m_Min, ImVec2(s_Split, s_Row.m_Max.y) }, "Reset colour", Anim(Control::ResetAccent), "Puts the default red back."
            ));
            Report(Control::ResetUi, m_Painter.Button(
                { ImVec2(s_Split + std::round(m_Em * 0.4f), s_Row.m_Min.y), s_Row.m_Max }, "Reset UI settings", Anim(Control::ResetUi),
                "Colour, opacity, scale and tracers go back to their defaults."
            ));

            Column(21.f, "Keys");
            KeyRow("Insert", "Menu");
            KeyRow("F11", "Hide all");
            KeyRow("End", "Panic (aimbot off)");
            ImGui::GetWindowDrawList()->AddText(
                ImGui::GetFont(), m_Em, ImVec2(std::floor(m_X), std::floor(m_Y)), Paint(Shade::c_Ink, 0.78f), m_Model.m_Build, nullptr, m_Width
            );
        }
    }

    void Draw(Model& p_Model, State& p_State) {
        const int s_Frame = ImGui::GetFrameCount();
        const float s_Step = std::min(ImGui::GetIO().DeltaTime, c_MaxStep);

        p_Model.m_Changes = 0;

        // Only does the maths when the picked colour changed.
        if (!std::equal(p_Model.m_Accent, p_Model.m_Accent + 3, p_State.m_PickedAccent)) {
            std::copy_n(p_Model.m_Accent, 3, p_State.m_PickedAccent);
            p_State.m_Theme = MakeTheme(p_Model.m_Accent);
        }

        const float s_LaneTarget = LaneHeight(p_Model.m_Tab);

        if (p_State.m_LastFrame != s_Frame - 1) {
            p_State.m_Open = 0.f;
            p_State.m_Content = 0.f;
            p_State.m_LaneHeight = s_LaneTarget;
            p_State.m_ScaleHeld = false;
        }

        p_State.m_LastFrame = s_Frame;
        p_State.m_Open = p_State.m_Still ? 1.f : Approach(p_State.m_Open, 1.f, s_Step / c_OpenSeconds);
        p_State.m_Content = p_State.m_Still ? 1.f : Approach(p_State.m_Content, 1.f, s_Step / c_ContentSeconds);
        p_State.m_LaneHeight = p_State.m_Still ? s_LaneTarget : Approach(
            p_State.m_LaneHeight, s_LaneTarget, (c_VisualsLaneHeight - c_LaneHeight) * s_Step / c_LaneSeconds
        );

        const bool s_Rescaled = !p_State.m_ScaleHeld && p_State.m_AppliedScale != p_Model.m_Scale.m_Value;

        if (s_Rescaled) {
            p_State.m_AppliedScale = p_Model.m_Scale.m_Value;
        }

        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        const Menu::Fonts& s_Fonts = p_Model.m_Fonts;

        // The UI scale goes into the font size, which child windows and the colour picker follow. Never so large that the
        // window is bigger than the game.
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize);
        const float s_Fit = std::min(
            s_Viewport->WorkSize.x / c_WindowWidth, s_Viewport->WorkSize.y / c_WindowHeight
        ) / ImGui::GetFontSize();
        ImGui::PopFont();
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize * std::min(p_State.m_AppliedScale, s_Fit));
        const float s_Em = ImGui::GetFontSize();

        // For what ImGui draws itself: the colour picker, the box a number is typed in, a scroll bar.
        const std::pair<ImGuiCol, ImVec4> s_Colors[] = {
            { ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f) }, // the surfaces are ours
            { ImGuiCol_PopupBg, Shade::c_Sheet },
            { ImGuiCol_Border, Faded(Shade::c_Ink, 0.55f) },
            { ImGuiCol_Text, Shade::c_Ink },
            { ImGuiCol_TextDisabled, Faded(Shade::c_Ink, 0.7f) },
            { ImGuiCol_TextSelectedBg, Faded(Shade::c_Fill, 0.45f) },
            { ImGuiCol_InputTextCursor, Shade::c_Ink },
            { ImGuiCol_FrameBg, Shade::c_White },
            { ImGuiCol_FrameBgHovered, Shade::c_White },
            { ImGuiCol_FrameBgActive, Shade::c_White },
            { ImGuiCol_Button, Shade::c_Track },
            { ImGuiCol_ButtonHovered, Faded(Shade::c_Fill, 0.45f) },
            { ImGuiCol_ButtonActive, Faded(Shade::c_Fill, 0.45f) },
            { ImGuiCol_Header, Shade::c_Track },
            { ImGuiCol_HeaderHovered, Faded(Shade::c_Fill, 0.45f) },
            { ImGuiCol_HeaderActive, Faded(Shade::c_Fill, 0.45f) },
            { ImGuiCol_CheckMark, Shade::c_Ink },
            { ImGuiCol_NavCursor, ImVec4(0.f, 0.f, 0.f, 0.f) }, // the controls draw their own
            { ImGuiCol_ScrollbarBg, ImVec4(0.f, 0.f, 0.f, 0.f) },
            { ImGuiCol_ScrollbarGrab, Faded(Shade::c_Ink, 0.4f) },
        };

        for (const auto& [s_Col, s_Value] : s_Colors) {
            ImGui::PushStyleColor(s_Col, s_Value);
        }

        // A detached window is its own OS window without see-through corners.
        const float s_Rounding = p_State.m_Detached ? 0.f : s_Em * c_WindowRounding;
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(Ease(p_State.m_Open), c_MinAlpha));
        ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.f); // Painter::Greyed has its own colours
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, s_Rounding);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, s_Em * c_PopupRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Em * 0.18f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, s_Em * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(s_Em * 0.5f, s_Em * 0.3f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Em * 0.6f, s_Em * 0.6f)); // the colour picker
        constexpr int c_StyleVarCount = 9;

        const ImVec2 s_Size(
            std::round(std::min(s_Em * c_WindowWidth, s_Viewport->WorkSize.x)),
            std::round(std::min(s_Em * c_WindowHeight, s_Viewport->WorkSize.y))
        );
        ImGui::SetNextWindowPos(
            ImVec2(
                std::round(s_Viewport->WorkPos.x + (s_Viewport->WorkSize.x - s_Size.x) * 0.5f),
                std::round(s_Viewport->WorkPos.y + std::max(s_Viewport->WorkSize.y - s_Size.y - s_Em * c_BottomMargin, 0.f))
            ),
            ImGuiCond_FirstUseEver
        );
        ImGui::SetNextWindowSize(s_Size);

        // The window grows with the UI scale. Moved before Begin, so it never reaches past the edge.
        if (s_Rescaled && p_State.m_PlacedOnScreen) {
            ImGui::SetNextWindowPos(KeepOnScreen(p_State.m_Position, s_Size, *s_Viewport));
        }

        // Only for the window itself: the surfaces reach its edges.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));

        const bool s_Visible = ImGui::Begin(
            "HITMAN HACKS###AimAssistWindowAlt", nullptr,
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
            Painter s_Painter(s_Fonts, p_State.m_Theme, s_Step, p_State.m_Still);
            const ImVec2 s_Min = ImGui::GetWindowPos();
            Frame(p_Model, p_State, s_Painter).Draw(
                { s_Min, ImVec2(s_Min.x + ImGui::GetWindowWidth(), s_Min.y + ImGui::GetWindowHeight()) }
            );
        }

        ImGui::End();
        ImGui::PopStyleVar(c_StyleVarCount);
        ImGui::PopStyleColor(IM_ARRAYSIZE(s_Colors));
        ImGui::PopFont();
    }
}
