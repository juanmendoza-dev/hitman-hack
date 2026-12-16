#pragma once

#include <atomic>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"

// Single-player, read-only probe: shows the player, camera and nearest actors so their struct offsets can be
// checked in-game. Game memory is read on the game thread only; the render thread draws a copied snapshot.
class AimAssist : public IPluginInterface {
public:
    ~AimAssist() override;

    void OnEngineInitialized() override;
    void OnDrawMenu() override;
    void OnDrawUI(bool p_HasFocus) override;

private:
    void OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent);

    std::atomic<bool> m_ShowWindow = false;
};

DECLARE_ZHM_PLUGIN(AimAssist)
