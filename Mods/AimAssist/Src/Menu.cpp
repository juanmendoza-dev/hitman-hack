#include "Menu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace Menu {
    namespace {
        constexpr float c_OpenSeconds = 0.18f;
        constexpr float c_ContentSeconds = 0.15f;
        constexpr float c_HighlightSpeed = 20.f; // per second, of the distance left
        constexpr float c_MaxStep = 0.05f; // a hitch, or the menu back after F11, doesn't skip an animation
        constexpr float c_MinAlpha = 0.02f; // ImGui skips a window at 0

        // In font sizes. The SDK scales the font with the resolution, so the window follows.
        constexpr float c_Width = 50.f;
        constexpr float c_Height = 38.5f;
        constexpr float c_SidebarWidth = 9.f;
        constexpr float c_StatusHeight = 2.4f;
        constexpr float c_Rounding = 0.3f;
        constexpr float c_ContentPadding = 1.5f;
        // The columns of a tab. The number ends at the right edge, the control takes what is left.
        constexpr float c_SectionWidth = 6.5f;
        constexpr float c_LabelWidth = 8.8f;
        constexpr float c_ValueWidth = 4.8f;
        constexpr float c_SlideDistance = 0.5f;

        constexpr float c_QuietAlpha = 0.66f; // white text that steps back
        constexpr ImVec4 c_Amber(1.f, 0.72f, 0.25f, 1.f); // something is wrong

        // The white knob on the accent stays visible between these luminances.
        constexpr float c_MinAccentLuminance = 0.08f;
        constexpr float c_MaxAccentLuminance = 0.40f;

        // Material icons, merged into every SDK font.
        constexpr const char* c_TabNames[c_TabCount] = { "Aimbot", "ESP", "Misc" };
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

        // One frame of the open menu: the model's values through the painter's controls. A tab is one column of rows, in
        // sections: section name, label, control, number, each at its own fixed x.
        class Frame {
        public:
            Frame(Model& p_Model, State& p_State, const Painter& p_Painter) :
                m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em) {}

            void DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawTab(const ImVec2& p_Size);
            void DrawStatus(const ImVec2& p_Min, const ImVec2& p_Max);

        private:
            void DrawAimbotTab();
            void DrawEspTab();
            void DrawMiscTab();

            void Header(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Tooltip);
            void Problem();
            void Section(const char* p_Title);

            ControlAnim& Anim(Control p_Control) { return m_State.m_Controls[static_cast<int>(p_Control)]; }

            void Report(Control p_Control, bool p_Changed) {
                if (p_Changed) {
                    m_Model.MarkChanged(p_Control);
                }
            }

            // The next row of the section.
            Row NextRow() {
                const Row s_Row {
                    ImVec2(m_Origin.x + m_Em * c_SectionWidth, m_Y), m_Width - m_Em * c_SectionWidth, m_Em * c_RowHeight,
                    m_Em * c_LabelWidth, m_Em * c_ValueWidth
                };
                m_Y += s_Row.m_Height;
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

            static void Tooltip(const char* p_Text) {
                if (*p_Text) {
                    ImGui::SetItemTooltip("%s", p_Text);
                }
            }

            // What is wrong with the row above, under its control.
            void Note(const char* p_Text) {
                if (*p_Text) {
                    const float s_X = m_Origin.x + m_Em * (c_SectionWidth + c_LabelWidth);
                    m_Y += m_Painter.Note(
                        ImVec2(s_X, m_Y), m_Origin.x + m_Width - s_X, ImGui::GetColorU32(c_Amber), p_Text
                    ) + m_Em * 0.35f;
                }
            }

            void KeyRow(const char* p_Key, const char* p_Text) {
                const Row s_Row = NextRow();
                m_Painter.Key(s_Row.m_Pos, p_Key);
                m_Painter.Label(ImVec2(s_Row.ControlX(), s_Row.m_Pos.y), s_Row.m_Height, Painter::White(c_QuietAlpha), p_Text);
            }

            Model& m_Model;
            State& m_State;
            const Painter& m_Painter;
            const float m_Em;

            ImVec2 m_Origin; // top left of the tab
            float m_Width = 0.f;
            float m_Y = 0.f; // where the next row goes
        };

        void Frame::DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Left = p_Min.x + m_Em * 1.1f;
            const float s_ItemHeight = std::round(m_Em * 2.4f);
            const float s_ItemWidth = p_Max.x - p_Min.x;

            s_List->AddRectFilled(
                p_Min, p_Max, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.3f)), ImGui::GetStyle().WindowRounding,
                ImDrawFlags_RoundCornersLeft
            );

            ImGui::PushFont(m_Painter.m_Fonts.m_Black, ImGui::GetStyle().FontSizeBase * 1.45f);
            const float s_TitleSize = ImGui::GetFontSize();
            const float s_TitleY = std::floor(p_Min.y + m_Em * 1.f);
            s_List->AddText(ImVec2(std::floor(s_Left), s_TitleY), Painter::White(1.f), "HITMAN");
            s_List->AddText(ImVec2(std::floor(s_Left), std::floor(s_TitleY + s_TitleSize * 0.9f)), Painter::White(1.f), "HACKS");
            ImGui::PopFont();

            // From edge to edge, so the open tab reads as cut out of the sidebar.
            const ImVec2 s_First(p_Min.x, std::floor(p_Min.y + m_Em * 5.2f));
            const float s_BlockY = std::round(s_First.y + s_ItemHeight * m_State.m_TabPosition);
            s_List->AddRectFilled(
                ImVec2(s_First.x, s_BlockY), ImVec2(s_First.x + s_ItemWidth, s_BlockY + s_ItemHeight), Painter::White(0.94f)
            );

            for (int i = 0; i < c_TabCount; ++i) {
                const ImVec2 s_Pos(s_First.x, s_First.y + s_ItemHeight * static_cast<float>(i));
                ImGui::SetCursorScreenPos(s_Pos);

                if (ImGui::InvisibleButton(c_TabNames[i], ImVec2(s_ItemWidth, s_ItemHeight), ImGuiButtonFlags_EnableNav) &&
                    static_cast<int>(m_Model.m_Tab) != i) {
                    m_Model.m_Tab = static_cast<Tab>(i);
                    m_Model.MarkChanged(Control::Tab);
                    m_State.m_Content = 0.f;
                }

                const bool s_Selected = static_cast<int>(m_Model.m_Tab) == i;
                const float s_Covered = std::max(0.f, 1.f - std::fabs(m_State.m_TabPosition - static_cast<float>(i)));
                ControlAnim& s_Anim = m_State.m_Tabs[i];
                m_Painter.Animate(s_Anim, s_Selected ? 1.f : 0.f, ImGui::IsItemHovered());

                const ImU32 s_Color = Painter::TextOnBlock(s_Covered, c_QuietAlpha + (1.f - c_QuietAlpha) * s_Anim.m_Hover);
                m_Painter.Label(ImVec2(s_Left, s_Pos.y), s_ItemHeight, s_Color, c_TabIcons[i]);
                ImGui::PushFont(m_Painter.m_Fonts.m_Bold, 0.f);
                m_Painter.Label(ImVec2(s_Left + m_Em * 1.6f, s_Pos.y), s_ItemHeight, s_Color, c_TabNames[i]);
                ImGui::PopFont();
            }

            const ImVec2 s_Key(s_Left, p_Max.y - m_Em * (c_StatusHeight + c_RowHeight) * 0.5f);
            m_Painter.Key(s_Key, "End");
            m_Painter.Label(ImVec2(s_Key.x + m_Em * 2.8f, s_Key.y), m_Em * c_RowHeight, Painter::White(c_QuietAlpha), "aimbot off");
        }

        void Frame::DrawTab(const ImVec2& p_Size) {
            // Flattened: the keyboard moves from the sidebar straight to the controls.
            ImGui::BeginChild("##tab", p_Size, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);

            const int s_FirstVertex = ImGui::GetWindowDrawList()->VtxBuffer.Size;

            if (m_Model.Changed(Control::Tab)) {
                ImGui::SetScrollY(0.f);
            }

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * std::max(Ease(m_State.m_Content), c_MinAlpha));

            m_Origin = ImGui::GetCursorScreenPos();
            m_Width = ImGui::GetContentRegionAvail().x;
            m_Y = m_Origin.y;

            switch (m_Model.m_Tab) {
                case Tab::Aimbot:
                    DrawAimbotTab();
                    break;
                case Tab::Esp:
                    DrawEspTab();
                    break;
                default:
                    DrawMiscTab();
                    break;
            }

            // For the scroll range.
            ImGui::SetCursorScreenPos(ImVec2(m_Origin.x, m_Y));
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

        // The tab's name and its main switch in one line. The switch sits on the same x as every control under it.
        void Frame::Header(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Tooltip) {
            const Row s_Row {
                ImVec2(m_Origin.x, m_Y), m_Width, m_Em * 2.2f, m_Em * (c_SectionWidth + c_LabelWidth), m_Em * c_ValueWidth,
                1.f
            };
            ImGui::PushFont(m_Painter.m_Fonts.m_Bold, ImGui::GetStyle().FontSizeBase * 1.45f);
            Report(p_Control, m_Painter.Toggle(s_Row, p_Label, p_Value, Anim(p_Control)));
            ImGui::PopFont();
            Tooltip(p_Tooltip);
            m_Y += s_Row.m_Height + m_Em * 0.4f;
        }

        void Frame::Problem() {
            if (!*m_Model.m_Problem) {
                return;
            }

            const float s_Indent = m_Em * 1.6f;
            const ImU32 s_Color = ImGui::GetColorU32(c_Amber);
            char s_Text[256];
            snprintf(
                s_Text, sizeof(s_Text), "%s%s%s", m_Model.m_Problem, *m_Model.m_ProblemDetail ? ": " : "",
                m_Model.m_ProblemDetail
            );
            m_Painter.Note(ImVec2(m_Origin.x, m_Y), m_Width, s_Color, c_WarningIcon);
            m_Y += m_Painter.Note(ImVec2(m_Origin.x + s_Indent, m_Y), m_Width - s_Indent, s_Color, s_Text) + m_Em * 0.6f;
        }

        // A rule across the tab, then the name level with the section's first row. The first thing in a tab has no rule.
        void Frame::Section(const char* p_Title) {
            if (m_Y > m_Origin.y) {
                m_Y = std::floor(m_Y + m_Em * 0.55f);
                ImGui::GetWindowDrawList()->AddRectFilled(
                    ImVec2(m_Origin.x, m_Y), ImVec2(m_Origin.x + m_Width, m_Y + 1.f), Painter::White(0.16f)
                );
                m_Y += m_Em * 0.55f;
            }

            ImGui::PushFont(m_Painter.m_Fonts.m_Bold, 0.f);
            m_Painter.Label(ImVec2(m_Origin.x, m_Y), m_Em * c_RowHeight, Painter::White(1.f), p_Title);
            ImGui::PopFont();
        }

        void Frame::DrawAimbotTab() {
            Model& m = m_Model;

            ImGui::BeginDisabled(!m.m_Aimbot && !m.m_CanTickAimbot);
            Header(
                Control::Aimbot, "Aimbot", m.m_Aimbot,
                "Hold right mouse to lock on. Changed settings apply from the next press."
            );
            ImGui::EndDisabled();
            Problem();

            Section("Targeting");
            Slider(Control::AimFov, "FOV", m.m_AimFov, "%.0f deg", "How far from the crosshair a target can be.");
            Slider(Control::AimRange, "Range##aimbot", m.m_AimRange, "%.0f m", "How far from 47 a target can be.");
            Toggle(
                Control::HeadBone, "Use head bone", m.m_HeadBone, "Aims at the real head, also on seated and crouched NPCs."
            );
            ImGui::BeginDisabled(!m.m_HeadBone);
            Slider(
                Control::BoneOffset, "Aim offset up", m.m_BoneOffset, "%.2f m", "Raises the aim point above the head bone."
            );
            ImGui::EndDisabled();
            Slider(
                Control::HeadHeight, "Head height", m.m_HeadHeight, "%.2f m",
                "Height above the feet. Used when the head bone is off or can't be read."
            );

            Section("Movement");
            Slider(
                Control::LockSpeed, "Lock speed", m.m_LockSpeed, "%.0f deg/s", "The fastest the aimbot turns the camera."
            );
            Slider(Control::Strength, "Strength", m.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            Toggle(Control::HardLock, "Hard lock", m.m_HardLock, "Ignores your mouse while locked.");

            Section("Switching");
            Toggle(
                Control::AutoSwitch, "Auto switch target", m.m_AutoSwitch,
                "Locks the next target when this one dies or is lost."
            );
            ImGui::BeginDisabled(!m.m_AutoSwitch);
            Slider(
                Control::RetargetDelay, "Retarget delay", m.m_RetargetDelay, "%.2f s",
                "How long your mouse is free before the next lock."
            );
            ImGui::EndDisabled();

            Section("Weapon");
            Slider(
                Control::Recoil, "Recoil", m.m_Recoil, "%d",
                "0: no kick. 50: the game's own. 100: every gun kicks like a Desert Eagle."
            );
            Note(m.m_RecoilProblem);
            ImGui::BeginDisabled(*m.m_RecoilModeProblem != '\0');
            Report(Control::RecoilMode, m_Painter.Segmented(
                NextRow(), "While locked", { "Always hit", "Wait" },
                {
                    "Every shot goes to the head, also while the view is thrown up.",
                    "A click fires once the aim is back on the head.",
                },
                m.m_RecoilMode, Anim(Control::RecoilMode)
            ));
            ImGui::EndDisabled();
            Note(m.m_RecoilModeProblem);
        }

        void Frame::DrawEspTab() {
            Model& m = m_Model;

            Header(Control::Esp, "ESP", m.m_Esp, "");

            ImGui::BeginDisabled(!m.m_Esp);
            Section("Boxes");
            Toggle(
                Control::Tracers, "Tracers", m.m_Tracers,
                "Lines from the bottom of the screen to each NPC, in the box colour."
            );
            Slider(Control::EspDistance, "Max distance", m.m_EspDistance, "%.0f m");
            Report(Control::BoxColour, m_Painter.Colour(NextRow(), "Box colour", m.m_BoxColour, true));

            Section("Skeleton");
            Toggle(Control::Skeleton, "Skeleton ESP", m.m_Skeleton, "");
            ImGui::BeginDisabled(!m.m_Skeleton);
            Report(Control::SkeletonColour, m_Painter.Colour(NextRow(), "Colour##skeleton", m.m_SkeletonColour, true));
            Slider(Control::SkeletonThickness, "Thickness##skeleton", m.m_SkeletonThickness, "%d px");
            Slider(
                Control::SkeletonRange, "Range##skeleton", m.m_SkeletonRange, "%.0f m", "Never further than Max distance."
            );
            ImGui::EndDisabled();
            ImGui::EndDisabled();
        }

        void Frame::DrawMiscTab() {
            Model& m = m_Model;

            Section("Anti-aim");
            ImGui::BeginDisabled(!m.m_CanTickSpin);
            Toggle(Control::Spin, "Spin", m.m_Spin, "47's body turns in place, only on screen.");
            ImGui::EndDisabled();
            Note(m.m_SpinNote);
            ImGui::BeginDisabled(!m.m_Spin);
            Slider(Control::SpinSpeed, "Spin speed", m.m_SpinSpeed, "%.0f deg/s");
            ImGui::EndDisabled();
            ImGui::BeginDisabled(!m.m_CanTickSpin);
            Toggle(Control::LookDown, "Look down", m.m_LookDown, "47's head bends to the floor, only on screen.");
            ImGui::EndDisabled();
            Note(m.m_LookDownNote);
            ImGui::BeginDisabled(!m.m_LookDown);
            Slider(Control::LookDownAngle, "Look-down angle", m.m_LookDownAngle, "%.0f deg");
            ImGui::EndDisabled();

            Section("Appearance");
            const Row s_Accent = NextRow();
            Report(Control::Accent, m_Painter.Colour(s_Accent, "Accent colour", m.m_Accent, false));
            Tooltip("Shows what is on. Very light or dark colours are toned so the switches stay readable.");
            Report(Control::ResetAccent, m_Painter.Button(
                ImVec2(s_Accent.ControlX() + m_Em * 2.1f, s_Accent.m_Pos.y), "Reset colour", Anim(Control::ResetAccent)
            ));
            Slider(Control::Opacity, "Window opacity", m.m_Opacity, "%.2f");
            Slider(Control::Scale, "UI scale", m.m_Scale, "%.2f");
            m_State.m_ScaleHeld = ImGui::IsItemActive();
            const Row s_Reset = NextRow();
            Report(Control::ResetUi, m_Painter.Button(
                ImVec2(s_Reset.ControlX(), s_Reset.m_Pos.y), "Reset UI settings", Anim(Control::ResetUi)
            ));
            Tooltip("Colour, opacity, scale and tracers go back to their defaults.");

            Section("Keys");
            KeyRow("Insert", "menu");
            KeyRow("F11", "hide all");
            KeyRow("End", "panic (aimbot off)");

            Section("Build");
            const Row s_Build = NextRow();
            m_Painter.Label(s_Build.m_Pos, s_Build.m_Height, Painter::White(c_QuietAlpha), m.m_Build);
        }

        void Frame::DrawStatus(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Height = p_Max.y - p_Min.y;
            const float s_Mark = std::round(m_Em * 0.5f);
            const float s_MarkY = std::round(p_Min.y + (s_Height - s_Mark) * 0.5f);
            float s_X = p_Min.x;

            const auto s_DrawPart = [&](const char* p_Text, const ImU32 p_Color) {
                m_Painter.Label(ImVec2(s_X, p_Min.y), s_Height, p_Color, p_Text);
                s_X += ImGui::CalcTextSize(p_Text).x + m_Em * 1.1f;
            };
            // Filled with the accent is on, an empty outline is off.
            const auto s_DrawState = [&](const char* p_Text, bool p_On) {
                const ImVec2 s_Min(std::floor(s_X), s_MarkY);
                const ImVec2 s_Max(s_Min.x + s_Mark, s_Min.y + s_Mark);

                if (p_On) {
                    s_List->AddRectFilled(s_Min, s_Max, ImGui::GetColorU32(m_Painter.m_Theme.m_Accent));
                }

                s_List->AddRect(s_Min, s_Max, Painter::White(p_On ? 0.22f : 0.4f));
                s_X += m_Em * 0.85f;
                s_DrawPart(p_Text, Painter::White(p_On ? 0.95f : c_QuietAlpha));
            };

            s_DrawState(m_Model.m_Aimbot ? "Aimbot on" : "Aimbot off", m_Model.m_Aimbot);
            s_DrawState(m_Model.m_Esp ? "ESP on" : "ESP off", m_Model.m_Esp);
            s_DrawPart(m_Model.m_Fps, Painter::White(c_QuietAlpha));

            if (*m_Model.m_Problem) {
                s_List->PushClipRect(p_Min, p_Max, true);
                s_DrawPart(m_Model.m_Problem, ImGui::GetColorU32(c_Amber));
                s_List->PopClipRect();
            }
        }
    }

    void Draw(Model& p_Model, State& p_State) {
        const int s_Frame = ImGui::GetFrameCount();
        const float s_Step = std::min(ImGui::GetIO().DeltaTime, c_MaxStep);
        const float s_TabTarget = static_cast<float>(p_Model.m_Tab);

        p_Model.m_Changes = 0;
        UpdateTheme(p_Model.m_Accent, p_State);

        if (p_State.m_LastFrame != s_Frame - 1) {
            p_State.m_Open = 0.f;
            p_State.m_Content = 0.f;
            p_State.m_TabPosition = s_TabTarget;
            p_State.m_ScaleHeld = false;
        }

        p_State.m_LastFrame = s_Frame;
        p_State.m_Open = Approach(p_State.m_Open, 1.f, s_Step / c_OpenSeconds);
        p_State.m_Content = Approach(p_State.m_Content, 1.f, s_Step / c_ContentSeconds);
        p_State.m_TabPosition += (s_TabTarget - p_State.m_TabPosition) * (1.f - std::exp(-c_HighlightSpeed * s_Step));

        const bool s_Rescaled = !p_State.m_ScaleHeld && p_State.m_AppliedScale != p_Model.m_Scale.m_Value;

        if (s_Rescaled) {
            p_State.m_AppliedScale = p_Model.m_Scale.m_Value;
        }

        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        const Fonts& s_Fonts = p_Model.m_Fonts;
        const Theme& s_Theme = p_State.m_Theme;

        // The UI scale goes into the font size, which child windows, tooltips and the colour picker all follow.
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize * p_State.m_AppliedScale);
        const float s_Em = ImGui::GetFontSize();

        const std::pair<ImGuiCol, ImVec4> s_Colors[] = {
            { ImGuiCol_WindowBg, ImVec4(0.066f, 0.070f, 0.082f, p_Model.m_Opacity.m_Value) },
            { ImGuiCol_PopupBg, ImVec4(0.095f, 0.100f, 0.115f, 0.98f) },
            { ImGuiCol_Border, ImVec4(1.f, 1.f, 1.f, 0.08f) },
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
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, s_Em * c_Rounding);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Em * c_ControlRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, s_Em * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, s_Em * c_ControlRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(s_Em * 0.5f, s_Em * 0.3f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Em * 0.6f, s_Em * 0.5f)); // tooltips and the colour picker
        constexpr int c_StyleVarCount = 9;

        ImGui::SetNextWindowPos(s_Viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        const ImVec2 s_Size(
            std::round(std::min(s_Em * c_Width, s_Viewport->WorkSize.x)),
            std::round(std::min(s_Em * c_Height, s_Viewport->WorkSize.y))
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
            const float s_Padding = s_Em * c_ContentPadding;
            const ImVec2 s_Content(s_Min.x + s_Em * c_SidebarWidth, s_Min.y + s_Em);
            const float s_StatusY = s_Max.y - s_Em * c_StatusHeight;

            Frame s_Drawer(p_Model, p_State, s_Painter);
            s_Drawer.DrawSidebar(s_Min, ImVec2(s_Content.x, s_Max.y));
            ImGui::SetCursorScreenPos(ImVec2(s_Content.x + s_Padding, s_Content.y));
            s_Drawer.DrawTab(ImVec2(s_Max.x - s_Content.x - s_Padding * 2.f, s_StatusY - s_Content.y));
            s_Drawer.DrawStatus(ImVec2(s_Content.x + s_Padding, s_StatusY), ImVec2(s_Max.x - s_Padding, s_Max.y));
        }

        ImGui::End();
        ImGui::PopStyleVar(c_StyleVarCount);
        ImGui::PopStyleColor(IM_ARRAYSIZE(s_Colors));
        ImGui::PopFont();
    }
}
