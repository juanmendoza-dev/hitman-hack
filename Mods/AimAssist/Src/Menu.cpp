#include "Menu.h"

#include <algorithm>
#include <cmath>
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
        constexpr float c_Height = 43.f;
        constexpr float c_SidebarWidth = 10.5f;
        constexpr float c_StatusHeight = 2.4f;
        constexpr float c_Rounding = 0.75f;
        constexpr float c_SlideDistance = 0.7f;

        // White on the accent stays readable between these luminances.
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

        // One frame of the open menu: the model's values through the painter's controls.
        class Frame {
        public:
            Frame(Model& p_Model, State& p_State, const Painter& p_Painter) :
                m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em) {}

            void DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max);
            void DrawTab(const ImVec2& p_Size);
            void DrawStatus(const ImVec2& p_Min, const ImVec2& p_Max);

        private:
            void DrawAimbotTab();
            void DrawProblem();
            void DrawEspTab();
            void DrawMiscTab();

            // Cards fill two columns, each card under the last one of its column.
            void BeginCard(const char* p_Title, int p_Column);
            void EndCard();
            void BeginWideCard();
            void EndWideCard();

            // The tab's main switch, in a card of its own.
            void MainToggle(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Tooltip) {
                ImGui::PushFont(m_Painter.m_Fonts.m_Bold, 0.f);
                Toggle(p_Control, p_Label, p_Value, p_Tooltip);
                ImGui::PopFont();
            }

            ControlAnim& Anim(Control p_Control) { return m_State.m_Controls[static_cast<int>(p_Control)]; }

            void Report(Control p_Control, bool p_Changed) {
                if (p_Changed) {
                    m_Model.MarkChanged(p_Control);
                }
            }

            void Toggle(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Tooltip) {
                Report(p_Control, m_Painter.Toggle(p_Label, p_Value, Anim(p_Control), m_Inner));
                Tooltip(p_Tooltip);
            }

            template<typename T>
            void Slider(
                Control p_Control, const char* p_Label, Ranged<T>& p_Value, const char* p_Format, const char* p_Tooltip = ""
            ) {
                Report(p_Control, m_Painter.Slider(
                    p_Label, p_Value.m_Value, p_Value.m_Min, p_Value.m_Max, p_Format, Anim(p_Control), m_Inner
                ));
                Tooltip(p_Tooltip);
            }

            static void Tooltip(const char* p_Text) {
                if (*p_Text) {
                    ImGui::SetItemTooltip("%s", p_Text);
                }
            }

            void Note(const char* p_Text) const {
                if (*p_Text) {
                    m_Painter.Note(p_Text, m_Inner);
                }
            }

            Model& m_Model;
            State& m_State;
            const Painter& m_Painter;
            const float m_Em;

            ImVec2 m_Origin; // top left of the cards
            float m_ColumnWidth = 0.f;
            float m_FullWidth = 0.f;
            float m_Gap = 0.f;
            float m_Bottom[2] = {}; // where the next card of each column goes
            int m_Column = 0;
            ImVec2 m_CardMin;
            float m_Inner = 0.f; // width of the open card's content
        };

        void Frame::DrawSidebar(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_Padding = m_Em * 0.8f;
            const float s_ItemHeight = m_Em * 2.3f;
            const float s_ItemGap = m_Em * 0.25f;
            const float s_ItemWidth = p_Max.x - p_Min.x - s_Padding * 2.f;

            s_List->AddRectFilled(
                p_Min, p_Max, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.22f)), ImGui::GetStyle().WindowRounding,
                ImDrawFlags_RoundCornersLeft
            );

            ImGui::PushFont(m_Painter.m_Fonts.m_Black, ImGui::GetStyle().FontSizeBase * 1.3f);
            const float s_TitleSize = ImGui::GetFontSize();
            ImGui::SetCursorScreenPos(ImVec2(p_Min.x + s_Padding * 1.3f, p_Min.y + m_Em * 1.1f));
            ImGui::BeginGroup();
            ImGui::TextUnformatted("HITMAN");
            ImGui::SetCursorScreenPos(ImVec2(p_Min.x + s_Padding * 1.3f, p_Min.y + m_Em * 1.1f + s_TitleSize * 0.95f));
            ImGui::PushStyleColor(ImGuiCol_Text, m_Painter.m_Theme.m_AccentHovered);
            ImGui::TextUnformatted("HACKS");
            ImGui::PopStyleColor();
            ImGui::EndGroup();
            ImGui::PopFont();

            const ImVec2 s_First(p_Min.x + s_Padding, p_Min.y + m_Em * 5.1f);
            const float s_HighlightY = std::round(s_First.y + (s_ItemHeight + s_ItemGap) * m_State.m_TabPosition);
            const float s_Rounding = m_Em * 0.45f;
            s_List->AddRectFilled(
                ImVec2(s_First.x, s_HighlightY), ImVec2(s_First.x + s_ItemWidth, s_HighlightY + s_ItemHeight),
                m_Painter.Accent(1.f), s_Rounding
            );
            s_List->AddRect(
                ImVec2(s_First.x, s_HighlightY), ImVec2(s_First.x + s_ItemWidth, s_HighlightY + s_ItemHeight),
                Painter::White(c_OutlineAlpha), s_Rounding
            );

            for (int i = 0; i < c_TabCount; ++i) {
                const ImVec2 s_Pos(s_First.x, s_First.y + (s_ItemHeight + s_ItemGap) * static_cast<float>(i));
                ImGui::SetCursorScreenPos(s_Pos);

                if (ImGui::InvisibleButton(c_TabNames[i], ImVec2(s_ItemWidth, s_ItemHeight), ImGuiButtonFlags_EnableNav) &&
                    static_cast<int>(m_Model.m_Tab) != i) {
                    m_Model.m_Tab = static_cast<Tab>(i);
                    m_Model.MarkChanged(Control::Tab);
                    m_State.m_Content = 0.f;
                }

                const bool s_Selected = static_cast<int>(m_Model.m_Tab) == i;
                ControlAnim& s_Anim = m_State.m_Tabs[i];
                m_Painter.Animate(s_Anim, s_Selected ? 1.f : 0.f, ImGui::IsItemHovered());

                if (!s_Selected && s_Anim.m_Hover > 0.f) {
                    s_List->AddRectFilled(
                        s_Pos, ImVec2(s_Pos.x + s_ItemWidth, s_Pos.y + s_ItemHeight), Painter::White(0.06f * s_Anim.m_Hover),
                        s_Rounding
                    );
                }

                const ImU32 s_Color = Painter::White(0.6f + 0.4f * std::max(s_Anim.m_On, s_Anim.m_Hover));
                const float s_TextY = std::floor(s_Pos.y + (s_ItemHeight - m_Em) * 0.5f);
                s_List->AddText(ImVec2(std::floor(s_Pos.x + m_Em * 0.7f), s_TextY), s_Color, c_TabIcons[i]);
                ImGui::PushFont(m_Painter.m_Fonts.m_Medium, 0.f);
                s_List->AddText(ImVec2(std::floor(s_Pos.x + m_Em * 2.2f), s_TextY), s_Color, c_TabNames[i]);
                ImGui::PopFont();
            }

            ImGui::SetCursorScreenPos(ImVec2(p_Min.x + s_Padding, p_Max.y - m_Em * 3.7f));
            m_Painter.KeyRow("End", "panic");
            ImGui::SetCursorScreenPos(ImVec2(p_Min.x + s_Padding, p_Max.y - m_Em * 2.f));
            ImGui::TextDisabled("(aimbot off)");
        }

        void Frame::DrawTab(const ImVec2& p_Size) {
            ImGui::BeginChild("##tab", p_Size, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);

            const float s_Eased = Ease(m_State.m_Content);
            const int s_FirstVertex = ImGui::GetWindowDrawList()->VtxBuffer.Size;

            if (m_Model.Changed(Control::Tab)) {
                ImGui::SetScrollY(0.f);
            }

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * std::max(s_Eased, c_MinAlpha));

            m_Gap = m_Em * 0.8f;
            m_Origin = ImGui::GetCursorScreenPos();
            m_FullWidth = ImGui::GetContentRegionAvail().x;
            m_ColumnWidth = std::floor((m_FullWidth - m_Gap) * 0.5f);
            m_Bottom[0] = m_Bottom[1] = m_Origin.y;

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

            // The cards' own bottoms, for the scroll range.
            ImGui::SetCursorScreenPos(ImVec2(m_Origin.x, std::max(m_Bottom[0], m_Bottom[1]) - m_Gap));
            ImGui::Dummy(ImVec2(0.f, 0.f));
            ImGui::PopStyleVar();

            // Moves what was drawn, not the layout, so sliding in can't bring up a scroll bar or change the controls.
            if (const float s_Slide = std::round((1.f - s_Eased) * m_Em * c_SlideDistance); s_Slide > 0.f) {
                ImVector<ImDrawVert>& s_Vertices = ImGui::GetWindowDrawList()->VtxBuffer;

                for (int i = s_FirstVertex; i < s_Vertices.Size; ++i) {
                    s_Vertices[i].pos.y += s_Slide;
                }
            }

            ImGui::EndChild();
        }

        void Frame::BeginCard(const char* p_Title, int p_Column) {
            m_Column = p_Column;
            m_CardMin = ImVec2(m_Origin.x + (m_ColumnWidth + m_Gap) * static_cast<float>(p_Column), m_Bottom[p_Column]);
            m_Inner = m_ColumnWidth - m_Painter.CardPadding() * 2.f;
            m_Painter.BeginCard(p_Title, m_CardMin);
        }

        void Frame::EndCard() {
            m_Bottom[m_Column] = m_Painter.EndCard(m_CardMin, m_ColumnWidth) + m_Gap;
        }

        void Frame::BeginWideCard() {
            m_CardMin = ImVec2(m_Origin.x, std::max(m_Bottom[0], m_Bottom[1]));
            m_Inner = m_FullWidth - m_Painter.CardPadding() * 2.f;
            m_Painter.BeginCard("", m_CardMin);
        }

        void Frame::EndWideCard() {
            m_Bottom[0] = m_Bottom[1] = m_Painter.EndCard(m_CardMin, m_FullWidth) + m_Gap;
        }

        void Frame::DrawProblem() {
            const float s_Indent = m_Em * 1.6f;
            const ImVec2 s_Pos = ImGui::GetCursorScreenPos();
            const ImVec4 s_Amber(1.f, 0.72f, 0.25f, 1.f);

            ImGui::PushStyleColor(ImGuiCol_Text, s_Amber);
            ImGui::TextUnformatted(c_WarningIcon);
            ImGui::SetCursorScreenPos(ImVec2(s_Pos.x + s_Indent, s_Pos.y));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + m_Inner - s_Indent);
            ImGui::Text(
                "%s%s%s", m_Model.m_Problem, *m_Model.m_ProblemDetail ? ": " : "", m_Model.m_ProblemDetail
            );
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }

        void Frame::DrawAimbotTab() {
            Model& m = m_Model;

            BeginWideCard();
            ImGui::BeginDisabled(!m.m_Aimbot && !m.m_CanTickAimbot);
            MainToggle(
                Control::Aimbot, "Aimbot", m.m_Aimbot,
                "Hold right mouse to lock on. Changed settings apply from the next press."
            );
            ImGui::EndDisabled();

            if (*m.m_Problem) {
                DrawProblem();
            }

            EndWideCard();

            BeginCard("Targeting", 0);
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
            EndCard();

            BeginCard("Recoil", 0);
            Slider(
                Control::Recoil, "Recoil", m.m_Recoil, "%d",
                "0: no kick. 50: the game's own. 100: every gun kicks like a Desert Eagle."
            );
            Note(m.m_RecoilProblem);
            ImGui::BeginDisabled(*m.m_RecoilModeProblem != '\0');
            ImGui::TextUnformatted("While locked");
            Report(Control::RecoilMode, m_Painter.Segmented(
                "recoil mode", { "Always hit", "Wait" },
                {
                    "Every shot goes to the head, also while the view is thrown up.",
                    "A click fires once the aim is back on the head.",
                },
                m.m_RecoilMode, Anim(Control::RecoilMode), m_Inner
            ));
            ImGui::EndDisabled();
            Note(m.m_RecoilModeProblem);
            EndCard();

            BeginCard("Movement", 1);
            Slider(
                Control::LockSpeed, "Lock speed", m.m_LockSpeed, "%.0f deg/s", "The fastest the aimbot turns the camera."
            );
            Slider(Control::Strength, "Strength", m.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            Toggle(Control::HardLock, "Hard lock", m.m_HardLock, "Ignores your mouse while locked.");
            EndCard();

            BeginCard("Switching", 1);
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
            EndCard();
        }

        void Frame::DrawEspTab() {
            Model& m = m_Model;

            BeginWideCard();
            MainToggle(Control::Esp, "ESP on", m.m_Esp, "");
            EndWideCard();

            ImGui::BeginDisabled(!m.m_Esp);
            BeginCard("Boxes", 0);
            Toggle(
                Control::Tracers, "Tracers", m.m_Tracers,
                "Lines from the bottom of the screen to each NPC, in the box colour."
            );
            Slider(Control::EspDistance, "Max distance", m.m_EspDistance, "%.0f m");
            Report(Control::BoxColour, m_Painter.Colour("Box colour", m.m_BoxColour, true, m_Inner));
            EndCard();

            BeginCard("Skeleton", 1);
            Toggle(Control::Skeleton, "Skeleton ESP", m.m_Skeleton, "");
            ImGui::BeginDisabled(!m.m_Skeleton);
            Report(Control::SkeletonColour, m_Painter.Colour("Colour##skeleton", m.m_SkeletonColour, true, m_Inner));
            Slider(Control::SkeletonThickness, "Thickness##skeleton", m.m_SkeletonThickness, "%d px");
            Slider(
                Control::SkeletonRange, "Range##skeleton", m.m_SkeletonRange, "%.0f m", "Never further than Max distance."
            );
            ImGui::EndDisabled();
            EndCard();
            ImGui::EndDisabled();
        }

        void Frame::DrawMiscTab() {
            Model& m = m_Model;

            BeginCard("Anti-aim", 0);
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
            EndCard();

            BeginCard("Appearance", 1);
            Report(Control::Accent, m_Painter.Colour("Accent colour", m.m_Accent, false, m_Inner));
            Tooltip("Very light or dark colours are toned so the text stays readable.");
            Report(
                Control::ResetAccent, m_Painter.Button("Reset colour", Anim(Control::ResetAccent), m_Inner)
            );
            ImGui::Dummy(ImVec2(0.f, 0.f));
            Slider(Control::Opacity, "Window opacity", m.m_Opacity, "%.2f");
            Slider(Control::Scale, "UI scale", m.m_Scale, "%.2f");
            m_State.m_ScaleHeld = ImGui::IsItemActive();
            Report(Control::ResetUi, m_Painter.Button("Reset UI settings", Anim(Control::ResetUi), m_Inner));
            Tooltip("Colour, opacity, scale and tracers go back to their defaults.");
            EndCard();

            BeginCard("Keys", 0);
            m_Painter.KeyRow("Insert", "menu");
            m_Painter.KeyRow("F11", "hide all");
            m_Painter.KeyRow("End", "panic (aimbot off)");
            EndCard();

            BeginCard("Build", 1);
            Note(m.m_Build);
            EndCard();
        }

        void Frame::DrawStatus(const ImVec2& p_Min, const ImVec2& p_Max) {
            ImDrawList* s_List = ImGui::GetWindowDrawList();
            const float s_TextY = std::floor(p_Min.y + (p_Max.y - p_Min.y - m_Em) * 0.5f);
            float s_X = p_Min.x;

            const auto s_DrawPart = [&](const char* p_Text, const ImU32 p_Color) {
                s_List->AddText(ImVec2(std::floor(s_X), s_TextY), p_Color, p_Text);
                s_X += ImGui::CalcTextSize(p_Text).x + m_Em * 0.9f;
            };
            const auto s_DrawState = [&](const char* p_Text, bool p_On) {
                s_List->AddCircleFilled(
                    ImVec2(s_X + m_Em * 0.25f, s_TextY + m_Em * 0.55f), m_Em * 0.22f,
                    p_On ? m_Painter.Accent(1.f) : Painter::White(0.25f)
                );

                if (p_On) {
                    s_List->AddCircle(
                        ImVec2(s_X + m_Em * 0.25f, s_TextY + m_Em * 0.55f), m_Em * 0.22f, Painter::White(c_OutlineAlpha)
                    );
                }

                s_X += m_Em * 0.75f;
                s_DrawPart(p_Text, Painter::White(p_On ? 0.9f : 0.5f));
            };

            s_DrawState(m_Model.m_Aimbot ? "Aimbot on" : "Aimbot off", m_Model.m_Aimbot);
            s_DrawState(m_Model.m_Esp ? "ESP on" : "ESP off", m_Model.m_Esp);
            s_DrawPart(m_Model.m_Fps, Painter::White(0.5f));

            if (*m_Model.m_Problem) {
                s_List->PushClipRect(p_Min, p_Max, true);
                s_DrawPart(m_Model.m_Problem, ImGui::GetColorU32(ImVec4(1.f, 0.72f, 0.25f, 0.9f)));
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
            { ImGuiCol_TextDisabled, ImVec4(1.f, 1.f, 1.f, 0.42f) },
            { ImGuiCol_FrameBg, ImVec4(1.f, 1.f, 1.f, 0.08f) },
            { ImGuiCol_FrameBgHovered, ImVec4(1.f, 1.f, 1.f, 0.13f) },
            { ImGuiCol_FrameBgActive, ImVec4(1.f, 1.f, 1.f, 0.13f) },
            { ImGuiCol_Button, ImVec4(1.f, 1.f, 1.f, 0.08f) },
            { ImGuiCol_ButtonHovered, s_Theme.m_AccentHovered },
            { ImGuiCol_ButtonActive, s_Theme.m_Accent },
            { ImGuiCol_Header, s_Theme.m_Accent },
            { ImGuiCol_HeaderHovered, s_Theme.m_AccentHovered },
            { ImGuiCol_HeaderActive, s_Theme.m_Accent },
            { ImGuiCol_CheckMark, s_Theme.m_AccentHovered },
            { ImGuiCol_NavCursor, s_Theme.m_AccentHovered },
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
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, s_Em * 0.4f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Em * 0.3f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, s_Em * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, s_Em * 0.25f);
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
            const float s_Padding = s_Em;
            const ImVec2 s_Content(s_Min.x + s_Em * c_SidebarWidth, s_Min.y + s_Padding);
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
