#pragma once

#include <cstdint>

// Spin (docs/specs/spin.md): 47's body turns in place on screen. Two detours on the skinning path hand the game a turned
// copy of 47's pose; nothing in the game is written. Offline, cosmetic.
namespace Spin {
    constexpr float c_DefaultSpeed = 720.f; // degrees per second
    constexpr float c_MinSpeed = 90.f;
    constexpr float c_MaxSpeed = 1800.f;

    // Game thread, AimAssist::OnEngineInitialized. Hooks are not created here, only on the first tick.
    void Start(uintptr_t p_ModuleBase, bool p_RightBuild);

    // ~AimAssist. Disables the hooks (never removes them) and waits for any 47 job still inside a detour.
    void Stop();

    // Any thread. The caller keeps it within c_MinSpeed and c_MaxSpeed.
    void SetSpeed(float p_DegreesPerSecond);

    // Render thread, Misc tab. Returns whether Spin is on.
    bool DrawCheckbox();
}
