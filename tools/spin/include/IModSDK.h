#pragma once
// Stand-ins for the few SDK names Spin.cpp uses, so spin_hook_test.cpp can build it off-game.
#include <cstdint>

enum class ESceneLoadingStage { eLoading_None = 0, eLoading_ScenePlaying = 8 };
enum class EUpdateMode { eUpdateAlways };

struct ZGameTime {
    double m_Seconds = 0;
    double ToSeconds() const { return m_Seconds; }
};

struct SGameUpdateEvent { ZGameTime m_GameTimeDelta; };
struct ZHitman5 { uint8_t m_Bytes[0x200] {}; };

template <class T>
struct TEntityRef {
    T* m_pInterfaceRef = nullptr;
    explicit operator bool() const { return m_pInterfaceRef != nullptr; }
};

struct ZEntitySceneContext { ESceneLoadingStage m_LoadingStage = ESceneLoadingStage::eLoading_ScenePlaying; };
struct ZHitman5Module { ZEntitySceneContext* m_pEntitySceneContext = nullptr; };

template <class C, class F>
struct ZMemberDelegate {
    template <class M>
    ZMemberDelegate(C*, M) {}
};

struct ZGameLoopManager {
    template <class D>
    void RegisterFrameUpdate(const D&, int, EUpdateMode) {}
    template <class D>
    void UnregisterFrameUpdate(const D&, int, EUpdateMode) {}
};

namespace Globals {
    inline ZHitman5Module* Hitman5Module = nullptr;
    inline ZGameLoopManager g_Loop;
    inline ZGameLoopManager* GameLoopManager = &g_Loop;
}

struct IModSDK {
    ZHitman5* m_Player = nullptr;
    TEntityRef<ZHitman5> GetLocalPlayer() { return { m_Player }; }
};

inline IModSDK* SDK() {
    static IModSDK s_Sdk;
    return &s_Sdk;
}

namespace ImGui {
    inline bool g_LastDisabled = false;
    inline void BeginDisabled(bool p_Disabled) { g_LastDisabled = p_Disabled; }
    inline void EndDisabled() {}
    inline void SameLine() {}
    inline bool Checkbox(const char*, bool*) { return false; }
    inline void TextDisabled(const char*, ...) {}
    inline void SetItemTooltip(const char*, ...) {}
}
