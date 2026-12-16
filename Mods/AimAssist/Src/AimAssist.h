#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"
#include "Glacier/ZInput.h"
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

// Analog action names the look-input finder can hold. Fixed size, so the ZInputAction::Analog detour never allocates.
constexpr size_t c_LookInputSlotCount = 64;
// 47 characters plus the terminating NUL.
constexpr size_t c_ActionNameCapacity = 48;
// Non-zero per-frame values of the horizontal look name kept for u_ref.
constexpr size_t c_URefSampleCapacity = 128;

// An action name as the detour copies it: at most 47 bytes, printable ASCII only (anything else becomes '?'), with an
// FNV-1a hash so most comparisons stop at one integer.
struct ActionName {
    char m_Chars[c_ActionNameCapacity] = {};
    uint32_t m_Length = 0;
    uint32_t m_Hash = 0;

    std::string_view View() const { return { m_Chars, m_Length }; }
};

enum class AimKeyState : uint32_t {
    NotRead,
    Released,
    Held,
};

enum class LookInputSlotState : uint32_t {
    Empty,
    Writing,
    Ready,
};

// One analog action name. The detour claims an empty slot, writes the name, then marks it ready. The name never
// changes after that and slots are never cleared, so any thread may read a ready slot's name without a lock.
struct LookInputSlot {
    std::atomic<LookInputSlotState> m_State = LookInputSlotState::Empty;
    ActionName m_Name;

    // Written by the detour (any thread), taken and reset by the game thread once per frame.
    std::atomic<uint32_t> m_Calls = 0;
    std::atomic<float> m_FramePeak = 0.f;

    // Game thread only: totals of the current one-second window.
    uint64_t m_WindowCalls = 0;
    float m_WindowPeak = 0.f;

    // Published by the game thread at the end of each window, read by the render thread.
    std::atomic<float> m_CallsPerFrame = 0.f;
    std::atomic<float> m_PeakLastSecond = 0.f;
};

// Single-player, read-only probe: shows the player, camera and nearest actors so their struct offsets can be
// checked in-game. Also a 2D box ESP on the same reads. Game memory is read on the game thread only; the render
// thread draws copied values.
class AimAssist : public IPluginInterface {
public:
    ~AimAssist() override;

    void Init() override;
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

    DECLARE_PLUGIN_DETOUR(AimAssist, float, ZInputAction_Analog, ZInputAction* th, int32_t controllerId);
    void RecordLookInput(const ActionName& p_Name, float p_Value);
    int FindOrClaimLookSlot(const ActionName& p_Name, bool p_MayClaim);
    const ActionName* FindReadyName(int p_Slot) const;
    void HarvestLookInputs(std::chrono::steady_clock::time_point p_Now);
    void ChooseDefaultName(int p_Slot, const ActionName& p_Name);
    void AddURefSample(float p_Value);
    bool ReadAimKey();
    void DrawNudgeWindow();
    void DrawLookInputs();
    void DrawNameCombo(const char* p_Label, std::atomic<int>& p_Choice);
    void DrawNudgeControls();
    void LogLookInputs();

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

    // Look-input finder. Slots are append-only; the chosen names are slot indices, -1 = none.
    std::atomic<bool> m_ShowNudgeWindow = false;
    std::atomic<bool> m_FindLookInputs = false;
    std::array<LookInputSlot, c_LookInputSlotCount> m_LookInputs;
    std::atomic<bool> m_LookInputTableFull = false;
    std::atomic<int> m_HorizontalChoice = -1;
    std::atomic<int> m_VerticalChoice = -1;

    // Game thread only.
    std::chrono::steady_clock::time_point m_LookWindowStart;
    uint32_t m_LookWindowFrames = 0;
    int m_URefSlot = -1;
    std::array<float, c_URefSampleCapacity> m_URefSamples {};
    size_t m_URefSampleCount = 0;
    size_t m_URefNextSample = 0;

    // Published by the game thread. 0 = not measured yet.
    std::atomic<float> m_URef = 0.f;
    std::atomic<uint32_t> m_URefSamplesUsed = 0;

    // Our own right-mouse action, added with AddBindings. Game thread only: ZInputAction::Digital updates its
    // m_pkMap and m_iSeq.
    ZInputAction m_AimKeyAction { "AimAssistAimKey" };
    std::atomic<bool> m_AimKeyBound = false;
    std::atomic<AimKeyState> m_AimKeyState = AimKeyState::NotRead;
    // From OnDrawUI. OnDrawUI doesn't run while F11 hides the SDK UI, so this can be stale; stale "true" only blocks.
    std::atomic<bool> m_UiHasFocus = false;
};

DECLARE_ZHM_PLUGIN(AimAssist)
