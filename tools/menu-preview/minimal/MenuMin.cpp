#include "MenuMin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <utility>

namespace MenuMin {
    using Menu::Control;
    using Menu::Model;
    using Menu::Tab;

    namespace {
        constexpr float c_OpenSeconds = 0.25f;
        constexpr float c_ContentSeconds = 0.25f;
        constexpr float c_GlideSeconds = 0.25f;
        constexpr float c_MaxStep = 0.05f; // a hitch doesn't skip an animation
        constexpr float c_MinAlpha = 0.02f; // ImGui skips a window at 0

        // In font sizes. The SDK scales the font with the resolution, so the window follows.
        constexpr float c_WindowWidth = 26.6f;
        constexpr float c_TallestPage = 39.f; // Aimbot, a little more than it needs
        // The open page's pill and the round button lie in the window's corners: same middle, c_Inset smaller radius.
        constexpr float c_Inset = 1.2f;
        constexpr float c_TabHeight = 2.4f;
        constexpr float c_WindowRadius = c_Inset + c_TabHeight * 0.5f;
        constexpr float c_TabPadding = 1.f;
        constexpr float c_TabGap = 0.1f;
        constexpr float c_Side = c_Inset + c_TabPadding; // the rows start under the page names
        constexpr float c_HeaderGap = 0.9f;
        constexpr float c_MainHeight = 2.7f;
        constexpr float c_RowHeight = 2.05f;
        constexpr float c_GroupGap = 0.75f;
        constexpr float c_Bottom = 1.85f;
        constexpr float c_LabelWidth = 8.8f;
        constexpr float c_ValueWidth = 3.9f;
        constexpr float c_MainScale = 1.4f;
        constexpr float c_NoticeWidth = 16.f;


        constexpr const char* c_TabNames[Menu::c_TabCount] = { "Aimbot", "Visuals", "Misc" };
        constexpr const char* c_KeyboardIcon = "\xee\x8c\x92";
        constexpr const char* c_ResetIcon = "\xef\x81\x93";
        constexpr const char* c_ProblemIcon = "\xee\x80\x80";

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

        // One frame of the open menu: the model's values through the painter's controls, one row under the other.
        class Frame {
        public:
            Frame(Model& p_Model, State& p_State, Painter& p_Painter) :
                m_Model(p_Model), m_State(p_State), m_Painter(p_Painter), m_Em(p_Painter.m_Em) {}

            void Draw();
            void DrawNotice(); // after the window's End

        private:
            struct Trouble {
                const char* m_What;
                const char* m_Text;
                const char* m_Detail = "";
            };

            // The game's texts continue a line. Here they start one.
            void Sentence(const char* p_Text, const ImVec4& p_Colour) const {
                char s_Text[256];
                snprintf(s_Text, sizeof(s_Text), "%s", p_Text);
                s_Text[0] = s_Text[0] >= 'a' && s_Text[0] <= 'z' ? static_cast<char>(s_Text[0] - 'a' + 'A') : s_Text[0];
                m_Painter.Paragraph(s_Text, p_Colour, m_Em * c_NoticeWidth, 0.92f);
            }

            void DrawHeader();
            void DrawKeys();

            void AimbotPage();
            void VisualsPage();
            void MiscPage();

            Menu::ControlAnim& Anim(Control p_Control) { return m_State.m_Controls[static_cast<int>(p_Control)]; }

            void Report(Control p_Control, bool p_Changed) {
                if (p_Changed) {
                    m_Model.MarkChanged(p_Control);
                }
            }

            float Pixels(float p_Ems) const { return std::round(m_Em * p_Ems); }

            Row NextRow(float p_Height = c_RowHeight) {
                const Area& s_Window = m_Painter.m_Window;
                const float s_Left = s_Window.m_Min.x + Pixels(c_Side);
                const Row s_Row {
                    { ImVec2(s_Left, m_Y), ImVec2(s_Window.m_Max.x - Pixels(c_Side), m_Y + Pixels(p_Height)) },
                    s_Left + Pixels(c_LabelWidth), Pixels(c_ValueWidth)
                };
                m_Y = s_Row.m_Area.m_Max.y;
                return s_Row;
            }

            void Gap() { m_Y += Pixels(c_GroupGap); }

            // The page's own switch.
            void Main(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Help, const char* p_Problem = "") {
                Report(p_Control, m_Painter.Switch(NextRow(c_MainHeight), p_Label, p_Value, Anim(p_Control), p_Help, p_Problem, c_MainScale));
                m_Y += Pixels(0.25f);
            }

            void Switch(Control p_Control, const char* p_Label, bool& p_Value, const char* p_Help, const char* p_Problem = "") {
                Report(p_Control, m_Painter.Switch(NextRow(), p_Label, p_Value, Anim(p_Control), p_Help, p_Problem));
            }

            template<typename T>
            void Slider(
                Control p_Control, const char* p_Label, Menu::Ranged<T>& p_Value, const char* p_Format, const char* p_Help,
                const char* p_Problem = ""
            ) {
                Report(p_Control, m_Painter.Slider(NextRow(), p_Label, p_Value, p_Format, Anim(p_Control), p_Help, p_Problem));
            }

            void Colour(Control p_Control, const char* p_Label, float* p_Rgba, const char* p_Help) {
                const ImVec4 s_Shown(p_Rgba[0], p_Rgba[1], p_Rgba[2], p_Rgba[3]);
                Report(p_Control, m_Painter.Colour(NextRow(), p_Label, p_Rgba, true, s_Shown, m_State.m_Hsv, Anim(p_Control), p_Help));
            }

            Model& m_Model;
            State& m_State;
            Painter& m_Painter;
            const float m_Em;
            float m_Y = 0.f; // where the next row goes
        };

        void Frame::Draw() {
            const Area& s_Window = m_Painter.m_Window;
            const float s_Alpha = WindowAlpha(m_Model.m_Opacity.m_Value);
            const ImVec4 s_Colour = Faded(m_Painter.m_Palette.m_Window, s_Alpha);

            if (m_State.m_Detached) {
                // Its own OS window has no see-through parts, so no round corners either.
                ImGui::GetWindowDrawList()->AddRectFilled(s_Window.m_Min, s_Window.m_Max, ImGui::GetColorU32(m_Painter.m_Palette.m_Window));
            }
            else {
                m_Painter.Surface(s_Window, m_Em * c_WindowRadius, s_Colour, false);
            }

            DrawHeader();

            m_Y = s_Window.m_Min.y + Pixels(c_Inset) + Pixels(c_TabHeight) + Pixels(c_HeaderGap);
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * std::max(Ease(m_State.m_Content), c_MinAlpha));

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

            ImGui::PopStyleVar();
            m_State.m_PageHeight = (m_Y + Pixels(c_Bottom) - s_Window.m_Min.y) / m_Em;
        }

        // The pages' names, the open one on a pill, and the round button that shows the keys.
        void Frame::DrawHeader() {
            const Area& s_Window = m_Painter.m_Window;
            const Palette& s_Palette = m_Painter.m_Palette;
            ImFont* s_Font = m_Painter.m_Fonts.m_Medium;
            const float s_Y = s_Window.m_Min.y + Pixels(c_Inset);
            const float s_Height = Pixels(c_TabHeight);
            const float s_Left = s_Window.m_Min.x + Pixels(c_Inset);

            const ImVec2 s_Pill(s_Left + std::round(m_State.m_TabLeft.Value() * m_Em), s_Y);

            if (m_State.m_OpenFrames > 1) {
                FillPill(
                    { s_Pill, ImVec2(s_Pill.x + std::round(m_State.m_TabWidth.Value() * m_Em), s_Y + s_Height) },
                    m_Painter.Paint(s_Palette.m_Track)
                );
            }

            float s_X = s_Left;
            ImGui::PushID("pages"); // the Aimbot page has a switch of the same name

            for (int i = 0; i < Menu::c_TabCount; ++i) {
                const float s_Width = std::round(m_Painter.TextWidth(c_TabNames[i], s_Font) + m_Em * c_TabPadding * 2.f);
                const Area s_Area { ImVec2(s_X, s_Y), ImVec2(s_X + s_Width, s_Y + s_Height) };
                Menu::ControlAnim& s_Anim = m_State.m_Tabs[i];
                ImGui::SetCursorScreenPos(s_Area.m_Min);

                if (ImGui::InvisibleButton(c_TabNames[i], s_Area.Size(), ImGuiButtonFlags_EnableNav) &&
                    static_cast<int>(m_Model.m_Tab) != i) {
                    m_Model.m_Tab = static_cast<Tab>(i);
                    m_Model.MarkChanged(Control::Tab);
                    m_State.m_Content = m_Painter.m_Still ? 1.f : 0.f;
                }

                const bool s_Open = static_cast<int>(m_Model.m_Tab) == i;
                m_Painter.Animate(s_Anim, s_Open ? 1.f : 0.f, ImGui::IsItemHovered());
                m_Painter.Text(
                    ImVec2(s_X + m_Em * c_TabPadding, s_Y), s_Height,
                    Mix(s_Palette.m_Quiet, s_Palette.m_Ink, std::max(Ease(s_Anim.m_On), s_Anim.m_Hover)), c_TabNames[i], s_Font
                );
                m_Painter.FocusRing(s_Area.Grown(-Pixels(0.3f)));

                if (s_Open) {
                    const float s_Step = m_Painter.m_Step / c_GlideSeconds;
                    const float s_LeftEms = (s_X - s_Left) / m_Em;

                    if (m_Painter.m_Still || m_State.m_OpenFrames <= 1) {
                        m_State.m_TabLeft.Jump(s_LeftEms);
                        m_State.m_TabWidth.Jump(s_Width / m_Em);
                    }
                    else {
                        m_State.m_TabLeft.Move(s_LeftEms, s_Step);
                        m_State.m_TabWidth.Move(s_Width / m_Em, s_Step);
                    }
                }

                s_X += s_Width + Pixels(c_TabGap);
            }

            ImGui::PopID();

            const float s_Right = s_Window.m_Max.x - Pixels(c_Inset);
            const Area s_Button { ImVec2(s_Right - s_Height, s_Y), ImVec2(s_Right, s_Y + s_Height) };
            m_Painter.RoundButton(s_Button, "Keys", c_KeyboardIcon, m_State.m_Keys, "");

            if (ImGui::IsItemHovered()) {
                DrawKeys();
            }
        }

        // The keys, and what the game reports about itself.
        void Frame::DrawKeys() {
            constexpr std::pair<const char*, const char*> c_Keys[] = {
                { "Insert", "Menu" }, { "F11", "Hide all" }, { "End", "Panic (aimbot off)" }, { "Ctrl + click", "Type a number" },
            };

            if (!m_Painter.BeginCard(m_Painter.m_Window.m_Min.y, true)) {
                return;
            }

            const Palette& s_Palette = m_Painter.m_Palette;
            const float s_Row = Pixels(1.9f);
            const float s_Cap = Pixels(1.5f);
            const ImVec2 s_Origin = ImGui::GetCursorScreenPos();
            float s_Y = s_Origin.y;
            float s_TextX = 0.f;

            for (const auto& [s_Key, s_What] : c_Keys) {
                s_TextX = std::max(s_TextX, m_Painter.TextWidth(s_Key) + m_Em * 1.9f);
            }

            for (const auto& [s_Key, s_What] : c_Keys) {
                const float s_Width = std::round(m_Painter.TextWidth(s_Key) + m_Em * 1.2f);
                const float s_CapY = s_Y + std::floor((s_Row - s_Cap) * 0.5f);
                FillPill({ ImVec2(s_Origin.x, s_CapY), ImVec2(s_Origin.x + s_Width, s_CapY + s_Cap) }, m_Painter.Paint(s_Palette.m_Track));
                m_Painter.Text(ImVec2(s_Origin.x + m_Em * 0.6f, s_CapY), s_Cap, s_Palette.m_Ink, s_Key);
                m_Painter.Text(ImVec2(s_Origin.x + s_TextX, s_CapY), s_Cap, s_Palette.m_Ink, s_What);
                s_Y += s_Row;
            }

            ImGui::Dummy(ImVec2(m_Em * c_NoticeWidth, s_Y - s_Origin.y + m_Em * 0.3f));
            m_Painter.Paragraph(m_Model.m_Fps, s_Palette.m_Quiet, m_Em * c_NoticeWidth, 0.86f);
            m_Painter.Paragraph(m_Model.m_Build, s_Palette.m_Quiet, m_Em * c_NoticeWidth, 0.86f);
            m_Painter.EndCard();
        }

        // What is wrong, in words, on the free side of the window. The aimbot's is there on every page.
        void Frame::DrawNotice() {
            const Tab s_Tab = m_Model.m_Tab;
            const auto s_On = [&](Tab p_Tab, const char* p_Text) { return s_Tab == p_Tab ? p_Text : ""; };
            const Trouble s_Troubles[] = {
                { "Aimbot", m_Model.m_Problem, m_Model.m_ProblemDetail },
                { "Recoil", s_On(Tab::Aimbot, m_Model.m_RecoilProblem) },
                { "While locked", s_On(Tab::Aimbot, m_Model.m_RecoilModeProblem) },
                { "Spin", s_On(Tab::Misc, m_Model.m_SpinNote) },
                { "Look down", s_On(Tab::Misc, m_Model.m_LookDownNote) },
            };
            const auto s_IsReal = [](const Trouble& p_Trouble) { return *p_Trouble.m_Text != '\0'; };

            if (std::none_of(std::begin(s_Troubles), std::end(s_Troubles), s_IsReal)) {
                m_State.m_Notice = 0.f;
                return;
            }

            m_State.m_Notice = m_Painter.m_Still ? 1.f : Approach(m_State.m_Notice, 1.f, m_Painter.m_Step / c_ContentSeconds);

            // Left of the window, so what opens at its right doesn't cover it.
            const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
            const Area& s_Window = m_Painter.m_Window;
            const float s_Gap = m_Em * 0.8f;
            const bool s_Left = s_Window.m_Min.x - s_Gap * 2.f - m_Em * (c_NoticeWidth + 3.6f) >= s_Viewport->WorkPos.x;
            ImGui::SetNextWindowPos(
                ImVec2(s_Left ? s_Window.m_Min.x - s_Gap : s_Window.m_Max.x + s_Gap, s_Window.m_Min.y), ImGuiCond_Always,
                ImVec2(s_Left ? 1.f : 0.f, 0.f)
            );
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(m_Em, m_Em));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, m_Em * 0.15f));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * std::max(Ease(m_State.m_Notice), c_MinAlpha));
            ImGui::Begin(
                "###AimAssistWindowMinNotice", nullptr,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking
            );
            const ImVec2 s_Pos = ImGui::GetWindowPos();
            const ImVec2 s_Size = ImGui::GetWindowSize();
            m_Painter.Surface({ s_Pos, ImVec2(s_Pos.x + s_Size.x, s_Pos.y + s_Size.y) }, m_Em * 1.6f, m_Painter.m_Palette.m_Popup);

            const float s_Indent = m_Em * 1.6f;
            bool s_First = true;

            for (const Trouble& s_Trouble : s_Troubles) {
                if (!s_IsReal(s_Trouble)) {
                    continue;
                }

                if (!s_First) {
                    ImGui::Dummy(ImVec2(0.f, m_Em * 0.5f));
                }

                s_First = false;
                const ImVec2 s_Start = ImGui::GetCursorScreenPos();
                m_Painter.Text(s_Start, m_Em, m_Painter.m_Palette.m_Warning, c_ProblemIcon);
                m_Painter.Text(ImVec2(s_Start.x + s_Indent, s_Start.y), m_Em, m_Painter.m_Palette.m_Ink, s_Trouble.m_What, m_Painter.m_Fonts.m_Medium);
                ImGui::Dummy(ImVec2(s_Indent + m_Em * c_NoticeWidth, m_Em * 1.05f));
                ImGui::Indent(s_Indent);
                Sentence(s_Trouble.m_Text, m_Painter.m_Palette.m_Ink);

                if (*s_Trouble.m_Detail) {
                    Sentence(s_Trouble.m_Detail, m_Painter.m_Palette.m_Quiet);
                }

                ImGui::Unindent(s_Indent);
            }

            ImGui::End();
            ImGui::PopStyleVar(3);
        }

        // ---- The pages ----

        void Frame::AimbotPage() {
            {
                const Painter::Greyed s_Greyed(m_Painter, !m_Model.m_Aimbot && !m_Model.m_CanTickAimbot);
                Main(
                    Control::Aimbot, "Aimbot", m_Model.m_Aimbot,
                    "Hold right mouse to lock on. Changed settings apply from the next press. End turns it off.", m_Model.m_Problem
                );
            }

            Slider(Control::AimFov, "FOV", m_Model.m_AimFov, "%.0f\xc2\xb0", "How far from the crosshair a target can be.");
            Slider(Control::AimRange, "Range##aimbot", m_Model.m_AimRange, "%.0f m", "How far from 47 a target can be.");

            Gap();
            Switch(Control::HeadBone, "Use head bone", m_Model.m_HeadBone, "Aims at the real head, also on seated and crouched NPCs.");
            {
                const Painter::Greyed s_Greyed(m_Painter, !m_Model.m_HeadBone);
                Slider(Control::BoneOffset, "Aim offset up", m_Model.m_BoneOffset, "%.2f m", "Raises the aim point above the head bone.");
            }
            Slider(
                Control::HeadHeight, "Head height", m_Model.m_HeadHeight, "%.2f m",
                "Height above the feet. Used when the head bone is off or can't be read."
            );

            Gap();
            Switch(
                Control::AutoSwitch, "Auto switch target", m_Model.m_AutoSwitch, "Locks the next target when this one dies or is lost."
            );
            {
                const Painter::Greyed s_Greyed(m_Painter, !m_Model.m_AutoSwitch);
                Slider(
                    Control::RetargetDelay, "Retarget delay", m_Model.m_RetargetDelay, "%.2f s",
                    "How long your mouse is free before the next lock."
                );
            }

            Gap();
            Slider(Control::LockSpeed, "Lock speed", m_Model.m_LockSpeed, "%.0f\xc2\xb0/s", "The fastest the aimbot turns the camera.");
            Slider(Control::Strength, "Strength", m_Model.m_Strength, "%.2f", "How hard it pulls toward the head each frame.");
            Slider(Control::Lead, "Lead", m_Model.m_Lead, "%.2f", "Aims ahead of moving targets. 0 is off, 1 is full.");
            Switch(Control::HardLock, "Hard lock", m_Model.m_HardLock, "Ignores your mouse while locked.");

            Gap();
            Slider(
                Control::Recoil, "Recoil", m_Model.m_Recoil, "%d",
                "0: no kick. 50: the game's own. 100: every gun kicks like a Desert Eagle.", m_Model.m_RecoilProblem
            );
            const Painter::Greyed s_Greyed(m_Painter, *m_Model.m_RecoilModeProblem != '\0');
            Report(Control::RecoilMode, m_Painter.Choice(
                NextRow(), "While locked", { "Always hit", "Wait" },
                {
                    "Every shot goes to the head, also while the view is thrown up.",
                    "A click fires once the aim is back on the head.",
                },
                m_Model.m_RecoilMode, Anim(Control::RecoilMode), m_Model.m_RecoilModeProblem
            ));
        }

        void Frame::VisualsPage() {
            Main(Control::Esp, "ESP", m_Model.m_Esp, "A box around every NPC in range.");

            const Painter::Greyed s_NoEsp(m_Painter, !m_Model.m_Esp);
            Switch(
                Control::Tracers, "Tracers", m_Model.m_Tracers, "Lines from the bottom of the screen to each NPC, in the box colour."
            );
            Slider(Control::EspDistance, "Max distance", m_Model.m_EspDistance, "%.0f m", "How far away an NPC can be.");
            Colour(Control::BoxColour, "Box colour", m_Model.m_BoxColour, "Also the tracers' colour.");

            Gap();
            Switch(Control::Skeleton, "Skeleton ESP", m_Model.m_Skeleton, "The bones of every NPC in the skeleton's range.");
            const Painter::Greyed s_NoSkeleton(m_Painter, !m_Model.m_Skeleton);
            Colour(Control::SkeletonColour, "Colour##skeleton", m_Model.m_SkeletonColour, "Of the skeleton.");
            Slider(Control::SkeletonThickness, "Thickness##skeleton", m_Model.m_SkeletonThickness, "%d px", "Of the skeleton's lines.");
            Slider(
                Control::SkeletonRange, "Range##skeleton", m_Model.m_SkeletonRange, "%.0f m",
                "Of the skeleton. Never further than Max distance."
            );
        }

        void Frame::MiscPage() {
            const auto s_Part = [&](
                Control p_Switch, const char* p_Label, bool& p_On, const char* p_Help, const char* p_Note, Control p_Slider,
                const char* p_SliderLabel, Menu::Ranged<float>& p_Value, const char* p_Format, const char* p_SliderHelp
            ) {
                {
                    const Painter::Greyed s_Greyed(m_Painter, !m_Model.m_CanTickSpin);
                    Switch(p_Switch, p_Label, p_On, p_Help, p_Note);
                }
                const Painter::Greyed s_Greyed(m_Painter, !p_On);
                Slider(p_Slider, p_SliderLabel, p_Value, p_Format, p_SliderHelp);
            };
            s_Part(
                Control::Spin, "Spin", m_Model.m_Spin, "47's body turns in place, only on screen.", m_Model.m_SpinNote,
                Control::SpinSpeed, "Spin speed", m_Model.m_SpinSpeed, "%.0f\xc2\xb0/s", "How fast 47 turns."
            );
            Gap();
            s_Part(
                Control::LookDown, "Look down", m_Model.m_LookDown, "47's head bends to the floor, only on screen.",
                m_Model.m_LookDownNote, Control::LookDownAngle, "Look-down angle", m_Model.m_LookDownAngle, "%.0f\xc2\xb0",
                "How far 47's head bends."
            );

            Gap();
            const Row s_Accent = NextRow();
            Report(Control::Accent, m_Painter.Colour(
                s_Accent, "Accent colour", m_Model.m_Accent, false, m_Painter.m_Accent, m_State.m_Hsv, Anim(Control::Accent),
                "Marks what is on. Shown softer than picked, so it stays easy on the eyes."
            ));
            const float s_Size = Pixels(1.7f);
            const ImVec2 s_Min(s_Accent.m_Area.m_Max.x - Pixels(3.7f), std::round(s_Accent.m_Area.Center().y - s_Size * 0.5f));
            Report(Control::ResetAccent, m_Painter.RoundButton(
                { s_Min, ImVec2(s_Min.x + s_Size, s_Min.y + s_Size) }, "Reset colour", c_ResetIcon, Anim(Control::ResetAccent),
                "Reset colour"
            ));
            Slider(Control::Opacity, "Window opacity", m_Model.m_Opacity, "%.2f", "How much of the game shows through the menu.");
            Slider(Control::Scale, "UI scale", m_Model.m_Scale, "%.2f", "The menu changes size when you let go.");
            m_State.m_ScaleHeld = ImGui::IsItemActive();
            Report(Control::ResetUi, m_Painter.ActionRow(
                NextRow(), "Reset UI settings", c_ResetIcon, Anim(Control::ResetUi),
                "Colour, opacity, scale and tracers go back to their defaults."
            ));
        }
    }

    float WindowAlpha(float p_Opacity) {
        constexpr float c_SeeThrough = 0.3f;
        return 1.f - (1.f - p_Opacity) * c_SeeThrough;
    }

    void Draw(Model& p_Model, State& p_State) {
        const int s_Frame = ImGui::GetFrameCount();
        const float s_Step = std::min(ImGui::GetIO().DeltaTime, c_MaxStep);
        const Palette& s_Palette = PaletteOf(p_State.m_Look);

        p_Model.m_Changes = 0;

        if (p_State.m_LastFrame != s_Frame - 1) {
            p_State.m_Open = 0.f;
            p_State.m_Content = 0.f;
            p_State.m_OpenFrames = 0;
            p_State.m_ScaleHeld = false;
        }

        p_State.m_LastFrame = s_Frame;
        ++p_State.m_OpenFrames;
        p_State.m_Open = p_State.m_Still ? 1.f : Approach(p_State.m_Open, 1.f, s_Step / c_OpenSeconds);
        p_State.m_Content = p_State.m_Still ? 1.f : Approach(p_State.m_Content, 1.f, s_Step / c_ContentSeconds);

        // The page's height is known once it was drawn. The first two frames are all but see-through.
        if (p_State.m_OpenFrames <= 2 || p_State.m_Still) {
            p_State.m_Height.Jump(p_State.m_PageHeight > 0.f ? p_State.m_PageHeight : c_TallestPage);
        }
        else {
            p_State.m_Height.Move(p_State.m_PageHeight, s_Step / c_GlideSeconds);
        }

        if (!p_State.m_ScaleHeld) {
            p_State.m_AppliedScale = p_Model.m_Scale.m_Value;
        }

        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        const Menu::Fonts& s_Fonts = p_Model.m_Fonts;

        // The UI scale goes into the font size, which the cards and the colour picker follow. Never so large that the window is
        // bigger than the game.
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize);
        const float s_Fit = std::min(
            s_Viewport->WorkSize.x / c_WindowWidth, s_Viewport->WorkSize.y / c_TallestPage
        ) / ImGui::GetFontSize();
        ImGui::PopFont();
        ImGui::PushFont(s_Fonts.m_Regular, s_Fonts.m_Regular->LegacySize * std::min(p_State.m_AppliedScale, s_Fit));
        const float s_Em = ImGui::GetFontSize();

        // For what ImGui draws itself: the boxes a number is typed in. The surfaces are ours.
        constexpr ImVec4 c_None(0.f, 0.f, 0.f, 0.f);
        const std::pair<ImGuiCol, ImVec4> s_Colors[] = {
            { ImGuiCol_WindowBg, c_None },
            { ImGuiCol_PopupBg, c_None },
            { ImGuiCol_Border, c_None },
            { ImGuiCol_NavCursor, c_None }, // the controls draw their own
            { ImGuiCol_Text, s_Palette.m_Ink },
            { ImGuiCol_TextDisabled, s_Palette.m_Quiet },
            { ImGuiCol_TextSelectedBg, Faded(s_Palette.m_Idle, 0.45f) },
            { ImGuiCol_InputTextCursor, s_Palette.m_Ink },
            { ImGuiCol_FrameBg, s_Palette.m_Track },
            { ImGuiCol_FrameBgHovered, s_Palette.m_Track },
            { ImGuiCol_FrameBgActive, s_Palette.m_Track },
        };

        for (const auto& [s_Col, s_Value] : s_Colors) {
            ImGui::PushStyleColor(s_Col, s_Value);
        }

        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(Ease(p_State.m_Open), c_MinAlpha));
        ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.f); // Painter::Greyed has its own colours
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(s_Em * 0.5f, s_Em * 0.2f));
        constexpr int c_StyleVarCount = 5;

        const ImVec2 s_Size(
            std::round(std::min(s_Em * c_WindowWidth, s_Viewport->WorkSize.x)),
            std::round(std::min(s_Em * p_State.m_Height.Value(), s_Viewport->WorkSize.y))
        );
        ImGui::SetNextWindowPos(
            ImVec2(
                std::round(s_Viewport->WorkPos.x + (s_Viewport->WorkSize.x - s_Size.x) * 0.5f),
                std::round(s_Viewport->WorkPos.y + (s_Viewport->WorkSize.y - s_Em * c_TallestPage) * 0.5f)
            ),
            ImGuiCond_FirstUseEver
        );
        ImGui::SetNextWindowSize(s_Size);

        // A taller page or a larger UI scale. Moved before Begin, so it never reaches past the edge.
        if (p_State.m_PlacedOnScreen && (s_Size.x > p_State.m_Size.x || s_Size.y > p_State.m_Size.y)) {
            ImGui::SetNextWindowPos(KeepOnScreen(p_State.m_Position, s_Size, *s_Viewport));
        }

        p_State.m_Size = s_Size;

        // Only for the window itself: the surface reaches its edges.
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
        const bool s_Visible = ImGui::Begin(
            "HITMAN HACKS###AimAssistWindowMin", nullptr,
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

        const ImVec2 s_Min = ImGui::GetWindowPos();
        Painter s_Painter(
            s_Fonts, s_Palette, SoftAccent(p_Model.m_Accent, s_Palette),
            { s_Min, ImVec2(s_Min.x + ImGui::GetWindowWidth(), s_Min.y + ImGui::GetWindowHeight()) }, s_Step, p_State.m_Still
        );
        Frame s_Menu(p_Model, p_State, s_Painter);

        if (s_Visible) {
            s_Menu.Draw();
        }

        ImGui::End();

        if (s_Visible) {
            s_Menu.DrawNotice();
        }

        ImGui::PopStyleVar(c_StyleVarCount);
        ImGui::PopStyleColor(IM_ARRAYSIZE(s_Colors));
        ImGui::PopFont();
    }
}
