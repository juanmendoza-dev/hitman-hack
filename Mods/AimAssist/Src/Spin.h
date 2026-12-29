#pragma once

#include <cstdint>

// Spin (docs/specs/spin.md): 47's body turns in place on screen. Two detours on the skinning path hand the game a turned
// copy of 47's pose; nothing in the game is written. Offline, cosmetic.
// Look down (docs/specs/anti-aim.md) bends the head in the same copy. Each works without the other.
namespace Spin {
    constexpr float c_DefaultSpeed = 720.f; // degrees per second
    constexpr float c_MinSpeed = 90.f;
    constexpr float c_MaxSpeed = 1800.f;
    constexpr float c_DefaultLookDown = 60.f; // degrees, added to the current animation
    constexpr float c_MinLookDown = 0.f;
    constexpr float c_MaxLookDown = 80.f;

    // AimAssist::Init, inside the SDK's DllMain on a normal launch. Creates the hooks and leaves them disabled: MinHook
    // needs free memory within 1 GB of the game's code, and later the game may have used it up. Never enables here.
    void CreateHooksEarly(uintptr_t p_ModuleBase, bool p_RightBuild);

    // Game thread, AimAssist::OnEngineInitialized.
    void Start(uintptr_t p_ModuleBase, bool p_RightBuild);

    // ~AimAssist. Disables the hooks (never removes them) and waits for any 47 job still inside a detour.
    void Stop();

    // Any thread. The caller keeps it within c_MinSpeed and c_MaxSpeed.
    void SetSpeed(float p_DegreesPerSecond);

    // Any thread. The caller keeps it within c_MinLookDown and c_MaxLookDown.
    void SetLookDownAngle(float p_Degrees);

    enum class Box : int {
        Spin,
        LookDown,
    };

    struct BoxState {
        bool m_CanTick = false; // false: can't be unticked either. The same for both boxes
        bool m_IsTicked = false;
        char m_Note[96] = ""; // why it can't be used or isn't working
    };

    // Render thread. The boxes aren't saved: off on every launch.
    BoxState ReadBox(Box p_Box);

    // Render thread. Can leave both boxes unticked, when the hooks can't be turned on: read them again after it.
    void TickBox(Box p_Box, bool p_Ticked);

    // Render thread, Misc tab. Each returns whether its box is ticked.
    bool DrawCheckbox();
    bool DrawLookDownCheckbox();
}
