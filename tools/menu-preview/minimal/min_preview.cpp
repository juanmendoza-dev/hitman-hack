// Desktop preview of the minimal menu design (MenuMin.h), next to ../preview.cpp, which shows the one in the game. Same fake
// game, fonts and style.
//   menu_min.exe [background image]                    the window
//   menu_min.exe --shots <folder> [names starting with] [background image]   a PNG of every page and state, dark and light
//   menu_min.exe --test [one part, see min_test.cpp]                    scripted clicks and drags, no window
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

#include "MenuMin.h"
#include "fake_game.h"
#include "gpu.h"
#include "sdk_setup.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

int RunMinTests(std::string_view p_Only);

namespace {
    constexpr const char* c_MenuWindow = "HITMAN HACKS###AimAssistWindowMin";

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

        // A room at dusk.
        constexpr ImU32 c_WallTop = IM_COL32(104, 96, 90, 255);
        constexpr ImU32 c_WallBottom = IM_COL32(70, 64, 62, 255);
        constexpr ImU32 c_FloorTop = IM_COL32(58, 51, 46, 255);
        constexpr ImU32 c_FloorBottom = IM_COL32(112, 96, 78, 255);
        s_List->AddRectFilledMultiColor(s_At(0.f, 0.f), s_At(1.f, 0.66f), c_WallTop, c_WallTop, c_WallBottom, c_WallBottom);
        s_List->AddRectFilledMultiColor(s_At(0.f, 0.66f), s_At(1.f, 1.f), c_FloorTop, c_FloorTop, c_FloorBottom, c_FloorBottom);

        for (int i = 0; i < 3; ++i) {
            const float s_X = 0.08f + 0.32f * static_cast<float>(i);
            constexpr ImU32 c_Sky = IM_COL32(176, 186, 194, 255);
            constexpr ImU32 c_Horizon = IM_COL32(214, 190, 164, 255);
            s_List->AddRectFilledMultiColor(s_At(s_X, 0.12f), s_At(s_X + 0.2f, 0.5f), c_Sky, c_Sky, c_Horizon, c_Horizon);
        }
    }

    void DrawMenu(FakeGame& p_Game, MenuMin::State& p_State) {
        p_Game.Update();
        MenuMin::Draw(p_Game.m_Model, p_State);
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
        ImVec2 m_Mouse {}; // in the menu window, in font sizes; {} = away from it
        bool m_Click = false;
        ImGuiKey m_Modifier = ImGuiKey_None; // held during the click
        int m_TabPresses = 0; // moves the keyboard focus this many controls on
        int m_Frames = 100; // at 60 per second; enough for every animation to finish
        bool m_Bright = false;
        bool m_WholeScreen = false; // not cut to the menu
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
        const auto s_Extremes = [](Tab p_Tab, bool p_Max) {
            return [=](FakeGame& p_Game) {
                TurnEverythingOn(p_Game);
                Menu::Model& m = p_Game.m_Model;
                m.m_Tab = p_Tab;
                const auto s_Set = [&](auto&... p_Values) { ((p_Values.m_Value = p_Max ? p_Values.m_Max : p_Values.m_Min), ...); };
                s_Set(
                    m.m_AimFov, m.m_AimRange, m.m_BoneOffset, m.m_HeadHeight, m.m_LockSpeed, m.m_Strength, m.m_Lead, m.m_RetargetDelay,
                    m.m_Recoil, m.m_EspDistance, m.m_SkeletonThickness, m.m_SkeletonRange, m.m_SpinSpeed, m.m_LookDownAngle
                );
                m.m_BoxColour[3] = p_Max ? 1.f : 0.3f;
            };
        };
        const auto s_On = [&](Tab p_Tab) { return s_Tab(p_Tab, true); };

        std::vector<Shot> s_Shots {
            { "aimbot", 1920, 1080, s_On(Tab::Aimbot) },
            { "aimbot-off", 1920, 1080, s_Tab(Tab::Aimbot, false) },
            { "aimbot-problems", 1920, 1080, s_Problems(Tab::Aimbot) },
            { "aimbot-key-failed", 1920, 1080, [](FakeGame& p_Game) {
                p_Game.m_AimKeyBound = false;
                p_Game.m_Model.m_HeadBone = p_Game.m_Model.m_AutoSwitch = false;
            } },
            { "visuals", 1920, 1080, s_On(Tab::Esp) },
            { "visuals-off", 1920, 1080, s_Tab(Tab::Esp, false) },
            { "misc", 1920, 1080, s_On(Tab::Misc) },
            { "misc-off", 1920, 1080, s_Tab(Tab::Misc, false) },
            { "misc-problems", 1920, 1080, s_Problems(Tab::Misc) },
            { "misc-wrong-build", 1920, 1080, [](FakeGame& p_Game) {
                p_Game.m_Model.m_Tab = Tab::Misc;
                p_Game.m_Spin = 4;
            } },
            { "input-tooltip", 1920, 1080, s_On(Tab::Aimbot), ImVec2(12.f, 10.5f) },
            { "input-keys", 1920, 1080, s_On(Tab::Aimbot), ImVec2(24.f, 2.4f) },
            { "input-typing", 1920, 1080, s_On(Tab::Aimbot), ImVec2(14.f, 10.5f), true, ImGuiMod_Ctrl },
            { "input-picker", 1920, 1080, s_On(Tab::Esp), ImVec2(12.f, 12.5f), true },
            { "input-picker-accent", 1920, 1080, s_On(Tab::Misc), ImVec2(4.f, 15.3f), true },
            { "focus-tab", 1920, 1080, s_On(Tab::Aimbot), {}, false, ImGuiKey_None, 1 },
            { "focus-main", 1920, 1080, s_On(Tab::Aimbot), {}, false, ImGuiKey_None, 5 },
            { "focus-slider", 1920, 1080, s_On(Tab::Aimbot), {}, false, ImGuiKey_None, 6 },
            { "focus-choice", 1920, 1080, s_On(Tab::Aimbot), {}, false, ImGuiKey_None, 18, 160 },
            { "moving-page", 1920, 1080, s_On(Tab::Aimbot), ImVec2(8.5f, 2.4f), true, ImGuiKey_None, 0, 33 },
            { "size-720p-aimbot", 1280, 720, s_Problems(Tab::Aimbot) },
            { "size-720p-visuals", 1280, 720, s_On(Tab::Esp) },
            { "size-720p-misc", 1280, 720, s_On(Tab::Misc) },
            { "size-4k-aimbot", 3840, 2160, s_On(Tab::Aimbot) },
            { "size-4k-visuals", 3840, 2160, s_On(Tab::Esp) },
            { "size-4k-picker", 3840, 2160, s_On(Tab::Esp), ImVec2(12.f, 12.5f), true },
            { "size-4k-misc", 3840, 2160, s_On(Tab::Misc) },
            { "size-scale-075", 1920, 1080, s_Scale(Tab::Aimbot, 0.75f) },
            { "size-scale-150", 1920, 1080, s_Scale(Tab::Aimbot, 1.5f) },
            { "limits-aimbot-min", 1920, 1080, s_Extremes(Tab::Aimbot, false) },
            { "limits-aimbot-max", 1920, 1080, s_Extremes(Tab::Aimbot, true) },
            { "limits-visuals-min", 1920, 1080, s_Extremes(Tab::Esp, false) },
            { "limits-visuals-max", 1920, 1080, s_Extremes(Tab::Esp, true) },
            { "limits-misc-max", 1920, 1080, s_Extremes(Tab::Misc, true) },
            { "accent-white", 1920, 1080, s_Accent(1.f, 1.f, 1.f, 0.95f) },
            { "accent-black", 1920, 1080, s_Accent(0.f, 0.f, 0.f, 0.95f) },
            { "accent-yellow", 1920, 1080, s_Accent(1.f, 0.85f, 0.f, 0.95f) },
            { "accent-blue", 1920, 1080, s_Accent(0.2f, 0.45f, 1.f, 0.95f) },
            { "accent-green", 1920, 1080, s_Accent(0.1f, 0.8f, 0.3f, 0.95f) },
        };

        // The whole screen, as the menu sits in the game, and over a scene as bright as it gets.
        Shot& s_Screen = s_Shots.emplace_back("screen", 1920, 1080, s_On(Tab::Aimbot));
        s_Screen.m_WholeScreen = true;
        Shot& s_Bright = s_Shots.emplace_back("bright-opacity-50", 1920, 1080, s_Accent(0.85f, 0.15f, 0.15f, 0.5f));
        s_Bright.m_Bright = true;
        return s_Shots;
    }

    // The menu and what is open beside it.
    ImRect ShownWindows() {
        ImRect s_All(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);

        for (const ImGuiWindow* s_Window : ImGui::GetCurrentContext()->Windows) {
            if (s_Window->WasActive && !s_Window->Hidden && !s_Window->IsFallbackWindow) {
                s_All.Add(s_Window->Rect());
            }
        }

        return s_All;
    }

    int SaveShots(const std::filesystem::path& p_Folder, const std::string& p_Only, const std::wstring& p_Background) {
        std::filesystem::create_directories(p_Folder);

        const std::vector<Shot> s_Shots = MakeShots();

        for (size_t s_Index = 0; s_Index < s_Shots.size() * 2; ++s_Index) {
            const Shot& s_Shot = s_Shots[s_Index / 2];
            const MenuMin::Look s_Look = s_Index % 2 == 0 ? MenuMin::Look::Dark : MenuMin::Look::Light;

            if (!std::string_view(s_Shot.m_Name).starts_with(p_Only)) {
                continue;
            }

            ImGui::CreateContext();
            ImGuiIO& s_IO = ImGui::GetIO();
            s_IO.IniFilename = nullptr;
            s_IO.DisplaySize = ImVec2(static_cast<float>(s_Shot.m_Width), static_cast<float>(s_Shot.m_Height));
            s_IO.DeltaTime = 1.f / 60.f;

            FakeGame s_Game;
            s_Game.m_Model.m_HasChams = false; // as in the game
            MenuMin::State s_State;
            s_Game.m_Model.m_Fonts = SetupSdkFonts();
            SetupSdkStyle();
            s_Shot.m_Setup(s_Game);
            s_State.m_Look = s_Look;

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
            const ImRect s_Menu = ShownWindows();
            const float s_Margin = s_Shot.m_WholeScreen ? 10000.f : s_IO.DisplaySize.y * 0.045f;
            const int s_Left = static_cast<int>(std::max(s_Menu.Min.x - s_Margin, 0.f));
            const int s_Top = static_cast<int>(std::max(s_Menu.Min.y - s_Margin, 0.f));
            const int s_Right = static_cast<int>(std::min(s_Menu.Max.x + s_Margin, s_IO.DisplaySize.x));
            const int s_Bottom = static_cast<int>(std::min(s_Menu.Max.y + s_Margin, s_IO.DisplaySize.y));
            Image s_Crop { static_cast<UINT>(s_Right - s_Left), static_cast<UINT>(s_Bottom - s_Top) };
            s_Crop.m_Rgba.resize(static_cast<size_t>(s_Crop.m_Width) * s_Crop.m_Height * 4);

            for (UINT y = 0; y < s_Crop.m_Height; ++y) {
                memcpy(
                    &s_Crop.m_Rgba[static_cast<size_t>(y) * s_Crop.m_Width * 4],
                    &s_Full.m_Rgba[(static_cast<size_t>(y + s_Top) * s_Full.m_Width + s_Left) * 4], s_Crop.m_Width * 4
                );
            }

            const std::filesystem::path s_Path = p_Folder / (std::string(s_Shot.m_Name) + (s_Look == MenuMin::Look::Dark ? "-dark.png" : "-light.png"));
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

    // Small and out of the way: the two looks and, folded, what the game can report.
    void DrawPreviewPanel(PreviewSettings& p_Settings, FakeGame& p_Game, MenuMin::State& p_State) {
        const ImVec2 s_Origin = ImGui::GetMainViewport()->Pos;
        const float s_Em = ImGui::GetFontSize();
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, s_Em);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, s_Em * 0.6f);
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, s_Em * 0.6f);
        ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, s_Em * 0.6f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s_Em, s_Em * 0.8f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(28, 28, 28, 220));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(60, 60, 60, 255));
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(60, 60, 60, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(90, 90, 90, 255));
        ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(60, 60, 60, 255));
        ImGui::SetNextWindowPos(ImVec2(s_Origin.x + 20.f, s_Origin.y + 20.f), ImGuiCond_FirstUseEver);
        ImGui::Begin("##preview", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDecoration);
        ImGui::PushItemWidth(s_Em * 13.f);
        ImGui::TextUnformatted("Preview, not part of the menu");

        if (ImGui::RadioButton("Dark", p_State.m_Look == MenuMin::Look::Dark)) {
            p_State.m_Look = MenuMin::Look::Dark;
        }

        ImGui::SameLine();

        if (ImGui::RadioButton("Light", p_State.m_Look == MenuMin::Look::Light)) {
            p_State.m_Look = MenuMin::Look::Light;
        }

        ImGui::SameLine();

        if (ImGui::Button("Quit")) {
            p_Settings.m_Quit = true;
        }

        if (ImGui::CollapsingHeader("More")) {
            ImGui::Checkbox("Background", &p_Settings.m_ShowBackground);
            ImGui::SameLine();
            ImGui::Checkbox("Bright", &p_Settings.m_Bright);
            ImGui::SliderFloat("Animation speed", &p_Settings.m_Speed, 0.1f, 1.f, "%.1fx");
            ImGui::Checkbox("No animations (as set in Windows)", &p_State.m_Still);
            ImGui::Checkbox("Aim key works", &p_Game.m_AimKeyBound);
            StateCombo("Aimbot problem", p_Game.m_Problem, FakeGame::c_Problems);
            StateCombo("Spin / look down", p_Game.m_Spin, FakeGame::c_Spins);
            ImGui::Checkbox("Recoil slider problem", &p_Game.m_RecoilSliderBroken);
            ImGui::Checkbox("Recoil modes unavailable", &p_Game.m_RecoilModesBroken);
            ImGui::TextDisabled("The aimbot problem shows while Aimbot is on.");
            ImGui::TextDisabled("Insert opens and closes the menu.");
            ImGui::Text("%.0f us per frame, %d vertices", p_Settings.m_DrawMicroseconds, p_Settings.m_Vertices);
        }

        ImGui::PopItemWidth();
        ImGui::End();
        ImGui::PopStyleColor(6);
        ImGui::PopStyleVar(5);
    }

    int RunWindow(const std::wstring& p_Background) {
        const WNDCLASSEXW s_Class {
            sizeof(WNDCLASSEXW), CS_CLASSDC, WindowProc, 0, 0, GetModuleHandleW(nullptr), nullptr,
            LoadCursorW(nullptr, IDC_ARROW), nullptr, nullptr, L"MenuMinPreview"
        };
        RegisterClassExW(&s_Class);
        // Borderless over the main screen, so sizes match the game at the desktop's resolution.
        const int s_Width = GetSystemMetrics(SM_CXSCREEN);
        const int s_Height = GetSystemMetrics(SM_CYSCREEN);
        const HWND s_Hwnd = CreateWindowExW(
            0, s_Class.lpszClassName, L"Menu, minimal design", WS_POPUP, 0, 0, s_Width, s_Height, nullptr, nullptr, s_Class.hInstance,
            nullptr
        );

        ImGui::CreateContext();
        ImGuiIO& s_IO = ImGui::GetIO();
        s_IO.IniFilename = "menu_min.ini";
        s_IO.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;

        FakeGame s_Game;
        s_Game.m_Model.m_HasChams = false; // as in the game
        MenuMin::State s_State;
        BOOL s_Animations = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &s_Animations, 0);
        s_State.m_Still = !s_Animations;
        PreviewSettings s_Settings;
        s_Game.m_Model.m_Fonts = SetupSdkFonts();
        SetupSdkStyle();
        ImGui_ImplWin32_Init(s_Hwnd);

        if (!g_Gpu.Init(s_Hwnd, static_cast<UINT>(s_Width), static_cast<UINT>(s_Height))) {
            MessageBoxW(nullptr, L"No Direct3D 12 device.", L"Menu, minimal design", MB_ICONERROR);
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

            // The window is gone: one more frame would move everything to its corner and save that.
            if (s_Settings.m_Quit) {
                break;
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
        return RunMinTests(std::filesystem::path(s_Arg(2)).string());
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
