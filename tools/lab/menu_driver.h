// Uses the mod's own menu with the real ImGui, without a window: draws frames of g_Mod->OnDrawUI, and presses its controls.
// Included after the stand-in SDK, by the tests that open the menu.
#pragma once

#include <imgui_internal.h>

namespace {
    ImFont* g_Font = nullptr;

    void SetUpMenu() {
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

    // Opens a colour's picker. Returns where its field of shades is, {} without a picker.
    ImVec2 OpenPicker(const char* p_Label) {
        Use(In(p_Label, "##ColorButton"));
        MenuFrame(5);
        const auto& s_Popups = ImGui::GetCurrentContext()->OpenPopupStack;
        if (s_Popups.Size != 1 || !s_Popups[0].Window) return {};
        const ImRect s_Picker = s_Popups[0].Window->Rect();
        return ImVec2(s_Picker.Min.x + s_Picker.GetWidth() * 0.3f, s_Picker.Min.y + s_Picker.GetHeight() * 0.35f);
    }
    void ClosePicker() {
        Press(ImGuiKey_Escape);
        MenuFrame(5);
    }
}
