// Scripted input against the real menu code: every control changes its own value and nothing else, sliders hold the
// active item until release (saving waits for that), limits hold, greyed controls do nothing, no tab scrolls at UI scale 1,
// and an open menu allocates nothing per frame.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "fake_game.h"
#include "sdk_setup.h"

namespace {
    using Menu::Control;
    using Menu::Tab;

    int g_Failures = 0;
    int g_Checks = 0;
    int g_Allocations = 0;

#define CHECK(condition, ...)                                 \
    do {                                                      \
        ++g_Checks;                                           \
        if (!(condition)) {                                   \
            ++g_Failures;                                     \
            printf("FAIL line %d: %s  ", __LINE__, #condition); \
            printf(__VA_ARGS__);                              \
            printf("\n");                                     \
        }                                                     \
    } while (false)

    uint64_t Bit(Control p_Control) {
        return 1ull << static_cast<int>(p_Control);
    }

    class Session {
    public:
        FakeGame m_Game;
        Menu::State m_State;
        uint64_t m_Seen = 0; // changes since the last Clear
        float m_Microseconds = 0.f; // spent in Menu::Draw

        explicit Session(float p_Width = 2560.f, float p_Height = 1080.f) {
            ImGui::CreateContext();
            ImGuiIO& s_IO = ImGui::GetIO();
            s_IO.IniFilename = nullptr;
            s_IO.DisplaySize = ImVec2(p_Width, p_Height);
            s_IO.DeltaTime = 1.f / 60.f;
            s_IO.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
            m_Game.m_Model.m_Fonts = SetupSdkFonts();
            SetupSdkStyle();
        }

        ~Session() {
            for (ImTextureData* s_Texture : ImGui::GetPlatformIO().Textures) {
                s_Texture->SetStatus(ImTextureStatus_Destroyed);
            }

            ImGui::DestroyContext();
        }

        void Frame(int p_Count = 1, bool p_Open = true) {
            for (int i = 0; i < p_Count; ++i) {
                SetSdkFontScale(ImGui::GetIO().DisplaySize.y);
                ImGui::NewFrame();

                if (p_Open) {
                    m_Game.Update();
                    const auto s_Start = std::chrono::steady_clock::now();
                    Menu::Draw(m_Game.m_Model, m_State);
                    m_Microseconds +=
                        std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - s_Start).count();
                    m_Game.Apply();
                    m_Seen |= m_Game.m_Model.m_Changes;
                }

                ImGui::Render();

                for (ImTextureData* s_Texture : ImGui::GetPlatformIO().Textures) {
                    if (s_Texture->Status == ImTextureStatus_WantDestroy) {
                        s_Texture->SetStatus(ImTextureStatus_Destroyed);
                    }
                    else if (s_Texture->Status != ImTextureStatus_Destroyed) {
                        s_Texture->SetTexID(1);
                        s_Texture->SetStatus(ImTextureStatus_OK);
                    }
                }
            }
        }

        void Show(Tab p_Tab) {
            m_Game.m_Model.m_Tab = p_Tab;
            Frame(30);
            FindItems();
            m_Seen = 0;
        }

        void MoveMouse(const ImVec2& p_Pos) {
            ImGui::GetIO().AddMousePosEvent(p_Pos.x, p_Pos.y);
            Frame(2);
        }

        void Press(bool p_Down) {
            ImGui::GetIO().AddMouseButtonEvent(0, p_Down);
            Frame(2);
        }

        void Click(const ImVec2& p_Pos) {
            MoveMouse(p_Pos);
            Press(true);
            Press(false);
        }

        void Key(ImGuiKey p_Key) {
            ImGui::GetIO().AddKeyEvent(p_Key, true);
            Frame(2);
            ImGui::GetIO().AddKeyEvent(p_Key, false);
            Frame(2);
        }

        ImRect Item(const char* p_Label, bool p_Slider = false) {
            ImGuiID s_Id = ImHashStr(p_Label, 0, Child()->ID);

            if (p_Slider) {
                s_Id = ImHashStr("##value", 0, s_Id);
            }

            CHECK(m_Items.contains(s_Id), "'%s' not found under the mouse", p_Label);
            return m_Items.contains(s_Id) ? m_Items[s_Id] : ImRect(0.f, 0.f, 0.f, 0.f);
        }

        bool HasItem(const char* p_Label) { return m_Items.contains(ImHashStr(p_Label, 0, Child()->ID)); }

        bool HasItemInId(const char* p_Scope, const char* p_Label) {
            return m_Items.contains(ImHashStr(p_Label, 0, ImHashStr(p_Scope, 0, Child()->ID)));
        }

        ImRect ItemInId(const char* p_Scope, const char* p_Label) {
            return m_Items[ImHashStr(p_Label, 0, ImHashStr(p_Scope, 0, Child()->ID))];
        }

        ImRect TabItem(const char* p_Label) {
            return m_Items[ImHashStr(p_Label, 0, Root()->ID)];
        }

        static ImGuiWindow* Root() { return ImGui::FindWindowByName("###AimAssistWindow"); }

        static ImGuiWindow* Child() {
            for (ImGuiWindow* s_Window : ImGui::GetCurrentContext()->Windows) {
                if (s_Window->ParentWindow == Root() && s_Window->WasActive && (s_Window->Flags & ImGuiWindowFlags_ChildWindow)) {
                    return s_Window;
                }
            }

            return nullptr;
        }

    private:
        std::map<ImGuiID, ImRect> m_Items;

        // Where every control reacts, by moving the mouse over the whole window.
        void FindItems() {
            m_Items.clear();
            const ImRect s_Window = Root()->Rect();

            for (float y = s_Window.Min.y + 2.f; y < s_Window.Max.y; y += 5.f) {
                for (float x = s_Window.Min.x + 2.f; x < s_Window.Max.x; x += 9.f) {
                    ImGui::GetIO().AddMousePosEvent(x, y);
                    Frame();
                    const ImGuiContext& g = *ImGui::GetCurrentContext();
                    CHECK(g.HoveredIdPreviousFrameItemCount <= 1, "two controls share an ID at %.0f, %.0f", x, y);

                    if (g.HoveredId != 0) {
                        const auto [s_It, s_New] = m_Items.try_emplace(g.HoveredId, ImRect(x, y, x, y));

                        if (!s_New) {
                            s_It->second.Add(ImVec2(x, y));
                        }
                    }
                }
            }
        }
    };

    ImVec2 Center(const ImRect& p_Rect) { return p_Rect.GetCenter(); }

    void TestToggle(Session& p_Session, Control p_Control, const char* p_Label, const bool& p_Value) {
        const bool s_Before = p_Value;
        p_Session.m_Seen = 0;
        p_Session.Click(Center(p_Session.Item(p_Label)));
        CHECK(p_Value == !s_Before, "%s didn't flip", p_Label);
        CHECK(p_Session.m_Seen == Bit(p_Control), "%s reported %llx", p_Label, p_Session.m_Seen);
        // The label works too, not only the switch.
        const ImRect s_Rect = p_Session.Item(p_Label);
        p_Session.Click(ImVec2(s_Rect.Min.x + 3.f, s_Rect.GetCenter().y));
        CHECK(p_Value == s_Before, "%s didn't flip back from its label", p_Label);
    }

    template<typename T>
    void TestSlider(Session& p_Session, Control p_Control, const char* p_Label, Menu::Ranged<T>& p_Value) {
        const T s_Default = p_Value.m_Value;
        const ImRect s_Rect = p_Session.Item(p_Label, true);
        const float s_Y = s_Rect.GetCenter().y;
        p_Session.m_Seen = 0;
        p_Session.MoveMouse(Center(s_Rect));
        p_Session.Press(true);
        CHECK(ImGui::IsAnyItemActive(), "%s isn't active while held", p_Label);
        const float s_Middle = (static_cast<float>(p_Value.m_Value) - p_Value.m_Min) / (p_Value.m_Max - p_Value.m_Min);
        // Thickness has 4 steps, so its middle is a step away from half.
        CHECK(std::fabs(s_Middle - 0.5f) < (p_Value.m_Max - p_Value.m_Min < 4 ? 0.2f : 0.06f), "%s is at %.2f with the mouse in the middle", p_Label, s_Middle);
        p_Session.MoveMouse(ImVec2(s_Rect.Max.x + 200.f, s_Y));
        CHECK(p_Value.m_Value == p_Value.m_Max, "%s", p_Label);
        CHECK(ImGui::IsAnyItemActive(), "%s let go during the drag", p_Label);
        p_Session.MoveMouse(ImVec2(s_Rect.Min.x - 200.f, s_Y));
        CHECK(p_Value.m_Value == p_Value.m_Min, "%s", p_Label);
        p_Session.Press(false);
        CHECK(!ImGui::IsAnyItemActive(), "%s still active after release", p_Label);
        CHECK(p_Session.m_Seen == Bit(p_Control), "%s reported %llx", p_Label, p_Session.m_Seen);

        // Ctrl+click and type something far too big.
        p_Session.MoveMouse(Center(s_Rect));
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
        p_Session.Press(true);
        p_Session.Press(false);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
        p_Session.Frame(2);
        CHECK(ImGui::GetIO().WantTextInput, "%s has no text box on Ctrl+click", p_Label);
        ImGui::GetIO().AddInputCharactersUTF8("99999");
        p_Session.Frame(2);
        p_Session.Key(ImGuiKey_Enter);
        CHECK(p_Value.m_Value == p_Value.m_Max, "%s typed past its limit", p_Label);
        CHECK(!ImGui::IsAnyItemActive(), "%s still active after typing", p_Label);
        p_Value.m_Value = s_Default;
        p_Session.Frame(2);
    }

    // The swatch opens the picker, and dragging in it changes this colour only.
    void TestColour(Session& p_Session, Control p_Control, const char* p_Label, const float* p_Rgb) {
        const float s_Before[3] = { p_Rgb[0], p_Rgb[1], p_Rgb[2] };
        p_Session.Click(Center(p_Session.ItemInId(p_Label, "##ColorButton")));
        p_Session.Frame(5);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        CHECK(g.OpenPopupStack.Size == 1 && g.OpenPopupStack[0].Window, "%s has no picker", p_Label);

        if (g.OpenPopupStack.Size != 1 || !g.OpenPopupStack[0].Window) {
            return;
        }

        const ImRect s_Picker = g.OpenPopupStack[0].Window->Rect();
        p_Session.m_Seen = 0;
        p_Session.MoveMouse(ImVec2(s_Picker.Min.x + s_Picker.GetWidth() * 0.3f, s_Picker.Min.y + s_Picker.GetHeight() * 0.35f));
        p_Session.Press(true);
        CHECK(ImGui::IsAnyItemActive(), "%s picker isn't active while held", p_Label);
        p_Session.Press(false);
        CHECK(!ImGui::IsAnyItemActive(), "%s picker still active", p_Label);
        CHECK(!std::equal(s_Before, s_Before + 3, p_Rgb), "%s didn't change", p_Label);
        CHECK(p_Session.m_Seen == Bit(p_Control), "%s reported %llx", p_Label, p_Session.m_Seen);

        // The ESP colours have an alpha bar, somewhere right of the hue bar.
        if (p_Control != Control::Accent) {
            for (float x = s_Picker.Min.x; x < s_Picker.Max.x && p_Rgb[3] == 1.f; x += 6.f) {
                p_Session.Click(ImVec2(x, s_Picker.Min.y + s_Picker.GetHeight() * 0.35f));
            }

            CHECK(p_Rgb[3] < 1.f && p_Session.m_Seen == Bit(p_Control), "%s has no alpha bar", p_Label);
        }

        p_Session.Click(ImVec2(5.f, 5.f));
        p_Session.Frame(5);
        CHECK(g.OpenPopupStack.Size == 0, "%s picker doesn't close", p_Label);
    }

    // Clicking where the control is changes nothing.
    void TestGreyed(Session& p_Session, const ImVec2& p_Pos, const char* p_What) {
        p_Session.Frame(2);
        p_Session.m_Seen = 0;
        p_Session.Click(p_Pos);
        CHECK(p_Session.m_Seen == 0, "greyed %s reported %llx", p_What, p_Session.m_Seen);
    }

    bool TooltipShown() {
        for (const ImGuiWindow* s_Window : ImGui::GetCurrentContext()->Windows) {
            if ((s_Window->Flags & ImGuiWindowFlags_Tooltip) && s_Window->WasActive) {
                return true;
            }
        }

        return false;
    }

    void TestAimbotTab() {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        s.Show(Tab::Aimbot);
        TestToggle(s, Control::Aimbot, "Aimbot", m.m_Aimbot);
        TestToggle(s, Control::HeadBone, "Use head bone", m.m_HeadBone);
        TestToggle(s, Control::HardLock, "Hard lock", m.m_HardLock);
        TestToggle(s, Control::AutoSwitch, "Auto switch target", m.m_AutoSwitch);
        TestSlider(s, Control::AimFov, "FOV", m.m_AimFov);
        TestSlider(s, Control::AimRange, "Range##aimbot", m.m_AimRange);
        TestSlider(s, Control::BoneOffset, "Aim offset up", m.m_BoneOffset);
        TestSlider(s, Control::HeadHeight, "Head height", m.m_HeadHeight);
        TestSlider(s, Control::LockSpeed, "Lock speed", m.m_LockSpeed);
        TestSlider(s, Control::Strength, "Strength", m.m_Strength);
        TestSlider(s, Control::Lead, "Lead", m.m_Lead);
        TestSlider(s, Control::RetargetDelay, "Retarget delay", m.m_RetargetDelay);
        TestSlider(s, Control::Recoil, "Recoil", m.m_Recoil);

        const ImVec2 s_Wait = Center(s.ItemInId("While locked", "Wait"));
        const ImVec2 s_Always = Center(s.ItemInId("While locked", "Always hit"));
        s.m_Seen = 0;
        s.Click(s_Wait);
        CHECK(m.m_RecoilMode == 1 && s.m_Seen == Bit(Control::RecoilMode), "Wait");
        s.m_Seen = 0;
        s.Click(s_Wait);
        CHECK(m.m_RecoilMode == 1 && s.m_Seen == 0, "Wait again is no change");
        s.Click(s_Always);
        CHECK(m.m_RecoilMode == 0, "Always hit");

        // Greyed controls. Head height is never one of them.
        const ImVec2 s_Aimbot = Center(s.Item("Aimbot"));
        const ImVec2 s_Offset = Center(s.Item("Aim offset up", true));
        const ImVec2 s_Height = Center(s.Item("Head height", true));
        const ImVec2 s_Delay = Center(s.Item("Retarget delay", true));
        m.m_HeadBone = m.m_AutoSwitch = false;
        TestGreyed(s, s_Offset, "aim offset");
        TestGreyed(s, s_Delay, "retarget delay");
        s.Frame(60);
        CHECK(TooltipShown(), "a greyed control still has its tooltip");
        s.m_Seen = 0;
        s.Click(s_Height);
        CHECK(s.m_Seen == Bit(Control::HeadHeight), "head height stays usable");

        // The aimbot can't be ticked without its key, but always unticked. The message moves the rows, not the toggle.
        s.m_Game.m_AimKeyBound = false;
        TestGreyed(s, s_Aimbot, "aimbot");
        m.m_Aimbot = true;
        s.Frame(2);
        s.Click(s_Aimbot);
        CHECK(!m.m_Aimbot, "the aimbot can be unticked without its key");

        // The panic key unticks it from outside: the menu reports nothing.
        s.m_Game.m_AimKeyBound = true;
        m.m_Aimbot = true;
        s.Frame(2);
        s.m_Seen = 0;
        m.m_Aimbot = false;
        s.Frame(20);
        CHECK(!m.m_Aimbot && s.m_Seen == 0, "panic");
    }

    float ChamsOnFigure(const Session& p_Session) {
        return p_Session.m_State.m_Figure[static_cast<int>(Menu::Shown::Chams)];
    }

    void TestChams(Session& p_Session) {
        Menu::Model& m = p_Session.m_Game.m_Model;
        TestToggle(p_Session, Control::Chams, "Chams", m.m_Chams);
        TestColour(p_Session, Control::ChamsSeen, "Colour seen", m.m_ChamsSeen);
        TestColour(p_Session, Control::ChamsHidden, "Colour hidden", m.m_ChamsHidden);
        TestSlider(p_Session, Control::ChamsRange, "Range##chams", m.m_ChamsRange);
        const ImVec2 s_Seen = Center(p_Session.ItemInId("Colour seen", "##ColorButton"));
        const ImVec2 s_Range = Center(p_Session.Item("Range##chams", true));
        // The range goes by the chams alone, not by the ESP.
        m.m_Esp = false;
        p_Session.Frame(2);
        p_Session.m_Seen = 0;
        p_Session.Click(s_Range);
        CHECK(p_Session.m_Seen == Bit(Control::ChamsRange), "chams range without ESP reported %llx", p_Session.m_Seen);
        m.m_Esp = true;
        m.m_Chams = false;
        TestGreyed(p_Session, s_Range, "chams range");
        TestGreyed(p_Session, s_Seen, "chams colour");
        CHECK(ImGui::GetCurrentContext()->OpenPopupStack.Size == 0, "greyed chams colour opened its picker");
        const ImVec2 s_Switch = Center(p_Session.Item("Chams"));
        p_Session.m_Game.m_Chams = 3;
        TestGreyed(p_Session, s_Switch, "chams on the wrong build");
        p_Session.m_Game.m_Chams = 2;
        p_Session.Frame(2);
        p_Session.Click(s_Switch);
        CHECK(m.m_Chams, "chams that failed can be tried again");
        p_Session.m_Game.m_Chams = 0;
        p_Session.Frame(2);
    }

    constexpr const char* c_TrackOptions[] = { "Off", "Aimed", "Everyone" };

    // Needs ESP and tracers on.
    void TestActiveTrack(Session& p_Session) {
        Menu::Model& m = p_Session.m_Game.m_Model;

        for (const int i : { 1, 2, 0, 2 }) {
            const ImVec2 s_Option = Center(p_Session.ItemInId("Active track", c_TrackOptions[i]));
            p_Session.m_Seen = 0;
            p_Session.Click(s_Option);
            CHECK(m.m_ActiveTrack == i && p_Session.m_Seen == Bit(Control::ActiveTrack), "active track %s", c_TrackOptions[i]);
            p_Session.m_Seen = 0;
            p_Session.Click(s_Option);
            CHECK(m.m_ActiveTrack == i && p_Session.m_Seen == 0, "%s again is no change", c_TrackOptions[i]);
        }

        const ImVec2 s_Aimed = Center(p_Session.ItemInId("Active track", "Aimed"));
        m.m_Tracers = false;
        TestGreyed(p_Session, s_Aimed, "active track without tracers");
        m.m_Tracers = true;
        m.m_Esp = false;
        TestGreyed(p_Session, s_Aimed, "active track without ESP");
        m.m_Esp = true;
        CHECK(m.m_ActiveTrack == 2, "greyed active track changed");
    }

    void TestEspTab(bool p_HasChams) {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        m.m_HasChams = p_HasChams;
        m.m_Esp = m.m_Skeleton = m.m_Chams = true;
        s.Show(Tab::Esp);
        TestToggle(s, Control::Esp, "ESP", m.m_Esp);
        TestToggle(s, Control::Tracers, "Tracers", m.m_Tracers);
        m.m_Tracers = true;
        s.Frame(2);
        TestActiveTrack(s);
        TestToggle(s, Control::Skeleton, "Skeleton ESP", m.m_Skeleton);
        TestSlider(s, Control::EspDistance, "Max distance", m.m_EspDistance);
        TestSlider(s, Control::SkeletonThickness, "Thickness##skeleton", m.m_SkeletonThickness);
        TestSlider(s, Control::SkeletonRange, "Range##skeleton", m.m_SkeletonRange);

        TestColour(s, Control::BoxColour, "Box colour", m.m_BoxColour);
        TestColour(s, Control::SkeletonColour, "Colour##skeleton", m.m_SkeletonColour);

        if (p_HasChams) {
            CHECK(ChamsOnFigure(s) == 1.f, "no chams on the figure");
            TestChams(s);
        }
        else {
            // The caller ticked them all the same.
            CHECK(!s.HasItem("Chams"), "a chams switch without chams");
            CHECK(
                !s.HasItemInId("Colour seen", "##ColorButton") && !s.HasItemInId("Colour hidden", "##ColorButton"),
                "a chams colour without chams"
            );
            CHECK(!s.HasItemInId("Range##chams", "##value"), "a chams range without chams");
            CHECK(ChamsOnFigure(s) == 0.f, "chams on the figure without chams");
        }

        const ImVec2 s_Tracers = Center(s.Item("Tracers"));
        const ImVec2 s_Range = Center(s.Item("Range##skeleton", true));
        const ImVec2 s_Skeleton = Center(s.Item("Skeleton ESP"));
        m.m_Skeleton = false;
        TestGreyed(s, s_Range, "skeleton range");
        m.m_Skeleton = true;
        m.m_Esp = false;
        TestGreyed(s, s_Tracers, "tracers");
        TestGreyed(s, s_Skeleton, "skeleton");
        TestGreyed(s, s_Range, "skeleton range under ESP off");
    }

    void TestAntiAim() {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        m.m_Spin = m.m_LookDown = true;
        s.Show(Tab::Misc);
        TestToggle(s, Control::Spin, "Spin", m.m_Spin);
        TestToggle(s, Control::LookDown, "Look down", m.m_LookDown);
        TestSlider(s, Control::SpinSpeed, "Spin speed", m.m_SpinSpeed);
        TestSlider(s, Control::LookDownAngle, "Look-down angle", m.m_LookDownAngle);

        const ImVec2 s_Spin = Center(s.Item("Spin"));
        m.m_Spin = false;
        s.m_Game.m_Spin = 4;
        TestGreyed(s, s_Spin, "spin on the wrong build");
        s.m_Game.m_Spin = 3;
        s.Frame(2);
        s.Click(s_Spin);
        CHECK(m.m_Spin, "a failed hook can be tried again");
    }

    void TestMiscTab() {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        s.Show(Tab::Misc);
        TestSlider(s, Control::Opacity, "Window opacity", m.m_Opacity);

        TestColour(s, Control::Accent, "Accent colour", m.m_Accent);

        // UI scale applies on release.
        const ImRect s_Scale = s.Item("UI scale", true);
        const float s_Width = Session::Root()->Size.x;
        s.MoveMouse(Center(s_Scale));
        s.Press(true);
        s.MoveMouse(ImVec2(s_Scale.Max.x + 50.f, s_Scale.GetCenter().y));
        CHECK(m.m_Scale.m_Value == m.m_Scale.m_Max && Session::Root()->Size.x == s_Width, "scale waits for the release");
        s.Press(false);
        s.Frame(3);
        CHECK(Session::Root()->Size.x > s_Width * 1.4f, "scale applied, %.0f from %.0f", Session::Root()->Size.x, s_Width);
        // The text inside the tab grows as well, not only the window: a slider is one text line plus its padding tall.
        s.Show(Tab::Misc);
        CHECK(
            s.Item("UI scale", true).GetHeight() > s_Scale.GetHeight() * 1.3f, "slider %.0f tall, was %.0f",
            s.Item("UI scale", true).GetHeight(), s_Scale.GetHeight()
        );
        m.m_Scale.m_Value = 1.f;
        s.Show(Tab::Misc);

        m.m_Accent[0] = 0.1f;
        m.m_Tracers = true;
        m.m_ActiveTrack = 2;
        s.m_Seen = 0;
        s.Click(Center(s.Item("Reset colour")));
        CHECK(s.m_Seen == Bit(Control::ResetAccent) && m.m_Accent[0] == 0.85f && m.m_Tracers, "reset colour");
        m.m_Opacity.m_Value = 0.6f;
        s.Click(Center(s.Item("Reset UI settings")));
        CHECK(m.m_Opacity.m_Value == 0.95f && !m.m_Tracers && m.m_ActiveTrack == 0, "reset ui");
    }

    void TestTabsAndKeyboard() {
        Session s;
        s.Show(Tab::Aimbot);
        const ImVec2 s_Other = Center(s.TabItem("Visuals"));
        s.Click(s_Other);
        CHECK(s.m_Game.m_Model.m_Tab == Tab::Esp && s.m_Seen == Bit(Control::Tab), "tab click");
        s.m_Seen = 0;
        s.Click(s_Other);
        CHECK(s.m_Seen == 0, "the open tab again is no change");

        // Closed and opened again: starts its fade over, with the switches already where they belong.
        s.m_Game.m_Model.m_Tab = Tab::Esp;
        s.m_Game.m_Model.m_Esp = true;
        s.Frame(30);
        CHECK(s.m_State.m_Open == 1.f, "fade finished");
        s.Frame(5, false);
        s.m_Game.m_Model.m_Esp = false;
        s.Frame();
        CHECK(s.m_State.m_Open < 0.2f, "fade restarted");
        CHECK(s.m_State.m_Controls[static_cast<int>(Control::Esp)].m_On == 0.f, "switch jumped to its value");

        // Keyboard: arrows reach the controls and space presses them.
        s.MoveMouse(ImVec2(5.f, 5.f));
        s.m_Seen = 0;

        for (int i = 0; i < 12 && s.m_Seen == 0; ++i) {
            s.Key(ImGuiKey_Tab);
            s.Key(ImGuiKey_Space);
        }

        CHECK(s.m_Seen != 0, "keyboard navigation reaches a control");
    }

    // Tab goes from the last tab of the sidebar straight to the page's first switch.
    void TestTabKey() {
        Session s;
        s.Show(Tab::Aimbot);
        s.MoveMouse(ImVec2(5.f, 5.f));

        for (int i = 0; i < 4; ++i) {
            s.Key(ImGuiKey_Tab);
        }

        s.m_Seen = 0;
        s.Key(ImGuiKey_Space);
        CHECK(s.m_Seen == Bit(Control::Aimbot), "4 x Tab and Space reported %llx", s.m_Seen);
    }

    void CheckOnScreen(const char* p_When) {
        const ImRect s_Rect = Session::Root()->Rect();
        const ImVec2 s_Screen = ImGui::GetIO().DisplaySize;
        CHECK(
            s_Rect.Min.x >= 0.f && s_Rect.Min.y >= 0.f && s_Rect.Max.x <= s_Screen.x && s_Rect.Max.y <= s_Screen.y,
            "%s: %.0f,%.0f to %.0f,%.0f", p_When, s_Rect.Min.x, s_Rect.Min.y, s_Rect.Max.x, s_Rect.Max.y
        );
    }

    // From the old window's saved position and from the centre: the UI scale never pushes the window off the screen, and
    // it can be dragged by its empty parts.
    void TestPosition() {
        for (const bool s_Saved : { true, false }) {
            Session s;

            if (s_Saved) {
                ImGui::LoadIniSettingsFromMemory("[Window][AimAssistWindow]\nPos=1669,129\nSize=765,770\nCollapsed=0\n");
            }

            s.Show(Tab::Misc);
            // Too far right for this window, so it is moved to the edge, at the saved height.
            CHECK(
                !s_Saved || (Session::Root()->Pos.y == 129.f && Session::Root()->Rect().Max.x == 2560.f),
                "saved position used, at %.0f, %.0f", Session::Root()->Pos.x, Session::Root()->Pos.y
            );
            CheckOnScreen("start");

            const ImRect s_Scale = s.Item("UI scale", true);
            s.MoveMouse(Center(s_Scale));
            s.Press(true);
            s.MoveMouse(ImVec2(s_Scale.Max.x + 20.f, s_Scale.GetCenter().y));
            ImGui::GetIO().AddMouseButtonEvent(0, false);

            for (int i = 0; i < 5; ++i) {
                s.Frame();
                CheckOnScreen("after scaling up");
            }

            CHECK(Session::Root()->Size.x > 1200.f, "scaled up");
            s.m_Game.m_Model.m_Scale.m_Value = 1.f;
            s.Frame(3);

            const ImVec2 s_Before = Session::Root()->Pos;
            const ImVec2 s_Empty(s_Before.x + Session::Root()->Size.x * 0.1f, s_Before.y + Session::Root()->Size.y * 0.7f);
            s.MoveMouse(s_Empty);
            s.Press(true);
            s.MoveMouse(ImVec2(s_Empty.x - 100.f, s_Empty.y + 40.f));
            s.Press(false);
            CHECK(
                Session::Root()->Pos.x == s_Before.x - 100.f && Session::Root()->Pos.y == s_Before.y + 40.f,
                "dragged to %.0f,%.0f from %.0f,%.0f", Session::Root()->Pos.x, Session::Root()->Pos.y, s_Before.x, s_Before.y
            );
        }
    }

    void TestLayout(bool p_HasChams) {
        const ImVec2 c_Sizes[] = { { 1280.f, 720.f }, { 1920.f, 1080.f }, { 2560.f, 1080.f }, { 2560.f, 1440.f }, { 3840.f, 2160.f } };

        for (const ImVec2& s_Size : c_Sizes) {
            Session s(s_Size.x, s_Size.y);
            Menu::Model& m = s.m_Game.m_Model;
            m.m_HasChams = p_HasChams;
            m.m_Aimbot = m.m_Esp = m.m_Skeleton = m.m_Spin = m.m_LookDown = true;
            s.m_Game.m_Problem = 1;
            s.m_Game.m_Spin = 2;
            s.m_Game.m_Chams = 2;
            s.m_Game.m_RecoilSliderBroken = s.m_Game.m_RecoilModesBroken = true;

            for (const Tab s_Tab : { Tab::Aimbot, Tab::Esp, Tab::Misc }) {
                m.m_Tab = s_Tab;
                s.Frame(30);
                const ImGuiWindow* s_Child = Session::Child();
                CHECK(
                    s_Child->ScrollMax.y == 0.f, "tab %d scrolls %.0f px at %.0fx%.0f", static_cast<int>(s_Tab),
                    s_Child->ScrollMax.y, s_Size.x, s_Size.y
                );
                printf(
                    "%.0fx%.0f tab %d: window %.0fx%.0f, content %.0f of %.0f\n", s_Size.x, s_Size.y, static_cast<int>(s_Tab),
                    Session::Root()->Size.x, Session::Root()->Size.y, s_Child->ContentSize.y, s_Child->Size.y
                );
            }
        }
    }

    // Of the control under that point, to the pixel.
    float WidthAt(Session& p_Session, const ImVec2& p_Pos) {
        auto s_IsOn = [&, s_Id = ImGuiID { 0 }](float p_X) mutable {
            ImGui::GetIO().AddMousePosEvent(p_X, p_Pos.y);
            p_Session.Frame(2);
            const ImGuiID s_Hovered = ImGui::GetCurrentContext()->HoveredId;
            s_Id = s_Id ? s_Id : s_Hovered;
            return s_Hovered != 0 && s_Hovered == s_Id;
        };
        float s_Left = p_Pos.x, s_Right = p_Pos.x;

        while (s_IsOn(s_Left)) {
            s_Left -= 1.f;
        }

        while (s_IsOn(s_Right)) {
            s_Right += 1.f;
        }

        return s_Right - s_Left - 1.f;
    }

    // Every option has room for its text and the round ends. The layout grows with the text, so the smallest is the worst.
    void TestPickerText() {
        Session s(1280.f, 720.f);
        s.m_Game.m_Model.m_Esp = s.m_Game.m_Model.m_Tracers = true;
        s.m_Game.m_Model.m_Scale.m_Value = s.m_Game.m_Model.m_Scale.m_Min;
        s.Show(Tab::Esp);

        for (const char* s_Option : c_TrackOptions) {
            const ImVec2 s_Pos = Center(s.ItemInId("Active track", s_Option));
            s.MoveMouse(s_Pos);
            const float s_Room = WidthAt(s, s_Pos);
            ImFont* const s_Font = s.m_Game.m_Model.m_Fonts.m_Regular;
            const float s_FontSize = s.m_State.m_AppliedScale * s_Font->LegacySize * ImGui::GetIO().FontGlobalScale;
            const float s_Text = s_Font->CalcTextSizeA(s_FontSize, FLT_MAX, 0.f, s_Option).x;
            printf("%s: %.1f px of text at %.1f px, %.0f px of room\n", s_Option, s_Text, s_FontSize, s_Room);
            // At the height of the text the round ends cut in by 0.09 font sizes.
            CHECK(s_Text > 0.f && s_Room >= s_Text + s_FontSize * 0.18f, "%s: %.0f px of text in %.0f px", s_Option, s_Text, s_Room);
        }
    }

    void TestAllocations(bool p_HasChams) {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        m.m_HasChams = p_HasChams;
        // Everything the figure can show.
        m.m_Aimbot = m.m_Esp = m.m_Tracers = m.m_Skeleton = m.m_Chams = m.m_LookDown = true;
        s.m_Game.m_Problem = 1;

        // Buffers grow while everything is seen for the first time.
        for (int i = 0; i < 2; ++i) {
            for (const Tab s_Tab : { Tab::Aimbot, Tab::Esp, Tab::Misc }) {
                s.m_Game.m_Model.m_Tab = s_Tab;
                s.Frame(60);
            }
        }

        for (const Tab s_Tab : { Tab::Aimbot, Tab::Esp, Tab::Misc }) {
            s.m_Game.m_Model.m_Tab = s_Tab;
            s.Frame(2);
            g_Allocations = 0;
            s.m_Microseconds = 0.f;
            s.Frame(200);
            printf("tab %d: %.0f us per frame\n", static_cast<int>(s_Tab), s.m_Microseconds / 200.f);
            CHECK(g_Allocations == 0, "%d allocations in 200 frames of tab %d", g_Allocations, static_cast<int>(s_Tab));
        }
    }

    void TestAccentLimit() {
        const float c_Picked[][3] = { { 1.f, 1.f, 1.f }, { 1.f, 1.f, 0.f }, { 0.f, 0.f, 0.f }, { 0.f, 0.f, 1.f } };
        Session s;

        for (const auto& s_Picked : c_Picked) {
            std::copy_n(s_Picked, 3, s.m_Game.m_Model.m_Accent);
            s.Frame();
            const ImVec4& s_Accent = s.m_State.m_Theme.m_Accent;
            const float s_Luminance = 0.2126f * s_Accent.x + 0.7152f * s_Accent.y + 0.0722f * s_Accent.z;
            CHECK(s_Luminance > 0.0799f && s_Luminance < 0.4001f, "luminance %.3f", s_Luminance);
            CHECK(s.m_Game.m_Model.m_Accent[0] == s_Picked[0], "the picked colour itself is kept");
        }
    }
}

int RunMenuTests(std::string_view p_Only) {
    ImGui::SetAllocatorFunctions(
        [](size_t p_Size, void*) {
            ++g_Allocations;
            return malloc(p_Size);
        },
        [](void* p_Pointer, void*) { free(p_Pointer); }
    );

    constexpr std::pair<std::string_view, void (*)()> c_Tests[] = {
        { "layout", [] { TestLayout(true); } }, { "layout-no-chams", [] { TestLayout(false); } },
        { "position", TestPosition },
        { "allocations", [] { TestAllocations(true); } }, { "allocations-no-chams", [] { TestAllocations(false); } },
        { "accent", TestAccentLimit }, { "tabs", TestTabsAndKeyboard }, { "tabkey", TestTabKey },
        { "aimbot", TestAimbotTab }, { "esp", [] { TestEspTab(true); } }, { "esp-no-chams", [] { TestEspTab(false); } },
        { "misc", TestMiscTab }, { "antiaim", TestAntiAim }, { "picker-text", TestPickerText },
    };

    for (const auto& [s_Name, s_Test] : c_Tests) {
        if (p_Only.empty() || p_Only == s_Name) {
            s_Test();
        }
    }

    printf("%d checks, %d failed\n", g_Checks, g_Failures);
    return g_Failures == 0 ? 0 : 1;
}
