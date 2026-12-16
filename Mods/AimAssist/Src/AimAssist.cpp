#include "AimAssist.h"

#include <IconsMaterialDesign.h>
#include <Globals.h>

#include <Glacier/ZGameLoopManager.h>

AimAssist::~AimAssist() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
}

void AimAssist::OnEngineInitialized() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
}

void AimAssist::OnDrawMenu() {
    if (ImGui::Button(ICON_MD_GPS_FIXED " AIM ASSIST PROBE")) {
        m_ShowWindow.store(!m_ShowWindow.load());
    }
}

void AimAssist::OnFrameUpdate(const SGameUpdateEvent&) {}

void AimAssist::OnDrawUI(bool) {
    if (!m_ShowWindow.load()) {
        return;
    }

    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    ImGui::Begin(ICON_MD_GPS_FIXED " AIM ASSIST PROBE", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowWindow.store(false);
    }
}

DEFINE_ZHM_PLUGIN(AimAssist);
