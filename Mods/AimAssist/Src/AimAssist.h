#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <vector>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"
#include "Glacier/ZMath.h"

struct ProbeActorRow {
    std::string m_Name;
    bool m_IsAlive = false;
    SVector3 m_Position;
    float m_Distance = 0.f;
};

// Plain values only: the render thread must never see a game pointer.
struct ProbeSnapshot {
    std::chrono::steady_clock::time_point m_Time;
    bool m_HasPlayer = false;
    SVector3 m_PlayerPosition;
    const char* m_CameraProblem = "no camera";
    SVector3 m_CameraPosition;
    SVector3 m_CameraForward;
    float m_CameraZAxisLength = 0.f;
    float m_CameraDeterminant = 0.f;
    bool m_HasActorManager = false;
    uint32_t m_ActorArraySize = 0;
    int m_NextActorId = -1;
    size_t m_ValidActorCount = 0;
    size_t m_SkippedActorCount = 0;
    std::vector<ProbeActorRow> m_NearestActors;

    bool IsLive() const { return m_Time != std::chrono::steady_clock::time_point {}; }
    bool HasCamera() const { return m_CameraProblem == nullptr; }
};

// Cap on boxes actually drawn per frame, counted on the render thread after the on-screen tests.
constexpr size_t c_EspMaxBoxes = 100;
// Capacity of ZActorManager::m_activatedActors (static_assert in AimAssist.cpp), so every alive actor in range fits.
constexpr size_t c_EspMaxTargets = 500;

// Foot positions (metres, world Z up) of every alive actor in range, collected on the game thread. Fixed size, so
// the per-frame path never allocates.
struct EspFrame {
    std::chrono::steady_clock::time_point m_Time;
    size_t m_Count = 0;
    std::array<SVector3, c_EspMaxTargets> m_FootPositions;
};

// Single-player, read-only probe: shows the player, camera and nearest actors so their struct offsets can be
// checked in-game. Also a 2D box ESP on the same reads. Game memory is read on the game thread only; the render
// thread draws copied values.
class AimAssist : public IPluginInterface {
public:
    ~AimAssist() override;

    void OnEngineInitialized() override;
    void OnDrawMenu() override;
    void OnDrawUI(bool p_HasFocus) override;
    void OnDraw3D(IRenderer* p_Renderer) override;

private:
    void OnFrameUpdate(const SGameUpdateEvent& p_UpdateEvent);
    ProbeSnapshot CopyLiveSnapshot();
    void UpdateEspFrame();
    void DrawEspWindow();
    void DrawEspBoxes(IRenderer* p_Renderer);

    std::atomic<bool> m_ShowWindow = false;
    std::mutex m_SnapshotMutex;
    ProbeSnapshot m_Snapshot;

    std::atomic<bool> m_ShowEspWindow = false;
    std::atomic<bool> m_EspEnabled = false;
    std::atomic<float> m_EspMaxDistance = 60.f;
    std::mutex m_EspMutex;
    EspFrame m_EspFrame;
    float m_EspColor[4] = { 1.f, 0.f, 0.f, 1.f }; // RGBA, guarded by m_EspMutex
    std::atomic<size_t> m_EspTargetCount = 0;
    std::atomic<size_t> m_EspDrawnCount = 0;
};

DECLARE_ZHM_PLUGIN(AimAssist)
