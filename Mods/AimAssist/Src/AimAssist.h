#pragma once

#include "IPluginInterface.h"

// Single-player only. Skeleton: lists living actors and their distance to the local player.
class AimAssist : public IPluginInterface {
public:
    void Init() override;
    void OnDrawMenu() override;
    void OnDrawUI(bool p_HasFocus) override;

private:
    bool m_ShowWindow = false;
};

DECLARE_ZHM_PLUGIN(AimAssist)
