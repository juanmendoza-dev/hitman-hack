// Desktop preview of the mod's menu (docs/specs/menu-redesign.md). Compiles the mod's own Menu.cpp and MenuWidgets.cpp
// against the SDK's ImGui build and fonts, with fake game data.
//   menu_preview.exe [background image]                    the window
//   menu_preview.exe --shots <folder> [names starting with] [background image]   a PNG of every tab and state
//   menu_preview.exe --test [one part, see menu_test.cpp] [4 for that layout]   scripted clicks and drags, no window
#include <Windows.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
#include <imgui_internal.h>

#include "fake_game.h"
#include "gpu.h"
#include "sdk_setup.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

int RunMenuTests(std::string_view p_Only, int p_Layout);

namespace {
    constexpr const char* c_MenuWindow = "HITMAN HACKS###AimAssistWindow";

    struct Background {
        ImTextureID m_Texture = 0;
        float m_Width = 0.f;
        float m_Height = 0.f;
    };

    Background LoadBackground(Gpu& p_Gpu, const std::wstring& p_Path) {
        const Image s_Image = p_Path.empty() ? Image {} : LoadImageFile(p_Path);

        if (s_Image.m_Rgba.empty()) {
            return {};
        }

        return { p_Gpu.CreateTexture(s_Image), static_cast<float>(s_Image.m_Width), static_cast<float>(s_Image.m_Height) };
    }

    // The picture, cropped to fill the screen. Without one, a rough room with bright and dark parts to judge opacity on.
    void DrawBackground(const Background& p_Background, bool p_Show, bool p_Bright = false) {
        const ImGuiViewport* s_Viewport = ImGui::GetMainViewport();
        ImDrawList* s_List = ImGui::GetBackgroundDrawList();
        const ImVec2 s_Pos = s_Viewport->Pos;
        const ImVec2 s_Size = s_Viewport->Size;
        const auto s_At = [&](float p_X, float p_Y) { return ImVec2(s_Pos.x + s_Size.x * p_X, s_Pos.y + s_Size.y * p_Y); };

        if (!p_Show) {
            s_List->AddRectFilled(s_At(0.f, 0.f), s_At(1.f, 1.f), IM_COL32(20, 20, 20, 255));
            return;
        }

        if (p_Bright) {
            // Snow in the sun: the worst case for white text.
            s_List->AddRectFilledMultiColor(
                s_At(0.f, 0.f), s_At(1.f, 1.f), IM_COL32(214, 232, 250, 255), IM_COL32(255, 255, 255, 255),
                IM_COL32(255, 255, 255, 255), IM_COL32(236, 240, 246, 255)
            );
            return;
        }

        if (p_Background.m_Texture) {
            const float s_Fit = std::max(s_Size.x / p_Background.m_Width, s_Size.y / p_Background.m_Height);
            const float s_U = s_Size.x / (p_Background.m_Width * s_Fit) * 0.5f;
            const float s_V = s_Size.y / (p_Background.m_Height * s_Fit) * 0.5f;
            s_List->AddImage(
                p_Background.m_Texture, s_At(0.f, 0.f), s_At(1.f, 1.f), ImVec2(0.5f - s_U, 0.5f - s_V),
                ImVec2(0.5f + s_U, 0.5f + s_V)
            );
            return;
        }

        constexpr ImU32 c_WallTop = IM_COL32(120, 104, 88, 255);
        constexpr ImU32 c_WallBottom = IM_COL32(66, 58, 54, 255);
        constexpr ImU32 c_FloorTop = IM_COL32(74, 62, 50, 255);
        constexpr ImU32 c_FloorBottom = IM_COL32(150, 126, 96, 255);
        s_List->AddRectFilledMultiColor(s_At(0.f, 0.f), s_At(1.f, 0.6f), c_WallTop, c_WallTop, c_WallBottom, c_WallBottom);
        s_List->AddRectFilledMultiColor(s_At(0.f, 0.6f), s_At(1.f, 1.f), c_FloorTop, c_FloorTop, c_FloorBottom, c_FloorBottom);

        for (int i = 0; i < 6; ++i) {
            const float s_X = 0.06f + 0.16f * static_cast<float>(i);
            s_List->AddRectFilled(s_At(s_X, 0.1f), s_At(s_X + 0.07f, 0.45f), IM_COL32(222, 228, 232, 255));
            s_List->AddRectFilled(s_At(s_X + 0.09f, 0.36f), s_At(s_X + 0.115f, 0.72f), IM_COL32(28, 30, 36, 255), 20.f);
        }
    }

    void DrawMenu(FakeGame& p_Game, Menu::State& p_State) {
        p_Game.Update();
        Menu::Draw(p_Game.m_Model, p_State);
        p_Game.Apply();
    }

    int MenuVertices() {
        const ImGuiWindow* s_Menu = ImGui::FindWindowByName(c_MenuWindow);
        int s_Count = 0;

        for (const ImGuiWindow* s_Window : ImGui::GetCurrentContext()->Windows) {
            if (s_Menu && s_Window->WasActive && s_Window->RootWindow == s_Menu) {
                s_Count += s_Window->DrawList->VtxBuffer.Size;
            }
        }

        return s_Count;
    }

    // ---- PNGs ----

    struct Shot {
        const char* m_Name;
        UINT m_Width;
        UINT m_Height;
        std::function<void(FakeGame&)> m_Setup;
        int m_Frames = 60; // at 60 per second; enough for every animation to finish
        ImVec2 m_Mouse {}; // in the menu window, in font sizes; {} = away from it
        bool m_Click = false;
        ImGuiKey m_Modifier = ImGuiKey_None; // held during the click
        int m_TabPresses = 0; // moves the keyboard focus this many controls on
        Menu::Layout m_Layout = Menu::Layout::Columns;
        int m_Section = 0;
        bool m_Bright = false;
    };

    void TurnEverythingOn(FakeGame& p_Game) {
        Menu::Model& m = p_Game.m_Model;
        m.m_Aimbot = m.m_Esp = m.m_Tracers = m.m_Skeleton = m.m_Spin = m.m_LookDown = true;
    }

    std::vector<Shot> MakeShots() {
        using Menu::Tab;
        const auto s_Tab = [](Tab p_Tab, bool p_On) {
            return [=](FakeGame& p_Game) {
                p_Game.m_Model.m_Tab = p_Tab;

                if (p_On) {
                    TurnEverythingOn(p_Game);
                }
            };
        };
        const auto s_Problems = [](Tab p_Tab) {
            return [=](FakeGame& p_Game) {
                TurnEverythingOn(p_Game);
                p_Game.m_Model.m_Tab = p_Tab;
                p_Game.m_Problem = 1;
                p_Game.m_Spin = 2;
                p_Game.m_RecoilSliderBroken = p_Game.m_RecoilModesBroken = true;
            };
        };
        const auto s_Scale = [](Tab p_Tab, float p_Scale) {
            return [=](FakeGame& p_Game) {
                TurnEverythingOn(p_Game);
                p_Game.m_Model.m_Tab = p_Tab;
                p_Game.m_Model.m_Scale.m_Value = p_Scale;
            };
        };
        const auto s_Accent = [](float p_R, float p_G, float p_B, float p_Opacity) {
            return [=](FakeGame& p_Game) {
                TurnEverythingOn(p_Game);
                p_Game.m_Model.m_Accent[0] = p_R;
                p_Game.m_Model.m_Accent[1] = p_G;
                p_Game.m_Model.m_Accent[2] = p_B;
                p_Game.m_Model.m_Opacity.m_Value = p_Opacity;
            };
        };

        const auto s_Draft = [](const char* p_Name, Menu::Layout p_Layout, Tab p_Tab, int p_Section = 0, bool p_Bright = false) {
            Shot s_Shot { p_Name, 1920, 1080, [=](FakeGame& p_Game) {
                Menu::Model& m = p_Game.m_Model;
                m.m_Tab = p_Tab;
                m.m_Aimbot = true;
                m.m_Opacity.m_Value = 0.86f;

                if (p_Tab != Tab::Aimbot || p_Layout == Menu::Layout::Gears) {
                    m.m_Esp = m.m_Skeleton = m.m_Chams = m.m_Tracers = true;
                    m.m_BoxColour[1] = m.m_BoxColour[2] = 0.25f;
                }
            } };
            s_Shot.m_Layout = p_Layout;
            s_Shot.m_Section = p_Section;
            s_Shot.m_Bright = p_Bright;
            return s_Shot;
        };
        const auto s_Body = [&](const char* p_Name, Tab p_Tab, bool p_Visuals, bool p_Bright = false) {
            Shot s_Shot = s_Draft(p_Name, Menu::Layout::Body, p_Tab, 0, p_Bright);
            s_Shot.m_Setup = [=](FakeGame& p_Game) {
                Menu::Model& m = p_Game.m_Model;
                m.m_Tab = p_Tab;
                m.m_Aimbot = true;
                m.m_Esp = m.m_Skeleton = m.m_Chams = m.m_Tracers = p_Visuals;
            };
            return s_Shot;
        };
        Shot s_AllBroken = s_Body("draft-4-problems", Tab::Aimbot, true);
        s_AllBroken.m_Setup = [](FakeGame& p_Game) {
            Menu::Model& m = p_Game.m_Model;
            m.m_Tab = Tab::Aimbot;
            m.m_Aimbot = m.m_Esp = m.m_Skeleton = m.m_Spin = m.m_LookDown = true;
            p_Game.m_Problem = 1;
            p_Game.m_Spin = 2;
            p_Game.m_RecoilSliderBroken = p_Game.m_RecoilModesBroken = true;
        };
        Shot s_Gear = s_Draft("draft-2-gear", Menu::Layout::Gears, Tab::Aimbot);
        s_Gear.m_Mouse = ImVec2(24.6f, 13.f);
        s_Gear.m_Click = true;

        return {
            s_Draft("draft-1-aimbot", Menu::Layout::Columns, Tab::Aimbot),
            s_Draft("draft-1-visuals", Menu::Layout::Columns, Tab::Esp),
            s_Draft("draft-1-misc", Menu::Layout::Columns, Tab::Misc),
            s_Draft("draft-1-bright", Menu::Layout::Columns, Tab::Esp, 0, true),
            s_Draft("draft-2-main", Menu::Layout::Gears, Tab::Aimbot),
            s_Gear,
            s_Draft("draft-2-menu", Menu::Layout::Gears, Tab::Misc),
            s_Draft("draft-3-targeting", Menu::Layout::Pills, Tab::Aimbot),
            s_Draft("draft-3-chams", Menu::Layout::Pills, Tab::Esp, 2),
            s_Draft("draft-3-boxes", Menu::Layout::Pills, Tab::Esp, 0),
            s_Body("draft-4-main", Tab::Aimbot, true),
            s_Body("draft-4-calm", Tab::Aimbot, false),
            s_Body("draft-4-menu", Tab::Misc, true),
            s_Body("draft-4-bright", Tab::Aimbot, true, true),
            s_AllBroken,
            { "aimbot", 2560, 1080, s_Tab(Tab::Aimbot, true) },
            { "esp", 2560, 1080, s_Tab(Tab::Esp, true) },
            { "misc", 2560, 1080, s_Tab(Tab::Misc, true) },
            { "aimbot-off", 2560, 1080, s_Tab(Tab::Aimbot, false) },
            { "esp-off", 2560, 1080, s_Tab(Tab::Esp, false) },
            { "misc-off", 2560, 1080, s_Tab(Tab::Misc, false) },
            { "aimbot-problems", 2560, 1080, s_Problems(Tab::Aimbot) },
            { "misc-problems", 2560, 1080, s_Problems(Tab::Misc) },
            { "aimbot-key-failed", 2560, 1080, [](FakeGame& p_Game) { p_Game.m_AimKeyBound = false; } },
            { "misc-wrong-build", 2560, 1080, [](FakeGame& p_Game) {
                p_Game.m_Model.m_Tab = Tab::Misc;
                p_Game.m_Spin = 4;
            } },
            { "aimbot-720p", 1280, 720, s_Tab(Tab::Aimbot, true) },
            { "aimbot-1440p", 2560, 1440, s_Tab(Tab::Aimbot, true) },
            { "aimbot-scale-075", 2560, 1080, s_Scale(Tab::Aimbot, 0.75f) },
            { "aimbot-scale-150", 2560, 1080, s_Scale(Tab::Aimbot, 1.5f) },
            { "aimbot-white-accent", 2560, 1080, s_Accent(1.f, 1.f, 1.f, 0.95f) },
            { "aimbot-black-accent", 2560, 1080, s_Accent(0.f, 0.f, 0.f, 0.95f) },
            { "aimbot-blue-opacity-50", 2560, 1080, s_Accent(0.2f, 0.45f, 1.f, 0.5f) },
            { "aimbot-opening", 2560, 1080, s_Tab(Tab::Aimbot, true), 6 },
            { "aimbot-tooltip", 2560, 1080, s_Tab(Tab::Aimbot, true), 120, ImVec2(32.f, 7.9f) },
            { "aimbot-typing", 2560, 1080, s_Tab(Tab::Aimbot, true), 60, ImVec2(32.f, 7.9f), true, ImGuiMod_Ctrl },
            { "misc-picker", 2560, 1080, s_Tab(Tab::Misc, true), 60, ImVec2(26.4f, 9.9f), true },
            { "aimbot-focus-tab", 2560, 1080, s_Tab(Tab::Aimbot, true), 60, {}, false, ImGuiKey_None, 1 },
            { "aimbot-focus-switch", 2560, 1080, s_Tab(Tab::Aimbot, true), 60, {}, false, ImGuiKey_None, 4 },
            { "aimbot-focus-slider", 2560, 1080, s_Tab(Tab::Aimbot, true), 60, {}, false, ImGuiKey_None, 5 },
        };
    }

    int SaveShots(const std::filesystem::path& p_Folder, const std::string& p_Only, const std::wstring& p_Background) {
        std::filesystem::create_directories(p_Folder);

        for (const Shot& s_Shot : MakeShots()) {
            if (!std::string_view(s_Shot.m_Name).starts_with(p_Only)) {
                continue;
            }

            ImGui::CreateContext();
            ImGuiIO& s_IO = ImGui::GetIO();
            s_IO.IniFilename = nullptr;
            s_IO.DisplaySize = ImVec2(static_cast<float>(s_Shot.m_Width), static_cast<float>(s_Shot.m_Height));
            s_IO.DeltaTime = 1.f / 60.f;

            FakeGame s_Game;
            Menu::State s_State;
            s_State.m_Layout = s_Shot.m_Layout;
            s_State.m_Section = s_Shot.m_Section;
            s_Game.m_Model.m_Fonts = SetupSdkFonts();
            SetupSdkStyle();
            s_Shot.m_Setup(s_Game);

            Gpu s_Gpu;

            if (!s_Gpu.Init(nullptr, s_Shot.m_Width, s_Shot.m_Height)) {
                fprintf(stderr, "no Direct3D 12 device\n");
                return 1;
            }

            const Background s_Background = LoadBackground(s_Gpu, p_Background);

            for (int i = 0; i < s_Shot.m_Frames; ++i) {
                if (s_Shot.m_Mouse.x > 0.f && i == 20) {
                    const ImVec2 s_Menu = ImGui::FindWindowByName(c_MenuWindow)->Pos;
                    const float s_Em = std::round(28.f * s_IO.DisplaySize.y / 1800.f);
                    s_IO.AddMousePosEvent(s_Menu.x + s_Shot.m_Mouse.x * s_Em, s_Menu.y + s_Shot.m_Mouse.y * s_Em);
                }

                if (s_Shot.m_Click && (i == 24 || i == 26)) {
                    if (s_Shot.m_Modifier != ImGuiKey_None) {
                        s_IO.AddKeyEvent(s_Shot.m_Modifier, i == 24);
                    }

                    s_IO.AddMouseButtonEvent(ImGuiMouseButton_Left, i == 24);
                }

                if (s_Shot.m_TabPresses > 0 && i >= 20 && i < 20 + s_Shot.m_TabPresses * 4 && i % 2 == 0) {
                    s_IO.AddKeyEvent(ImGuiKey_Tab, i % 4 == 0);
                }

                ImGui_ImplDX12_NewFrame();
                SetSdkFontScale(s_IO.DisplaySize.y);
                ImGui::NewFrame();
                DrawBackground(s_Background, true, s_Shot.m_Bright);
                DrawMenu(s_Game, s_State);
                ImGui::Render();
                s_Gpu.Render(ImGui::GetDrawData());
            }

            // The menu with a margin around it.
            const Image s_Full = s_Gpu.ReadBack();
            const ImGuiWindow* s_Menu = ImGui::FindWindowByName(c_MenuWindow);
            constexpr int c_Margin = 30;
            const int s_Left = std::max(static_cast<int>(s_Menu->Pos.x) - c_Margin, 0);
            const int s_Top = std::max(static_cast<int>(s_Menu->Pos.y) - c_Margin, 0);
            const int s_Right = std::min(static_cast<int>(s_Menu->Pos.x + s_Menu->Size.x) + c_Margin, static_cast<int>(s_Shot.m_Width));
            const int s_Bottom = std::min(static_cast<int>(s_Menu->Pos.y + s_Menu->Size.y) + c_Margin, static_cast<int>(s_Shot.m_Height));
            Image s_Crop { static_cast<UINT>(s_Right - s_Left), static_cast<UINT>(s_Bottom - s_Top) };
            s_Crop.m_Rgba.resize(static_cast<size_t>(s_Crop.m_Width) * s_Crop.m_Height * 4);

            for (UINT y = 0; y < s_Crop.m_Height; ++y) {
                memcpy(
                    &s_Crop.m_Rgba[static_cast<size_t>(y) * s_Crop.m_Width * 4],
                    &s_Full.m_Rgba[(static_cast<size_t>(y + s_Top) * s_Full.m_Width + s_Left) * 4], s_Crop.m_Width * 4
                );
            }

            const std::filesystem::path s_Path = p_Folder / (std::string(s_Shot.m_Name) + ".png");
            printf("%s%s\n", s_Path.string().c_str(), SavePng(s_Path.wstring(), s_Crop) ? "" : ": NOT SAVED");
            s_Gpu.Shutdown();
            ImGui::DestroyContext();
        }

        return 0;
    }

    // ---- The window ----

    Gpu g_Gpu;
    bool g_Ready = false;
    bool g_MenuOpen = true;

    LRESULT CALLBACK WindowProc(HWND p_Hwnd, UINT p_Message, WPARAM p_Wparam, LPARAM p_Lparam) {
        // As in the game: Insert opens and closes the menu.
        if (p_Message == WM_KEYDOWN && p_Wparam == VK_INSERT && !(p_Lparam & (1 << 30))) {
            g_MenuOpen = !g_MenuOpen;
            return 0;
        }

        if (g_Ready && ImGui_ImplWin32_WndProcHandler(p_Hwnd, p_Message, p_Wparam, p_Lparam)) {
            return 1;
        }

        if (p_Message == WM_SIZE && g_Ready && p_Wparam != SIZE_MINIMIZED) {
            g_Gpu.Resize(LOWORD(p_Lparam), HIWORD(p_Lparam));
        }

        if (p_Message == WM_DESTROY) {
            PostQuitMessage(0);
        }

        return DefWindowProcW(p_Hwnd, p_Message, p_Wparam, p_Lparam);
    }

    struct PreviewSettings {
        bool m_ShowBackground = true;
        bool m_Bright = false;
        float m_Speed = 1.f;
        bool m_Quit = false;
        float m_DrawMicroseconds = 0.f;
        int m_Vertices = 0;
    };

    // Not RenderPlatformWindowsDefault: the SDK's ImGui is patched to take the draw data as an argument.
    void RenderDetachedWindows() {
        ImGuiPlatformIO& s_Platform = ImGui::GetPlatformIO();

        for (ImGuiViewport* s_Viewport : s_Platform.Viewports) {
            if (s_Viewport != ImGui::GetMainViewport() && !(s_Viewport->Flags & ImGuiViewportFlags_IsMinimized)) {
                s_Platform.Renderer_RenderWindow(s_Viewport, s_Viewport->DrawData);
                s_Platform.Renderer_SwapBuffers(s_Viewport, nullptr);
            }
        }
    }

    template<size_t N>
    void StateCombo(const char* p_Label, int& p_Value, const char* const (&p_Items)[N]) {
        ImGui::Combo(p_Label, &p_Value, p_Items, static_cast<int>(N));
    }

    void DrawPreviewPanel(PreviewSettings& p_Settings, FakeGame& p_Game, Menu::State& p_State) {
        const ImVec2 s_Origin = ImGui::GetMainViewport()->Pos;
        ImGui::SetNextWindowPos(ImVec2(s_Origin.x + 20.f, s_Origin.y + 20.f), ImGuiCond_FirstUseEver);
        ImGui::Begin("PREVIEW (not part of the menu)", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PushItemWidth(ImGui::GetFontSize() * 13.f);

        if (ImGui::Button(g_MenuOpen ? "Close menu (Insert)" : "Open menu (Insert)")) {
            g_MenuOpen = !g_MenuOpen;
        }

        ImGui::SameLine();

        if (ImGui::Button("Quit preview")) {
            p_Settings.m_Quit = true;
        }

        int s_Layout = static_cast<int>(p_State.m_Layout);
        StateCombo("Layout", s_Layout, { "1: two columns", "2: one page, gears", "3: compact, pills", "4: the figure in the middle" });
        p_State.m_Layout = static_cast<Menu::Layout>(s_Layout);
        ImGui::Checkbox("Background", &p_Settings.m_ShowBackground);
        ImGui::SameLine();
        ImGui::Checkbox("Bright", &p_Settings.m_Bright);
        ImGui::SliderFloat("Animation speed", &p_Settings.m_Speed, 0.1f, 1.f, "%.1fx");
        ImGui::SeparatorText("What the game reports");
        ImGui::Checkbox("Aim key works", &p_Game.m_AimKeyBound);
        StateCombo("Aimbot problem", p_Game.m_Problem, FakeGame::c_Problems);
        StateCombo("Spin / look down", p_Game.m_Spin, FakeGame::c_Spins);
        ImGui::Checkbox("Recoil slider problem", &p_Game.m_RecoilSliderBroken);
        ImGui::Checkbox("Recoil modes unavailable", &p_Game.m_RecoilModesBroken);
        ImGui::TextDisabled("The aimbot problem shows while Aimbot is on.");
        ImGui::SeparatorText("Cost of the menu");
        ImGui::Text("%.0f us per frame, %d vertices", p_Settings.m_DrawMicroseconds, p_Settings.m_Vertices);
        ImGui::PopItemWidth();
        ImGui::End();
    }

    int RunWindow(const std::wstring& p_Background) {
        const WNDCLASSEXW s_Class {
            sizeof(WNDCLASSEXW), CS_CLASSDC, WindowProc, 0, 0, GetModuleHandleW(nullptr), nullptr,
            LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"MenuPreview"
        };
        RegisterClassExW(&s_Class);
        // Borderless over the main screen, so sizes match the game at the desktop's resolution.
        const int s_Width = GetSystemMetrics(SM_CXSCREEN);
        const int s_Height = GetSystemMetrics(SM_CYSCREEN);
        const HWND s_Hwnd = CreateWindowExW(
            0, s_Class.lpszClassName, L"Menu preview", WS_POPUP, 0, 0, s_Width, s_Height, nullptr, nullptr, s_Class.hInstance,
            nullptr
        );

        ImGui::CreateContext();
        ImGuiIO& s_IO = ImGui::GetIO();
        s_IO.IniFilename = "menu_preview.ini";
        s_IO.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;

        FakeGame s_Game;
        Menu::State s_State;
        PreviewSettings s_Settings;
        s_Game.m_Model.m_Fonts = SetupSdkFonts();
        SetupSdkStyle();
        ImGui_ImplWin32_Init(s_Hwnd);

        if (!g_Gpu.Init(s_Hwnd, static_cast<UINT>(s_Width), static_cast<UINT>(s_Height))) {
            MessageBoxW(nullptr, L"No Direct3D 12 device.", L"Menu preview", MB_ICONERROR);
            return 1;
        }

        g_Ready = true;
        const Background s_Background = LoadBackground(g_Gpu, p_Background);
        ShowWindow(s_Hwnd, SW_SHOW);

        using Clock = std::chrono::steady_clock;
        Clock::time_point s_Refresh {};
        float s_Total = 0.f;
        int s_Frames = 0;

        while (!s_Settings.m_Quit) {
            for (MSG s_Message; PeekMessageW(&s_Message, nullptr, 0, 0, PM_REMOVE);) {
                TranslateMessage(&s_Message);
                DispatchMessageW(&s_Message);
                s_Settings.m_Quit |= s_Message.message == WM_QUIT;
            }

            ImGui_ImplDX12_NewFrame();
            ImGui_ImplWin32_NewFrame();
            SetSdkFontScale(s_IO.DisplaySize.y);
            s_IO.DeltaTime *= s_Settings.m_Speed;
            ImGui::NewFrame();
            DrawBackground(s_Background, s_Settings.m_ShowBackground, s_Settings.m_Bright);

            if (g_MenuOpen) {
                const auto s_Start = Clock::now();
                DrawMenu(s_Game, s_State);
                s_Total += std::chrono::duration<float, std::micro>(Clock::now() - s_Start).count();
                ++s_Frames;
            }

            DrawPreviewPanel(s_Settings, s_Game, s_State);
            ImGui::Render();
            g_Gpu.Render(ImGui::GetDrawData());
            ImGui::UpdatePlatformWindows();
            RenderDetachedWindows();

            // As the mod does: the texts are rebuilt a few times a second.
            if (Clock::now() - s_Refresh > std::chrono::milliseconds(250)) {
                s_Refresh = Clock::now();
                snprintf(s_Game.m_Fps, sizeof(s_Game.m_Fps), "%.0f fps", s_IO.Framerate * s_Settings.m_Speed);
                s_Settings.m_DrawMicroseconds = s_Frames ? s_Total / static_cast<float>(s_Frames) : 0.f;
                s_Settings.m_Vertices = g_MenuOpen ? MenuVertices() : 0;
                s_Total = 0.f;
                s_Frames = 0;
            }
        }

        g_Ready = false;
        g_Gpu.Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        DestroyWindow(s_Hwnd);
        return 0;
    }
}

int wmain(int argc, wchar_t** argv) {
    const auto s_Arg = [&](int p_Index) { return p_Index < argc ? std::wstring(argv[p_Index]) : std::wstring(); };

    if (s_Arg(1) == L"--test") {
        const std::wstring s_Layout = s_Arg(3);
        return RunMenuTests(std::filesystem::path(s_Arg(2)).string(), s_Layout == L"4" ? 3 : 0);
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    if (s_Arg(1) == L"--shots") {
        return SaveShots(s_Arg(2), std::filesystem::path(s_Arg(3)).string(), s_Arg(4));
    }

    // The game window is per-pixel too: no blurry scaling by Windows.
    ImGui_ImplWin32_EnableDpiAwareness();
    ShowWindow(GetConsoleWindow(), SW_HIDE);
    return RunWindow(s_Arg(1));
}
