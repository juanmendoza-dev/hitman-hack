// The menu as the mod uses it: the real AimAssist.dll draws it with the real ImGui, every control is used once, and all the
// mod's values and the whole ini are compared before and after. How the controls look and react is menu_test.cpp's job.
//
//   bench.exe <AimAssist.dll>
//
// Not seen from here: that a value reaches Spin.cpp and Recoil.cpp, whose hooks need the game's code.
#define SCENARIOS_ENTRY RunScenario
#include "scenarios.cpp"

#include "menu_driver.h"

#include <thread>

namespace {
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
            { "esp", Text(m.m_EspEnabled) }, { "tracers", Text(m.m_Ui.m_Tracers) },
            { "active track", Text(static_cast<int>(m.m_Ui.m_ActiveTrack)) }, { "distance", Text(m.m_EspMaxDistance) },
            { "box colour", Text(m.m_EspColor, 4) }, { "skeleton", Text(m.m_SkeletonEnabled) },
            { "bone colour", Text(m.m_SkeletonColor, 4) }, { "thickness", Text(m.m_SkeletonThickness) },
            { "bone range", Text(m.m_SkeletonRange) }, { "spin speed", Text(m.m_Ui.m_SpinSpeed) },
            { "look down angle", Text(m.m_Ui.m_LookDownAngle) }, { "accent", Text(m.m_Ui.m_Accent, 3) },
            { "opacity", Text(m.m_Ui.m_Opacity) }, { "scale", Text(m.m_Ui.m_Scale) }, { "tab", Text(static_cast<int>(m.m_Ui.m_Tab)) },
            { "chams", Text(m.m_Chams.m_IsWanted) }, { "seen", Text(m.m_Chams.m_Colors.m_Seen.data(), 4) },
            { "hidden", Text(m.m_Chams.m_Colors.m_Hidden.data(), 4) }, { "chams range", Text(m.m_Chams.m_Range) },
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

    void Tab(const char* p_Label, const std::string& p_Expected) {
        Use(ImHashStr(p_Label, 0, Root()));
        MenuFrame(5);
        ExpectChanges(p_Label, p_Expected);
    }

    void Button(const char* p_Label, const std::string& p_Expected) {
        Use(ImHashStr(p_Label, 0, Page()));
        ExpectChanges(p_Label, p_Expected);
    }

    void Pick(const char* p_Label, const char* p_Option, const std::string& p_Expected) {
        Use(In(p_Label, p_Option));
        ExpectChanges((std::string(p_Label) + ", " + p_Option).c_str(), p_Expected);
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
        const ImVec2 s_Shade = OpenPicker(p_Label);
        if (s_Shade.x == 0.f) return Expect(false, "%s: no picker", p_Label);
        Click(s_Shade);
        ClosePicker();
        std::string s_Names, s_Changes = Changes() + ", ";
        for (size_t s_At = 0, s_End; (s_End = s_Changes.find(", ", s_At)) != std::string::npos; s_At = s_End + 2)
            s_Names += (s_Names.empty() ? "" : ", ") + s_Changes.substr(s_At, s_Changes.rfind(' ', s_End - 1) - s_At);
        Expect(s_Names == p_Names && ImGui::GetCurrentContext()->OpenPopupStack.Size == 0, "%s: %s", p_Label, s_Names.c_str());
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

    // Dragged in the picker: every step counts at once, the ini waits for the release.
    void HeldColour() {
        ImVec2 s_Mouse = OpenPicker("Colour seen");
        ImGui::GetIO().AddMousePosEvent(s_Mouse.x, s_Mouse.y);
        MenuFrame(2);
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        MenuFrame(2);
        Changes();
        bool s_IsEveryStep = true;
        for (int i = 0; i < 5; ++i) {
            ImGui::GetIO().AddMousePosEvent(s_Mouse.x += 5.f, s_Mouse.y);
            MenuFrame(2);
            const std::string s_Step = Changes();
            s_IsEveryStep = s_IsEveryStep && s_Step.starts_with("seen ") && !s_Step.contains("ini");
        }
        Expect(s_IsEveryStep, "colour dragged: the chams get every step, the ini none");
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        MenuFrame(2);
        const std::string s_Released = Changes();
        Expect(s_Released.starts_with("ini chams/seen_") && !s_Released.contains("hidden") && !s_Released.contains(" seen "), "released: %s", s_Released.c_str());
        ClosePicker();
        ExpectChanges("closed", "");
    }

    // Moved with the keyboard: every step counts at once, the ini waits for the release.
    void HeldRange() {
        Use(In("Range##chams", "##value"));
        bool s_IsEveryStep = true;
        for (int i = 0; i < 5; ++i) {
            Press(ImGuiKey_LeftArrow);
            const std::string s_Step = Changes();
            s_IsEveryStep = s_IsEveryStep && s_Step.starts_with("chams range ") && !s_Step.contains(",");
        }
        Expect(s_IsEveryStep, "chams range held: the chams get every step, the ini none");
        Press(ImGuiKey_Escape);
        const std::string s_Released = Changes();
        Expect(s_Released.starts_with("ini chams/range ") && !s_Released.contains(","), "released: %s", s_Released.c_str());
    }

    // Nothing but the start may be needed for a saved range to work.
    void LoadRange(const char* p_Ini, float p_Expected) {
        g_Ini.erase("chams/range");
        if (p_Ini) g_Ini["chams/range"] = p_Ini;
        const auto s_Ini = g_Ini;
        g_Mod->Init();
        const float s_Range = g_Mod->m_Chams.m_Range;
        MenuFrame(3);
        Expect(s_Range == p_Expected && g_Mod->m_Chams.m_Range == p_Expected && g_Ini == s_Ini, "chams range saved as %s: %g m", p_Ini ? p_Ini : "nothing", s_Range);
    }

    // Loads an ini that somebody has written by hand.
    void LoadColours(const char* p_What, const std::array<const char*, 8>& p_Ini, const std::string& p_Seen, const std::string& p_Hidden) {
        constexpr const char* c_Names[] { "seen_r", "seen_g", "seen_b", "seen_a", "hidden_r", "hidden_g", "hidden_b", "hidden_a" };
        for (int i = 0; i < 8; ++i) {
            if (p_Ini[i]) g_Ini[std::string("chams/") + c_Names[i]] = p_Ini[i];
            else g_Ini.erase(std::string("chams/") + c_Names[i]);
        }
        const auto s_Ini = g_Ini;
        g_Mod->Init(); // reads them
        const std::string s_Seen = Text(g_Mod->m_Chams.m_Colors.m_Seen.data(), 4), s_Hidden = Text(g_Mod->m_Chams.m_Colors.m_Hidden.data(), 4);
        MenuFrame(3);
        Expect(s_Seen == p_Seen && s_Hidden == p_Hidden && g_Ini == s_Ini, "%s: seen %s, hidden %s", p_What, s_Seen.c_str(), s_Hidden.c_str());
    }

    // Nothing but the start may be needed for a saved picker to work.
    void LoadActiveTrack(const char* p_Ini, ActiveTrack p_Expected) {
        g_Ini["esp/active_track"] = p_Ini;
        g_Ini["esp/tracers"] = "true";
        g_Mod->Init();
        g_Mod->m_Ui.m_Tracers = true;
        Draw();
        Expect(g_Mod->m_Ui.m_ActiveTrack == p_Expected && g_Mod->m_ActiveTrack.load() == p_Expected && g_Ini["esp/active_track"] == p_Ini,
            "active track saved as %s: %d", p_Ini, static_cast<int>(g_Mod->m_ActiveTrack.load()));
    }

    const char* OrNone(const char* p_Text) { return p_Text ? p_Text : "no problem"; }

    void VisualsPage() {
        Button("Tracers", "");
        Button("ESP", "esp 1");
        Toggle("Tracers", "ini esp/tracers 1, tracers 1", "ini esp/tracers 0, tracers 0");
        Pick("Active track", "Everyone", "");
        Slider("Max distance", "90", "distance 90");
        Colour("Box colour", "box colour");
        Button("Skeleton ESP", "skeleton 1");
        Colour("Colour##skeleton", "bone colour");
        Slider("Thickness##skeleton", "3", "thickness 3");
        Slider("Range##skeleton", "55", "bone range 55");
        // The game's code isn't here, so chams can't be used and the switch is greyed.
        Expect(g_Mod->m_Chams.m_Problem.load() != nullptr, "chams can't be used: %s", OrNone(g_Mod->m_Chams.m_Problem));
        Button("Chams", "");
        g_Mod->m_Chams.m_Problem = nullptr; // as in the game, where what is wanted is up to the next update
        Button("Chams", "chams 1");
        Colour("Colour seen", "ini chams/seen_b, ini chams/seen_g, ini chams/seen_r, seen");
        Colour("Colour hidden", "hidden, ini chams/hidden_b, ini chams/hidden_g, ini chams/hidden_r");
        HeldColour();
        Slider("Range##chams", "20", "chams range 20, ini chams/range 20");
        Slider("Range##chams", "1", "chams range 5, ini chams/range 5");
        Slider("Range##chams", "999", "chams range 100, ini chams/range 100");
        Slider("Range##chams", "nan", "");
        HeldRange();
        Slider("Range##chams", "35", "chams range 35, ini chams/range 35");
        Button("Chams", "chams 0");
        Button("Tracers", "ini esp/tracers 1, tracers 1");
        Pick("Active track", "Aimed", "active track 1, ini esp/active_track 1");
        Pick("Active track", "Off", "active track 0, ini esp/active_track 0");
        Pick("Active track", "Everyone", "active track 2, ini esp/active_track 2");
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

        Button("Reset UI settings", "active track 0, chams range 100, ini chams/range 100, ini esp/active_track 0, ini esp/tracers 0, ini ui/opacity 0.95, ini ui/scale 1, opacity 0.95, scale 1, tracers 0");
    }
}

extern "C" __declspec(dllexport) int RunBench(int argc, char** argv) {
    if (argc < 2 || !StartGame(argv[1], "")) return 1;

    SetUpMenu();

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

    // Like the SDK: text that is no number gives the default.
    g_Sdk.Set([](IModSDK* p) { p->GetPluginSettingDouble(nullptr, s_Empty, s_Empty, 0.0); },
        +[](void*, void*, const ZString& p_Section, const ZString& p_Name, double p_Default) {
            const auto s_Entry = g_Ini.find(Key(p_Section, p_Name));
            if (s_Entry == g_Ini.end()) return p_Default;
            try { return std::stod(s_Entry->second); }
            catch (const std::exception&) { return p_Default; }
        });

    g_Sdk.Set([](IModSDK* p) { p->GetPluginSettingInt(nullptr, s_Empty, s_Empty, 0); },
        +[](void*, void*, const ZString& p_Section, const ZString& p_Name, int64 p_Default) -> int64 {
            const auto s_Entry = g_Ini.find(Key(p_Section, p_Name));
            if (s_Entry == g_Ini.end()) return p_Default;
            try { return std::stoll(s_Entry->second); }
            catch (const std::exception&) { return p_Default; }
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
    LoadColours("colours never saved", {}, "0/1/0/1", "1/0/0/1");
    LoadColours("saved", { "0.25", "0.5", "0.75", "0.4", "0", "0", "1", "0" }, "0.25/0.5/0.75/0.4", "0/0/1/0");
    LoadColours("not numbers", { "nan", "nan", "inf", "-inf", "red", "", "nan", "inf" }, "0/1/0/1", "1/0/0/1");
    LoadColours("out of range", { "-1", "7", "1e30", "-0.1", "0.5", "1.01", "255", "2" }, "0/1/1/0", "0.5/1/1/1");
    LoadRange(nullptr, 100.f);
    LoadRange("20", 20.f);
    LoadRange("62.5", 62.5f);
    for (const char* s_Bad : { "nan", "inf", "-inf", "1e300", "red", "" }) LoadRange(s_Bad, 100.f);
    for (const char* s_Bad : { "4.9", "0", "-20" }) LoadRange(s_Bad, 5.f);
    for (const char* s_Bad : { "100.1", "1e30" }) LoadRange(s_Bad, 100.f);
    LoadActiveTrack("1", ActiveTrack::Aimed);
    LoadActiveTrack("2", ActiveTrack::Everyone);
    for (const char* s_Bad : { "0", "3", "-1", "258", "4294967298", "red" }) LoadActiveTrack(s_Bad, ActiveTrack::Off);
    g_Mod->OnDrawUI(false);
    Expect(!g_Mod->m_UiHasFocus && !g_Mod->m_ShowAimbotWindow, "closed");

    printf("%s (%d failed)\n", g_Failed ? "FAILED" : "ALL PASSED", g_Failed);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_Failed != 0);
    return 0;
}
