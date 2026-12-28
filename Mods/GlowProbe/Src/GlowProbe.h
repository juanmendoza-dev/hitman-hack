#pragma once

#include "Chams.h"
#include "GlowLooks.h"
#include "NpcList.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <mutex>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"

// Chams, step 1: one key makes every living NPC in range glow, green when the camera has a free line to them and red when
// not. It uses the game's own Instinct glow. Every NPC wears a label that says what we did, so a missing glow can be told
// from a missing mark. Off until the key is pressed, and it does nothing at all when the game isn't the known one.
class GlowProbe : public IPluginInterface {
public:
    ~GlowProbe() override;

    void Init() override;
    void OnEngineInitialized() override;
    void OnDraw3D(IRenderer* p_Renderer) override;

private:
    using Clock = Chams::Clock;
    using Text = std::array<char, 200>;

    // What the screen shows. Made on the game thread, copied for the render thread.
    struct Sign {
        bool m_IsOn = false;
        const char* m_Problem = nullptr;
        const char* m_LooksProblem = nullptr;
        const char* m_SightProblem = nullptr;
        Text m_Message {};
        Text m_Aimed {};
        Chams::Counts m_Counts;
        std::array<Chams::Label, Chams::c_MostLabels> m_Labels {};
        size_t m_LabelCount = 0;
    };

    void OnPlayUpdate(const SGameUpdateEvent& p_Event);

    bool TakePress();
    bool IsLevelReady();
    void OnLevelCleared();

    void SwitchOn();
    void SwitchOff();
    void PutLooksBack();
    void Check();

    void LogLook(uint8_t p_Type) const;
    void LogState() const;
    void UpdateSign(bool p_HasLevel);
    void DrawSign(IRenderer* p_Renderer, const Sign& p_Sign) const;

    // On the screen and in the log.
    template <class... T>
    void Say(std::format_string<const T&...> p_Format, const T&... p_Values);

    DECLARE_PLUGIN_DETOUR(GlowProbe, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene);

    // Game thread.
    Chams m_Chams;
    GlowLooks m_Looks;
    NpcList m_Npcs; // empty between updates
    const char* m_Problem = "not started";
    const char* m_LooksProblem = nullptr;
    const char* m_SightProblem = nullptr;
    bool m_IsOn = false;
    bool m_WasDown = false;
    Clock::time_point m_SignEnd {};
    Clock::time_point m_NextCheck {};
    Sign m_SignDraft;

    // Any thread.
    std::atomic<bool> m_IsCleared { false };
    std::atomic<int> m_SettleUpdates { 0 }; // left until the level is touched
    std::atomic<bool> m_IsSignOn { false };

    std::mutex m_SignMutex; // held for a copy only
    Sign m_Sign;

    Sign m_SignShown; // render thread
};

DECLARE_ZHM_PLUGIN(GlowProbe)
