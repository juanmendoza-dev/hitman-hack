#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "IPluginInterface.h"
#include "Glacier/SGameUpdateEvent.h"
#include "Glacier/ZInput.h"
#include "Glacier/ZMath.h"

#include "BoneRead.h"
#include "ChamsSwitch.h"
#include "SightTracker.h"
#include "SkeletonEsp.h"
#include "Ui.h"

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
// Cap on tracers per frame, the nearest ones.
constexpr size_t c_EspMaxTracers = 100;
// Capacity of ZActorManager::m_activatedActors (static_assert in AimAssist.cpp), so every alive actor in range fits.
constexpr size_t c_EspMaxTargets = 500;

// Foot positions (metres, world Z up) of every alive actor in range, collected on the game thread. Fixed size, so
// the per-frame path never allocates.
struct EspFrame {
    std::chrono::steady_clock::time_point m_Time;
    size_t m_Count = 0;
    std::array<SVector3, c_EspMaxTargets> m_FootPositions;
    std::array<float, c_EspMaxTargets> m_DistancesSquared; // to the player, same order
    std::array<Sight, c_EspMaxTargets> m_Sights; // same order
    size_t m_Locked = c_EspMaxTargets; // the aimbot's NPC, c_EspMaxTargets = nobody

    // Only the entries in use: the arrays hold 500 and a frame has a few dozen.
    void CopyFrom(const EspFrame& p_Other) {
        m_Time = p_Other.m_Time;
        m_Count = std::min(p_Other.m_Count, c_EspMaxTargets);
        std::copy_n(p_Other.m_FootPositions.begin(), m_Count, m_FootPositions.begin());
        std::copy_n(p_Other.m_DistancesSquared.begin(), m_Count, m_DistancesSquared.begin());
        std::copy_n(p_Other.m_Sights.begin(), m_Count, m_Sights.begin());
        m_Locked = p_Other.m_Locked;
    }
};

// One alive actor within range, from the shared per-frame pass (ESP and aimbot). m_Id is the ZActor's address as a
// number: compared between frames to find the same actor again, never turned back into a pointer.
struct ActorSample {
    SVector3 m_Foot;
    float m_PlayerDistanceSquared = 0.f;
    uintptr_t m_Id = 0;
    SMatrix43 m_World; // the actor's m_mTransform this frame, for the head bone (m_Foot is its Trans)
    int32_t m_RuntimeId = 0; // ZActor::m_nActorRuntimeId, its own while the level lasts
    Sight m_Sight = Sight::Unknown; // from SightTracker
};

// Game thread only. Rebuilt every frame the ESP or the aimbot needs it.
struct ActorFrame {
    bool m_Valid = false; // player, camera and actor array were all there
    const char* m_Problem = "not collected"; // why not, when m_Valid is false
    SVector3 m_PlayerFoot;
    size_t m_Count = 0;
    std::array<ActorSample, c_EspMaxTargets> m_Actors;
};

// Analog action names the look-input finder can hold. Fixed size, so the ZInputAction::Analog detour never allocates.
constexpr size_t c_LookInputSlotCount = 64;
// 47 characters plus the terminating NUL.
constexpr size_t c_ActionNameCapacity = 48;
// Non-zero per-frame values of the horizontal look name kept for u_ref.
constexpr size_t c_URefSampleCapacity = 128;

// An action name as the detour copies it: at most 47 bytes, printable ASCII only (anything else becomes '?'), with an
// FNV-1a hash so most comparisons stop at one integer. A truncated name (longer than 47) is never matched or recorded.
struct ActionName {
    char m_Chars[c_ActionNameCapacity] = {};
    uint32_t m_Length = 0;
    uint32_t m_Hash = 0;
    bool m_Truncated = false;

    std::string_view View() const { return { m_Chars, m_Length }; }
};

enum class AimKeyState : uint32_t {
    NotRead,
    Released,
    Held,
};

// Right mouse this game frame. Pressed = held now and not held at the last unfocused frame.
struct AimKeyEdge {
    bool m_Held = false;
    bool m_Pressed = false;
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

constexpr float c_NotMeasured = std::numeric_limits<float>::quiet_NaN();

// The gameplay camera as the nudge test uses it. Metres, world Z up, angles in degrees.
struct CameraPose {
    SVector3 m_Position;
    SVector3 m_Forward; // unit, -ZAxis
    float m_Yaw = 0.f; // atan2(forward.y, forward.x)
    float m_Pitch = 0.f; // asin(forward.z)
    float m_RightYaw = 0.f; // atan2(right.y, right.x) of the camera's XAxis
    uintptr_t m_CameraId = 0; // the camera entity's address as a number, compared only
};

// What the detour did since the last game frame, taken once per frame by the game thread. The user's fields count only
// mouse input that reached the game: under the hard lock the user's value is replaced, so they stay 0 and the checks
// built on them (review A3) see what was actually applied. The replaced input is only shown (m_IgnoredInput).
struct LookFrame {
    float m_ConsumedHorizontal = 0.f; // sum of the deltas the detour added (input the game actually received)
    float m_ConsumedVertical = 0.f;
    float m_UserInput = 0.f; // largest raw |value| of the user's own mouse that went to the game while the output is live
    float m_UserHorizontal = 0.f; // sum of those values per name (review A3)
    float m_UserVertical = 0.f;
    float m_IgnoredInput = 0.f; // largest raw |value| of the user's mouse the hard lock replaced
};

// The delta the detour adds for one call, which axis it belongs to, and whether it replaces the user's value (hard
// lock) instead of adding to it.
struct LookDelta {
    float m_Value = 0.f;
    bool m_IsVertical = false;
    bool m_Replace = false;
};

// One axis of a gain calibration. Angles in degrees, input in the game's look units. NaN = not measured.
struct AxisCalibration {
    float m_DriftPerFrame = c_NotMeasured; // the camera's own turn per frame with no input, before the pulse
    float m_Turn = c_NotMeasured; // raw change from the pulse start to the measurement
    float m_CorrectedTurn = c_NotMeasured; // m_Turn minus the drift over the same frames
    float m_Cross = c_NotMeasured; // the other axis's change over the same frames
    float m_Input = 0.f; // input the game received during the pulse
    int m_PulseFrames = 0;
    float m_Gain = c_NotMeasured; // degrees per unit, with its sign
};

enum class CalibrationStage : uint32_t {
    Quiet, // aimbot only: frames of 0 before the drift
    Drift,
    Pulse,
    Settle,
};

// Game thread only. The nudge test: yaw first, then pitch. The aimbot: both at once (hard lock fix).
struct CalibrationRun {
    bool m_IsPitch = false;
    bool m_YawPulsing = true; // aimbot: the axis still gets its pulse (off for good once it stopped)
    bool m_PitchPulsing = true;
    CalibrationStage m_Stage = CalibrationStage::Drift;
    int m_Frame = 0;
    float m_StartYaw = 0.f; // camera angles at the start of the current stage
    float m_StartPitch = 0.f;
    float m_Pulse = 0.f; // input per pulse frame, 0.5 u_ref
    float m_UserInput = 0.f; // largest raw |value| of the user's own mouse while it ran
    AxisCalibration m_Yaw;
    AxisCalibration m_Pitch;
};

// Game thread only. 30 frames of output: how far the camera turned against how far the input the game received
// should have turned it (review F2). The aimbot's first window is shorter (review A1).
struct ProgressWindow {
    int m_Frames = 0;
    int m_Length = 0;
    float m_OurPath = 0.f; // sum of each frame's expected turn size: a window that went back and forth gives no verdict
    float m_StartYaw = 0.f;
    float m_StartPitch = 0.f;
    float m_ExpectedYaw = 0.f;
    float m_ExpectedPitch = 0.f;
    float m_UserPath = 0.f; // the same for the user's own input: no verdict when it is the larger (review A3)
    bool m_Disturbed = false; // a shot's recoil may have turned the camera in this window: no verdict (review A2)
    float m_LastRatio = c_NotMeasured; // actual / expected of the last window that gave a verdict
};

// What one game frame hands to the nudge test and the aimbot.
struct FrameInput {
    std::chrono::steady_clock::time_point m_Now;
    bool m_SceneCleared = false;
    bool m_FrameGap = false; // over 100 ms since the last frame update: pause, menu or loading
    float m_FrameSeconds = 0.f; // since the last frame update, 0 on the first
    bool m_HasFocus = false; // SDK UI
    AimKeyEdge m_AimKey;
    LookFrame m_Look;
};

// The settle check after a press: the aim-in camera move has to finish before anything is measured or locked.
struct SettleCheck {
    SVector3 m_PreviousForward;
    float m_PreviousCameraToPlayer = c_NotMeasured; // aimbot only (review A6)
    float m_PreviousFovDeg = c_NotMeasured;
    int m_StableFrames = 0;
};

enum class NudgePhase : uint32_t {
    Idle,
    Settling,
    CalibrateYaw,
    CalibratePitch,
    ClosedLoop,
    Stopped,
};

// The last nudge. Angles in degrees, inputs in the game's own look units. NaN = not measured.
struct NudgeResult {
    int m_HorizontalSlot = -1;
    int m_VerticalSlot = -1;
    float m_URef = c_NotMeasured;
    AxisCalibration m_CalibrationYaw; // horizontal pulse; its gain is degrees of yaw per unit of horizontal input
    AxisCalibration m_CalibrationPitch;
    float m_ProgressRatio = c_NotMeasured; // last 30-frame window of the closed loop, actual / expected turn
    // Largest raw |value| of the two names while the nudge was adding: the user's own mouse. 0 = hands off.
    float m_CalibrationMouseInput = 0.f;
    float m_LoopMouseInput = 0.f;
    int m_LoopFrames = 0;
    int m_FramesToConverge = -1;
    float m_ErrorYaw = c_NotMeasured; // latest, final once stopped
    float m_ErrorPitch = c_NotMeasured;
    float m_OvershootYaw = 0.f; // largest error past the target, against the sign the closed loop started with
    float m_OvershootPitch = 0.f;
    float m_TotalTurn = 0.f; // angle between the forward when turning began and now
    float m_CallsPerFrameHorizontal = c_NotMeasured;
    float m_CallsPerFrameVertical = c_NotMeasured;
    float m_Seconds = 0.f; // since the press
};

// Published by the game thread behind m_NudgeMutex. Messages are string literals.
struct NudgeStatus {
    NudgePhase m_Phase = NudgePhase::Idle;
    const char* m_Message = "";
    const char* m_Detail = "";
    bool m_HasTarget = false;
    SVector3 m_Target;
    NudgeResult m_Result;
};

// One game-thread frame of a press (nudge or aimbot), recorded but no longer shown. The phase is a string literal.
struct TraceRow {
    float m_Seconds = 0.f;
    const char* m_Phase = "";
    float m_Yaw = 0.f;
    float m_Pitch = 0.f;
    float m_ErrorYaw = c_NotMeasured;
    float m_ErrorPitch = c_NotMeasured;
    float m_OutputHorizontal = 0.f;
    float m_OutputVertical = 0.f;
    bool m_Shot = false; // the game's shoot action read held this frame (review A2)
    float m_CameraToPlayer = c_NotMeasured; // camera to 47's head point, m (review A6, aimbot only)
    float m_RenderFovDeg = c_NotMeasured; // vertical, from the render projection (review A6, aimbot only)
    float m_IgnoredInput = 0.f; // largest raw |value| of the user's mouse the hard lock replaced this frame (aimbot)
};

constexpr size_t c_TraceCapacity = 512;

// The first 512 frames of the last press. Stops appending when full. Guarded by its owner's mutex.
struct TraceBuffer {
    std::array<TraceRow, c_TraceCapacity> m_Rows {};
    size_t m_Count = 0;

    void Append(const TraceRow& p_Row) {
        if (m_Count < m_Rows.size()) {
            m_Rows[m_Count++] = p_Row;
        }
    }
};

// Which feature the published look output belongs to. The detour only adds it while that feature's toggle is on.
enum class LookOwner : uint32_t {
    None,
    Nudge,
    Aimbot,
};

// Game thread only: the nudge in progress.
struct NudgeRun {
    NudgeStatus m_Status;
    std::chrono::steady_clock::time_point m_PressTime;
    std::chrono::steady_clock::time_point m_CalibrationStart;
    CalibrationRun m_Calibration;
    ProgressWindow m_Progress;
    SettleCheck m_Settle;
    int m_GrowingFrames = 0;
    int m_OutputFrames = 0;
    float m_PreviousErrorSize = c_NotMeasured;
    float m_InitialErrorSignYaw = 1.f;
    float m_InitialErrorSignPitch = 1.f;
    SVector3 m_StartForward;
    // This frame's camera angles and published output, for the trace.
    float m_Yaw = 0.f;
    float m_Pitch = 0.f;
    float m_OutputHorizontal = 0.f;
    float m_OutputVertical = 0.f;
};

enum class AimbotPhase : uint32_t {
    Idle,
    Settling,
    Calibrating,
    Tracking,
    Waiting, // fight tracking: the target was lost, nothing is sent, the next one is picked after the retarget delay
    Stopped,
};

// The sliders, read once per press.
struct AimbotSettings {
    float m_FovDeg = 15.f; // half-angle of the cone around the crosshair
    float m_Range = 50.f; // metres from 47
    float m_Strength = 0.4f; // k
    float m_HeadHeight = 1.65f; // metres above the foot
    bool m_HardLock = true; // while locked, the game gets our look value only, not the user's
    float m_LockSpeed = 720.f; // most the tracking turns the camera, deg/s
    bool m_AutoSwitch = true; // fight tracking: a lost target doesn't end the press, the next one is picked
    float m_RetargetDelaySeconds = 0.15f; // from losing a target to looking for the next one
    float m_Lead = 1.f; // share of the moving target's predicted turn fed forward, 0 = off
    bool m_UseHeadBone = true; // aim at each NPC's head joint (BoneRead), foot + m_HeadHeight when a read fails
    float m_BoneOffsetUp = 0.06f; // metres along world Z added to the head joint, not to the fallback point
};

// Where the locked target's head point came from this frame.
enum class HeadSource : uint8_t {
    None,
    Bone,     // read this frame
    BoneHeld, // read failed, the last good head joint (as an offset from the foot) for up to 3 frames
    Fallback, // foot + head height
};

// Lead (fight tracking): the locked target's velocity from its foot positions over the last frames. Values only, cleared
// on every lock; a new press starts from a fresh AimbotRun.
struct LeadEstimate {
    SVector3 m_Velocity; // m/s, world Z up, filtered
    int m_Samples = 0; // since the lock or the last restart, capped
    std::chrono::steady_clock::time_point m_LastTime; // of the last foot position used
};

// Fight tracking: at most this many targets locked in one press (the first included), so the total turn of a press stays
// bounded (each target has its own 2x FOV + 20 deg cap).
constexpr int c_AimbotMaxLocksPerPress = 10;

// One lost target in a press with auto switch. Seconds from the press, NaN = not yet.
struct AimbotSwitch {
    const char* m_Reason = ""; // string literal
    float m_LostSeconds = std::numeric_limits<float>::quiet_NaN();
    float m_NextLockSeconds = std::numeric_limits<float>::quiet_NaN();
};

// Reactivity readout: one entry per lock (a press's first lock, or an auto switch re-lock), the last c_ReactLogSize
// kept across presses. Times are ms from the start: the press for a first lock, the loss for a re-lock (so the retarget
// delay is inside). NaN / -1 = not reached. Values and string literals only.
constexpr size_t c_ReactLogSize = 10;

struct ReactEntry {
    bool m_Relock = false; // false: the press's first lock
    int m_LockIndex = 0; // 1 = the press's first target
    const char* m_GainSource = ""; // "cached" / "loaded from file" / "measured this press"
    const char* m_CacheNote = ""; // a first lock with no usable cache: why (the cache's note at the lock), else ""
    float m_LockAngle = std::numeric_limits<float>::quiet_NaN(); // deg off the crosshair at the lock
    float m_SinceShotMs = std::numeric_limits<float>::quiet_NaN(); // last shot before the lock, NaN = none seen
    float m_LockMs = std::numeric_limits<float>::quiet_NaN();
    int m_OnTargetFrames = -1; // frames to both errors within c_OnTargetDeg
    float m_OnTargetMs = std::numeric_limits<float>::quiet_NaN();
    HeadSource m_OnTargetSource = HeadSource::None; // where the head point came from on that frame
    float m_OnHeadMs = std::numeric_limits<float>::quiet_NaN(); // to the first dead-zone entry
    float m_SoftStartMs = std::numeric_limits<float>::quiet_NaN(); // to the end of the soft start
    int m_CappedFrames = 0; // tracking frames whose turn the soft start's 1 deg cap cut
    const char* m_End = ""; // why this lock ended, "" while it runs
};

struct ReactLog {
    std::array<ReactEntry, c_ReactLogSize> m_Entries {};
    int m_Count = 0; // entries written ever; the latest is m_Entries[(m_Count - 1) % c_ReactLogSize]
};

// The look gain kept between presses and scenes (gain persist). Game thread only; a copy goes out with the status. NaN
// gains = nothing cached. Keyed on the two look names: slot indices are handed out in the order names first move, so
// they can differ between launches (FindOrClaimLookSlot).
struct GainCache {
    float m_Yaw = c_NotMeasured;
    float m_Pitch = c_NotMeasured;
    ActionName m_HorizontalName;
    ActionName m_VerticalName;
    const char* m_Note = "not measured yet";
    float m_FovDeg = c_NotMeasured; // render FOV it was measured at (review A1)
    bool m_FromFile = false; // loaded from mods\AimAssist.ini at startup, not measured this launch
    const char* m_FileNote = "nothing stored"; // what the ini holds, string literal
    const char* m_FileReason = ""; // why it was ignored, not saved or deleted, string literal
};

// The ini write still to do. Done once no press runs: each SetSetting / RemoveSetting rewrites the whole file.
enum class GainFileOp {
    None,
    Save,
    Remove,
};

// Where the u_ref the aimbot uses came from (tick and go). Live: the median of 30 or more sideways frames this launch.
// Stored: the ini's, for the same horizontal look name, until the live median has its 30 frames.
enum class URefSource : uint32_t {
    None,
    Stored,
    Live,
};

// Tick and go: u_ref kept in mods\AimAssist.ini ([gain] uref). Game thread (loaded before the frame update starts); a
// copy goes out with the status. Its own key, so the gain's drops leave it alone.
struct StoredURef {
    float m_Value = 0.f; // 0 = nothing stored, or dropped
    ActionName m_Name; // the horizontal look name it was measured on
    bool m_FileHasEntry = false; // the ini holds m_Value, or will once m_FileOp is done
    GainFileOp m_FileOp = GainFileOp::None;
    std::chrono::steady_clock::time_point m_LastWrite; // when the last write was queued, for the one-a-minute limit
    const char* m_FileNote = "nothing stored"; // string literal
    const char* m_FileReason = ""; // string literal
};

// The last (or current) press. Angles in degrees, distances in metres, NaN = not
// measured.
struct AimbotResult {
    int m_HorizontalSlot = -1;
    int m_VerticalSlot = -1;
    float m_URef = c_NotMeasured;
    URefSource m_URefSource = URefSource::None; // a stored one halves the calibration pulses
    AimbotSettings m_Settings;
    int m_Candidates = 0; // at the lock
    float m_LockAngle = c_NotMeasured; // angle between the forward and the head at the lock
    float m_LockDistance = c_NotMeasured; // from 47, at the lock
    float m_Distance = c_NotMeasured; // from 47, latest
    float m_CameraDistance = c_NotMeasured; // camera to head, latest
    float m_Angle = c_NotMeasured; // latest
    float m_ErrorYaw = c_NotMeasured; // latest, final once stopped
    float m_ErrorPitch = c_NotMeasured;
    float m_GainYaw = c_NotMeasured; // used this press
    float m_GainPitch = c_NotMeasured;
    const char* m_GainSource = "-";
    AxisCalibration m_CalibrationYaw; // only when the gain was measured this press
    AxisCalibration m_CalibrationPitch;
    float m_CalibrationMouseInput = 0.f; // largest raw |value| of the user's own mouse that reached the game, 0 = none
    float m_TrackingMouseInput = 0.f;
    float m_IgnoredMouseInput = 0.f; // largest raw |value| of the user's mouse the hard lock replaced, this press
    int m_Shots = 0; // presses of the game's shoot action seen during this press (review A2)
    int m_TrackingFrames = 0;
    int m_DeadZoneFrames = 0;
    int m_DeadZoneChanges = 0; // entries plus exits
    float m_FirstOnTargetSeconds = c_NotMeasured; // from the start of tracking to the first dead-zone entry
    float m_SoftStartSeconds = c_NotMeasured; // from the press to the end of the soft start (cached presses)
    // Hard lock fix, from the press (frame 0 is the press frame; -1 / NaN until it happens): the lock, the first frame
    // with both errors within 1 deg, the first dead-zone entry.
    int m_LockFrame = -1;
    float m_LockSeconds = c_NotMeasured;
    int m_OneDegFrame = -1;
    float m_OneDegSeconds = c_NotMeasured;
    int m_OnHeadFrame = -1;
    float m_OnHeadSeconds = c_NotMeasured;
    float m_MaxOutput = 0.f; // largest |look value| sent in one frame (calibration pulses too), game units
    float m_MaxErrorAfterOnTarget = 0.f; // largest max(|yaw|, |pitch|) error after that
    float m_TotalTurn = 0.f; // angle between the forward at the lock and now
    float m_ProgressRatio = c_NotMeasured; // last 30-frame window, actual / expected turn
    int m_MostSignChanges = 0; // most error sign changes on one axis within 16 frames (oscillation stop at 4)
    int m_CameraChanges = 0; // times the current camera entity changed after the lock (diagnostic only)
    float m_CameraToPlayer = c_NotMeasured; // camera to 47's head point, latest
    float m_RenderFovDeg = c_NotMeasured; // vertical render FOV, latest (stale while F11 hides the SDK UI)
    float m_CallsPerFrameHorizontal = c_NotMeasured;
    float m_CallsPerFrameVertical = c_NotMeasured;
    float m_Seconds = 0.f; // since the press
    // Fight tracking: targets locked this press (the first included), the lost ones in order, and the lost ones still
    // alive (out of range, out of the cone, too close, a 2 m step; capped, c_AimbotMaxLostAlive).
    int m_Locks = 0;
    int m_SwitchCount = 0;
    std::array<AimbotSwitch, c_AimbotMaxLocksPerPress> m_Switches {};
    int m_LostAlive = 0;
    float m_TargetSpeed = c_NotMeasured; // lead: the locked target's filtered speed, m/s, latest
    float m_LeadTurn = 0.f; // lead: the turn fed forward last frame, deg
    int m_LeadRestarts = 0; // lead: estimates started over after a jump, this press
    // Cost of UpdateAimbot on the game thread during this press (steady_clock, QueryPerformanceCounter on MSVC), up to the
    // status publish; actor passes (CollectActors, at most 500 entries each) made by the lock and the waiting search.
    float m_FrameMicros = 0.f; // last frame
    float m_MaxFrameMicros = 0.f;
    double m_TotalMicros = 0.0;
    int m_TimedFrames = 0;
    int m_ActorPasses = 0;
    int m_ActorsInRange = 0; // alive actors within range at the last pass
    // Head bone. The locked target's head point, latest: where it came from, why the read failed (None = it worked),
    // the head joint's and the aimed point's height above the foot (NaN = no joint this frame).
    HeadSource m_HeadSource = HeadSource::None;
    BoneFail m_HeadFail = BoneFail::None;
    float m_BoneAboveFoot = c_NotMeasured;
    float m_AimAboveFoot = c_NotMeasured;
    int m_HeldFrames = 0; // frames in a row on the held point, latest
    int m_GoodReads = 0; // good reads in a row, latest (after a fallback the joint is used again from c_BoneReturnReads)
    uint32_t m_FailBits = 0; // bit n: the locked target's read n frames ago failed (held or fallback)
    int m_FailBitsFrames = 0; // reads in m_FailBits, up to 32; both reset on every lock
    BoneFailCounts m_LockedFails {}; // every locked-target read this press, by result (None = worked)
    BoneFailCounts m_CandidateFails {}; // every candidate considered at a lock or a search, by result
    int m_BoneReadsLastFrame = 0; // TryGetHeadBone calls in the last timed frame
    int m_BoneReadsMaxFrame = 0;
    float m_BoneMicrosLast = 0.f; // time inside those calls, last frame
    float m_BoneMicrosMax = 0.f;
    uint32_t m_BonePageQueriesLast = 0;
    uint32_t m_BoneVirtualQueries = 0; // this press
    bool m_BoneRightBuild = false;
    uint32_t m_BonePeTimestamp = 0;
};

struct AimbotStatus {
    AimbotPhase m_Phase = AimbotPhase::Idle;
    const char* m_Message = "";
    const char* m_Detail = "";
    bool m_HasTarget = false;
    SVector3 m_Head; // the locked target's head point, for the x
    AimbotResult m_Result;
    GainCache m_Cache;
    StoredURef m_StoredURef;
};

// One axis's error sign for the oscillation stop (review A1). Bit n of m_Changes: the sign flipped n frames ago.
struct SignChanges {
    int m_Sign = 0; // -1 or 1 once the error has been outside the floor, 0 before
    uint32_t m_Changes = 0;
};

// Game thread only: the press in progress.
struct AimbotRun {
    AimbotStatus m_Status;
    std::chrono::steady_clock::time_point m_PressTime;
    std::chrono::steady_clock::time_point m_TrackingStart;
    SettleCheck m_Settle;
    // Hard lock fix: a usable cached gain at the press. The lock is on the press frame, with no settle wait, and the
    // aim-in is watched while tracking instead (m_AimIn): until it is over, progress windows give no verdict, and at
    // its end the render FOV is compared with the cache's (review A1, moved here from the lock).
    bool m_Cached = false;
    bool m_AimInDone = true;
    SettleCheck m_AimIn; // only its FOV fields
    float m_CacheFovDeg = c_NotMeasured;
    // Hard lock fix, soft start: false from a cached lock until the camera has been seen turning the way the cached
    // gain says. The camera at the start of the check and the turn the input since then should have made.
    bool m_Verified = true;
    // Combined review C1: false from a cached lock until the press's first soft start passes. Unlike m_Verified, a
    // re-lock doesn't reset it: a gain that worked once this press isn't blamed for a later lost target.
    bool m_GainConfirmed = true;
    float m_VerifyStartYaw = 0.f;
    float m_VerifyStartPitch = 0.f;
    float m_VerifyExpectedYaw = 0.f;
    float m_VerifyExpectedPitch = 0.f;
    int m_PressFrames = 0; // frame updates since the press frame
    float m_IgnoredInput = 0.f; // this frame's, for the trace
    CalibrationRun m_Calibration;
    ProgressWindow m_Progress;
    uintptr_t m_TargetId = 0; // compared only, see ActorSample
    SVector3 m_TargetFoot; // last frame's
    std::chrono::steady_clock::time_point m_LostTime; // fight tracking: when the last target was lost (Waiting)
    int m_RelockHold = 0; // fight tracking: frames after a re-lock in which the user's last mouse input still lands
    LeadEstimate m_Lead;
    // Head bone hold: the last good head joint minus the foot (values only), and frames it has been reused since.
    bool m_HasBoneOffset = false;
    SVector3 m_BoneOffset;
    int m_BoneHeldFrames = 0;
    // Head bone switching: on the fallback point since a failed read (back to the joint after c_BoneReturnReads good
    // reads in a row), good reads in a row, and the aimed point minus the foot last frame, which ramps at
    // c_HeadBlendSpeed after a change between the joint and the fallback point instead of jumping.
    bool m_InFallback = false;
    int m_GoodReads = 0;
    bool m_HasAimOffset = false;
    SVector3 m_AimOffset;
    bool m_AimWasFallback = false;
    bool m_Blending = false;
    SVector3 m_StartForward; // at the lock
    float m_LastYaw = c_NotMeasured; // last frame's camera and errors, for the turned-away check
    float m_LastPitch = c_NotMeasured;
    float m_LastErrorYaw = c_NotMeasured;
    float m_LastErrorPitch = c_NotMeasured;
    // Last frame's reported input (consumed and the user's own), which this frame's camera turn shows (review A3).
    float m_LastConsumedHorizontal = 0.f;
    float m_LastConsumedVertical = 0.f;
    float m_LastUserHorizontal = 0.f;
    float m_LastUserVertical = 0.f;
    bool m_HasLastCamera = false; // the camera fields below are set (from the first frame after the lock)
    SVector3 m_LastCameraPosition;
    SVector3 m_LastForward;
    // Deg the input reported 1 and 2 frames ago should turn the camera. Hard lock fix: two frames, as a turn reported 2
    // frames ago can still be landing at 3 frames of lag, and fast locks make it large.
    std::array<float, 2> m_LastExpectedTurns {};
    uintptr_t m_CameraId = 0;
    uint32_t m_ShootPressesAtStart = 0;
    bool m_ShotDuringCalibration = false;
    bool m_WideCone = false; // calibrating, or tracking hasn't brought the head back inside 2x FOV yet (review A4)
    uint32_t m_SentHistory = 0; // bit n: output sent n frames ago
    int m_AwayFrames = 0;
    SignChanges m_SignsYaw;
    SignChanges m_SignsPitch;
    bool m_InDeadZone = false;
    int m_OutputFrames = 0;
    // This frame's camera angles and published output, for the trace.
    float m_Yaw = 0.f;
    float m_Pitch = 0.f;
    float m_OutputHorizontal = 0.f;
    float m_OutputVertical = 0.f;
    // Reactivity readout: the latest ReactLog entry belongs to this press and is still open; its start (the press, or
    // the loss before a re-lock) as a time and as m_PressFrames.
    bool m_ReactOpen = false;
    std::chrono::steady_clock::time_point m_ReactStart;
    int m_ReactStartFrame = 0;
};

// The opt-in check of the candidate "Aim at" read on the actor the aimbot would pick now. Values only.
struct ActorTypeCheck {
    bool m_HasActor = false;
    bool m_ActorReadable = false; // the ZActor bytes read below are in committed, readable memory (review A7)
    bool m_OutfitPlausible = false; // the outfit pointer looks valid and its m_eActorType is readable (review A7)
    int32_t m_ActorType = -1; // EActorType: 0 civilian, 1 guard, 2 hitman
    bool m_ContractTarget = false;
    float m_Distance = 0.f; // from 47
    float m_Angle = 0.f; // off the crosshair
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
    bool UpdateFrameTiming(std::chrono::steady_clock::time_point p_Now);
    ProbeSnapshot CopyLiveSnapshot();
    uintptr_t FindLockedActor() const;
    void UpdateSights(const FrameInput& p_Frame);
    void UpdateEspFrame(float p_MaxDistance);
    void DrawEspBoxes(IRenderer* p_Renderer);
    void UpdateSkeletonEsp(bool p_EspEnabled, bool p_SceneCleared);
    void DrawSkeletons(IRenderer* p_Renderer);

    DECLARE_PLUGIN_DETOUR(AimAssist, float, ZInputAction_Analog, ZInputAction* th, int32_t controllerId);
    void RecordLookInput(const ActionName& p_Name, float p_Value);
    void RecordSlotInput(int p_Slot, float p_Value);
    int FindWatchedSlot(const ActionName& p_Name);
    int WatchDefaultName(std::atomic<int>& p_Slot, const ActionName& p_Name);
    int FindOrClaimLookSlot(const ActionName& p_Name, bool p_MayClaim);
    const ActionName* FindReadyName(int p_Slot) const;
    void HarvestLookInputs(std::chrono::steady_clock::time_point p_Now, bool p_AimKeyHeld);
    void ChooseDefaultName(int p_Slot, const ActionName& p_Name);
    void AddURefSample(float p_Value);
    void UpdateAimbotURef(std::chrono::steady_clock::time_point p_Now);
    void QueueURefSave(float p_Live, const ActionName& p_Name, std::chrono::steady_clock::time_point p_Now);
    void DropStoredURef(const char* p_Note, const char* p_Reason);
    void LoadStoredURef();
    void FlushURefFile();
    AimbotProblem FindAimbotProblem();
    bool ReadAimKey();
    AimKeyEdge ReadAimKeyEdge(bool p_HasFocus);
    void HandlePanicKey();
    void ReadShootKey(std::chrono::steady_clock::time_point p_Now);
    bool ShotWithin(std::chrono::steady_clock::time_point p_Now, std::chrono::milliseconds p_Window) const;
    bool IsRecoiling(std::chrono::steady_clock::time_point p_Now) const;
    float RecoilAllowance(std::chrono::steady_clock::time_point p_Now) const;
    void PublishRecoilLock();
    void UpdateActorTypeCheck();
    void ReadGameAimKey();

    DECLARE_PLUGIN_DETOUR(AimAssist, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene);
    DECLARE_PLUGIN_DETOUR(
        AimAssist, void, OnRecoilWeapon, ZHM5WeaponRecoilController* th, const TEntityRef<ZHM5ItemWeapon>& rWeapon
    );
    std::optional<LookDelta> FindLookDelta(const ActionName& p_Name, int64_t p_OutputTicks);
    LookFrame TakeLookFrame();
    bool IsLookOwnerEnabled(LookOwner p_Owner) const;
    void PublishLookOutput(
        LookOwner p_Owner, float p_Horizontal, float p_Vertical, bool p_Replace,
        std::chrono::steady_clock::time_point p_Now
    );
    void ClearLookOutput();
    void UpdateNudge(const FrameInput& p_Frame);
    void StartNudge(std::chrono::steady_clock::time_point p_Now);
    void StepNudge(const FrameInput& p_Frame);
    void BeginCalibration(const CameraPose& p_Pose, std::chrono::steady_clock::time_point p_Now);
    void StepCalibration(const CameraPose& p_Pose, const FrameInput& p_Frame);
    void StepClosedLoop(const CameraPose& p_Pose, const FrameInput& p_Frame);
    void PublishNudgeOutput(float p_Horizontal, float p_Vertical, std::chrono::steady_clock::time_point p_Now);
    void StopNudge(const char* p_Reason, const char* p_Detail = "");
    void PublishNudgeStatus(bool p_AppendTrace, std::chrono::steady_clock::time_point p_Now);
    void DrawNudgeMarker(IRenderer* p_Renderer);

    void UpdateAimbot(const FrameInput& p_Frame);
    void StartAimbot(std::chrono::steady_clock::time_point p_Now);
    void StepAimbot(const FrameInput& p_Frame);
    bool LockTarget(const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now);
    bool PickTarget(const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now);
    bool StepWaiting(const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now);
    SVector3 ResolveLockedHead(const SVector3& p_Foot, const SMatrix43& p_World, float p_Seconds);
    void RelockTarget(const CameraPose& p_Pose);
    void LoseTarget(
        const char* p_Reason, const char* p_StopReason, bool p_StillAlive, std::chrono::steady_clock::time_point p_Now
    );
    bool UpdateLockedTarget(
        const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now
    );
    bool CheckCamera(const CameraPose& p_Pose, const SVector3& p_PlayerFoot, const LookFrame& p_Look, bool p_Recoil);
    bool StepAimIn(const CameraPose& p_Pose, std::chrono::steady_clock::time_point p_Now);
    bool StepSoftStart(const CameraPose& p_Pose, const FrameInput& p_Frame);
    void StepAimbotCalibration(const CameraPose& p_Pose, const FrameInput& p_Frame);
    void StepTracking(const CameraPose& p_Pose, const FrameInput& p_Frame);
    void PublishAimbotOutput(float p_Horizontal, float p_Vertical, std::chrono::steady_clock::time_point p_Now);
    void StopAimbot(const char* p_Reason, const char* p_Detail = "");
    void DropCachedGain(const char* p_Note);
    void KeepMeasuredGain(const AimbotResult& p_Result);
    void LoadStoredGain();
    void FlushGainFile();
    void PublishAimbotStatus(bool p_AppendTrace, std::chrono::steady_clock::time_point p_Now);
    void OpenReactEntry(float p_LockAngle, std::chrono::steady_clock::time_point p_Now);
    void CloseReactEntry(const char* p_End);
    ReactEntry* CurrentReactEntry();
    void DrawAimbotMarker(IRenderer* p_Renderer);

    // Ui.cpp: the one window.
    void LoadUiSettings();
    void SaveUiSettings();
    void SetChamsRange(float p_Range);
    void SaveColor(
        std::string_view p_Section, const std::string_view (&p_Keys)[4], const GlowLooks::Color& p_Color,
        GlowLooks::Color& p_Saved
    );
    void DrawWindow(bool p_HasFocus);
    void RefreshMenuTexts();
    // Fill: the current values into the menu's model, every frame. Apply: only what the user just changed. The Aimbot and
    // Visuals pages are in AimAssist.cpp, next to their limits.
    void FillAimbotPage(Menu::Model& p_Model);
    void ApplyAimbotPage(const Menu::Model& p_Model);
    void FillRecoil(Menu::Model& p_Model);
    void ApplyRecoil(const Menu::Model& p_Model);
    void FillVisualsPage(Menu::Model& p_Model, const ChamsSwitch::MenuState& p_Chams);
    void ApplyVisualsPage(const Menu::Model& p_Model);
    void FillMiscPage(Menu::Model& p_Model, const Spin::BoxState& p_Spin, const Spin::BoxState& p_LookDown);
    void ApplyMiscPage(const Menu::Model& p_Model);

    std::atomic<bool> m_ShowWindow = false;
    std::mutex m_SnapshotMutex;
    ProbeSnapshot m_Snapshot;

    std::atomic<bool> m_EspEnabled = false;
    std::atomic<float> m_EspMaxDistance = 60.f;
    std::mutex m_EspMutex;
    EspFrame m_EspFrame;
    EspFrame m_EspDrawFrame; // render thread only, its copy of m_EspFrame
    float m_EspColor[4] = { 1.f, 0.f, 0.f, 1.f }; // RGBA, guarded by m_EspMutex
    std::atomic<size_t> m_EspTargetCount = 0;
    std::atomic<size_t> m_EspDrawnCount = 0;

    // Skeleton ESP: drawn with the boxes (same "ESP on" toggle, hidden with the SDK UI). Off by default, never saved.
    std::atomic<bool> m_SkeletonEnabled = false;
    std::atomic<float> m_SkeletonRange = 40.f;
    std::atomic<int> m_SkeletonReads = 12;     // skeleton reads per frame
    std::atomic<int> m_SkeletonThickness = 1;  // pixels
    float m_SkeletonColor[4] = { 1.f, 1.f, 1.f, 1.f }; // RGBA, guarded by m_EspMutex
    SkeletonFrame m_SkeletonFrame;                     // guarded by m_EspMutex
    SkeletonFrame m_SkeletonDrawFrame;                 // render thread only, its copy of m_SkeletonFrame
    std::chrono::steady_clock::time_point m_SkeletonTime; // of m_SkeletonFrame, guarded by m_EspMutex
    std::atomic<size_t> m_SkeletonDrawnCount = 0;
    // Game thread only.
    SkeletonEsp m_Skeleton;
    SkeletonFrame m_SkeletonWork;
    std::array<SkeletonActor, c_EspMaxTargets> m_SkeletonActors {};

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

    // Published by the game thread. 0 = not measured yet. The live median only: the nudge test uses nothing else.
    std::atomic<float> m_URef = 0.f;
    std::atomic<uint32_t> m_URefSamplesUsed = 0;
    // Tick and go. What the aimbot uses (UpdateAimbotURef): m_URef once it has 30 frames, else the stored value for the
    // same horizontal name, else 0.
    std::atomic<float> m_AimbotURef = 0.f;
    std::atomic<URefSource> m_AimbotURefSource = URefSource::None;
    // Slots of the two default look names, cached by the detour while only Aimbot is ticked, -1 = not claimed yet.
    std::atomic<int> m_DefaultHorizontalSlot = -1;
    std::atomic<int> m_DefaultVerticalSlot = -1;

    // Our own right-mouse action, added with AddBindings. Game thread only: ZInputAction::Digital updates its
    // m_pkMap and m_iSeq.
    ZInputAction m_AimKeyAction { "AimAssistAimKey" };
    ZInputAction m_PanicKeyAction { "AimAssistPanicKey" }; // added by the same AddBindings call
    ZInputAction m_GameAimAction { "eIAKBMAim" }; // the game's own, read-only cross-check (review F7)
    ZInputAction m_ShootAction { "eIAKBMShoot" }; // the game's own, read-only: shots kick the camera (review A2)
    std::atomic<bool> m_AimKeyBound = false; // both of our actions
    std::atomic<AimKeyState> m_AimKeyState = AimKeyState::NotRead;
    std::atomic<AimKeyState> m_GameAimState = AimKeyState::NotRead;
    std::atomic<AimKeyState> m_ShootState = AimKeyState::NotRead;
    std::atomic<uint32_t> m_ShootPresses = 0; // since the game started
    // From OnDrawUI. OnDrawUI doesn't run while F11 hides the SDK UI, so this can be stale; stale "true" only blocks.
    std::atomic<bool> m_UiHasFocus = false;
    std::atomic<ActiveTrack> m_ActiveTrack = ActiveTrack::Off; // what the tracers on screen need

    std::atomic<bool> m_NudgeEnabled = false;
    // Aimbot. Off by default and never saved; the sliders are read once per press.
    // The Aimbot tab is on screen (UI has focus, tab selected): set in OnDrawUI, read on the game thread.
    std::atomic<bool> m_ShowAimbotWindow = false;
    std::atomic<bool> m_AimbotEnabled = false;
    std::atomic<float> m_AimbotFovDeg = 15.f;
    std::atomic<float> m_AimbotRange = 50.f;
    std::atomic<float> m_AimbotStrength = 0.4f;
    std::atomic<float> m_AimbotHeadHeight = 1.65f;
    std::atomic<bool> m_AimbotHardLock = true; // the user asked for it on; does nothing while the aimbot is off
    std::atomic<float> m_AimbotLockSpeed = 720.f;
    std::atomic<bool> m_AimbotAutoSwitch = true; // like the other toggles, never saved
    std::atomic<float> m_AimbotRetargetDelay = 0.15f;
    std::atomic<float> m_AimbotLead = 1.f;
    std::atomic<bool> m_AimbotHeadBone = true; // like the other toggles, never saved
    std::atomic<float> m_AimbotBoneOffset = 0.06f;
    std::atomic<bool> m_CheckActorType = false;
    std::atomic<bool> m_SceneClearRequested = false; // set by the scene-clear detour, taken once per game frame
    // The vertical render FOV, read on the render thread in OnDraw3D (as the probe reads it) for the game thread.
    std::atomic<float> m_RenderFovYDeg = c_NotMeasured;

    // Look output, shared by the nudge test and the aimbot (one owner at a time). The detour reads only these
    // atomics, the owner's toggle and the two slots' fixed names.
    std::atomic<LookOwner> m_LookOwner = LookOwner::None;
    std::atomic<int64_t> m_LookOutputTicks = 0; // steady_clock ticks at the last publish, 0 = no output
    // Review A5: per axis, the publish's sequence number (high 32 bits, 0 = cleared) and the delta's float bits (low 32
    // bits) in one atomic, so the detour always sees a matching pair. Taken holds the last sequence added to the game.
    std::atomic<uint64_t> m_LookOutputHorizontal = 0;
    std::atomic<uint64_t> m_LookOutputVertical = 0;
    std::atomic<uint32_t> m_LookTakenHorizontal = 0;
    std::atomic<uint32_t> m_LookTakenVertical = 0;
    std::atomic<int> m_LookHorizontalSlot = -1;
    std::atomic<int> m_LookVerticalSlot = -1;
    // Hard lock: while the output is live, the two names return our delta only (0 once taken), never the user's value.
    // Set with each publish, cleared first by ClearLookOutput.
    std::atomic<bool> m_LookReplace = false;
    // Written by the detour while it adds: publishes taken per name and the user's own raw input, applied or replaced.
    std::atomic<uint32_t> m_LookHitsHorizontal = 0;
    std::atomic<uint32_t> m_LookHitsVertical = 0;
    std::atomic<float> m_LookUserInput = 0.f;
    std::atomic<float> m_LookUserHorizontal = 0.f;
    std::atomic<float> m_LookUserVertical = 0.f;
    std::atomic<float> m_LookIgnoredInput = 0.f;
    // Sum of the deltas the detour actually returned to the game, per axis.
    std::atomic<float> m_LookConsumedHorizontal = 0.f;
    std::atomic<float> m_LookConsumedVertical = 0.f;

    // Game thread only.
    ActorFrame m_ActorFrame;
    NudgeRun m_Nudge;
    std::chrono::steady_clock::time_point m_LastFrameUpdate;
    uint32_t m_LookSequence = 0; // of the last publish, never 0
    bool m_NudgeWasEnabled = false;
    bool m_AimKeyWasHeld = false;
    AimbotRun m_Aimbot;
    GainCache m_GainCache;
    GainFileOp m_GainFileOp = GainFileOp::None;
    bool m_GainFileHasEntry = false; // the ini holds the cache's entry, or will once m_GainFileOp is done
    StoredURef m_StoredURef;
    BoneReader m_Bones;
    SightTracker m_Sight;
    float m_BoneMicros = 0.f; // time inside TryGetHeadBone this frame
    bool m_AimbotWasEnabled = false;
    bool m_ShootHeld = false;
    uint32_t m_ShootPressCount = 0;
    std::chrono::steady_clock::time_point m_LastShotTime; // last frame the shoot action read held, or last real shot
    std::chrono::steady_clock::time_point m_RecoilSettled; // the last real shot's kick and recovery are over
    float m_RecoilDegrees = 0.f; // the size of its kick

    // Game thread to render thread.
    std::mutex m_NudgeMutex;
    NudgeStatus m_NudgeStatus;
    TraceBuffer m_NudgeTrace;
    std::mutex m_AimbotMutex;
    AimbotStatus m_AimbotStatus;
    TraceBuffer m_AimbotTrace;
    ActorTypeCheck m_ActorTypeCheck; // guarded by m_AimbotMutex
    ReactLog m_AimbotReact; // guarded by m_AimbotMutex, a copy of m_ReactLog

    // Reactivity readout, game thread only.
    ReactLog m_ReactLog;

    ChamsSwitch m_Chams;

    // Render thread only.
    UiState m_Ui;
};

DECLARE_ZHM_PLUGIN(AimAssist)
