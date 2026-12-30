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

// Chams: every living NPC in range glows, in one colour where something is in front of it and in another where nothing is.
// It uses the game's own Instinct glow. Off at every start, and it does nothing at all when the game isn't the known one.
//
// The menu and the keys only say what is wanted. The game's thread does it in its next update, so in a pause or while
// loading it waits.
//
// The screen shows a line after each change, and a warning while something is wrong. The rest is in the log.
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

    struct Colors {
        GlowLooks::Color m_Seen { 0.f, 1.f, 0.f, 1.f };
        GlowLooks::Color m_Hidden { 1.f, 0.f, 0.f, 1.f };
    };

    // Any thread. Each part has to be from 0 to 1. The same colours again write nothing.
    void SetColors(const Colors& p_Colors) {
        std::scoped_lock s_Lock(m_ColorsMutex);
        m_Colors = p_Colors;
        m_HasNewColors = true;
    }

    // Any thread. In metres from the camera, from Chams::c_MinRange to c_MaxRange. The next update goes by it.
    void SetRange(float p_Range) { m_Range = p_Range; }

    struct MenuState {
        bool m_CanTick = false;
        bool m_IsTicked = false;
        char m_Note[128] = ""; // why it can't be used, didn't work or hasn't happened yet
    };

    // Render thread, every frame while the menu is open.
    MenuState ReadMenu();
    void Tick(bool p_IsOn) { m_IsWanted = p_IsOn; }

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
    void OnPress(bool p_IsReady);
    bool IsLevelReady();
    void OnLevelCleared();

    void SwitchOn();
    const char* PutOn();
    void SwitchOff();
    Colors TakeColors();
    void Recolor();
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
    uintptr_t m_ModuleBase = 0;
    const char* m_LooksProblem = nullptr;
    bool m_WasDown = false;
    Clock::time_point m_MessageEnd {};
    Clock::time_point m_NextCheck {};
    Sign m_SignDraft;

    // Written by the game's thread, the menu reads them.
    std::atomic<bool> m_IsOn { false };
    std::atomic<const char*> m_Problem { "not started yet" }; // it can't be used at all
    std::atomic<const char*> m_Failure { nullptr };           // it didn't go on, another try may work

    // Any thread.
    std::atomic<bool> m_IsWanted { false };
    std::atomic<bool> m_IsCleared { false };
    std::atomic<int> m_SettleUpdates { 0 }; // left until the level is touched
    std::atomic<bool> m_IsSignOn { false };
    std::atomic<bool> m_HasNewColors { false };
    std::atomic<float> m_Range { Chams::c_DefaultRange };

    std::mutex m_ColorsMutex; // held for a copy only
    Colors m_Colors;

    std::mutex m_SignMutex; // held for a copy only
    Sign m_Sign;

    // Render thread.
    Clock::time_point m_InStepTime {}; // when the menu last saw that what is wanted is done
};
