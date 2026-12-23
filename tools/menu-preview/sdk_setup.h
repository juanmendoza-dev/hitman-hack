#pragma once

#include <imgui.h>

#include <Fonts.h>
#include <IconsMaterialDesign.h>

#include "MenuWidgets.h"

// The SDK's ImGui setup, copied from ImGuiRenderer.cpp (constructor and SetupStyles), so the menu starts from the same
// fonts, sizes and style as in the game. Copy it again if the SDK's changes.
inline Menu::Fonts SetupSdkFonts() {
    ImGuiIO& s_IO = ImGui::GetIO();
    s_IO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;

    ImFontConfig s_IconsConfig {};
    s_IconsConfig.MergeMode = true;
    s_IconsConfig.GlyphOffset = { 0.f, 6.f };

    static constexpr ImWchar c_TextRanges[] = { 0x0020, 0x00FF, 0x2010, 0x2027, 0 };
    static constexpr ImWchar c_IconRanges[] = { ICON_MIN_MD, ICON_MAX_16_MD, 0 };

    const auto s_Add = [&](const unsigned int* p_Data, int p_Size) {
        ImFont* s_Font = s_IO.Fonts->AddFontFromMemoryCompressedTTF(p_Data, p_Size, 28.f, nullptr, c_TextRanges);
        s_IO.Fonts->AddFontFromMemoryCompressedTTF(
            MaterialIconsRegular_compressed_data, MaterialIconsRegular_compressed_size, 28.f, &s_IconsConfig, c_IconRanges
        );
        return s_Font;
    };

    Menu::Fonts s_Fonts;
    s_Fonts.m_Regular = s_Add(RobotoRegular_compressed_data, RobotoRegular_compressed_size);
    s_Fonts.m_Medium = s_Add(RobotoMedium_compressed_data, RobotoMedium_compressed_size);
    s_Fonts.m_Bold = s_Add(RobotoBold_compressed_data, RobotoBold_compressed_size);
    s_Fonts.m_Black = s_Add(RobotoBlack_compressed_data, RobotoBlack_compressed_size);
    s_IO.FontDefault = s_Fonts.m_Regular;

    return s_Fonts;
}

// ImGuiRenderer::RunFrame, before every NewFrame.
inline void SetSdkFontScale(float p_GameHeight) {
    ImGui::GetIO().FontGlobalScale = p_GameHeight / 1800.f;
}

inline void SetupSdkStyle() {
    auto& s_Style = ImGui::GetStyle();

    s_Style.ChildRounding = 0.f;
    s_Style.FrameRounding = 0.f;
    s_Style.GrabRounding = 0.f;
    s_Style.PopupRounding = 0.f;
    s_Style.ScrollbarRounding = 0.f;
    s_Style.TabRounding = 0.f;
    s_Style.WindowRounding = 0.f;
    s_Style.WindowBorderSize = 0.f;

    s_Style.WindowPadding = ImVec2(12.f, 12.f);
    s_Style.FramePadding = ImVec2(6.f, 6.f);
    s_Style.CellPadding = ImVec2(6.f, 3.f);
    s_Style.ItemSpacing = ImVec2(10.f, 6.f);
    s_Style.ItemInnerSpacing = ImVec2(10.f, 10.f);
    s_Style.TouchExtraPadding = ImVec2(0.f, 0.f);
    s_Style.IndentSpacing = 34.f;
    s_Style.ScrollbarSize = 12.f;
    s_Style.GrabMinSize = 12.f;

    s_Style.WindowBorderSize = 0.f;
    s_Style.ChildBorderSize = 0.f;
    s_Style.PopupBorderSize = 0.f;
    s_Style.FrameBorderSize = 0.f;
    s_Style.TabBorderSize = 0.f;

    ImVec4* s_Colors = s_Style.Colors;
    s_Colors[ImGuiCol_Text] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
    s_Colors[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
    s_Colors[ImGuiCol_WindowBg] = ImVec4(0.18f, 0.19f, 0.22f, 1.00f);
    s_Colors[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    s_Colors[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.08f, 0.08f, 0.94f);
    s_Colors[ImGuiCol_Border] = ImVec4(0.43f, 0.43f, 0.50f, 0.50f);
    s_Colors[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    s_Colors[ImGuiCol_FrameBg] = ImVec4(0.06f, 0.05f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_FrameBgHovered] = ImVec4(1.00f, 1.00f, 1.00f, 0.13f);
    s_Colors[ImGuiCol_FrameBgActive] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_TitleBg] = ImVec4(0.18f, 0.19f, 0.22f, 1.00f);
    s_Colors[ImGuiCol_TitleBgActive] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.18f, 0.19f, 0.22f, 1.00f);
    s_Colors[ImGuiCol_MenuBarBg] = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
    s_Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.02f, 0.02f, 0.02f, 0.53f);
    s_Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.31f, 0.31f, 0.31f, 1.00f);
    s_Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.41f, 0.41f, 0.41f, 1.00f);
    s_Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.51f, 0.51f, 0.51f, 1.00f);
    s_Colors[ImGuiCol_CheckMark] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_CheckboxSelectedBg] = ImVec4(0.06f, 0.05f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_SliderGrab] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.06f, 0.05f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_Button] = ImVec4(0.55f, 0.11f, 0.13f, 1.00f);
    s_Colors[ImGuiCol_ButtonHovered] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_ButtonActive] = ImVec4(0.06f, 0.05f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_Header] = ImVec4(0.55f, 0.11f, 0.13f, 1.00f);
    s_Colors[ImGuiCol_HeaderHovered] = ImVec4(0.98f, 0.00f, 0.00f, 1.00f);
    s_Colors[ImGuiCol_HeaderActive] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_Separator] = ImVec4(0.43f, 0.43f, 0.50f, 0.50f);
    s_Colors[ImGuiCol_SeparatorHovered] = ImVec4(0.55f, 0.11f, 0.13f, 0.78f);
    s_Colors[ImGuiCol_SeparatorActive] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_ResizeGrip] = ImVec4(1.00f, 1.00f, 1.00f, 0.09f);
    s_Colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.55f, 0.11f, 0.13f, 1.00f);
    s_Colors[ImGuiCol_ResizeGripActive] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_Tab] = ImVec4(0.55f, 0.11f, 0.13f, 1.00f);
    s_Colors[ImGuiCol_TabHovered] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_TabActive] = ImVec4(0.98f, 0.00f, 0.05f, 1.00f);
    s_Colors[ImGuiCol_TabUnfocused] = ImVec4(0.25f, 0.07f, 0.08f, 0.97f);
    s_Colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.40f, 0.09f, 0.11f, 1.00f);
    s_Colors[ImGuiCol_PlotLines] = ImVec4(0.61f, 0.61f, 0.61f, 1.00f);
    s_Colors[ImGuiCol_PlotLinesHovered] = ImVec4(1.00f, 0.43f, 0.35f, 1.00f);
    s_Colors[ImGuiCol_PlotHistogram] = ImVec4(0.90f, 0.70f, 0.00f, 1.00f);
    s_Colors[ImGuiCol_PlotHistogramHovered] = ImVec4(1.00f, 0.60f, 0.00f, 1.00f);
    s_Colors[ImGuiCol_TableHeaderBg] = ImVec4(0.19f, 0.19f, 0.20f, 1.00f);
    s_Colors[ImGuiCol_TableBorderStrong] = ImVec4(0.31f, 0.31f, 0.35f, 1.00f);
    s_Colors[ImGuiCol_TableBorderLight] = ImVec4(0.23f, 0.23f, 0.25f, 1.00f);
    s_Colors[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    s_Colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
    s_Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.26f, 0.59f, 0.98f, 0.35f);
    s_Colors[ImGuiCol_DragDropTarget] = ImVec4(1.00f, 1.00f, 0.00f, 0.90f);
    s_Colors[ImGuiCol_NavHighlight] = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    s_Colors[ImGuiCol_NavWindowingHighlight] = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
    s_Colors[ImGuiCol_NavWindowingDimBg] = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);
    s_Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.80f, 0.80f, 0.80f, 0.35f);
}
