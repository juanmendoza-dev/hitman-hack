#pragma once

#include <chrono>
#include <cstdint>

#include "RecoilMath.h"

class ZHM5WeaponRecoilController;

// Recoil slider and head hits while the aimbot is locked (docs/specs/recoil.md). Offline, 47's weapon only.
// Writes to the game: 47's recoil controller, right after the game set up a shot's kick and only off slider 50; and the
// pending-click bit of 47's trigger, only to forget a click Wait mode held back. The bullet is steered through the
// return value of the game's own direction function, so nothing is written for that.
namespace Recoil {
    enum class Mode : int {
        AlwaysHit = 0,
        Wait = 1,
    };

    // The aimbot's lock as the hooks need it. Values only, published every frame, ignored once 100 ms old.
    struct Lock {
        bool m_Locked = false; // a target is chosen and its head point is good
        bool m_OnHead = false;
        Vec3 m_Head {};
        Vec3 m_Velocity {}; // m/s
        uintptr_t m_Player = 0; // 47's entity reference as a number, compared with the weapon's owner
    };

    // AimAssist::Init. Creates the hooks and leaves them disabled, as Spin does and for the same reason.
    void CreateHooksEarly(uintptr_t p_ModuleBase, bool p_RightBuild);

    // AimAssist::OnEngineInitialized. Enables them. They pass everything through while there is no lock.
    void Start();

    // ~AimAssist. Disables them; the DLL stays pinned.
    void Stop();

    // Any thread.
    void SetSlider(int p_Slider);
    void SetMode(Mode p_Mode);

    // Game thread, once per frame, locked or not.
    void PublishLock(const Lock& p_Lock);

    // Any thread: no lock from now on.
    void ClearLock();

    // The RecoilWeapon detour, after the original has run. p_Weapon is the ZHM5ItemWeapon.
    void OnKick(ZHM5WeaponRecoilController* p_Controller, uintptr_t p_Weapon);

    // The last real shot of 47's, for the aimbot's safety stops. m_Degrees is the size of its kick.
    struct Shot {
        std::chrono::steady_clock::time_point m_Time {}; // {} = none yet
        std::chrono::steady_clock::time_point m_Settled {}; // kick and recovery over
        float m_Degrees = 0.f;
    };

    Shot LastShot();

    // Game thread, once per frame: writes what the hooks saw to the log, never from inside a hook.
    void LogFrame(bool p_InPress);

    // "" when everything works, else why the slider or the modes don't.
    const char* SliderProblem();
    const char* ModeProblem();
}
