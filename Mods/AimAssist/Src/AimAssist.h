#pragma once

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

// Single-player, read-only probe: shows the player, camera and nearest actors so their struct offsets can be
// checked in-game. Game memory is read on the game thread only; the render thread draws a copied snapshot.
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

    std::atomic<bool> m_ShowWindow = false;
    std::mutex m_SnapshotMutex;
    ProbeSnapshot m_Snapshot;
};

DECLARE_ZHM_PLUGIN(AimAssist)
