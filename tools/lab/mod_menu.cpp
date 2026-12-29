// The menu as the mod uses it: the real AimAssist.dll draws it with the real ImGui, every control is used once, and all the
// mod's values and the whole ini are compared before and after. How the controls look and react is menu_test.cpp's job.
//
//   bench.exe <AimAssist.dll>
//
// Not seen from here: that a value reaches Spin.cpp and Recoil.cpp, whose hooks need the game's code.
#define SCENARIOS_ENTRY RunScenario
#include "scenarios.cpp"

#include <imgui_internal.h>

#include <thread>

namespace {
    ImFont* g_Font = nullptr;
    std::map<std::string, std::string> g_Before;

    std::string Text(double p_Value) {
        char s_Text[32];
        snprintf(s_Text, sizeof(s_Text), "%.4g", p_Value);
        return s_Text;
    }

    std::string Text(const float* p_Colour, int p_Count) {
        std::string s_Text;
        for (int i = 0; i < p_Count; ++i) s_Text += (i ? "/" : "") + Text(p_Colour[i]);
        return s_Text;
    }

    std::map<std::string, std::string> Everything() {
        AimAssist& m = *g_Mod;
        std::map<std::string, std::string> s_All {
            { "aimbot", Text(m.m_AimbotEnabled) }, { "nudge", Text(m.m_NudgeEnabled) }, { "fov", Text(m.m_AimbotFovDeg) },
            { "range", Text(m.m_AimbotRange) }, { "head bone", Text(m.m_AimbotHeadBone) }, { "offset", Text(m.m_AimbotBoneOffset) },
            { "height", Text(m.m_AimbotHeadHeight) }, { "lock speed", Text(m.m_AimbotLockSpeed) },
            { "strength", Text(m.m_AimbotStrength) }, { "lead", Text(m.m_AimbotLead) }, { "hard lock", Text(m.m_AimbotHardLock) },
            { "auto switch", Text(m.m_AimbotAutoSwitch) }, { "delay", Text(m.m_AimbotRetargetDelay) },
            { "recoil", Text(m.m_Ui.m_Recoil) }, { "recoil mode", Text(static_cast<int>(m.m_Ui.m_RecoilMode)) },
            { "esp", Text(m.m_EspEnabled) }, { "tracers", Text(m.m_Ui.m_Tracers) }, { "distance", Text(m.m_EspMaxDistance) },
            { "box colour", Text(m.m_EspColor, 4) }, { "skeleton", Text(m.m_SkeletonEnabled) },
            { "bone colour", Text(m.m_SkeletonColor, 4) }, { "thickness", Text(m.m_SkeletonThickness) },
            { "bone range", Text(m.m_SkeletonRange) }, { "spin speed", Text(m.m_Ui.m_SpinSpeed) },
            { "look down angle", Text(m.m_Ui.m_LookDownAngle) }, { "accent", Text(m.m_Ui.m_Accent, 3) },
            { "opacity", Text(m.m_Ui.m_Opacity) }, { "scale", Text(m.m_Ui.m_Scale) }, { "tab", Text(static_cast<int>(m.m_Ui.m_Tab)) },
        };
        for (const auto& [s_Key, s_Value] : g_Ini) s_All["ini " + s_Key] = Text(std::atof(s_Value.c_str()) + (s_Value == "true"));
        return s_All;
    }

    // What is different since the last call: "name value, name value".
    std::string Changes() {
        std::string s_Changes;
        const auto s_Now = Everything();
        for (const auto& [s_Name, s_Value] : s_Now)
            if (const auto s_Old = g_Before.find(s_Name); s_Old == g_Before.end() || s_Old->second != s_Value)
                s_Changes += (s_Changes.empty() ? "" : ", ") + s_Name + " " + s_Value;
        g_Before = s_Now;
        return s_Changes;
    }

    void ExpectChanges(const char* p_What, const std::string& p_Expected) {
        const std::string s_Changes = Changes();
        Expect(s_Changes == p_Expected, "%s: %s", p_What, s_Changes == p_Expected ? (s_Changes.empty() ? "no change" : s_Changes.c_str())
            : ("\"" + s_Changes + "\", expected \"" + p_Expected + "\"").c_str());
    }

    void MenuFrame(int p_Count = 1) {
        for (; p_Count > 0; --p_Count) {
            ImGui::NewFrame();
            g_Mod->OnDrawUI(true);
            ImGui::Render();
            for (ImTextureData* s_Texture : ImGui::GetPlatformIO().Textures) {
                s_Texture->SetTexID(1);
                s_Texture->SetStatus(s_Texture->Status == ImTextureStatus_WantDestroy ? ImTextureStatus_Destroyed : ImTextureStatus_OK);
            }
        }
    }

    ImGuiID Root() { return ImGui::FindWindowByName("###AimAssistWindow")->ID; }

    ImGuiID Page() {
        for (const ImGuiWindow* s_Window : ImGui::GetCurrentContext()->Windows)
            if (s_Window->ParentWindow && s_Window->ParentWindow->ID == Root() && s_Window->WasActive) return s_Window->ID;
        return 0;
    }

    ImGuiID In(const char* p_Scope, const char* p_Label) { return ImHashStr(p_Label, 0, ImHashStr(p_Scope, 0, Page())); }

    // As the keyboard does it. Works on greyed sliders too, which a user can't reach.
    void Use(ImGuiID p_Item, ImGuiActivateFlags p_Flags = 0) {
        ImGui::ActivateItemByID(p_Item);
        ImGui::GetCurrentContext()->NavNextActivateFlags = p_Flags;
        ImGui::GetCurrentContext()->NavInputSource = ImGuiInputSource_Keyboard;
        MenuFrame(3);
    }

    void Press(ImGuiKey p_Key) {
        for (const bool s_Down : { true, false }) {
            ImGui::GetIO().AddKeyEvent(p_Key, s_Down);
            MenuFrame(2);
        }
    }

    void Click(const ImVec2& p_Position) {
        ImGui::GetIO().AddMousePosEvent(p_Position.x, p_Position.y);
        MenuFrame(2);
        for (const bool s_Down : { true, false }) {
            ImGui::GetIO().AddMouseButtonEvent(0, s_Down);
            MenuFrame(2);
        }
    }

    void Tab(const char* p_Label, const std::string& p_Expected) {
        Use(ImHashStr(p_Label, 0, Root()));
        MenuFrame(5);
        ExpectChanges(p_Label, p_Expected);
    }

    void Button(const char* p_Label, const std::string& p_Expected) {
        Use(ImHashStr(p_Label, 0, Page()));
        ExpectChanges(p_Label, p_Expected);
    }

    void Toggle(const char* p_Label, const std::string& p_First, const std::string& p_Second) {
        Button(p_Label, p_First);
        Button(p_Label, p_Second);
    }

    // Types a value into the slider.
    void Slider(const char* p_Label, const char* p_Value, const std::string& p_Expected) {
        Use(In(p_Label, "##value"), ImGuiActivateFlags_PreferInput);
        ImGui::GetIO().AddInputCharactersUTF8(p_Value);
        MenuFrame(2);
        Press(ImGuiKey_Enter);
        ExpectChanges(p_Label, p_Expected);
    }

    // ImGui doesn't let go of a greyed text box by itself, so this one is saved in two steps.
    void GreyedSlider(const char* p_Label, const char* p_Value, const std::string& p_Expected, const std::string& p_Saved) {
        Slider(p_Label, p_Value, p_Expected);
        ImGui::ClearActiveID();
        MenuFrame(2);
        ExpectChanges("and let go", p_Saved);
    }

    // One click into the picker. Which colour that gives is ImGui's business, so only the names are compared.
    void Colour(const char* p_Label, const std::string& p_Names) {
        Use(In(p_Label, "##ColorButton"));
        MenuFrame(5);
        const auto& s_Popups = ImGui::GetCurrentContext()->OpenPopupStack;
        if (s_Popups.Size != 1 || !s_Popups[0].Window) return Expect(false, "%s: no picker", p_Label);
        const ImRect s_Picker = s_Popups[0].Window->Rect();
        Click(ImVec2(s_Picker.Min.x + s_Picker.GetWidth() * 0.3f, s_Picker.Min.y + s_Picker.GetHeight() * 0.35f));
        Press(ImGuiKey_Escape);
        MenuFrame(5);
        std::string s_Names, s_Changes = Changes() + ", ";
        for (size_t s_At = 0, s_End; (s_End = s_Changes.find(", ", s_At)) != std::string::npos; s_At = s_End + 2)
            s_Names += (s_Names.empty() ? "" : ", ") + s_Changes.substr(s_At, s_Changes.rfind(' ', s_End - 1) - s_At);
        Expect(s_Names == p_Names && s_Popups.Size == 0, "%s: %s", p_Label, s_Names.c_str());
    }

    // The panic key and the game thread change values while the menu is being drawn. Drawing must not put the old ones back.
    void PanicWhileDrawing() {
        std::atomic<int> s_Round = 0;
        std::thread s_Panic([&] {
            for (int i = 1; i <= 400; ++i) {
                while (s_Round.load() < i) {}
                for (const double s_Until = Now() + i % 100; Now() < s_Until;) {}
                g_Mod->m_AimbotEnabled = false;
                s_Round = -i;
                while (s_Round.load() == -i) {}
            }
        });
        int s_BackOn = 0;
        for (int i = 1; i <= 400; ++i) {
            g_Mod->m_AimbotEnabled = true;
            s_Round = i;
            MenuFrame();
            while (s_Round.load() != -i) {}
            s_BackOn += g_Mod->m_AimbotEnabled;
            s_Round = 0;
        }
        s_Panic.join();
        Expect(s_BackOn == 0, "aimbot switched off while the menu draws, 400 times: %d times back on", s_BackOn);
    }

    void AimbotPage() {
        g_Mod->m_NudgeEnabled = true;
        Changes();
        Toggle("Aimbot", "aimbot 1, nudge 0", "aimbot 0");
        Slider("FOV", "33", "fov 33");
        Slider("Range##aimbot", "120", "range 120");
        Slider("Aim offset up", "0.11", "offset 0.11");
        Toggle("Use head bone", "head bone 0", "head bone 1");
        Slider("Head height", "1.5", "height 1.5");
        Slider("Retarget delay", "0.3", "delay 0.3");
        Toggle("Auto switch target", "auto switch 0", "auto switch 1");
        Slider("Lock speed", "900", "lock speed 900");
        Slider("Strength", "0.22", "strength 0.22");
        Slider("Lead", "0.4", "lead 0.4");
        Toggle("Hard lock", "hard lock 0", "hard lock 1");
        Slider("Recoil", "70", "ini recoil/amount 70, recoil 70");
        Slider("FOV", "9999", "fov 60");
        Slider("FOV", "nan", "");

        g_Mod->m_AimKeyBound = false;
        Button("Aimbot", "");
        g_Mod->m_AimbotEnabled = true;
        Changes();
        Button("Aimbot", "aimbot 0");
        g_Mod->m_AimKeyBound = true;
    }

    void VisualsPage() {
        Button("Tracers", "");
        Button("ESP", "esp 1");
        Toggle("Tracers", "ini esp/tracers 1, tracers 1", "ini esp/tracers 0, tracers 0");
        Slider("Max distance", "90", "distance 90");
        Colour("Box colour", "box colour");
        Button("Skeleton ESP", "skeleton 1");
        Colour("Colour##skeleton", "bone colour");
        Slider("Thickness##skeleton", "3", "thickness 3");
        Slider("Range##skeleton", "55", "bone range 55");
        Button("Chams", "");
        Button("Tracers", "ini esp/tracers 1, tracers 1");
    }

    void MiscPage() {
        // The hooks can't be made here, so neither box can be ticked and their sliders are greyed.
        Button("Spin", "");
        Button("Look down", "");
        GreyedSlider("Spin speed", "500", "spin speed 500", "ini spin/speed 500");
        GreyedSlider("Look-down angle", "25", "look down angle 25", "ini spin/look_down_angle 25");
        Colour("Accent colour", "accent, ini ui/accent_b, ini ui/accent_g, ini ui/accent_r");
        Button("Reset colour", "accent 0.85/0.15/0.15, ini ui/accent_b 0.15, ini ui/accent_g 0.15, ini ui/accent_r 0.85");
        Slider("Window opacity", "0.7", "ini ui/opacity 0.7, opacity 0.7");
        Slider("UI scale", "1.2", "ini ui/scale 1.2, scale 1.2");

        // Held: the value changes at once, the ini waits for the release.
        Use(In("Window opacity", "##value"));
        for (int i = 0; i < 5; ++i) Press(ImGuiKey_RightArrow);
        const std::string s_Held = Changes();
        Expect(ImGui::IsAnyItemActive() && s_Held.starts_with("opacity ") && !s_Held.contains("ini"), "opacity held: %s", s_Held.c_str());
        Press(ImGuiKey_Escape);
        const std::string s_Released = Changes();
        Expect(!ImGui::IsAnyItemActive() && s_Released.starts_with("ini ui/opacity ") && !s_Released.contains(","), "released: %s", s_Released.c_str());

        Button("Reset UI settings", "ini esp/tracers 0, ini ui/opacity 0.95, ini ui/scale 1, opacity 0.95, scale 1, tracers 0");
    }
}

extern "C" __declspec(dllexport) int RunBench(int argc, char** argv) {
    if (argc < 2 || !StartGame(argv[1], "")) return 1;

    ImGui::CreateContext();
    ImGuiIO& s_IO = ImGui::GetIO();
    s_IO.IniFilename = nullptr;
    s_IO.DisplaySize = ImVec2(1920.f, 1080.f);
    s_IO.DeltaTime = 1.f / 60.f;
    s_IO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    s_IO.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    s_IO.FontGlobalScale = 0.6f;
    ImFontConfig s_Config;
    s_Config.SizePixels = 28.f;
    g_Font = s_IO.Fonts->AddFontDefaultVector(&s_Config);
    constexpr auto c_Font = +[](void*) { return g_Font; };
    g_Sdk.Set([](IModSDK* p) { p->GetImGuiRegularFont(); }, c_Font);
    g_Sdk.Set([](IModSDK* p) { p->GetImGuiMediumFont(); }, c_Font);
    g_Sdk.Set([](IModSDK* p) { p->GetImGuiBoldFont(); }, c_Font);
    g_Sdk.Set([](IModSDK* p) { p->GetImGuiBlackFont(); }, c_Font);

    static const ZString s_Empty(std::string_view(""));
    g_Sdk.Set([](IModSDK* p) { p->SetPluginSettingInt(nullptr, s_Empty, s_Empty, 0); },
        +[](void*, void*, const ZString& p_Section, const ZString& p_Name, int64 p_Value) {
            g_Ini[Key(p_Section, p_Name)] = std::to_string(p_Value);
        });
    g_Sdk.Set([](IModSDK* p) { p->SetPluginSettingDouble(nullptr, s_Empty, s_Empty, 0.0); },
        +[](void*, void*, const ZString& p_Section, const ZString& p_Name, double p_Value) {
            g_Ini[Key(p_Section, p_Name)] = std::to_string(p_Value);
        });
    g_Sdk.Set([](IModSDK* p) { p->SetPluginSettingBool(nullptr, s_Empty, s_Empty, false); },
        +[](void*, void*, const ZString& p_Section, const ZString& p_Name, bool p_Value) {
            g_Ini[Key(p_Section, p_Name)] = p_Value ? "true" : "false";
        });

    Changes();
    MenuFrame(30);
    ExpectChanges("opened", "");
    Expect(g_Mod->m_ShowAimbotWindow, "the Aimbot page is open");
    AimbotPage();
    Tab("Visuals", "ini ui/tab 1, tab 1");
    Expect(!g_Mod->m_ShowAimbotWindow, "the Aimbot page is not open");
    VisualsPage();
    Tab("Misc", "ini ui/tab 2, tab 2");
    MiscPage();
    PanicWhileDrawing();
    g_Mod->OnDrawUI(false);
    Expect(!g_Mod->m_UiHasFocus && !g_Mod->m_ShowAimbotWindow, "closed");

    printf("%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
