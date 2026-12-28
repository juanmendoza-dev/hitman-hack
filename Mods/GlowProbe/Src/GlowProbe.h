#pragma once

#include "Chams.h"
#include "GlowLooks.h"
#include "NpcList.h"
#include "SplitDraw.h"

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
//
// A second key steps through test looks: can the visible part of a body have another colour than the covered part?
class GlowProbe : public IPluginInterface {
public:
    ~GlowProbe() override;

    void Init() override;
    void OnEngineInitialized() override;
    void OnDraw3D(IRenderer* p_Renderer) override;

private:
    using Clock = Chams::Clock;
    using Text = std::array<char, 200>;

    enum class Key : uint8_t { None, Chams, Test };

    struct Coat {
        uint8_t m_Type;
        GlowLooks::Color m_Body;
        GlowLooks::Color m_Edge;
    };

    // One look for all NPCs.
    struct Mode {
        const char* m_Name;
        const char* m_Legend;
        uint8_t m_TypeForAll; // 0: seen or blocked, by the rays
        size_t m_MostMarks;
        bool m_IsSplit;
        std::array<Coat, 2> m_Coats; // type 0: none

        bool Uses(uint8_t p_Type) const;
    };

    static const Mode c_Chams;
    static const std::array<Mode, 5> c_Tests;

    // What the screen shows. Made on the game thread, copied for the render thread.
    struct Sign {
        const Mode* m_Mode = nullptr;
        const char* m_Problem = nullptr;
        const char* m_LooksProblem = nullptr;
        const char* m_SightProblem = nullptr;
        SplitDraw::Counts m_Split;
        Text m_Message {};
        Text m_Aimed {};
        Chams::Counts m_Counts;
        std::array<Chams::Label, Chams::c_MostLabels> m_Labels {};
        size_t m_LabelCount = 0;
    };

    void OnPlayUpdate(const SGameUpdateEvent& p_Event);

    bool IsOn() const { return m_Mode != nullptr; }
    Key TakePress();
    void OnKey(Key p_Key);
    bool IsLevelReady();
    void OnLevelCleared();

    void SwitchTo(const Mode& p_Mode);
    const char* PutOn(const Mode& p_Mode);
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
    const char* m_SplitProblem = "not started";
    const Mode* m_Mode = nullptr; // null: off
    bool m_HasFailed = false;     // off, because the last one couldn't run
    size_t m_NextTest = 0;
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
