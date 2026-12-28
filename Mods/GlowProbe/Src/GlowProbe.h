#pragma once

#include "GlowLooks.h"
#include "GlowOverride.h"
#include "NpcList.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <mutex>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"

// A probe, not a feature: does the game's Instinct glow draw an NPC through a wall, and how does it look? A key gives
// the NPC nearest the crosshair another glow type, with the game's own calls. Off until a key is pressed, and it does
// nothing at all when the game isn't the known one.
class GlowProbe : public IPluginInterface {
public:
    ~GlowProbe() override;

    void Init() override;
    void OnEngineInitialized() override;
    void OnDraw3D(IRenderer* p_Renderer) override;

private:
    using Clock = std::chrono::steady_clock;
    using Text = std::array<char, 160>;

    enum Key { NextType, PutNpcsBack, BrightLook, OldLook, KeyCount };

    static constexpr size_t c_MostChanged = 16;

    // An NPC with our type on it. Numbers to compare with the game's list, nothing here is read through.
    struct Changed {
        NpcKey m_Key;
        uintptr_t m_Model = 0;
        uint8_t m_Type = 0;
        bool m_IsLeaving = false; // is put back as soon as it is in the list
    };

    struct Marker {
        SVector3 m_Foot;
        uint8_t m_Type = 0; // 0: not changed, the one the key would take
    };

    // What the screen shows. Made on the game thread, copied for the render thread.
    struct Sign {
        bool m_IsOn = false;
        const char* m_Problem = nullptr;
        size_t m_ChangedCount = 0;
        int32_t m_NpcId = 0;
        float m_Distance = 0.f;
        uint8_t m_Type = 0;
        bool m_IsInList = false;
        const char* m_LookProblem = nullptr;
        GlowLook m_Look;
        bool m_IsBright = false;
        Text m_Message {};
        std::array<Marker, c_MostChanged + 1> m_Markers {};
        size_t m_MarkerCount = 0;
    };

    void OnPlayUpdate(const SGameUpdateEvent& p_Event);

    bool TakePress(Key p_Key);
    bool IsLevelReady();
    void OnLevelCleared();
    void OnLevelReady();

    void CheckChanged(const NpcList& p_Npcs);
    void StepType(const NpcSight& p_Npc);
    bool PutBack(const Changed& p_Changed);
    void PutLeavingBack(const NpcList& p_Npcs);
    void HandleKeys(const std::array<bool, KeyCount>& p_Presses, const NpcList& p_Npcs);
    void MakeBright();
    void PutLooksBack();

    Changed* Find(const NpcKey& p_Key);
    void Forget(size_t p_Index);
    size_t StayingCount() const;

    void LogLook(uint8_t p_Type) const;
    void ReadLook();
    void UpdateSign(const NpcList* p_Npcs);
    void DrawSign(IRenderer* p_Renderer, const Sign& p_Sign) const;

    // On the screen and in the log.
    template <class... T>
    void Say(std::format_string<const T&...> p_Format, const T&... p_Values);

    DECLARE_PLUGIN_DETOUR(GlowProbe, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene);

    // Game thread.
    GlowOverride m_Override;
    GlowLooks m_Looks;
    const char* m_Problem = "not started";
    const char* m_LooksProblem = nullptr;
    std::array<bool, KeyCount> m_WasDown {};
    std::array<Changed, c_MostChanged> m_Changed {};
    size_t m_ChangedCount = 0;
    NpcKey m_LastNpc;
    uint8_t m_LastType = GlowLooks::c_Types.front();
    bool m_IsNewLevel = true;
    bool m_AreLooksLogged = false;
    Clock::time_point m_SignEnd {};
    Sign m_SignDraft;

    // Any thread.
    std::atomic<bool> m_IsCleared { false };
    std::atomic<int> m_SettleUpdates { 0 }; // left until the level is touched
    std::atomic<bool> m_IsSignOn { false };

    std::mutex m_SignMutex; // held for a copy only
    Sign m_Sign;
};

DECLARE_ZHM_PLUGIN(GlowProbe)
