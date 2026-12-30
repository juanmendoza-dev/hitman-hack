#pragma once

#include "Chams.h"
#include "GlowLooks.h"
#include "NpcList.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <mutex>

#include "Glacier/SGameUpdateEvent.h"

class IRenderer;

// Chams: one key makes every living NPC in range glow, red where something is in front of it and green where nothing is.
// It uses the game's own Instinct glow. Off until the key is pressed, and it does nothing at all when the game isn't the
// known one.
//
// The screen only shows a line after the key, and a warning while something is wrong. The rest is in the log.
class ChamsSwitch {
public:
    // AimAssist::Init, inside the SDK's DllMain on a normal launch: early, while there is memory left near the exe.
    void CreateHookEarly(uintptr_t p_ModuleBase);

    // Game thread, AimAssist::OnEngineInitialized.
    void Start(uintptr_t p_ModuleBase);

    // ~AimAssist. No call into the game: this isn't its thread, and the level may be gone. What is changed stays until the
    // level is loaded again.
    void Stop();

    // Any thread, before the level is taken down.
    void OnClearScene();

    // Render thread.
    void DrawSign(IRenderer* p_Renderer);

private:
    using Clock = Chams::Clock;
    using Text = std::array<char, 200>;

    // What the screen shows. Made on the game thread, copied for the render thread. An empty line isn't drawn.
    struct Sign {
        Text m_Message {};
        Text m_Warning {};
    };

    void OnPlayUpdate(const SGameUpdateEvent& p_Event);

    bool TakePress();
    bool IsLevelReady();
    void OnLevelCleared();

    void SwitchOn();
    const char* PutOn();
    void SwitchOff();
    void PutLooksBack();
    const char* FindWarning() const;

    void LogLook(uint8_t p_Type) const;
    void LogState() const;
    void UpdateSign();

    // On the screen and in the log.
    template <class... T>
    void Say(std::format_string<const T&...> p_Format, const T&... p_Values);

    // Game thread.
    Chams m_Chams;
    GlowLooks m_Looks;
    NpcList m_Npcs; // empty between updates
    const char* m_Problem = "not started";
    const char* m_LooksProblem = nullptr;
    bool m_IsOn = false;
    bool m_WasDown = false;
    Clock::time_point m_MessageEnd {};
    Clock::time_point m_NextCheck {};
    Sign m_SignDraft;

    // Any thread.
    std::atomic<bool> m_IsCleared { false };
    std::atomic<int> m_SettleUpdates { 0 }; // left until the level is touched
    std::atomic<bool> m_IsSignOn { false };

    std::mutex m_SignMutex; // held for a copy only
    Sign m_Sign;
};
