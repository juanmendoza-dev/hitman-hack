// Scripted input against the second design, after ../menu_test.cpp: every control changes its own value and nothing else,
// sliders hold the active item until release (saving waits for that), limits hold, greyed controls do nothing, nothing
// scrolls or leaves the screen, text stays readable, and an open menu allocates nothing per frame.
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
#include "MenuAlt.h"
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
        MenuAlt::State m_State;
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
            m_Game.m_Model.m_HasChams = false;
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
                    MenuAlt::Draw(m_Game.m_Model, m_State);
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

        ImRect Item(const char* p_Label, bool p_Slider = false, bool p_Main = false) {
            ImGuiID s_Id = ImHashStr(p_Label, 0, p_Main ? ImHashStr("main", 0, Root()->ID) : Child()->ID);

            if (p_Slider) {
                s_Id = ImHashStr("##value", 0, s_Id);
            }

            CHECK(m_Items.contains(s_Id), "'%s' not found under the mouse", p_Label);
            return m_Items.contains(s_Id) ? m_Items[s_Id] : ImRect(0.f, 0.f, 0.f, 0.f);
        }

        // A page's own switch, left of the lane.
        ImRect Main(const char* p_Label) { return Item(p_Label, false, true); }

        bool HasItem(const char* p_Label) { return m_Items.contains(ImHashStr(p_Label, 0, Child()->ID)); }

        ImRect ItemInId(const char* p_Scope, const char* p_Label) {
            return m_Items[ImHashStr(p_Label, 0, ImHashStr(p_Scope, 0, Child()->ID))];
        }

        ImRect TabItem(const char* p_Label) {
            return m_Items[ImHashStr(p_Label, 0, Root()->ID)];
        }

        static ImGuiWindow* Root() { return ImGui::FindWindowByName("###AimAssistWindowAlt"); }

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

    void TestToggle(Session& p_Session, Control p_Control, const char* p_Label, const bool& p_Value, bool p_Main = false) {
        const bool s_Before = p_Value;
        p_Session.m_Seen = 0;
        p_Session.Click(Center(p_Session.Item(p_Label, false, p_Main)));
        CHECK(p_Value == !s_Before, "%s didn't flip", p_Label);
        CHECK(p_Session.m_Seen == Bit(p_Control), "%s reported %llx", p_Label, p_Session.m_Seen);
        // Its left end works too, not only the middle.
        const ImRect s_Rect = p_Session.Item(p_Label, false, p_Main);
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

    // The bar opens the picker, and dragging in it changes this colour only.
    void TestColour(Session& p_Session, Control p_Control, const char* p_Label, const float* p_Rgb) {
        const float s_Before[3] = { p_Rgb[0], p_Rgb[1], p_Rgb[2] };
        p_Session.Click(Center(p_Session.Item(p_Label)));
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
        p_Session.Click(Center(p_Session.Item(p_Label)));
        p_Session.Frame(5);
        CHECK(g.OpenPopupStack.Size == 1, "%s picker doesn't open again", p_Label);
        p_Session.Key(ImGuiKey_Escape);
        p_Session.Frame(5);
        CHECK(g.OpenPopupStack.Size == 0, "%s picker doesn't close on Escape", p_Label);
    }

    // Clicking where the control is changes nothing.
    void TestGreyed(Session& p_Session, const ImVec2& p_Pos, const char* p_What) {
        p_Session.Frame(2);
        p_Session.m_Seen = 0;
        p_Session.Click(p_Pos);
        CHECK(p_Session.m_Seen == 0, "greyed %s reported %llx", p_What, p_Session.m_Seen);
    }

    void TestAimbotTab() {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        s.Show(Tab::Aimbot);
        TestToggle(s, Control::Aimbot, "Aimbot", m.m_Aimbot, true);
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
        const ImVec2 s_Aimbot = Center(s.Main("Aimbot"));
        const ImVec2 s_Offset = Center(s.Item("Aim offset up", true));
        const ImVec2 s_Height = Center(s.Item("Head height", true));
        const ImVec2 s_Delay = Center(s.Item("Retarget delay", true));
        m.m_HeadBone = m.m_AutoSwitch = false;
        TestGreyed(s, s_Offset, "aim offset");
        TestGreyed(s, s_Delay, "retarget delay");
        s.Frame(5);
        CHECK(s.m_State.m_Controls[static_cast<int>(Control::RetargetDelay)].m_Hover == 0.f, "a greyed control doesn't light up");
        s.m_Seen = 0;
        s.Click(s_Height);
        CHECK(s.m_Seen == Bit(Control::HeadHeight), "head height stays usable");

        // The aimbot can't be ticked without its key, but always unticked.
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

    void TestEspTab() {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        m.m_Esp = m.m_Skeleton = m.m_Chams = true;
        s.Show(Tab::Esp);
        TestToggle(s, Control::Esp, "ESP", m.m_Esp, true);
        TestToggle(s, Control::Tracers, "Tracers", m.m_Tracers);
        TestToggle(s, Control::Skeleton, "Skeleton ESP", m.m_Skeleton);
        TestSlider(s, Control::EspDistance, "Max distance", m.m_EspDistance);
        TestSlider(s, Control::SkeletonThickness, "Thickness##skeleton", m.m_SkeletonThickness);
        TestSlider(s, Control::SkeletonRange, "Range##skeleton", m.m_SkeletonRange);

        TestColour(s, Control::BoxColour, "Box colour", m.m_BoxColour);
        TestColour(s, Control::SkeletonColour, "Colour##skeleton", m.m_SkeletonColour);

        CHECK(!s.HasItem("Chams") && !s.HasItem("Colour seen") && !s.HasItem("Colour hidden"), "chams rows without chams");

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
        TestToggle(s, Control::Spin, "Spin", m.m_Spin, true);
        TestToggle(s, Control::LookDown, "Look down", m.m_LookDown, true);
        TestSlider(s, Control::SpinSpeed, "Spin speed", m.m_SpinSpeed);
        TestSlider(s, Control::LookDownAngle, "Look-down angle", m.m_LookDownAngle);

        const ImVec2 s_Spin = Center(s.Main("Spin"));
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
        s.m_Seen = 0;
        s.Click(Center(s.Item("Reset colour")));
        CHECK(s.m_Seen == Bit(Control::ResetAccent) && m.m_Accent[0] == 0.85f && m.m_Tracers, "reset colour");
        m.m_Opacity.m_Value = 0.6f;
        s.Click(Center(s.Item("Reset UI settings")));
        CHECK(m.m_Opacity.m_Value == 0.95f && !m.m_Tracers, "reset ui");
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

    // Tab goes from the last page tab straight to the page's own switch.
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

        // Past the sliders, which open for typing on the way, to the last control of the page.
        for (int i = 0; i < 14; ++i) {
            s.Key(ImGuiKey_Tab);
        }

        s.m_Seen = 0;
        s.Key(ImGuiKey_Space);
        CHECK(
            s.m_Seen == Bit(Control::RecoilMode) && s.m_Game.m_Model.m_RecoilMode == 1, "18 x Tab and Space reported %llx", s.m_Seen
        );
    }

    void CheckOnScreen(const char* p_When) {
        const ImRect s_Rect = Session::Root()->Rect();
        const ImVec2 s_Screen = ImGui::GetIO().DisplaySize;
        CHECK(
            s_Rect.Min.x >= 0.f && s_Rect.Min.y >= 0.f && s_Rect.Max.x <= s_Screen.x && s_Rect.Max.y <= s_Screen.y,
            "%s: %.0f,%.0f to %.0f,%.0f", p_When, s_Rect.Min.x, s_Rect.Min.y, s_Rect.Max.x, s_Rect.Max.y
        );
    }

    // From a saved position and from the start: the UI scale never pushes the window off the screen, and it can be dragged
    // by its empty parts.
    void TestPosition() {
        for (const bool s_Saved : { true, false }) {
            Session s;

            if (s_Saved) {
                ImGui::LoadIniSettingsFromMemory("[Window][###AimAssistWindowAlt]\nPos=1669,129\nSize=765,770\nCollapsed=0\n");
            }

            s.Show(Tab::Misc);
            const ImRect s_Start = Session::Root()->Rect();
            // Too far right for this window, so it is moved to the edge, at the saved height. Without one: bottom centre.
            CHECK(
                s_Saved ? s_Start.Min.y == 129.f && s_Start.Max.x == 2560.f
                        : std::fabs(s_Start.GetCenter().x - 1280.f) <= 1.f && s_Start.Max.y > 1040.f,
                "starts at %.0f, %.0f", s_Start.Min.x, s_Start.Min.y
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

            CHECK(Session::Root()->Size.x > s_Start.GetWidth() * 1.4f, "scaled up");
            s.m_Game.m_Model.m_Scale.m_Value = 1.f;
            s.Frame(3);

            // By the header, right of the page tabs.
            const ImVec2 s_Before = Session::Root()->Pos;
            const ImVec2 s_Empty(s_Before.x + Session::Root()->Size.x * 0.6f, s_Before.y + 10.f);
            s.MoveMouse(s_Empty);
            s.Press(true);
            s.MoveMouse(ImVec2(s_Empty.x - 100.f, s_Empty.y - 40.f));
            s.Press(false);
            CHECK(
                Session::Root()->Pos.x == s_Before.x - 100.f && Session::Root()->Pos.y == s_Before.y - 40.f,
                "dragged to %.0f,%.0f from %.0f,%.0f", Session::Root()->Pos.x, Session::Root()->Pos.y, s_Before.x, s_Before.y
            );
        }
    }

    // Every page with every problem and note showing, at each UI scale's ends.
    void TestLayout() {
        const ImVec2 c_Sizes[] = { { 1280.f, 720.f }, { 1920.f, 1080.f }, { 2560.f, 1080.f }, { 1920.f, 1200.f }, { 2560.f, 1440.f }, { 3840.f, 2160.f } };

        for (const ImVec2& s_Size : c_Sizes) {
            Session s(s_Size.x, s_Size.y);
            Menu::Model& m = s.m_Game.m_Model;
            s.m_Game.m_RecoilSliderBroken = s.m_Game.m_RecoilModesBroken = true;

            for (const float s_Scale : { 1.f, 0.75f, 1.5f }) {
                m.m_Scale.m_Value = s_Scale;

                for (int s_State = 0; s_State < 5; ++s_State) {
                    m.m_Aimbot = m.m_Esp = m.m_Skeleton = m.m_Spin = m.m_LookDown = true;
                    s.m_Game.m_Problem = s_State;
                    s.m_Game.m_Spin = s_State;

                    for (const Tab s_Tab : { Tab::Aimbot, Tab::Esp, Tab::Misc }) {
                        m.m_Tab = s_Tab;
                        s.Frame(30);
                        const ImGuiWindow* s_Child = Session::Child();
                        CHECK(
                            s_Child->ScrollMax.x == 0.f && s_Child->ScrollMax.y == 0.f,
                            "tab %d state %d scrolls %.0f px at %.0fx%.0f, scale %.2f", static_cast<int>(s_Tab), s_State,
                            s_Child->ScrollMax.y, s_Size.x, s_Size.y, s_Scale
                        );
                        CheckOnScreen("layout");
                    }
                }
            }

            printf("%.0fx%.0f: window %.0fx%.0f at 1.5\n", s_Size.x, s_Size.y, Session::Root()->Size.x, Session::Root()->Size.y);
        }
    }

    void TestAllocations() {
        Session s;
        Menu::Model& m = s.m_Game.m_Model;
        // Everything the lane can show.
        m.m_Aimbot = m.m_Esp = m.m_Tracers = m.m_Skeleton = m.m_Spin = m.m_LookDown = true;
        m.m_AimRange.m_Value = m.m_EspDistance.m_Value = 200.f;
        m.m_SkeletonRange.m_Value = 100.f;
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
            printf(
                "tab %d: %.0f us per frame, %d vertices\n", static_cast<int>(s_Tab), s.m_Microseconds / 200.f,
                ImGui::GetDrawData()->TotalVtxCount
            );
            CHECK(g_Allocations == 0, "%d allocations in 200 frames of tab %d", g_Allocations, static_cast<int>(s_Tab));
        }
    }

    float Luminance(const ImVec4& p_Colour) {
        const auto s_Linear = [](float p_Value) {
            return p_Value <= 0.04045f ? p_Value / 12.92f : std::pow((p_Value + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * s_Linear(p_Colour.x) + 0.7152f * s_Linear(p_Colour.y) + 0.0722f * s_Linear(p_Colour.z);
    }

    float Contrast(const ImVec4& p_One, const ImVec4& p_Other) {
        const float s_One = Luminance(p_One);
        const float s_Other = Luminance(p_Other);
        return (std::max(s_One, s_Other) + 0.05f) / (std::min(s_One, s_Other) + 0.05f);
    }

    // Any accent: the switch's own text reads on it, and lines in it stand out in the lane.
    void TestAccent() {
        Session s;

        for (int i = 0; i < 6 * 6 * 6; ++i) {
            float* s_Accent = s.m_Game.m_Model.m_Accent;
            s_Accent[0] = static_cast<float>(i % 6) / 5.f;
            s_Accent[1] = static_cast<float>(i / 6 % 6) / 5.f;
            s_Accent[2] = static_cast<float>(i / 36) / 5.f;
            const float s_Red = s_Accent[0];
            s.Frame();
            const MenuAlt::Theme& s_Theme = s.m_State.m_Theme;
            CHECK(
                Contrast(s_Theme.m_OnAccent, s_Theme.m_Accent) >= 4.5f, "text on accent %d: %.2f", i,
                Contrast(s_Theme.m_OnAccent, s_Theme.m_Accent)
            );
            CHECK(
                Contrast(s_Theme.m_AccentOnDark, MenuAlt::Shade::c_Lane) >= 3.f, "lines of accent %d: %.2f", i,
                Contrast(s_Theme.m_AccentOnDark, MenuAlt::Shade::c_Lane)
            );
            CHECK(s_Accent[0] == s_Red && s_Theme.m_Accent.x == s_Red, "the picked colour is used as it is");
        }
    }

    // The pixels' colour where p_Over, see-through by p_Alpha, lies on p_Under.
    ImVec4 Over(const ImVec4& p_Over, float p_Alpha, const ImVec4& p_Under) {
        return MenuAlt::Mix(p_Under, p_Over, p_Alpha);
    }

    // Text on the see-through surfaces, over a white and a black game picture, at the default opacity and the least.
    void TestContrast() {
        using namespace MenuAlt::Shade;

        for (const float s_Setting : { 0.95f, 0.5f }) {
            const float s_Alpha = 1.f - (1.f - s_Setting) * 0.5f; // c_SeeThrough in MenuAlt.cpp

            for (const ImVec4& s_Game : { c_White, ImVec4(0.f, 0.f, 0.f, 1.f) }) {
                const ImVec4 s_Header = Over(c_Header, s_Alpha, s_Game);
                const ImVec4 s_Lane = Over(c_Lane, s_Alpha, s_Game);
                const ImVec4 s_Sheet = Over(c_Sheet, s_Alpha, s_Game);
                const ImVec4 s_Help = Over(c_Track, s_Alpha, s_Game);
                const std::pair<const char*, float> c_Pairs[] = {
                    { "header", Contrast(Over(c_White, 0.78f, s_Header), s_Header) },
                    { "lane scale", Contrast(Over(c_White, 0.72f, s_Lane), s_Lane) },
                    { "sheet titles", Contrast(c_Ink, s_Sheet) },
                    { "build line", Contrast(Over(c_Ink, 0.78f, s_Sheet), s_Sheet) },
                    { "help tip", Contrast(Over(c_Ink, 0.85f, s_Help), s_Help) },
                };

                for (const auto& [s_What, s_Contrast] : c_Pairs) {
                    printf("opacity %.2f over %s, %s: %.1f\n", s_Setting, s_Game.x > 0.5f ? "white" : "black", s_What, s_Contrast);
                    CHECK(s_Contrast >= 4.5f, "%s", s_What);
                }
            }
        }

        CHECK(Contrast(c_White, c_Fill) >= 4.5f, "text on a slider's fill");
        CHECK(Contrast(c_Ink, c_Track) >= 4.5f, "text on a slider's empty part");
        CHECK(Contrast(c_Fill, c_Track) >= 3.f, "a slider's edge");
        CHECK(Contrast(c_Ink, c_Warning) >= 4.5f, "a warning");
    }

    // With Windows' animations off everything is in its place on the next frame, and 47 stands still.
    void TestStill() {
        Session s;
        s.m_State.m_Still = true;
        Menu::Model& m = s.m_Game.m_Model;
        m.m_Spin = m.m_Esp = true;
        m.m_Tab = Tab::Misc;
        s.Frame(2);
        CHECK(s.m_State.m_Open == 1.f && s.m_State.m_Content == 1.f, "no fade on opening");
        const float s_Yaw = s.m_State.m_Yaw;
        const float s_Height = s.m_State.m_LaneHeight;
        s.Frame(20);
        CHECK(s.m_State.m_Yaw == s_Yaw, "47 doesn't turn");
        m.m_Tab = Tab::Esp;
        s.Frame(2);
        const float s_Tall = s.m_State.m_LaneHeight;
        s.Frame(20);
        CHECK(s_Tall > s_Height && s.m_State.m_LaneHeight == s_Tall, "the lane doesn't glide");
    }
}

int RunAltTests(std::string_view p_Only) {
    ImGui::SetAllocatorFunctions(
        [](size_t p_Size, void*) {
            ++g_Allocations;
            return malloc(p_Size);
        },
        [](void* p_Pointer, void*) { free(p_Pointer); }
    );

    constexpr std::pair<std::string_view, void (*)()> c_Tests[] = {
        { "layout", TestLayout }, { "position", TestPosition }, { "allocations", TestAllocations }, { "accent", TestAccent },
        { "contrast", TestContrast }, { "still", TestStill }, { "tabs", TestTabsAndKeyboard }, { "tabkey", TestTabKey },
        { "aimbot", TestAimbotTab }, { "esp", TestEspTab }, { "misc", TestMiscTab }, { "antiaim", TestAntiAim },
    };

    for (const auto& [s_Name, s_Test] : c_Tests) {
        if (p_Only.empty() || p_Only == s_Name) {
            s_Test();
        }
    }

    printf("%d checks, %d failed\n", g_Checks, g_Failures);
    return g_Failures == 0 ? 0 : 1;
}
