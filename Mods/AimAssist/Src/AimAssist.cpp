#include "AimAssist.h"
#include "Spin.h"
#include "TracerMath.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <numeric>
#include <optional>

#include <IconsMaterialDesign.h>
#include <Functions.h>
#include <Globals.h>
#include <Logging.h>

#include <Glacier/ZActor.h>
#include <Glacier/ZCameraEntity.h>
#include <Glacier/ZGameLoopManager.h>
#include <Glacier/ZHitman5.h>
#include <Glacier/ZInputActionManager.h>
#include <Glacier/ZOutfit.h>
#include <Glacier/ZRender.h>
#include <Glacier/ZSpatialEntity.h>

namespace {
    constexpr size_t c_MaxActorRows = 15;
    constexpr size_t c_MaxNameLength = 128;
    constexpr float c_MinAxisLength = 1e-6f;
    constexpr auto c_SnapshotMaxAge = std::chrono::milliseconds(500);
    constexpr float c_ForwardMarkerDistance = 10.f;
    constexpr float c_MarkerNameOffset = 12.f;
    const SVector4 c_AliveColor(0.3f, 1.f, 0.3f, 1.f);
    const SVector4 c_DeadColor(1.f, 0.3f, 0.3f, 1.f);
    const SVector4 c_ForwardColor(1.f, 1.f, 0.f, 1.f);

    constexpr float c_EspMinDistance = 10.f;
    constexpr float c_EspMaxDistanceLimit = 200.f;
    constexpr float c_EspBoxHeight = 1.8f;
    constexpr float c_EspBoxWidthRatio = 0.45f;
    constexpr float c_EspMinBoxHeightPixels = 2.f;
    constexpr float c_EspMinPixelsPerMetre = 1e-3f;
    // A box is skipped if any corner re-projects further than this from its target pixel (review F2).
    constexpr float c_EspMaxCornerErrorPixels = 1.f;
    // Shorter than the probe's 0.5 s, so boxes from a mission's last update don't linger on a loading screen.
    constexpr auto c_EspFrameMaxAge = std::chrono::milliseconds(200);

    constexpr size_t c_ActionNameMaxLength = c_ActionNameCapacity - 1;
    constexpr auto c_LookStatsWindow = std::chrono::seconds(1);
    // u_ref needs this many non-zero frames of the horizontal look name before the nudge test can start.
    constexpr uint32_t c_URefMinSamples = 30;
    // A u_ref frame needs the horizontal value above this many times the vertical one.
    constexpr float c_URefDominance = 2.f;
    const ImVec4 c_HistoryNameColor(1.f, 0.85f, 0.2f, 1.f);

    // Analog names the SDK itself blocked while its menu had focus, 2022 to 2023 (commits e21cd642 and bc8862ac).
    constexpr std::string_view c_HistoryLookNames[] = {
        "eIAKBMLookHorizontal", "eIAKBMLookVertical", "TurnCamera", "TiltCamera",
        "eIAStickRightHorizontal_Analog", "eIAStickRightVertical_Analog", "AnalogRightX", "AnalogRightY",
    };
    constexpr std::string_view c_DefaultHorizontalName = "eIAKBMLookHorizontal";
    constexpr std::string_view c_DefaultVerticalName = "eIAKBMLookVertical";

    // Same grammar as FreeCam's bindings (FreeCam.cpp:136-140); mb2 is right mouse (FreeCam.cpp:628, "RMB" at :68).
    // One AddBindings call: right mouse (hold) for the nudge test and the aimbot, End (tap) as the aimbot's panic key.
    constexpr const char* c_AimKeyBindings =
        "AimAssistInput={AimAssistAimKey=hold(ms,mb2);AimAssistPanicKey=tap(kb,end);};";

    // Nudge test numbers, spec section 5 part 2 unless noted.
    // Review A5 (replaces the F5 lifetime): each publish is added to the game at most once per axis, so one value can't
    // land on two frames after a hitch and a long frame can't drop it. A publish older than 50 ms is never added (pause,
    // menu or loading).
    constexpr auto c_MaxOutputAge = std::chrono::milliseconds(50);
    // A longer gap between game-thread frame updates means pause, menu or loading: a run ends and needs a new press.
    constexpr auto c_MaxFrameGap = std::chrono::milliseconds(100);
    constexpr float c_MaxCameraRollZ = 0.1f;
    constexpr float c_MaxCameraPitchDeg = 80.f;
    constexpr float c_MinTargetDistance = 0.5f;
    constexpr float c_SettleMaxStepDeg = 0.05f;
    constexpr int c_SettleFrames = 5;
    constexpr auto c_SettleMaxTime = std::chrono::milliseconds(500);
    // Review A6, aimbot only: also the camera's distance from 47 and the render FOV still, and at least 0.3 s since the
    // press. In the nudge trace the look gain was still falling 0.2 s after the forward had stopped.
    constexpr float c_SettleMaxCameraStep = 0.01f;
    constexpr float c_SettleMaxFovStepDeg = 0.05f;
    constexpr auto c_AimbotSettleMinTime = std::chrono::milliseconds(300);
    constexpr float c_TargetDistance = 10.f;
    constexpr float c_TargetYawOffsetDeg = 5.f;
    constexpr float c_TargetPitchOffsetDeg = 3.f;
    // Review F2: zero-input frames before each pulse, to measure the camera's own turn per frame.
    constexpr int c_DriftFrames = 3;
    constexpr int c_CalibrationPulseFrames = 6;
    // Not in the spec: zero-input frames after each pulse, so a camera that answers a frame or two late still shows
    // the whole turn before it is measured.
    constexpr int c_CalibrationSettleFrames = 3;
    constexpr float c_CalibrationPulseScale = 0.5f;
    // Hard lock fix, aimbot only: frames of 0 at the lock before the drift, so mouse input already on its way (the hard
    // lock replaces it from the lock on) doesn't land in the drift. Scratch model: without them a moving hand at the
    // lock stopped the first press with "not consumed".
    constexpr int c_CalibrationQuietFrames = 2;
    // Review F1: the pulse ends early once its axis has turned this far (u_ref may be larger than it looked).
    constexpr float c_PulseStopDeg = 2.f;
    // Review F2: a pulse counts as consumed only if its drift-corrected turn is at least the larger of 0.05 deg and 3
    // times the drift over the longest pulse plus settle (9 frames).
    constexpr float c_NotConsumedDeg = 0.05f;
    constexpr float c_NotConsumedDriftFactor = 3.f;
    constexpr int c_MaxPulseAndSettleFrames = c_CalibrationPulseFrames + c_CalibrationSettleFrames;
    // Review F1: one frame of loop output turns the camera at most this far on its axis.
    constexpr float c_MaxFrameTurnDeg = 0.5f;
    // Review F2, tracking stop: every 30 frames of output, the camera's turn against the turn the input the game
    // received should have made. Skipped below 0.5 deg expected or when the user's own mouse moved.
    constexpr int c_ProgressFrames = 30;
    constexpr float c_ProgressMinExpectedDeg = 0.5f;
    constexpr float c_NotConsumedRatio = 0.1f;
    constexpr float c_MinGainRatio = 0.4f;
    constexpr float c_MaxGainRatio = 2.5f;
    // Review A1: the aimbot's first window closes after 10 frames, so a gain that no longer fits is caught early. A
    // ratio r means the loop runs at r times its strength k, so the upper bound is also capped at 0.9 / k (the loop
    // rings at k = 1 with the measured latency; with the hard lock fix's predictor 0.9 / k stays under the ratio that
    // rings, for every k up to 0.5 at 1 to 3 frames of lag). A window whose net expected turn is under 30% of its path
    // went back and forth, and gives no verdict (the oscillation stop covers that).
    constexpr int c_FirstProgressFrames = 10;
    constexpr float c_StableLoopGain = 0.9f;
    constexpr float c_ProgressMinNetShare = 0.3f;
    // Review A1, oscillation stop: the error on one axis changed sign 4 times within 16 frames, counting only frames
    // with output sent in the last 3 and the error outside max(restart bound, 0.25 deg). Scratch model: catches the
    // too-small-gain shake at the measured latency and one frame more, never fires at the default strength.
    constexpr int c_OscillationFrames = 16;
    constexpr uint32_t c_OscillationMask = (1u << c_OscillationFrames) - 1;
    constexpr int c_OscillationChanges = 4;
    constexpr float c_OscillationFloorDeg = 0.25f;
    // Review A1: the cached gain is only used at a render FOV within 10% of the one it was measured at (scope, precision
    // aim and the aim-in zoom change the FOV, and with it, probably, the look gain).
    constexpr float c_GainCacheFovTolerance = 0.1f;
    // Gain persist: the cache in one ini line, [gain] stored = v1|<HITMAN3.exe PE timestamp>|<yaw>|<pitch>|<render FOV>|
    // <horizontal name>|<vertical name>. One key, so a save or a delete is one file write and never half done. The PE
    // timestamp stands for the build (0x6B128685 = 3.300.1.0): the file version would need version.dll.
    constexpr char c_GainSection[] = "gain";
    constexpr char c_GainKey[] = "stored";
    constexpr std::string_view c_GainFormat = "v1";
    constexpr size_t c_GainFields = 7;
    // Load and save bounds, deg per unit and deg. The one gain on record is -0.064 / -0.058; a pulse that turns under
    // 0.05 deg isn't accepted, so a measured gain stays well above 1e-4. Over 1 deg per unit, the user's own slow mouse
    // (u_ref about 30) would turn 30 deg a frame.
    constexpr float c_StoredGainMin = 1e-4f;
    constexpr float c_StoredGainMax = 1.f;
    constexpr float c_StoredFovMin = 1.f;
    constexpr float c_StoredFovMax = 170.f;
    // Tick and go: u_ref in its own line, [gain] uref = u1|<HITMAN3.exe PE timestamp>|<u_ref>|<horizontal look name>.
    // Not in the gain's line: every gain drop (the scope's FOV stop too) deletes that one, and u_ref doesn't depend on
    // the gain.
    constexpr char c_URefKey[] = "uref";
    constexpr std::string_view c_URefFormat = "u1";
    constexpr size_t c_URefFields = 4;
    // Load and save bounds, in the look name's units per frame. The one u_ref on record is 30 (2026-12-16, about 165
    // fps). At 0.5 a halved pulse (0.25 u_ref for 6 frames at the recorded |g| 0.058 to 0.065) turns 0.044 to 0.048
    // deg, under the 0.05 deg "not consumed" floor, so a smaller value couldn't calibrate. Over 120 (4x the record: the
    // same hand at about 40 fps), a halved pulse would turn over 1.9 deg a frame at the recorded gain, twice a normal
    // pulse.
    constexpr float c_StoredURefMin = 0.5f;
    constexpr float c_StoredURefMax = 120.f;
    // The live median is written when it is more than 5% off the value last written, and at most once a minute.
    constexpr float c_URefSaveChange = 0.05f;
    constexpr auto c_URefMinWriteGap = std::chrono::seconds(60);
    // A calibrating press on a stored u_ref (the live median has no 30 frames yet) sends pulses this much smaller.
    constexpr float c_StoredURefPulseFactor = 0.5f;
    // Combined review C3: a halved pulse from a stored u_ref normally runs its full 6 frames. If an axis hits the 2 deg
    // stop within this many (the first pulse frame shows 2 to 3 frames later), the stored u_ref is too large.
    constexpr int c_StoredURefEarlyStopFrames = 3;
    // Review A2: a shot kicks the camera (recoil), which the tracking checks would read as a wrong gain. For 0.3 s after
    // the last frame the game's shoot action read held, the turned-away and oscillation counts and the camera-jump
    // forward check are off; progress windows that touch the first 1 s give no verdict (scratch model: a recovery up to
    // 1 s long), and a calibration that does doesn't go into the cache.
    constexpr auto c_RecoilGrace = std::chrono::milliseconds(300);
    constexpr auto c_RecoilProgressGrace = std::chrono::milliseconds(1000);
    constexpr float c_LoopGain = 0.3f;
    constexpr float c_ConvergedDeg = 0.3f;
    constexpr auto c_NudgeMaxTime = std::chrono::seconds(2);
    constexpr float c_MaxTotalTurnDeg = 15.f;
    constexpr int c_MaxGrowingFrames = 6;
    // Aimbot (spec "Target selection" and "Turning"). Slider ranges. Hard lock fix: the strength tops out at 0.5
    // (scratch model, predictor law: k = 0.5 is stable at 1 to 3 frames of lag with the real gain up to 2 times the used
    // one, k 0.7 and up ring at 1 or 3 frames).
    constexpr float c_AimbotMinFovDeg = 2.f;
    constexpr float c_AimbotMaxFovDeg = 60.f;
    constexpr float c_AimbotMinRange = 10.f;
    constexpr float c_AimbotMaxRange = 200.f;
    constexpr float c_AimbotMinStrength = 0.05f;
    constexpr float c_AimbotMaxStrength = 0.5f;
    // Hard lock fix: the lock speed replaces F1's 0.5 deg per frame while tracking. A frame longer than 1/30 s counts as
    // 1/30 s, so a hitch can't make one big step.
    constexpr float c_AimbotMinLockSpeed = 60.f;
    constexpr float c_AimbotMaxLockSpeed = 1440.f;
    constexpr float c_MaxSpeedFrameSeconds = 1.f / 30.f;
    // Hard lock fix, soft start (cached presses only): until the camera has turned 0.5 to 2 times the turn the cached gain
    // expects (checked once 0.3 deg is expected), the tracking turns at most 1 deg a frame; -0.5 or less means the gain
    // is wrong (sign) and stops the press. Within 1 s of a shot the check starts over (recoil). Scratch model: a cache
    // with the wrong sign swings the view 2.2 deg the wrong way before the stop, 25.7 deg without the soft start.
    constexpr float c_SoftStartMaxTurnDeg = 1.f;
    constexpr float c_SoftStartMinExpectedDeg = 0.3f;
    constexpr float c_SoftStartMinRatio = 0.5f;
    constexpr float c_SoftStartMaxRatio = 2.f;
    constexpr float c_SoftStartWrongWayRatio = -0.5f;
    constexpr float c_AimbotMinHeadHeight = 1.2f;
    constexpr float c_AimbotMaxHeadHeight = 1.9f;
    // A candidate is at least this far from 47, and its head at least this much farther from the camera than 47's.
    constexpr float c_AimbotMinDistance = 1.5f;
    // Angles to the head within this of each other are a tie, and the nearer actor wins.
    constexpr float c_AimbotTieDeg = 0.1f;
    // A locked target that moves further than this in one frame was replaced or respawned: stop.
    constexpr float c_AimbotMaxTargetStep = 2.f;
    constexpr float c_AimbotLostConeFactor = 2.f;
    // Fight tracking: losses of a target still alive (out of range, too close, left the cone, a 2 m step) allowed in one
    // press before it stops, and the retarget delay slider (s). A death doesn't count, nor a target that left the actor
    // list: a corpse may (unconfirmed), and counting it would end a fight after 3 kills.
    constexpr int c_AimbotMaxLostAlive = 3;
    // The user's mouse is free while waiting, and what it sent just before a re-lock still turns the camera in the next
    // frames (measured lag: seen 2 frames after it was sent, 3 at worst). For this many tracking frames after a re-lock
    // the soft start and the first progress window start over and the forward-jump check is off, so that turn isn't read
    // as a wrong gain ("turned the wrong way", "gain no longer fits", both drop the cache) or as a cut.
    constexpr int c_RelockHoldFrames = 3;
    constexpr float c_AimbotMinRetargetDelay = 0.f;
    constexpr float c_AimbotMaxRetargetDelay = 0.5f;
    // Lead (fight tracking). The velocity filter's time constant, the most a target is taken to move (a faster step is a
    // jump: teleport or animation snap, and the estimate starts over at 0), plus 2 cm of slack for a step on a short
    // frame, the samples a fresh estimate needs before it is used, and the largest orbit factor (see StepTracking).
    constexpr float c_LeadFilterSeconds = 0.08f;
    constexpr float c_LeadMaxSpeed = 10.f;
    constexpr float c_LeadJumpSlack = 0.02f;
    constexpr int c_LeadMinSamples = 4;
    constexpr float c_LeadMaxOrbitFactor = 2.f;
    // Reactivity: the first c_LeadMinSamples steps after a lock or a restart are averaged (weight 1 / (n + 1), never less
    // than the filter's own) instead of filtering up from 0, so the lead is at full speed when it is switched on; the
    // filter after that is unchanged. Scratch model (tools/aimreact): the filter had reached 25% (165 fps) to 53%
    // (60 fps) of the speed at 4 samples; averaging puts a crossing runner at 10 m on the head 33 ms (165 fps) to 75 ms
    // (60 fps) sooner at 2 frames of lag, no stop with 1 to 3 cm of foot noise. false = the old filter.
    constexpr bool c_LeadAverageFirstSamples = true;
    constexpr float c_AimbotMinLead = 0.f;
    constexpr float c_AimbotMaxLead = 1.f;
    // Head bone. At most this many candidate reads a frame (lock and search frames; the locked target is read on top),
    // nearest the crosshair first. A candidate's foot + head height point is widened by c_BonePrefilterMetres around it
    // before the read, so a head joint that far away (a seated NPC's is about 0.5 m lower) is still considered. A failed
    // read on the locked target reuses its last good joint for this many frames, then falls back. Offset slider range.
    constexpr size_t c_BoneReadsPerFrame = 16;
    constexpr float c_BonePrefilterMetres = 0.6f;
    constexpr int c_BoneHoldFrames = 3;
    // Scratch model (hb_model.py): a seated NPC whose joint is 0.5 m under foot + head height, reads failing at random.
    // A plain switch between the two points tripped the oscillation stop (it drops the cached gain) 1.7 to 4.2 times in
    // 10 s at 50% failed reads and 12 to 41 at 80%. Going back to the joint only after 4 good reads in a row, and ramping
    // the aimed point at 3 m/s after a switch, gave 0 in every case (3 and 10 m, 60 and 165 fps, 20 to 95% failed).
    // Joint-to-joint motion is not ramped: a real fast move (a duck, 5 m/s) would trail by up to 20 cm.
    constexpr int c_BoneReturnReads = 4;
    constexpr float c_HeadBlendSpeed = 3.f;
    constexpr int c_BoneFailHistory = 32;
    constexpr float c_AimbotMinBoneOffset = -0.05f;
    constexpr float c_AimbotMaxBoneOffset = 0.2f;
    // Review A4: the calibration pulses turn the camera 3 to 5 deg one way, so while calibrating, and until tracking
    // first brings the head back inside 2x FOV (at most 0.5 s), the cone is at least FOV + 10 deg.
    constexpr float c_CalibrationConeMarginDeg = 10.f;
    constexpr auto c_WideConeMaxTime = std::chrono::milliseconds(500);
    // Total turn cap from the lock. Hard lock fix: 2x FOV + 20 deg (was FOV + 20). The camera orbits 47, so near
    // targets need more turn than their angle: scratch model, a lock at the cone's edge on a target 6 m from 47 needs
    // 29, 54 and 103 deg at FOV 15, 30 and 60 (FOV + 20 allows 35, 50, 80), and with FOV + 20 a target walking across
    // at 6 m was dropped after 0.5 s (now 1.7 s).
    constexpr float c_AimbotTurnFovFactor = 2.f;
    constexpr float c_AimbotTurnMarginDeg = 20.f;
    // Dead zone: stop sending when the miss at the target is under 3 cm and the error has stopped moving (under
    // 0.02 deg since the last frame), start again above 6 cm. Never wider than the spec's 0.2 and 0.4 deg.
    constexpr float c_DeadZoneEnterMetres = 0.03f;
    constexpr float c_DeadZoneRestartMetres = 0.06f;
    constexpr float c_DeadZoneEnterDeg = 0.2f;
    constexpr float c_DeadZoneRestartDeg = 0.4f;
    constexpr float c_DeadZoneSettledDeg = 0.02f;
    // Growth stop for a moving target: the camera moved away from the target (by more than 0.01 deg along the error)
    // on 6 frames in a row, while output went out in the last 3 frames and the error was outside the dead zone.
    constexpr uint32_t c_SentHistoryMask = 0b111;
    // Cutscene / other-camera backstop (no confirmed "player has control" read): stop when the camera is over 10 m
    // from 47, moves over 1 m in one frame, or its forward jumps by more than max(5 deg, 3x the turn the input explains).
    // Hard lock fix: "the input" is the largest turn reported this frame or the 2 before (scratch model: with 1 frame
    // back, fast locks at 3 frames of lag stopped here falsely).
    constexpr float c_MaxCameraToPlayer = 10.f;
    constexpr float c_MaxCameraStep = 1.f;
    constexpr float c_MinCameraJumpDeg = 5.f;
    constexpr float c_CameraJumpFactor = 3.f;
    constexpr float c_TurnedAwayDeg = 0.01f;
    constexpr float c_DegreesPerRadian = 180.f / std::numbers::pi_v<float>;
    // Reactivity readout: a lock is "on target" from the first frame both errors are within this.
    constexpr float c_OnTargetDeg = 1.f;
    const SVector4 c_TargetMarkerColor(0.f, 1.f, 1.f, 1.f);

    // Any thread. Reads at most 48 bytes through the game's pointer, stopping at the first NUL (no strlen on it).
    // Bytes outside printable ASCII become '?', as in ReadActorName. After 47 non-NUL bytes the 48th is read only to see
    // whether the name goes on (review F4); it exists, because the game's string is NUL-terminated.
    ActionName CopyActionName(const char* p_Source) {
        ActionName s_Name;
        uint32_t s_Hash = 2166136261u;
        size_t s_Length = 0;

        while (s_Length < c_ActionNameMaxLength && p_Source[s_Length] != '\0') {
            const auto s_Byte = static_cast<unsigned char>(p_Source[s_Length]);
            const char s_Char = s_Byte >= 0x20 && s_Byte <= 0x7E ? static_cast<char>(s_Byte) : '?';

            s_Name.m_Chars[s_Length++] = s_Char;
            s_Hash = (s_Hash ^ static_cast<unsigned char>(s_Char)) * 16777619u;
        }

        s_Name.m_Length = static_cast<uint32_t>(s_Length);
        s_Name.m_Hash = s_Hash;
        s_Name.m_Truncated = s_Length == c_ActionNameMaxLength && p_Source[s_Length] != '\0';

        return s_Name;
    }

    bool IsSameName(const ActionName& p_Left, const ActionName& p_Right) {
        return p_Left.m_Hash == p_Right.m_Hash && p_Left.m_Length == p_Right.m_Length &&
            std::memcmp(p_Left.m_Chars, p_Right.m_Chars, p_Left.m_Length) == 0;
    }

    // Tick and go: what the detour compares a call's name with while only Aimbot is ticked. Both views are literals, so
    // data() ends in a NUL.
    const ActionName c_DefaultHorizontalAction = CopyActionName(c_DefaultHorizontalName.data());
    const ActionName c_DefaultVerticalAction = CopyActionName(c_DefaultVerticalName.data());

    // Gain persist. Why a gain can't go to or come from the ini, nullptr = it can. The same bounds both ways.
    const char* FindStoredGainProblem(float p_Yaw, float p_Pitch, float p_FovDeg) {
        for (const float s_Gain : { p_Yaw, p_Pitch }) {
            const float s_Size = std::fabs(s_Gain);

            if (!(s_Size >= c_StoredGainMin && s_Size <= c_StoredGainMax)) {
                return "gain not finite, zero or out of range";
            }
        }

        if (!(p_FovDeg >= c_StoredFovMin && p_FovDeg <= c_StoredFovMax)) {
            return "render FOV unknown or out of range";
        }

        return nullptr;
    }

    // A look name the ini line holds and gives back unchanged: letters, digits and '_', short enough not to truncate.
    bool IsStorableName(std::string_view p_Name) {
        return !p_Name.empty() && p_Name.size() <= c_ActionNameMaxLength &&
            std::ranges::all_of(p_Name, [](char p_Char) {
                return (p_Char >= 'a' && p_Char <= 'z') || (p_Char >= 'A' && p_Char <= 'Z') ||
                    (p_Char >= '0' && p_Char <= '9') || p_Char == '_';
            });
    }

    bool ReadWholeFloat(std::string_view p_Text, float& p_Value) {
        const char* s_End = p_Text.data() + p_Text.size();
        const auto [s_Stop, s_Error] = std::from_chars(p_Text.data(), s_End, p_Value);
        return s_Error == std::errc() && s_Stop == s_End;
    }

    struct StoredGain {
        uint32_t m_PeTimestamp = 0;
        float m_Yaw = c_NotMeasured;
        float m_Pitch = c_NotMeasured;
        float m_FovDeg = c_NotMeasured;
        std::string_view m_Horizontal;
        std::string_view m_Vertical;
    };

    // Gain persist: the ini line into its fields (views into p_Line). Why it can't be read, nullptr = it was. Values are
    // only read here; FindStoredGainProblem and IsStorableName check them.
    const char* ParseStoredGain(std::string_view p_Line, StoredGain& p_Out) {
        std::array<std::string_view, c_GainFields> s_Fields;
        size_t s_Count = 0;
        size_t s_Start = 0;

        while (true) {
            if (s_Count == s_Fields.size()) {
                return "unreadable line (too many fields)";
            }

            const size_t s_Bar = p_Line.find('|', s_Start);
            s_Fields[s_Count++] = p_Line.substr(s_Start, s_Bar == std::string_view::npos ? s_Bar : s_Bar - s_Start);

            if (s_Bar == std::string_view::npos) {
                break;
            }

            s_Start = s_Bar + 1;
        }

        if (s_Fields[0] != c_GainFormat) {
            return "written by another version of the mod";
        }

        if (s_Count != c_GainFields) {
            return "unreadable line (too few fields)";
        }

        const std::string_view s_Build = s_Fields[1];
        const char* s_BuildEnd = s_Build.data() + s_Build.size();
        const auto [s_BuildStop, s_BuildError] = std::from_chars(s_Build.data(), s_BuildEnd, p_Out.m_PeTimestamp, 16);

        if (s_BuildError != std::errc() || s_BuildStop != s_BuildEnd || !ReadWholeFloat(s_Fields[2], p_Out.m_Yaw) ||
            !ReadWholeFloat(s_Fields[3], p_Out.m_Pitch) || !ReadWholeFloat(s_Fields[4], p_Out.m_FovDeg)) {
            return "unreadable line (a number doesn't read)";
        }

        p_Out.m_Horizontal = s_Fields[5];
        p_Out.m_Vertical = s_Fields[6];
        return nullptr;
    }

    // Tick and go. Why a u_ref can't go to or come from the ini, nullptr = it can. The same bounds both ways.
    const char* FindStoredURefProblem(float p_URef) {
        return p_URef >= c_StoredURefMin && p_URef <= c_StoredURefMax ? nullptr
                                                                       : "u_ref not finite or out of range (0.5 to 120)";
    }

    struct StoredURefLine {
        uint32_t m_PeTimestamp = 0;
        float m_Value = c_NotMeasured;
        std::string_view m_Name;
    };

    // Tick and go: the ini line into its fields (views into p_Line), the way ParseStoredGain reads the gain's. Why it
    // can't be read, nullptr = it was. FindStoredURefProblem and IsStorableName check the values.
    const char* ParseStoredURef(std::string_view p_Line, StoredURefLine& p_Out) {
        std::array<std::string_view, c_URefFields> s_Fields;
        size_t s_Count = 0;
        size_t s_Start = 0;

        while (true) {
            if (s_Count == s_Fields.size()) {
                return "unreadable line (too many fields)";
            }

            const size_t s_Bar = p_Line.find('|', s_Start);
            s_Fields[s_Count++] = p_Line.substr(s_Start, s_Bar == std::string_view::npos ? s_Bar : s_Bar - s_Start);

            if (s_Bar == std::string_view::npos) {
                break;
            }

            s_Start = s_Bar + 1;
        }

        if (s_Fields[0] != c_URefFormat) {
            return "written by another version of the mod";
        }

        if (s_Count != c_URefFields) {
            return "unreadable line (too few fields)";
        }

        const std::string_view s_Build = s_Fields[1];
        const char* s_BuildEnd = s_Build.data() + s_Build.size();
        const auto [s_BuildStop, s_BuildError] = std::from_chars(s_Build.data(), s_BuildEnd, p_Out.m_PeTimestamp, 16);

        if (s_BuildError != std::errc() || s_BuildStop != s_BuildEnd || !ReadWholeFloat(s_Fields[2], p_Out.m_Value)) {
            return "unreadable line (a number doesn't read)";
        }

        p_Out.m_Name = s_Fields[3];
        return nullptr;
    }

    const char* URefSourceName(URefSource p_Source) {
        switch (p_Source) {
            case URefSource::Stored: return "stored";
            case URefSource::Live: return "measured live";
            default: return "none";
        }
    }

    // NaN never replaces the stored value: the comparison is false.
    void StoreMax(std::atomic<float>& p_Target, float p_Value) {
        float s_Current = p_Target.load(std::memory_order_relaxed);

        while (p_Value > s_Current &&
            !p_Target.compare_exchange_weak(s_Current, p_Value, std::memory_order_relaxed)) {}
    }

    uint64_t PackLookOutput(uint32_t p_Sequence, float p_Delta) {
        return static_cast<uint64_t>(p_Sequence) << 32 | std::bit_cast<uint32_t>(p_Delta);
    }

    // Any thread. Review A5: the publish's delta the first time any call takes it for this axis, 0 after that (and for
    // a cleared output). The exchange makes "first" hold across threads. Counts each publish taken.
    float TakeLookOutput(
        const std::atomic<uint64_t>& p_Output, std::atomic<uint32_t>& p_Taken, std::atomic<uint32_t>& p_Hits
    ) {
        const uint64_t s_Packed = p_Output.load();
        const auto s_Sequence = static_cast<uint32_t>(s_Packed >> 32);

        if (s_Sequence == 0 || p_Taken.exchange(s_Sequence) == s_Sequence) {
            return 0.f;
        }

        p_Hits.fetch_add(1, std::memory_order_relaxed);
        return std::bit_cast<float>(static_cast<uint32_t>(s_Packed));
    }

    bool IsHistoryLookName(std::string_view p_Name) {
        return std::ranges::find(c_HistoryLookNames, p_Name) != std::end(c_HistoryLookNames);
    }

    struct ActorCandidate {
        ZActor* m_Actor;
        SVector3 m_Position;
        float m_Distance;
    };

    bool IsFinite(const SVector3& p_Vector) {
        return std::isfinite(p_Vector.x) && std::isfinite(p_Vector.y) && std::isfinite(p_Vector.z);
    }

    // Transforms are read straight from ZSpatialEntity::m_mTransform. GetObjectToWorldMatrix() would call the
    // game's cache refresh when the dirty bit is set, which writes game memory; the cached value can lag one update.
    void ReadPlayer(ProbeSnapshot& p_Snapshot) {
        const auto s_Player = SDK()->GetLocalPlayer();

        if (!s_Player) {
            return;
        }

        const auto* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();

        if (!s_Spatial) {
            return;
        }

        p_Snapshot.m_HasPlayer = true;
        p_Snapshot.m_PlayerPosition = s_Spatial->m_mTransform.Trans;
    }

    void ReadCamera(ProbeSnapshot& p_Snapshot) {
        // Conventions, read from the SDK source (not yet confirmed in-game):
        // - Units are metres. World Z is up: DebugMod.cpp:206-209 puts head labels at the top of the bounds on z.
        // - m_mTransform (SMatrix43) stores the object's local axes in world space as rows XAxis, YAxis, ZAxis plus
        //   Trans, applied to row vectors (SMatrix::WVectorTransform in ZMath.h).
        // - Camera local axes: X = right, Y = up, Z = backward, so forward = -ZAxis and up = +YAxis. Sources:
        //   ZMath.h:665-669 names the camera rows CameraRight, CameraUp, CameraBackward; DirectXTKRenderer.cpp:110-115
        //   builds the render camera-to-world matrix from rows right, up, -cameraFwd; Noclip.cpp:109 moves forward
        //   along -ZAxis (its "Up" alias).
        // - Right-handed: right x up = backward. ViewFrustum.cpp:30 rebuilds the projection with
        //   MatrixPerspectiveFovRH. The determinant of the 3x3 is shown: about +1 means a right-handed rotation.
        // - Assumes a finite matrix with a non-zero Z axis. Otherwise the camera is reported invalid for this update:
        //   no forward vector, no distances, and nothing is divided by a near-zero length.
        const ZCameraEntity* s_Camera = Functions::GetCurrentCamera->Call();

        if (!s_Camera) {
            return;
        }

        const SMatrix43& s_Transform = s_Camera->m_mTransform;
        const float s_ZAxisLength = s_Transform.ZAxis.Length();

        if (!IsFinite(s_Transform.XAxis) || !IsFinite(s_Transform.YAxis) || !IsFinite(s_Transform.ZAxis) ||
            !IsFinite(s_Transform.Trans) || !std::isfinite(s_ZAxisLength)) {
            p_Snapshot.m_CameraProblem = "camera matrix is not finite";
            return;
        }

        if (s_ZAxisLength < c_MinAxisLength) {
            p_Snapshot.m_CameraProblem = "camera Z axis has zero length";
            return;
        }

        p_Snapshot.m_CameraProblem = nullptr;
        p_Snapshot.m_CameraPosition = s_Transform.Trans;
        p_Snapshot.m_CameraForward = -s_Transform.ZAxis / s_ZAxisLength;
        p_Snapshot.m_CameraZAxisLength = s_ZAxisLength;
        p_Snapshot.m_CameraDeterminant = s_Transform.XAxis.Cross(s_Transform.YAxis).Dot(s_Transform.ZAxis);
    }

    // Reads m_sActorName by reference: copying a ZString bumps the game's refcount.
    // Keeps printable ASCII only: the marker font (DrawText2D) has no other glyphs and no default character, and
    // DirectXTK throws on a missing glyph, which would crash the render thread on a garbage name.
    std::string ReadActorName(const ZActor& p_Actor) {
        const ZString& s_Name = p_Actor.m_sActorName;

        if (!s_Name.c_str()) {
            return {};
        }

        std::string s_Result(s_Name.c_str(), std::min<size_t>(s_Name.size(), c_MaxNameLength));
        std::ranges::replace_if(
            s_Result,
            [](char p_Char) {
                const auto s_Byte = static_cast<unsigned char>(p_Char);
                return s_Byte < 0x20 || s_Byte > 0x7E;
            },
            '?'
        );

        return s_Result;
    }

    // Uses the entry's own entity ref instead of the GetID() virtual call.
    const ZSpatialEntity* FindActorSpatial(const TEntityRef<ZActor>& p_Entry) {
        if (!p_Entry.m_pInterfaceRef) {
            return nullptr;
        }

        return p_Entry.m_entityRef.QueryInterface<ZSpatialEntity>();
    }

    std::vector<ActorCandidate> FindActorCandidates(const ZActorManager& p_Manager, ProbeSnapshot& p_Snapshot) {
        const auto& s_Actors = p_Manager.m_activatedActors;
        const size_t s_Count = std::min(s_Actors.size(), s_Actors.capacity());

        std::vector<ActorCandidate> s_Candidates;
        s_Candidates.reserve(s_Count);

        for (size_t i = 0; i < s_Count; ++i) {
            const auto& s_Entry = s_Actors[i];
            const ZSpatialEntity* s_Spatial = FindActorSpatial(s_Entry);

            if (!s_Spatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
                ++p_Snapshot.m_SkippedActorCount;
                continue;
            }

            const SVector3 s_Position = s_Spatial->m_mTransform.Trans;
            const float s_Distance = p_Snapshot.HasCamera()
                                         ? (s_Position - p_Snapshot.m_CameraPosition).Length()
                                         : 0.f;

            s_Candidates.push_back({ s_Entry.m_pInterfaceRef, s_Position, s_Distance });
        }

        return s_Candidates;
    }

    void ReadActors(ProbeSnapshot& p_Snapshot) {
        const ZActorManager* s_Manager = Globals::ActorManager;

        if (!s_Manager) {
            return;
        }

        p_Snapshot.m_HasActorManager = true;
        p_Snapshot.m_ActorArraySize = s_Manager->m_activatedActors.m_nSize;

        if (Globals::NextActorId) {
            p_Snapshot.m_NextActorId = *Globals::NextActorId;
        }

        auto s_Candidates = FindActorCandidates(*s_Manager, p_Snapshot);
        const size_t s_RowCount = std::min(s_Candidates.size(), c_MaxActorRows);

        p_Snapshot.m_ValidActorCount = s_Candidates.size();

        if (p_Snapshot.HasCamera()) {
            std::ranges::partial_sort(
                s_Candidates, s_Candidates.begin() + s_RowCount,
                [](const ActorCandidate& a, const ActorCandidate& b) { return a.m_Distance < b.m_Distance; }
            );
        }

        for (size_t i = 0; i < s_RowCount; ++i) {
            const ActorCandidate& s_Candidate = s_Candidates[i];

            p_Snapshot.m_NearestActors.push_back(
                {
                    ReadActorName(*s_Candidate.m_Actor),
                    s_Candidate.m_Actor->IsAlive(),
                    s_Candidate.m_Position,
                    s_Candidate.m_Distance
                }
            );
        }
    }

    // Game thread. The player's spatial entity, if it has a finite position. Valid only inside this frame's call.
    const ZSpatialEntity* ReadPlayerSpatial() {
        const auto s_Player = SDK()->GetLocalPlayer();

        if (!s_Player) {
            return nullptr;
        }

        const auto* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();

        if (!s_Spatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
            return nullptr;
        }

        return s_Spatial;
    }

    bool IsNudgeActive(NudgePhase p_Phase) {
        return p_Phase == NudgePhase::Settling || p_Phase == NudgePhase::CalibrateYaw ||
            p_Phase == NudgePhase::CalibratePitch || p_Phase == NudgePhase::ClosedLoop;
    }

    bool IsAimbotActive(AimbotPhase p_Phase) {
        return p_Phase == AimbotPhase::Settling || p_Phase == AimbotPhase::Calibrating ||
            p_Phase == AimbotPhase::Tracking || p_Phase == AimbotPhase::Waiting;
    }

    const char* AimbotPhaseName(AimbotPhase p_Phase) {
        switch (p_Phase) {
            case AimbotPhase::Settling: return "settling";
            case AimbotPhase::Calibrating: return "calibrating";
            case AimbotPhase::Tracking: return "tracking";
            case AimbotPhase::Waiting: return "waiting";
            case AimbotPhase::Stopped: return "stopped";
            default: return "idle";
        }
    }

    const char* NudgePhaseName(NudgePhase p_Phase) {
        switch (p_Phase) {
            case NudgePhase::Settling: return "settling";
            case NudgePhase::CalibrateYaw: return "calibrating horizontal";
            case NudgePhase::CalibratePitch: return "calibrating vertical";
            case NudgePhase::ClosedLoop: return "closed loop";
            case NudgePhase::Stopped: return "stopped";
            default: return "idle";
        }
    }

    // Into [-180, 180].
    float WrapDegrees(float p_Angle) {
        return std::remainder(p_Angle, 360.f);
    }

    // atan2 of |cross| and dot stays accurate for the 0.05 deg steps the settle check compares; acos would not.
    float AngleBetweenDeg(const SVector3& p_First, const SVector3& p_Second) {
        return std::atan2(p_First.Cross(p_Second).Length(), p_First.Dot(p_Second)) * c_DegreesPerRadian;
    }

    // Game thread. The probe's camera read (ReadCamera, same conventions: metres, world Z up, forward = -ZAxis,
    // right = XAxis), plus spec section 4's validity rules: small roll (|right.z| < 0.1) and pitch within 80 deg.
    std::optional<CameraPose> ReadCameraPose(const char*& p_Problem) {
        const ZCameraEntity* s_Camera = Functions::GetCurrentCamera->Call();

        if (!s_Camera) {
            p_Problem = "no camera";
            return std::nullopt;
        }

        const SMatrix43& s_Transform = s_Camera->m_mTransform;
        const float s_ZAxisLength = s_Transform.ZAxis.Length();
        const float s_XAxisLength = s_Transform.XAxis.Length();

        if (!IsFinite(s_Transform.XAxis) || !IsFinite(s_Transform.ZAxis) || !IsFinite(s_Transform.Trans) ||
            !std::isfinite(s_ZAxisLength) || !std::isfinite(s_XAxisLength)) {
            p_Problem = "camera matrix is not finite";
            return std::nullopt;
        }

        if (s_ZAxisLength < c_MinAxisLength || s_XAxisLength < c_MinAxisLength) {
            p_Problem = "camera axis has zero length";
            return std::nullopt;
        }

        const SVector3 s_Forward = -s_Transform.ZAxis / s_ZAxisLength;
        const SVector3 s_Right = s_Transform.XAxis / s_XAxisLength;

        if (!(std::fabs(s_Right.z) < c_MaxCameraRollZ)) {
            p_Problem = "camera roll too large";
            return std::nullopt;
        }

        const float s_Pitch = std::asin(std::clamp(s_Forward.z, -1.f, 1.f)) * c_DegreesPerRadian;

        if (!(std::fabs(s_Pitch) <= c_MaxCameraPitchDeg)) {
            p_Problem = "camera pitch beyond 80 deg";
            return std::nullopt;
        }

        return CameraPose {
            s_Transform.Trans,
            s_Forward,
            std::atan2(s_Forward.y, s_Forward.x) * c_DegreesPerRadian,
            s_Pitch,
            std::atan2(s_Right.y, s_Right.x) * c_DegreesPerRadian,
            reinterpret_cast<uintptr_t>(s_Camera)
        };
    }

    // 10 m along the forward turned 5 deg toward the camera's right (about world Z) and 3 deg up. "Right" is the side
    // the camera's own X axis points to, so no handedness or sign convention is assumed.
    SVector3 MakeNudgeTarget(const CameraPose& p_Pose) {
        const float s_RightSign = WrapDegrees(p_Pose.m_RightYaw - p_Pose.m_Yaw) < 0.f ? -1.f : 1.f;
        const float s_Yaw = (p_Pose.m_Yaw + s_RightSign * c_TargetYawOffsetDeg) / c_DegreesPerRadian;
        const float s_Pitch = (p_Pose.m_Pitch + c_TargetPitchOffsetDeg) / c_DegreesPerRadian;
        const SVector3 s_Direction(
            std::cos(s_Pitch) * std::cos(s_Yaw), std::cos(s_Pitch) * std::sin(s_Yaw), std::sin(s_Pitch)
        );

        return p_Pose.m_Position + s_Direction * c_TargetDistance;
    }

    struct AimError {
        float m_Yaw;
        float m_Pitch;
    };

    // Spec section 4: target yaw/pitch of d = P - C, yaw error wrapped. Recomputed every frame from the current camera
    // position, because the camera orbits a pivot near 47 and moves as it turns.
    std::optional<AimError> ComputeAimError(const CameraPose& p_Pose, const SVector3& p_Target) {
        const SVector3 s_Offset = p_Target - p_Pose.m_Position;
        const float s_Distance = s_Offset.Length();

        if (!(s_Distance > c_MinTargetDistance)) {
            return std::nullopt;
        }

        const float s_TargetYaw = std::atan2(s_Offset.y, s_Offset.x) * c_DegreesPerRadian;
        const float s_TargetPitch = std::asin(std::clamp(s_Offset.z / s_Distance, -1.f, 1.f)) * c_DegreesPerRadian;

        return AimError { WrapDegrees(s_TargetYaw - p_Pose.m_Yaw), s_TargetPitch - p_Pose.m_Pitch };
    }

    enum class CalibrationOutcome {
        Running,
        Done,
        NotConsumed,
    };

    // One frame of a calibration: what to publish, and whether it finished.
    struct CalibrationStep {
        CalibrationOutcome m_Outcome = CalibrationOutcome::Running;
        float m_Horizontal = 0.f;
        float m_Vertical = 0.f;
    };

    void RestartCalibrationStage(CalibrationRun& p_Run, CalibrationStage p_Stage, const CameraPose& p_Pose) {
        p_Run.m_Stage = p_Stage;
        p_Run.m_Frame = 0;
        p_Run.m_StartYaw = p_Pose.m_Yaw;
        p_Run.m_StartPitch = p_Pose.m_Pitch;
    }

    // Game thread. The first StepCalibrationRun call belongs to the same frame.
    void BeginCalibrationRun(CalibrationRun& p_Run, const CameraPose& p_Pose, float p_URef) {
        p_Run = CalibrationRun {};
        p_Run.m_Pulse = c_CalibrationPulseScale * p_URef;
        RestartCalibrationStage(p_Run, CalibrationStage::Drift, p_Pose);
    }

    // The camera's change since the current stage started: on the axis being calibrated, and on the other one.
    std::pair<float, float> FindCalibrationChange(const CalibrationRun& p_Run, const CameraPose& p_Pose) {
        const float s_YawChange = WrapDegrees(p_Pose.m_Yaw - p_Run.m_StartYaw);
        const float s_PitchChange = p_Pose.m_Pitch - p_Run.m_StartPitch;

        return p_Run.m_IsPitch ? std::pair { s_PitchChange, s_YawChange } : std::pair { s_YawChange, s_PitchChange };
    }

    // Game thread, once per frame. Spec section 4 with review F1 and F2, per axis (yaw, then pitch):
    // 3 frames of 0 to measure the drift; up to 6 frames of 0.5 u_ref, ended early once the axis turned 2 deg;
    // 3 frames of 0 so a camera that answers late still shows the whole turn; then
    // gain = (turn - drift * frames) / input the game received. The gain carries the sign, so nothing is assumed about
    // which way a positive value turns or whether the user inverted Y.
    CalibrationStep StepCalibrationRun(CalibrationRun& p_Run, const CameraPose& p_Pose, const LookFrame& p_Look) {
        AxisCalibration& s_Axis = p_Run.m_IsPitch ? p_Run.m_Pitch : p_Run.m_Yaw;

        p_Run.m_UserInput = std::max(p_Run.m_UserInput, p_Look.m_UserInput);

        // The input reported this frame went to the game since the last frame, so it belongs to the pulse or settle.
        if (p_Run.m_Stage != CalibrationStage::Drift) {
            s_Axis.m_Input += p_Run.m_IsPitch ? p_Look.m_ConsumedVertical : p_Look.m_ConsumedHorizontal;
        }

        if (p_Run.m_Stage == CalibrationStage::Drift) {
            if (p_Run.m_Frame < c_DriftFrames) {
                ++p_Run.m_Frame;
                return {};
            }

            s_Axis.m_DriftPerFrame = FindCalibrationChange(p_Run, p_Pose).first / static_cast<float>(c_DriftFrames);
            RestartCalibrationStage(p_Run, CalibrationStage::Pulse, p_Pose);
        }

        if (p_Run.m_Stage == CalibrationStage::Pulse) {
            const float s_Turn = FindCalibrationChange(p_Run, p_Pose).first;

            if (p_Run.m_Frame < c_CalibrationPulseFrames && !(std::fabs(s_Turn) >= c_PulseStopDeg)) {
                ++p_Run.m_Frame;

                return CalibrationStep {
                    CalibrationOutcome::Running, p_Run.m_IsPitch ? 0.f : p_Run.m_Pulse,
                    p_Run.m_IsPitch ? p_Run.m_Pulse : 0.f
                };
            }

            // The settle keeps the pulse's start angles: the turn is measured from the first pulse frame.
            s_Axis.m_PulseFrames = p_Run.m_Frame;
            p_Run.m_Stage = CalibrationStage::Settle;
            p_Run.m_Frame = 0;
        }

        if (p_Run.m_Frame < c_CalibrationSettleFrames) {
            ++p_Run.m_Frame;
            return {};
        }

        const auto [s_Turn, s_Cross] = FindCalibrationChange(p_Run, p_Pose);
        const float s_Frames = static_cast<float>(s_Axis.m_PulseFrames + c_CalibrationSettleFrames);
        const float s_Threshold = std::max(
            c_NotConsumedDeg, c_NotConsumedDriftFactor * std::fabs(s_Axis.m_DriftPerFrame) *
                                  static_cast<float>(c_MaxPulseAndSettleFrames)
        );

        s_Axis.m_Turn = s_Turn;
        s_Axis.m_Cross = s_Cross;
        s_Axis.m_CorrectedTurn = s_Turn - s_Axis.m_DriftPerFrame * s_Frames;
        s_Axis.m_Gain = s_Axis.m_CorrectedTurn / s_Axis.m_Input;

        if (!(std::fabs(s_Axis.m_CorrectedTurn) >= s_Threshold) || !std::isfinite(s_Axis.m_Gain) ||
            s_Axis.m_Gain == 0.f) {
            s_Axis.m_Gain = c_NotMeasured;
            return CalibrationStep { CalibrationOutcome::NotConsumed };
        }

        if (p_Run.m_IsPitch) {
            return CalibrationStep { CalibrationOutcome::Done };
        }

        // This frame is the pitch drift's first.
        p_Run.m_IsPitch = true;
        RestartCalibrationStage(p_Run, CalibrationStage::Drift, p_Pose);

        return StepCalibrationRun(p_Run, p_Pose, LookFrame {});
    }

    // Hard lock fix, aimbot only (the nudge test keeps StepCalibrationRun): both axes at once, 8 frames shorter. 2 frames
    // of 0 (c_CalibrationQuietFrames); 3 frames of 0 for both drifts; each axis gets 0.5 u_ref a frame until 6 frames or
    // a 2 deg turn on that axis (F1, off for good per axis); 3 frames of 0 once both stopped; then each gain as in
    // StepCalibrationRun, over the frames since the first pulse frame. The input counted is what the game took: ours
    // and, with the hard lock off, the user's own (review A3). Starts in the Quiet stage.
    CalibrationStep StepBothAxesCalibration(CalibrationRun& p_Run, const CameraPose& p_Pose, const LookFrame& p_Look) {
        p_Run.m_UserInput = std::max(p_Run.m_UserInput, p_Look.m_UserInput);

        if (p_Run.m_Stage == CalibrationStage::Pulse || p_Run.m_Stage == CalibrationStage::Settle) {
            p_Run.m_Yaw.m_Input += p_Look.m_ConsumedHorizontal + p_Look.m_UserHorizontal;
            p_Run.m_Pitch.m_Input += p_Look.m_ConsumedVertical + p_Look.m_UserVertical;
        }

        if (p_Run.m_Stage == CalibrationStage::Quiet) {
            if (p_Run.m_Frame < c_CalibrationQuietFrames) {
                ++p_Run.m_Frame;
                return {};
            }

            RestartCalibrationStage(p_Run, CalibrationStage::Drift, p_Pose);
        }

        const float s_YawChange = WrapDegrees(p_Pose.m_Yaw - p_Run.m_StartYaw);
        const float s_PitchChange = p_Pose.m_Pitch - p_Run.m_StartPitch;

        if (p_Run.m_Stage == CalibrationStage::Drift) {
            if (p_Run.m_Frame < c_DriftFrames) {
                ++p_Run.m_Frame;
                return {};
            }

            p_Run.m_Yaw.m_DriftPerFrame = s_YawChange / static_cast<float>(c_DriftFrames);
            p_Run.m_Pitch.m_DriftPerFrame = s_PitchChange / static_cast<float>(c_DriftFrames);
            RestartCalibrationStage(p_Run, CalibrationStage::Pulse, p_Pose);
            return StepBothAxesCalibration(p_Run, p_Pose, LookFrame {});
        }

        if (p_Run.m_Stage == CalibrationStage::Pulse) {
            p_Run.m_YawPulsing = p_Run.m_YawPulsing && p_Run.m_Yaw.m_PulseFrames < c_CalibrationPulseFrames &&
                !(std::fabs(s_YawChange) >= c_PulseStopDeg);
            p_Run.m_PitchPulsing = p_Run.m_PitchPulsing && p_Run.m_Pitch.m_PulseFrames < c_CalibrationPulseFrames &&
                !(std::fabs(s_PitchChange) >= c_PulseStopDeg);

            if (p_Run.m_YawPulsing || p_Run.m_PitchPulsing) {
                p_Run.m_Yaw.m_PulseFrames += p_Run.m_YawPulsing ? 1 : 0;
                p_Run.m_Pitch.m_PulseFrames += p_Run.m_PitchPulsing ? 1 : 0;

                return CalibrationStep {
                    CalibrationOutcome::Running, p_Run.m_YawPulsing ? p_Run.m_Pulse : 0.f,
                    p_Run.m_PitchPulsing ? p_Run.m_Pulse : 0.f
                };
            }

            // The settle keeps the pulse's start angles: the turn is measured from the first pulse frame.
            p_Run.m_Stage = CalibrationStage::Settle;
            p_Run.m_Frame = 0;
        }

        if (p_Run.m_Frame < c_CalibrationSettleFrames) {
            ++p_Run.m_Frame;
            return {};
        }

        const float s_Frames = static_cast<float>(
            std::max(p_Run.m_Yaw.m_PulseFrames, p_Run.m_Pitch.m_PulseFrames) + c_CalibrationSettleFrames
        );
        const auto s_Measure = [s_Frames](AxisCalibration& p_Axis, float p_Turn) {
            const float s_Threshold = std::max(
                c_NotConsumedDeg, c_NotConsumedDriftFactor * std::fabs(p_Axis.m_DriftPerFrame) *
                                      static_cast<float>(c_MaxPulseAndSettleFrames)
            );

            p_Axis.m_Turn = p_Turn;
            p_Axis.m_CorrectedTurn = p_Turn - p_Axis.m_DriftPerFrame * s_Frames;
            p_Axis.m_Gain = p_Axis.m_CorrectedTurn / p_Axis.m_Input;

            if (!(std::fabs(p_Axis.m_CorrectedTurn) >= s_Threshold) || !std::isfinite(p_Axis.m_Gain) ||
                p_Axis.m_Gain == 0.f) {
                p_Axis.m_Gain = c_NotMeasured;
                return false;
            }

            return true;
        };

        if (!s_Measure(p_Run.m_Yaw, s_YawChange) || !s_Measure(p_Run.m_Pitch, s_PitchChange)) {
            return CalibrationStep { CalibrationOutcome::NotConsumed };
        }

        return CalibrationStep { CalibrationOutcome::Done };
    }

    // Spec section 4 with review F1: u = clamp(k e / g) per axis, the limit being the smaller of u_ref and the input
    // that turns 0.5 deg. The gain is finite and non-zero (checked by the calibration).
    float ComputeLookOutput(float p_Strength, float p_Error, float p_Gain, float p_URef) {
        const float s_Limit = std::min(p_URef, c_MaxFrameTurnDeg / std::fabs(p_Gain));

        return std::clamp(p_Strength * p_Error / p_Gain, -s_Limit, s_Limit);
    }

    enum class ProgressVerdict {
        None, // no window finished this frame, or it was skipped
        Fine,
        NotConsumed, // turned under 10% of the expected turn
        GainOff, // turned under 40% or over the upper bound of it: the gain no longer fits
    };

    void BeginProgressWindow(ProgressWindow& p_Window, const CameraPose& p_Pose, int p_Length = c_ProgressFrames) {
        p_Window.m_Frames = 0;
        p_Window.m_Length = p_Length;
        p_Window.m_OurPath = 0.f;
        p_Window.m_StartYaw = p_Pose.m_Yaw;
        p_Window.m_StartPitch = p_Pose.m_Pitch;
        p_Window.m_ExpectedYaw = 0.f;
        p_Window.m_ExpectedPitch = 0.f;
        p_Window.m_UserPath = 0.f;
        p_Window.m_Disturbed = false;
    }

    // Game thread, every frame of output, from the frame BeginProgressWindow was called. Input reported on frame m
    // first shows in the pose of frame m + 1 (measured: published on n, taken by the game before n + 1, seen on n + 2),
    // so this frame's input is added after the check and counts toward the window that sees it.
    ProgressVerdict StepProgressWindow(
        ProgressWindow& p_Window, const CameraPose& p_Pose, const LookFrame& p_Look, float p_GainYaw, float p_GainPitch,
        float p_MaxRatio, bool p_Disturbed
    ) {
        ProgressVerdict s_Verdict = ProgressVerdict::None;

        // Before the verdict: a shot read this frame may already show in this pose.
        p_Window.m_Disturbed = p_Window.m_Disturbed || p_Disturbed;

        if (p_Window.m_Frames >= p_Window.m_Length) {
            const float s_ActualYaw = WrapDegrees(p_Pose.m_Yaw - p_Window.m_StartYaw);
            const float s_ActualPitch = p_Pose.m_Pitch - p_Window.m_StartPitch;
            const float s_ExpectedSquared =
                p_Window.m_ExpectedYaw * p_Window.m_ExpectedYaw + p_Window.m_ExpectedPitch * p_Window.m_ExpectedPitch;
            const float s_MinNet = c_ProgressMinNetShare * (p_Window.m_OurPath + p_Window.m_UserPath);

            if (!(p_Window.m_UserPath > p_Window.m_OurPath) && !p_Window.m_Disturbed &&
                s_ExpectedSquared >= c_ProgressMinExpectedDeg * c_ProgressMinExpectedDeg &&
                s_ExpectedSquared >= s_MinNet * s_MinNet) {
                const float s_Ratio =
                    (s_ActualYaw * p_Window.m_ExpectedYaw + s_ActualPitch * p_Window.m_ExpectedPitch) /
                    s_ExpectedSquared;

                p_Window.m_LastRatio = s_Ratio;
                s_Verdict = s_Ratio < c_NotConsumedRatio                      ? ProgressVerdict::NotConsumed
                            : s_Ratio < c_MinGainRatio || s_Ratio > p_MaxRatio ? ProgressVerdict::GainOff
                                                                              : ProgressVerdict::Fine;
            }

            BeginProgressWindow(p_Window, p_Pose);
        }

        // Review A3: the user's own input turns the camera by the same gain, so it counts toward the expected turn.
        p_Window.m_ExpectedYaw += p_GainYaw * (p_Look.m_ConsumedHorizontal + p_Look.m_UserHorizontal);
        p_Window.m_ExpectedPitch += p_GainPitch * (p_Look.m_ConsumedVertical + p_Look.m_UserVertical);
        p_Window.m_OurPath +=
            std::hypot(p_GainYaw * p_Look.m_ConsumedHorizontal, p_GainPitch * p_Look.m_ConsumedVertical);
        p_Window.m_UserPath += std::hypot(p_GainYaw * p_Look.m_UserHorizontal, p_GainPitch * p_Look.m_UserVertical);
        ++p_Window.m_Frames;

        return s_Verdict;
    }

    // Review A1. Game thread, every tracking frame, one axis. A sign is only taken while |error| is above the floor, so
    // frames near zero (dead zone included) neither count nor reset anything; p_Count false (nothing sent lately)
    // follows the sign without counting a change. Returns the changes within the last 16 frames. NaN: no sign.
    int StepSignChanges(SignChanges& p_State, float p_Error, float p_Floor, bool p_Count) {
        p_State.m_Changes = (p_State.m_Changes << 1) & c_OscillationMask;

        if (std::fabs(p_Error) > p_Floor) {
            const int s_Sign = p_Error > 0.f ? 1 : -1;

            if (p_Count && p_State.m_Sign != 0 && s_Sign != p_State.m_Sign) {
                p_State.m_Changes |= 1u;
            }

            p_State.m_Sign = s_Sign;
        }

        return std::popcount(p_State.m_Changes);
    }

    // Lead (fight tracking), game thread. One foot position step of the locked target: metres, world Z up, p_Step finite
    // (both positions passed IsFinite and the 2 m step check). p_Seconds since the last position used; 0 on the lock frame
    // (same position), which adds nothing. An exponential filter (time constant c_LeadFilterSeconds) of step / time,
    // clamped to c_LeadMaxSpeed. A step faster than that starts the estimate over at 0 (returns true).
    bool StepLeadEstimate(LeadEstimate& p_Lead, const SVector3& p_Step, float p_Seconds) {
        if (!(p_Seconds > 0.f)) {
            return false;
        }

        float s_Weight = p_Seconds / (c_LeadFilterSeconds + p_Seconds);

        if (c_LeadAverageFirstSamples && p_Lead.m_Samples < c_LeadMinSamples) {
            s_Weight = std::max(s_Weight, 1.f / static_cast<float>(p_Lead.m_Samples + 1));
        }

        const SVector3 s_Velocity = p_Lead.m_Velocity + (p_Step / p_Seconds - p_Lead.m_Velocity) * s_Weight;
        const float s_Speed = s_Velocity.Length();

        if (!(p_Step.Length() <= c_LeadMaxSpeed * p_Seconds + c_LeadJumpSlack) || !std::isfinite(s_Speed)) {
            p_Lead.m_Velocity = SVector3();
            p_Lead.m_Samples = 0;
            return true;
        }

        p_Lead.m_Velocity = s_Speed > c_LeadMaxSpeed ? s_Velocity * (c_LeadMaxSpeed / s_Speed) : s_Velocity;
        p_Lead.m_Samples = std::min(p_Lead.m_Samples + 1, c_LeadMinSamples);
        return false;
    }

    // The fixed head point: the foot position plus a fixed height. 47's own head always; an NPC's when its head bone
    // read fails or "Use head bone" is off (wrong for seated, crouched and ragdolled NPCs: the x sits above their head).
    SVector3 HeadPosition(const SVector3& p_Foot, float p_HeadHeight) {
        return p_Foot + SVector3(0.f, 0.f, p_HeadHeight);
    }

    // One head bone read, timed into p_Micros. p_Id is an actor address collected this frame; BoneReader only uses it as
    // a number for checked reads, never as a pointer.
    bool ReadHeadBone(
        BoneReader& p_Bones, uintptr_t p_Id, const SMatrix43& p_World, SVector3& p_Head, BoneFail& p_Why, float& p_Micros
    ) {
        const auto s_Start = std::chrono::steady_clock::now();
        const bool s_Ok = p_Bones.TryGetHeadBone(p_Id, p_World, p_Head, p_Why);
        p_Micros += std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - s_Start).count();
        return s_Ok;
    }

    // Head bone reads for one ChooseTarget pass. No reader: every candidate uses foot + head height (the type check).
    struct BonePass {
        BoneReader* m_Reader = nullptr;
        BoneFailCounts m_Fails {};
        float m_Micros = 0.f;
    };

    // A dead-zone bound in degrees for a target this far from the camera: p_Metres of miss at the target, capped.
    float DeadZoneDeg(float p_Metres, float p_CameraDistance, float p_MaxDeg) {
        return std::min(p_MaxDeg, std::atan(p_Metres / p_CameraDistance) * c_DegreesPerRadian);
    }

    struct TargetChoice {
        const ActorSample* m_Actor = nullptr;
        float m_Angle = 0.f;
        float m_Distance = 0.f;
        int m_Candidates = 0;
        // The picked actor's head joint minus its foot, when its bone read this frame worked: seeds the hold, so a
        // failed read on the lock frame's tracking step is held instead of falling back.
        bool m_HasBone = false;
        SVector3 m_BoneOffset;
    };

    struct Prefiltered {
        uint16_t m_Index;
        float m_Angle;
    };

    // Spec "Target selection". A candidate (alive and finite already, from CollectActors) is 1.5 m to the range from
    // 47, its head at least 1.5 m farther from the camera than 47's own (a target between the camera and 47 would make
    // the orbiting camera turn away from it as it turns toward it), and the angle between the forward and the head is
    // within the FOV half-angle. Smallest angle wins; angles within 0.1 deg are a tie and the nearer actor wins.
    // Head bone: first a prefilter on foot + head height, widened by c_BonePrefilterMetres (the cone by the angle that
    // distance makes at the point); then the head joint of the c_BoneReadsPerFrame prefiltered actors nearest the
    // crosshair (the rest, and any read that fails, keep foot + head height); then the rule above on each one's head
    // point. With the bone off, or every read failing, it is the old rule on the old points.
    TargetChoice ChooseTarget(
        const ActorFrame& p_Actors, const CameraPose& p_Pose, const AimbotSettings& p_Settings, BonePass& p_Bones
    ) {
        TargetChoice s_Best;
        const float s_PlayerCameraDistance =
            (HeadPosition(p_Actors.m_PlayerFoot, p_Settings.m_HeadHeight) - p_Pose.m_Position).Length();
        const bool s_UseBones = p_Bones.m_Reader && p_Settings.m_UseHeadBone;
        const float s_Slack = s_UseBones ? c_BonePrefilterMetres : 0.f;
        std::array<Prefiltered, c_EspMaxTargets> s_List;
        size_t s_ListCount = 0;

        for (size_t i = 0; i < p_Actors.m_Count && i < p_Actors.m_Actors.size(); ++i) {
            const ActorSample& s_Actor = p_Actors.m_Actors[i];
            const float s_Distance = std::sqrt(s_Actor.m_PlayerDistanceSquared);

            if (!(s_Distance >= c_AimbotMinDistance && s_Distance <= p_Settings.m_Range)) {
                continue;
            }

            const SVector3 s_ToHead = HeadPosition(s_Actor.m_Foot, p_Settings.m_HeadHeight) - p_Pose.m_Position;
            const float s_HeadDistance = s_ToHead.Length();

            if (!(s_HeadDistance >= s_PlayerCameraDistance + c_AimbotMinDistance - s_Slack)) {
                continue;
            }

            const float s_Angle = AngleBetweenDeg(p_Pose.m_Forward, s_ToHead);
            const float s_ConeSlack = s_Slack > 0.f ? std::atan(s_Slack / s_HeadDistance) * c_DegreesPerRadian : 0.f;

            if (!(s_Angle <= p_Settings.m_FovDeg + s_ConeSlack)) {
                continue;
            }

            s_List[s_ListCount++] = Prefiltered { static_cast<uint16_t>(i), s_Angle };
        }

        const size_t s_ReadCount = s_UseBones ? std::min(s_ListCount, c_BoneReadsPerFrame) : 0;

        std::partial_sort(
            s_List.begin(), s_List.begin() + s_ReadCount, s_List.begin() + s_ListCount,
            [](const Prefiltered& a, const Prefiltered& b) { return a.m_Angle < b.m_Angle; }
        );

        for (size_t k = 0; k < s_ListCount; ++k) {
            const ActorSample& s_Actor = p_Actors.m_Actors[s_List[k].m_Index];
            const float s_Distance = std::sqrt(s_Actor.m_PlayerDistanceSquared);
            SVector3 s_Head = HeadPosition(s_Actor.m_Foot, p_Settings.m_HeadHeight);
            bool s_HasBone = false;
            SVector3 s_Bone;

            if (k < s_ReadCount) {
                BoneFail s_Why = BoneFail::None;
                s_HasBone =
                    ReadHeadBone(*p_Bones.m_Reader, s_Actor.m_Id, s_Actor.m_World, s_Bone, s_Why, p_Bones.m_Micros);

                if (s_HasBone) {
                    s_Head = s_Bone + SVector3(0.f, 0.f, p_Settings.m_BoneOffsetUp);
                }

                ++p_Bones.m_Fails[static_cast<size_t>(s_Why)];
            }
            else if (s_UseBones) {
                ++p_Bones.m_Fails[static_cast<size_t>(BoneFail::NotRead)];
            }

            const SVector3 s_ToHead = s_Head - p_Pose.m_Position;

            if (!(s_ToHead.Length() >= s_PlayerCameraDistance + c_AimbotMinDistance)) {
                continue;
            }

            const float s_Angle = AngleBetweenDeg(p_Pose.m_Forward, s_ToHead);

            if (!(s_Angle <= p_Settings.m_FovDeg)) {
                continue;
            }

            ++s_Best.m_Candidates;

            const bool s_IsBetter = !s_Best.m_Actor || s_Angle < s_Best.m_Angle - c_AimbotTieDeg ||
                (s_Angle <= s_Best.m_Angle + c_AimbotTieDeg && s_Distance < s_Best.m_Distance);

            if (s_IsBetter) {
                s_Best.m_Actor = &s_Actor;
                s_Best.m_Angle = s_Angle;
                s_Best.m_Distance = s_Distance;
                s_Best.m_HasBone = s_HasBone;
                s_Best.m_BoneOffset = s_HasBone ? s_Bone - s_Actor.m_Foot : SVector3();
            }
        }

        return s_Best;
    }

    enum class TargetState {
        Gone,
        Dead,
        Alive,
    };

    struct TargetRead {
        TargetState m_State = TargetState::Gone;
        SVector3 m_Foot;
        SMatrix43 m_World; // m_Foot is its Trans
    };

    // Game thread. Finds the locked actor again by comparing each live entry's ZActor address with the stored number.
    // The stored number is never dereferenced; the pointer used is the live array's, valid this frame.
    TargetRead ReadLockedTarget(uintptr_t p_Id) {
        const ZActorManager* s_Manager = Globals::ActorManager;

        if (!s_Manager || p_Id == 0) {
            return {};
        }

        const auto& s_Actors = s_Manager->m_activatedActors;
        const size_t s_ActorCount = s_Actors.size();

        if (s_ActorCount > s_Actors.capacity()) {
            return {};
        }

        for (size_t i = 0; i < s_ActorCount; ++i) {
            const auto& s_Entry = s_Actors[i];

            if (reinterpret_cast<uintptr_t>(s_Entry.m_pInterfaceRef) != p_Id) {
                continue;
            }

            const ZSpatialEntity* s_Spatial = FindActorSpatial(s_Entry);

            if (!s_Spatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
                return {};
            }

            if (!s_Entry.m_pInterfaceRef->IsAlive()) {
                return TargetRead { TargetState::Dead };
            }

            return TargetRead { TargetState::Alive, s_Spatial->m_mTransform.Trans, s_Spatial->m_mTransform };
        }

        return {};
    }

    // A pointer the opt-in type check may follow: non-null, 8-byte aligned, inside the x64 user address range. Not a
    // guarantee, only a guard against the obvious bad values.
    bool IsPlausiblePointer(const void* p_Pointer) {
        const auto s_Address = reinterpret_cast<uintptr_t>(p_Pointer);

        return s_Address >= 0x10000 && s_Address <= 0x7FFFFFFFFFFF && s_Address % alignof(void*) == 0;
    }

    // Review A7. All of [p_Address, p_Address + p_Size) lies in one committed region that can be read (no guard or
    // no-access page), per VirtualQuery (kernel32, read-only). A page another thread frees between this and the read
    // can still fault, which is why the type line stays opt-in.
    bool IsReadable(const void* p_Address, size_t p_Size) {
        constexpr DWORD c_ReadableProtect = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        MEMORY_BASIC_INFORMATION s_Info {};

        if (VirtualQuery(p_Address, &s_Info, sizeof(s_Info)) != sizeof(s_Info)) {
            return false;
        }

        const auto s_Start = reinterpret_cast<uintptr_t>(p_Address);
        const auto s_RegionEnd = reinterpret_cast<uintptr_t>(s_Info.BaseAddress) + s_Info.RegionSize;

        return s_Info.State == MEM_COMMIT && (s_Info.Protect & c_ReadableProtect) != 0 &&
            (s_Info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0 && s_Start + p_Size <= s_RegionEnd;
    }

    // Game thread, only for the opt-in "Check actor type read" line; nothing acts on it. NOT CONFIRMED on this
    // install: ZActor::m_rOutfit (0xFF8) -> ZGlobalOutfitKit::m_eActorType (0x108), the read the upstream Editor
    // (Components/Actors.cpp:104-117) and Randomizer use, and ZActor::m_bContractTarget (bit at 0x117A). The actor is
    // found by comparing live entries' addresses with p_Id, as ReadLockedTarget does. Review A7: only runs while the
    // AIMBOT window is open and the line is ticked (UpdateActorTypeCheck), and every byte it reads is checked with
    // IsReadable first; the address math (&member) reads nothing.
    ActorTypeCheck ReadActorType(uintptr_t p_Id) {
        ActorTypeCheck s_Check;
        const ZActorManager* s_Manager = Globals::ActorManager;

        if (!s_Manager || p_Id == 0) {
            return s_Check;
        }

        const auto& s_Actors = s_Manager->m_activatedActors;
        const size_t s_ActorCount = s_Actors.size();

        if (s_ActorCount > s_Actors.capacity()) {
            return s_Check;
        }

        for (size_t i = 0; i < s_ActorCount; ++i) {
            const ZActor* s_Actor = s_Actors[i].m_pInterfaceRef;

            if (reinterpret_cast<uintptr_t>(s_Actor) != p_Id) {
                continue;
            }

            s_Check.m_HasActor = true;

            // m_rOutfit (0xFF8) up to m_nActorRuntimeId (0x119C) covers both ZActor reads, the contract bit included.
            const auto* s_First = reinterpret_cast<const char*>(&s_Actor->m_rOutfit);
            const auto* s_End = reinterpret_cast<const char*>(&s_Actor->m_nActorRuntimeId);
            s_Check.m_ActorReadable = IsReadable(s_First, static_cast<size_t>(s_End - s_First));

            if (!s_Check.m_ActorReadable) {
                return s_Check;
            }

            const ZGlobalOutfitKit* s_Outfit = s_Actor->m_rOutfit.m_pInterfaceRef;

            s_Check.m_ContractTarget = s_Actor->m_bContractTarget;
            s_Check.m_OutfitPlausible = IsPlausiblePointer(s_Outfit) &&
                IsReadable(&s_Outfit->m_eActorType, sizeof(s_Outfit->m_eActorType));

            if (s_Check.m_OutfitPlausible) {
                s_Check.m_ActorType = static_cast<int32_t>(s_Outfit->m_eActorType);
            }

            return s_Check;
        }

        return s_Check;
    }

    const char* ActorTypeName(int32_t p_Type) {
        switch (p_Type) {
            case static_cast<int32_t>(EActorType::eAT_Civilian): return "civilian";
            case static_cast<int32_t>(EActorType::eAT_Guard): return "guard";
            case static_cast<int32_t>(EActorType::eAT_Hitman): return "hitman";
            default: return "?";
        }
    }

    // Render thread. One line for the window and the dump.
    std::string DescribeActorTypeCheck(const ActorTypeCheck& p_Check) {
        if (!p_Check.m_HasActor) {
            return "no actor in the cone";
        }

        if (!p_Check.m_ActorReadable) {
            return std::format(
                "{:.1f} m, {:.1f} deg off: actor bytes at 0xFF8-0x119C not readable, nothing read", p_Check.m_Distance,
                p_Check.m_Angle
            );
        }

        if (!p_Check.m_OutfitPlausible) {
            return std::format(
                "{:.1f} m, {:.1f} deg off: outfit pointer not plausible or not readable, contract target bit {}",
                p_Check.m_Distance, p_Check.m_Angle, p_Check.m_ContractTarget ? "set" : "clear"
            );
        }

        return std::format(
            "{:.1f} m, {:.1f} deg off: actor type {} ({}), contract target bit {}", p_Check.m_Distance,
            p_Check.m_Angle, ActorTypeName(p_Check.m_ActorType), p_Check.m_ActorType,
            p_Check.m_ContractTarget ? "set" : "clear"
        );
    }

    // Settled: the forward moved less than 0.05 deg per frame for 5 frames in a row, or 0.5 s since the press,
    // whichever comes first.
    bool StepSettleCheck(SettleCheck& p_Check, const CameraPose& p_Pose, bool p_TimedOut) {
        const float s_Step = AngleBetweenDeg(p_Check.m_PreviousForward, p_Pose.m_Forward);

        p_Check.m_PreviousForward = p_Pose.m_Forward;
        p_Check.m_StableFrames = s_Step < c_SettleMaxStepDeg ? p_Check.m_StableFrames + 1 : 0;

        return p_Check.m_StableFrames >= c_SettleFrames || p_TimedOut;
    }

    // Review A6. The aimbot's settle: as StepSettleCheck, plus the camera's distance from 47's head point (under 1 cm a
    // frame) and the render FOV (under 0.05 deg a frame) still, and never before 0.3 s since the press. 0.5 s ends it
    // either way. A FOV that can't be read (NaN) doesn't hold it up.
    bool StepAimbotSettleCheck(
        SettleCheck& p_Check, const CameraPose& p_Pose, float p_CameraToPlayer, float p_FovDeg,
        std::chrono::steady_clock::duration p_SincePress
    ) {
        const float s_Step = AngleBetweenDeg(p_Check.m_PreviousForward, p_Pose.m_Forward);
        const float s_DistanceStep = std::fabs(p_CameraToPlayer - p_Check.m_PreviousCameraToPlayer);
        const float s_FovStep = std::fabs(p_FovDeg - p_Check.m_PreviousFovDeg);

        p_Check.m_PreviousForward = p_Pose.m_Forward;
        p_Check.m_PreviousCameraToPlayer = p_CameraToPlayer;
        p_Check.m_PreviousFovDeg = p_FovDeg;

        const bool s_Still = s_Step < c_SettleMaxStepDeg && s_DistanceStep < c_SettleMaxCameraStep &&
            !(s_FovStep >= c_SettleMaxFovStepDeg);
        p_Check.m_StableFrames = s_Still ? p_Check.m_StableFrames + 1 : 0;

        return (p_Check.m_StableFrames >= c_SettleFrames && p_SincePress >= c_AimbotSettleMinTime) ||
            p_SincePress >= c_SettleMaxTime;
    }

    // The stops that end a nudge or an aimbot press at once, in the order they are checked.
    const char* FindStopReason(
        const char* p_ToggleOffReason, bool p_Enabled, bool p_SceneCleared, bool p_FrameGap, bool p_Held,
        bool p_HasFocus
    ) {
        if (!p_Enabled) {
            return p_ToggleOffReason;
        }

        if (p_SceneCleared) {
            return "stopped: scene cleared";
        }

        if (p_FrameGap) {
            return "stopped: game updates paused (pause, menu or loading)";
        }

        // Before the button check: with the panel focused the input manager is off, so the key reads "released" too.
        if (p_HasFocus) {
            return "stopped: SDK UI has focus";
        }

        if (!p_Held) {
            return "stopped: right mouse released";
        }

        return nullptr;
    }

    std::string FormatMeasured(float p_Value, const char* p_Unit) {
        return std::isnan(p_Value) ? std::string("-") : std::format("{:.4g}{}", p_Value, p_Unit);
    }

    // Render thread and dump. The locked target's head point: "bone, head joint 1.52 m above the foot, aimed 1.58 m".
    std::string DescribeHeadPoint(const AimbotResult& p_Result) {
        switch (p_Result.m_HeadSource) {
            case HeadSource::Bone:
                return std::format(
                    "bone, head joint {:.2f} m above the foot, aimed {:.2f} m", p_Result.m_BoneAboveFoot,
                    p_Result.m_AimAboveFoot
                );
            case HeadSource::BoneHeld:
                return std::format(
                    "bone (held, frame {} of {}: {}), head joint {:.2f} m above the foot, aimed {:.2f} m",
                    p_Result.m_HeldFrames, c_BoneHoldFrames, BoneFailName(p_Result.m_HeadFail),
                    p_Result.m_BoneAboveFoot, p_Result.m_AimAboveFoot
                );
            case HeadSource::Fallback:
                if (p_Result.m_HeadFail == BoneFail::None) {
                    return std::format(
                        "fallback, back to the bone after {} good reads in a row ({} so far, joint {:.2f} m above the "
                        "foot), aimed {:.2f} m", c_BoneReturnReads, p_Result.m_GoodReads, p_Result.m_BoneAboveFoot,
                        p_Result.m_AimAboveFoot
                    );
                }

                return std::format(
                    "fallback ({}), foot + head height, aimed {:.2f} m above the foot", BoneFailName(p_Result.m_HeadFail),
                    p_Result.m_AimAboveFoot
                );
            default:
                return "no locked target yet";
        }
    }

    // Render thread and dump. "ok 230, pose busy 2" (reasons with a count only), or "none".
    std::string DescribeFails(const BoneFailCounts& p_Counts) {
        std::string s_Text;

        for (size_t i = 0; i < p_Counts.size(); ++i) {
            if (p_Counts[i] != 0) {
                s_Text += std::format(
                    "{}{} {}", s_Text.empty() ? "" : ", ", BoneFailName(static_cast<BoneFail>(i)), p_Counts[i]
                );
            }
        }

        return s_Text.empty() ? "none" : s_Text;
    }

    // Render thread and dump. Head bone reads per frame, the time inside them, and the build gate.
    std::string DescribeBoneCost(const AimbotResult& p_Result) {
        return std::format(
            "{} last frame ({} page queries), most {} in a frame; {:.1f} us last frame, largest {:.1f} us; VirtualQuery "
            "{} this press; HITMAN3.exe PE 0x{:08X} {}",
            p_Result.m_BoneReadsLastFrame, p_Result.m_BonePageQueriesLast, p_Result.m_BoneReadsMaxFrame,
            p_Result.m_BoneMicrosLast, p_Result.m_BoneMicrosMax, p_Result.m_BoneVirtualQueries,
            p_Result.m_BonePeTimestamp, p_Result.m_BoneRightBuild ? "(right build)" : "(WRONG build, head bone off)"
        );
    }

    // Render thread. "at 1.234 s (0.170 s after the loss)", or "none yet".
    std::string DescribeNextLock(const AimbotSwitch& p_Switch) {
        if (std::isnan(p_Switch.m_NextLockSeconds)) {
            return "none yet";
        }

        return std::format(
            "at {:.3f} s ({:.3f} s after the loss)", p_Switch.m_NextLockSeconds,
            p_Switch.m_NextLockSeconds - p_Switch.m_LostSeconds
        );
    }

    // Render thread and dump, reactivity readout. "+183 ms", or "-" when not reached.
    std::string FormatMs(float p_Ms) {
        return std::isnan(p_Ms) ? std::string("-") : std::format("+{:.0f} ms", p_Ms);
    }

    const char* ReactSourceName(HeadSource p_Source) {
        switch (p_Source) {
            case HeadSource::Bone:
                return "bone";
            case HeadSource::BoneHeld:
                return "bone held";
            case HeadSource::Fallback:
                return "fallback";
            default:
                return "-";
        }
    }

    // One lock: "press, target 1, cached, 12.3 deg off, last shot 340 ms before: lock +0 ms, within 1 deg +183 ms
    // (31 frames, bone), on the head +260 ms, soft start over +210 ms, 1 deg cap cut 12 frames; ended: target died".
    std::string DescribeReactEntry(const ReactEntry& p_Entry) {
        const std::string s_Shot = std::isnan(p_Entry.m_SinceShotMs)
                                       ? std::string("no shot seen")
                                       : std::format("last shot {:.0f} ms before", p_Entry.m_SinceShotMs);
        const std::string s_OnTarget = p_Entry.m_OnTargetFrames < 0
                                           ? std::string("never")
                                           : std::format(
                                                 "{} ({} frames, {})", FormatMs(p_Entry.m_OnTargetMs),
                                                 p_Entry.m_OnTargetFrames, ReactSourceName(p_Entry.m_OnTargetSource)
                                             );

        return std::format(
            "{}, target {}, {}{}{}{}, {:.1f} deg off, {}: lock {}, within {:.0f} deg {}, on the head {}, soft start over "
            "{}, 1 deg cap cut {} frames; {}{}",
            p_Entry.m_Relock ? "re-lock" : "press", p_Entry.m_LockIndex, p_Entry.m_GainSource,
            *p_Entry.m_CacheNote ? " (no cache: " : "", p_Entry.m_CacheNote, *p_Entry.m_CacheNote ? ")" : "",
            p_Entry.m_LockAngle, s_Shot, FormatMs(p_Entry.m_LockMs), c_OnTargetDeg, s_OnTarget, FormatMs(p_Entry.m_OnHeadMs),
            FormatMs(p_Entry.m_SoftStartMs), p_Entry.m_CappedFrames, *p_Entry.m_End ? "ended: " : "running",
            p_Entry.m_End
        );
    }

    // One calibration axis for the window and the log, e.g. "yaw 2.9 deg (drift 0.001 deg/frame, corrected 2.89),
    // pitch 0.01 deg, 4 pulse frames, input 45, gain -0.0645 deg per unit".
    std::string DescribeCalibration(const AxisCalibration& p_Axis, const char* p_TurnName, const char* p_CrossName) {
        return std::format(
            "{} {} (drift {}/frame, corrected {}), {} {}, {} pulse frames, input {:.4g}, gain {} deg per unit",
            p_TurnName, FormatMeasured(p_Axis.m_Turn, " deg"), FormatMeasured(p_Axis.m_DriftPerFrame, " deg"),
            FormatMeasured(p_Axis.m_CorrectedTurn, ""), p_CrossName, FormatMeasured(p_Axis.m_Cross, " deg"),
            p_Axis.m_PulseFrames, p_Axis.m_Input, FormatMeasured(p_Axis.m_Gain, "")
        );
    }

    // Render thread, on a dump button.
    void LogTrace(const std::vector<TraceRow>& p_Trace) {
        Logger::Info(
            "[AimAssist] trace, {} frames (time s | phase | camera yaw pitch deg | error yaw pitch deg | added h v | shot | "
            "camera to 47 m | render FOV deg | mouse ignored by the hard lock):",
            p_Trace.size()
        );

        for (const TraceRow& s_Row : p_Trace) {
            Logger::Info(
                "[AimAssist] {:.3f} | {} | {:.3f} {:.3f} | {} {} | {:.4g} {:.4g} | {} | {} | {} | {:.4g}",
                s_Row.m_Seconds, s_Row.m_Phase, s_Row.m_Yaw, s_Row.m_Pitch, FormatMeasured(s_Row.m_ErrorYaw, ""),
                FormatMeasured(s_Row.m_ErrorPitch, ""), s_Row.m_OutputHorizontal, s_Row.m_OutputVertical,
                s_Row.m_Shot ? "shot" : "-", FormatMeasured(s_Row.m_CameraToPlayer, ""),
                FormatMeasured(s_Row.m_RenderFovDeg, ""), s_Row.m_IgnoredInput
            );
        }
    }

    // Render thread. Only ever stores a finite value inside the slider's range.
    void DrawClampedSlider(
        const char* p_Label, std::atomic<float>& p_Value, float p_Min, float p_Max, const char* p_Format
    ) {
        float s_Value = p_Value.load();

        if (ImGui::SliderFloat(p_Label, &s_Value, p_Min, p_Max, p_Format, ImGuiSliderFlags_AlwaysClamp) &&
            std::isfinite(s_Value)) {
            p_Value.store(std::clamp(s_Value, p_Min, p_Max));
        }
    }

    static_assert(
        sizeof(decltype(ZActorManager::m_activatedActors)::m_data) / sizeof(TEntityRef<ZActor>) == c_EspMaxTargets,
        "EspFrame must hold the whole actor array"
    );

    // Game thread. One pass over the activated actors, in array order, keeping every alive one within p_MaxDistance
    // of the player (feet), for the ESP and the aimbot. Squared distance to the player comes before the IsAlive call.
    // The player's own entity is skipped. No player, camera or valid actor array: empty frame, m_Valid false.
    void CollectActors(float p_MaxDistance, ActorFrame& p_Frame) {
        p_Frame.m_Valid = false;
        p_Frame.m_Count = 0;

        const ZSpatialEntity* s_PlayerSpatial = ReadPlayerSpatial();
        const ZActorManager* s_Manager = Globals::ActorManager;

        if (!s_PlayerSpatial) {
            p_Frame.m_Problem = "no player";
            return;
        }

        if (!Functions::GetCurrentCamera->Call()) {
            p_Frame.m_Problem = "no camera";
            return;
        }

        if (!s_Manager) {
            p_Frame.m_Problem = "no actor manager";
            return;
        }

        const auto& s_Actors = s_Manager->m_activatedActors;
        const size_t s_ActorCount = s_Actors.size();

        if (s_ActorCount > s_Actors.capacity()) {
            p_Frame.m_Problem = "actor array size out of range";
            return;
        }

        const SVector3 s_PlayerPosition = s_PlayerSpatial->m_mTransform.Trans;
        const float s_MaxDistanceSquared = p_MaxDistance * p_MaxDistance;

        p_Frame.m_Valid = true;
        p_Frame.m_Problem = nullptr;
        p_Frame.m_PlayerFoot = s_PlayerPosition;

        for (size_t i = 0; i < s_ActorCount && p_Frame.m_Count < p_Frame.m_Actors.size(); ++i) {
            const auto& s_Entry = s_Actors[i];
            const ZSpatialEntity* s_Spatial = FindActorSpatial(s_Entry);

            // FindActorSpatial returns null when the entry's ZActor pointer is null, so IsAlive below has an actor.
            if (!s_Spatial || s_Spatial == s_PlayerSpatial || !IsFinite(s_Spatial->m_mTransform.Trans)) {
                continue;
            }

            const SVector3 s_Position = s_Spatial->m_mTransform.Trans;
            const SVector3 s_Offset = s_Position - s_PlayerPosition;
            const float s_DistanceSquared = s_Offset.Dot(s_Offset);

            if (!(s_DistanceSquared <= s_MaxDistanceSquared) || !s_Entry.m_pInterfaceRef->IsAlive()) {
                continue;
            }

            p_Frame.m_Actors[p_Frame.m_Count++] = ActorSample {
                s_Position, s_DistanceSquared, reinterpret_cast<uintptr_t>(s_Entry.m_pInterfaceRef),
                s_Spatial->m_mTransform
            };
        }
    }

    std::string FormatVector(const SVector3& p_Vector) {
        return std::format("({:.2f}, {:.2f}, {:.2f})", p_Vector.x, p_Vector.y, p_Vector.z);
    }

    std::optional<SVector2> ProjectToScreen(const SVector3& p_WorldPosition) {
        SVector2 s_Screen;

        if (!SDK()->WorldToScreen(p_WorldPosition, s_Screen)) {
            return std::nullopt;
        }

        return s_Screen;
    }

    std::string FormatScreen(const std::optional<SVector2>& p_Screen) {
        if (!p_Screen) {
            return "off-screen";
        }

        return std::format("({:.0f}, {:.0f})", p_Screen->x, p_Screen->y);
    }

    SVector3 ForwardMarkerPosition(const ProbeSnapshot& p_Snapshot) {
        return p_Snapshot.m_CameraPosition + p_Snapshot.m_CameraForward * c_ForwardMarkerDistance;
    }

    // Render thread. m22 of a perspective projection is cot(fovY / 2). This is the matrix WorldToScreen projects
    // with (DirectXTKRenderer.cpp:118-121), so it is the FOV the markers are drawn with.
    std::optional<float> ReadRenderFovYDeg() {
        const ZRenderManager* s_RenderManager = Globals::RenderManager;

        if (!s_RenderManager || !s_RenderManager->m_pDevice) {
            return std::nullopt;
        }

        const float s_YScale = s_RenderManager->m_pDevice->m_Constants.cameraViewToClip.m22;

        if (!std::isfinite(s_YScale) || s_YScale <= 0.f) {
            return std::nullopt;
        }

        return 2.f * std::atan(1.f / s_YScale) * 180.f / std::numbers::pi_v<float>;
    }

    void AppendCameraLines(const ProbeSnapshot& p_Snapshot, std::vector<std::string>& p_Lines) {
        if (!p_Snapshot.HasCamera()) {
            p_Lines.push_back(std::format("Camera: {}", p_Snapshot.m_CameraProblem));
            return;
        }

        const ImVec2 s_DisplaySize = ImGui::GetIO().DisplaySize;

        p_Lines.push_back("Camera position: " + FormatVector(p_Snapshot.m_CameraPosition));
        p_Lines.push_back(
            std::format(
                "Camera forward: {} (raw |Z| {:.3f}, det {:.3f})",
                FormatVector(p_Snapshot.m_CameraForward),
                p_Snapshot.m_CameraZAxisLength,
                p_Snapshot.m_CameraDeterminant
            )
        );
        p_Lines.push_back(
            std::format(
                "Point 10 m ahead projects to {}, window centre ({:.0f}, {:.0f})",
                FormatScreen(ProjectToScreen(ForwardMarkerPosition(p_Snapshot))),
                s_DisplaySize.x / 2.f,
                s_DisplaySize.y / 2.f
            )
        );
    }

    std::string DescribeActorCounts(const ProbeSnapshot& p_Snapshot) {
        if (!p_Snapshot.m_HasActorManager) {
            return "Actors: no actor data";
        }

        return std::format(
            "Actors: m_activatedActors size {}, NextActorId {}, valid {}, skipped {}",
            p_Snapshot.m_ActorArraySize,
            p_Snapshot.m_NextActorId,
            p_Snapshot.m_ValidActorCount,
            p_Snapshot.m_SkippedActorCount
        );
    }

    std::vector<std::string> DescribeSummary(const ProbeSnapshot& p_Snapshot) {
        std::vector<std::string> s_Lines;

        s_Lines.push_back(
            p_Snapshot.IsLive() ? "Status: live" : "Status: no game update for 0.5 s (main menu, loading or paused)"
        );
        s_Lines.push_back(
            p_Snapshot.m_HasPlayer ? "Player: " + FormatVector(p_Snapshot.m_PlayerPosition) : "Player: no player"
        );

        AppendCameraLines(p_Snapshot, s_Lines);

        const auto s_FovYDeg = ReadRenderFovYDeg();
        s_Lines.push_back(
            s_FovYDeg ? std::format("Vertical FOV (render projection): {:.1f} deg", *s_FovYDeg)
                      : "Vertical FOV: unavailable"
        );
        s_Lines.push_back(DescribeActorCounts(p_Snapshot));

        return s_Lines;
    }

    struct ActorRowText {
        std::string m_Name;
        std::string m_State;
        std::string m_Position;
        std::string m_Distance;
        std::string m_Screen;
    };

    // Spec: without a camera, distance and screen data are skipped.
    ActorRowText DescribeActor(const ProbeActorRow& p_Row, bool p_HasCamera) {
        return {
            p_Row.m_Name.empty() ? "<empty>" : p_Row.m_Name,
            p_Row.m_IsAlive ? "alive" : "dead",
            FormatVector(p_Row.m_Position),
            p_HasCamera ? std::format("{:.2f}", p_Row.m_Distance) : "-",
            p_HasCamera ? FormatScreen(ProjectToScreen(p_Row.m_Position)) : "-"
        };
    }

    void DrawActorTable(const ProbeSnapshot& p_Snapshot) {
        if (p_Snapshot.m_NearestActors.empty()) {
            ImGui::TextUnformatted("Nearest actors: none");
            return;
        }

        ImGui::TextUnformatted(
            p_Snapshot.HasCamera() ? "Nearest actors, by distance to camera:" : "Actors (no camera, array order):"
        );

        if (!ImGui::BeginTable(
            "AimAssistActors", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit
        )) {
            return;
        }

        for (const char* s_Header : { "Name", "State", "Position (m)", "Distance (m)", "Screen (px)" }) {
            ImGui::TableSetupColumn(s_Header);
        }

        ImGui::TableHeadersRow();

        for (const ProbeActorRow& s_Row : p_Snapshot.m_NearestActors) {
            const ActorRowText s_Text = DescribeActor(s_Row, p_Snapshot.HasCamera());

            ImGui::TableNextRow();

            for (const std::string* s_Cell : {
                     &s_Text.m_Name, &s_Text.m_State, &s_Text.m_Position, &s_Text.m_Distance, &s_Text.m_Screen
                 }) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(s_Cell->c_str());
            }
        }

        ImGui::EndTable();
    }

    void LogSnapshot(const ProbeSnapshot& p_Snapshot) {
        Logger::Info("[AimAssist] ---- probe snapshot ----");

        for (const std::string& s_Line : DescribeSummary(p_Snapshot)) {
            Logger::Info("[AimAssist] {}", s_Line);
        }

        if (p_Snapshot.m_NearestActors.empty()) {
            Logger::Info("[AimAssist] Nearest actors: none");
        }

        for (const ProbeActorRow& s_Row : p_Snapshot.m_NearestActors) {
            const ActorRowText s_Text = DescribeActor(s_Row, p_Snapshot.HasCamera());

            Logger::Info(
                "[AimAssist] {} | {} | pos {} | dist {} | screen {}",
                s_Text.m_Name, s_Text.m_State, s_Text.m_Position, s_Text.m_Distance, s_Text.m_Screen
            );
        }
    }

    void DrawProbeWindow(const ProbeSnapshot& p_Snapshot) {
        for (const std::string& s_Line : DescribeSummary(p_Snapshot)) {
            ImGui::TextUnformatted(s_Line.c_str());
        }

        if (ImGui::Button("Dump snapshot to log")) {
            LogSnapshot(p_Snapshot);
        }

        ImGui::Separator();
        DrawActorTable(p_Snapshot);
    }

    // ZString(std::string_view) only points at our NUL-terminated characters. Passing a string literal straight to
    // DrawText2D would pick the allocating ZString constructor, which uses the game's allocator.
    void DrawScreenText(
        IRenderer* p_Renderer, const std::string& p_Text, const SVector2& p_Position, const SVector4& p_Color,
        TextAlignment p_VerticalAlignment
    ) {
        p_Renderer->DrawText2D(
            ZString(std::string_view(p_Text)), p_Position, p_Color, 0.f, 1.f, TextAlignment::Center,
            p_VerticalAlignment
        );
    }

    void DrawActorMarker(IRenderer* p_Renderer, const ProbeActorRow& p_Row) {
        const auto s_Screen = ProjectToScreen(p_Row.m_Position);

        if (!s_Screen) {
            return;
        }

        const SVector4& s_Color = p_Row.m_IsAlive ? c_AliveColor : c_DeadColor;
        const SVector2 s_NamePosition(s_Screen->x, s_Screen->y + c_MarkerNameOffset);

        DrawScreenText(p_Renderer, "+", *s_Screen, s_Color, TextAlignment::Middle);
        DrawScreenText(p_Renderer, p_Row.m_Name, s_NamePosition, s_Color, TextAlignment::Top);
    }

    struct RenderCameraAxes {
        SVector3 m_Right;
        SVector3 m_Up;
    };

    // Render thread. DirectXTKRenderer::OnPresent builds the WorldToScreen view matrix from these same constants
    // (DirectXTKRenderer.cpp:104-121) just before it calls OnDraw3D.
    std::optional<RenderCameraAxes> ReadRenderCameraAxes() {
        const ZRenderManager* s_RenderManager = Globals::RenderManager;

        if (!s_RenderManager || !s_RenderManager->m_pDevice) {
            return std::nullopt;
        }

        const SVector3 s_Right = s_RenderManager->m_pDevice->m_Constants.cameraRight;
        const SVector3 s_Up = s_RenderManager->m_pDevice->m_Constants.cameraUp;

        if (!IsFinite(s_Right) || !IsFinite(s_Up)) {
            return std::nullopt;
        }

        return RenderCameraAxes { s_Right, s_Up };
    }

    // The plane through m_Origin spanned by the render camera's right and up axes. The view matrix maps those axes
    // to view x and y, so the whole plane has the origin's view depth and the projection on it is linear: 1 m along
    // right moves the pixel by m_PixelsPerMetreRight in x, 1 m along up by m_PixelsPerMetreUp in y. ToWorld inverts
    // that. A line between two points on the plane projects to the straight line between their pixels.
    struct ScreenPlane {
        SVector3 m_Origin;
        SVector2 m_OriginPixel;
        RenderCameraAxes m_Axes;
        float m_PixelsPerMetreRight;
        float m_PixelsPerMetreUp;

        SVector3 ToWorld(float p_X, float p_Y) const {
            return m_Origin + m_Axes.m_Right * ((p_X - m_OriginPixel.x) / m_PixelsPerMetreRight) +
                m_Axes.m_Up * ((p_Y - m_OriginPixel.y) / m_PixelsPerMetreUp);
        }
    };

    std::optional<ScreenPlane> MakeScreenPlane(
        const SVector3& p_Origin, const SVector2& p_OriginPixel, const RenderCameraAxes& p_Axes
    ) {
        SVector2 s_RightPixel;
        SVector2 s_UpPixel;

        if (!SDK()->WorldToScreen(p_Origin + p_Axes.m_Right, s_RightPixel) ||
            !SDK()->WorldToScreen(p_Origin + p_Axes.m_Up, s_UpPixel)) {
            return std::nullopt;
        }

        const float s_PixelsPerMetreRight = s_RightPixel.x - p_OriginPixel.x;
        const float s_PixelsPerMetreUp = s_UpPixel.y - p_OriginPixel.y;

        // Written so that NaN fails too.
        if (!(std::fabs(s_PixelsPerMetreRight) > c_EspMinPixelsPerMetre) ||
            !(std::fabs(s_PixelsPerMetreUp) > c_EspMinPixelsPerMetre)) {
            return std::nullopt;
        }

        return ScreenPlane { p_Origin, p_OriginPixel, p_Axes, s_PixelsPerMetreRight, s_PixelsPerMetreUp };
    }

    // ReadRenderCameraAxes reads the camera constants after the SDK built WorldToScreen's view matrix from them. If the
    // game changed them in between, the plane is off and the corners miss their pixels. DrawLine3D rasterises with
    // the same matrices as WorldToScreen, so re-projecting a corner shows where it really lands. Euclidean distance,
    // written so that NaN fails too.
    bool LandsOnPixel(const SVector3& p_Corner, const SVector2& p_Pixel) {
        SVector2 s_Projected;

        if (!SDK()->WorldToScreen(p_Corner, s_Projected)) {
            return false;
        }

        const float s_DeltaX = s_Projected.x - p_Pixel.x;
        const float s_DeltaY = s_Projected.y - p_Pixel.y;

        return s_DeltaX * s_DeltaX + s_DeltaY * s_DeltaY <= c_EspMaxCornerErrorPixels * c_EspMaxCornerErrorPixels;
    }

    // Units are metres and world Z is up: the probe dump on 3.300.1.0 has actor positions at foot level and the camera
    // 1.74 m above the player's position on Z. Foot = actor position, head = foot + 1.8 m on Z. WorldToScreen gives
    // swapchain pixels, x right and y down. h = |y_foot - y_head|, w = 0.45 h, centred on the mean x of the two.
    // DirectXTK has no 2D line, so the edges are DrawLine3D calls between points on the foot's ScreenPlane.
    bool DrawEspBox(
        IRenderer* p_Renderer, const SVector3& p_Foot, const RenderCameraAxes& p_Axes, const SVector4& p_Color
    ) {
        const SVector3 s_Head = p_Foot + SVector3(0.f, 0.f, c_EspBoxHeight);

        // WorldToScreen only fails behind the camera, so the frustum test is what skips off-screen actors. With both
        // points on screen, h can't exceed the screen height, which covers the spec's "h > 3 x screen height" skip.
        if (!p_Renderer->IsPointInsideViewFrustum(p_Foot) || !p_Renderer->IsPointInsideViewFrustum(s_Head)) {
            return false;
        }

        SVector2 s_FootPixel;
        SVector2 s_HeadPixel;

        if (!SDK()->WorldToScreen(p_Foot, s_FootPixel) || !SDK()->WorldToScreen(s_Head, s_HeadPixel)) {
            return false;
        }

        const float s_Height = std::fabs(s_FootPixel.y - s_HeadPixel.y);
        const std::optional<ScreenPlane> s_Plane = MakeScreenPlane(p_Foot, s_FootPixel, p_Axes);

        if (!(s_Height >= c_EspMinBoxHeightPixels) || !s_Plane) {
            return false;
        }

        const float s_HalfWidth = s_Height * c_EspBoxWidthRatio * 0.5f;
        const float s_CentreX = (s_FootPixel.x + s_HeadPixel.x) * 0.5f;
        const float s_Top = std::min(s_FootPixel.y, s_HeadPixel.y);
        const float s_Bottom = std::max(s_FootPixel.y, s_HeadPixel.y);

        const float s_Left = s_CentreX - s_HalfWidth;
        const float s_Right = s_CentreX + s_HalfWidth;
        const SVector2 s_CornerPixels[] = {
            { s_Left, s_Top }, { s_Right, s_Top }, { s_Right, s_Bottom }, { s_Left, s_Bottom }
        };
        SVector3 s_Corners[std::size(s_CornerPixels)];

        for (size_t i = 0; i < std::size(s_Corners); ++i) {
            s_Corners[i] = s_Plane->ToWorld(s_CornerPixels[i].x, s_CornerPixels[i].y);

            // No partial boxes in v1: a box that would be cut off at the left or right screen edge is skipped. So is a
            // box with a corner that misses its pixel, instead of being drawn skewed.
            if (!p_Renderer->IsPointInsideViewFrustum(s_Corners[i]) || !LandsOnPixel(s_Corners[i], s_CornerPixels[i])) {
                return false;
            }
        }

        for (size_t i = 0; i < std::size(s_Corners); ++i) {
            p_Renderer->DrawLine3D(s_Corners[i], s_Corners[(i + 1) % std::size(s_Corners)], p_Color, p_Color);
        }

        return true;
    }

    // Render thread. One line per NPC from the bottom centre of the screen: to the feet when they are on screen, else to
    // the screen edge on their side (TracerMath.h). A plain line to an NPC behind the camera would be clipped correctly
    // but leaves through the bottom of the screen right where it starts, so nothing would show.
    void DrawTracers(IRenderer* p_Renderer, const EspFrame& p_Frame, const SVector4& p_Color) {
        const ZRenderManager* s_RenderManager = Globals::RenderManager;

        if (!s_RenderManager || !s_RenderManager->m_pDevice) {
            return;
        }

        // The constants DirectXTKRenderer::OnPresent built this frame's matrices from.
        const auto& s_Constants = s_RenderManager->m_pDevice->m_Constants;
        const SVector3 s_Position = s_Constants.cameraPos;
        const SVector3 s_Right = s_Constants.cameraRight;
        const SVector3 s_Up = s_Constants.cameraUp;
        const SVector3 s_Forward = s_Constants.cameraFwd;
        const float s_ScaleX = s_Constants.cameraViewToClip.m11;
        const float s_ScaleY = s_Constants.cameraViewToClip.m22;

        if (!IsFinite(s_Position) || !IsFinite(s_Right) || !IsFinite(s_Up) || !IsFinite(s_Forward) ||
            !std::isfinite(s_ScaleX) || !std::isfinite(s_ScaleY) || s_ScaleX <= 0.f || s_ScaleY <= 0.f) {
            return;
        }

        // The world point 1 m in front of the camera that shows at p_X, p_Y (-1 to 1, y up).
        const auto s_ToWorld = [&](float p_X, float p_Y) {
            return s_Position + s_Forward + s_Right * (p_X / s_ScaleX) + s_Up * (p_Y / s_ScaleY);
        };

        const SVector3 s_Start = s_ToWorld(0.f, -Tracer::c_ScreenInset);
        const size_t s_Count = std::min(p_Frame.m_Count, p_Frame.m_FootPositions.size());
        const size_t s_LineCount = std::min(s_Count, c_EspMaxTracers);
        std::array<uint16_t, c_EspMaxTargets> s_Order;
        std::iota(s_Order.begin(), s_Order.begin() + s_Count, uint16_t { 0 });

        if (s_Count > s_LineCount) {
            std::nth_element(
                s_Order.begin(), s_Order.begin() + s_LineCount, s_Order.begin() + s_Count,
                [&](uint16_t p_First, uint16_t p_Second) {
                    return p_Frame.m_DistancesSquared[p_First] < p_Frame.m_DistancesSquared[p_Second];
                }
            );
        }

        for (size_t i = 0; i < s_LineCount; ++i) {
            const SVector3& s_Foot = p_Frame.m_FootPositions[s_Order[i]];
            const SVector3 s_Offset = s_Foot - s_Position;
            const Tracer::End s_End = Tracer::FindEnd(
                s_Offset.Dot(s_Right), s_Offset.Dot(s_Up), s_Offset.Dot(s_Forward), s_Offset.z, s_ScaleX, s_ScaleY
            );

            if (s_End.m_Kind == Tracer::EndKind::None) {
                continue;
            }

            const SVector3 s_Target =
                s_End.m_Kind == Tracer::EndKind::OnScreen ? s_Foot : s_ToWorld(s_End.m_X, s_End.m_Y);
            p_Renderer->DrawLine3D(s_Start, s_Target, p_Color, p_Color);
        }
    }
}

AimAssist::~AimAssist() {
    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->UnregisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);
    Spin::Stop();

    // The SDK has already removed our detours (ModLoader::UnloadMod clears them before deleting the plugin).
    ClearLookOutput();
}

// The SDK removes these detours when the mod unloads (ModLoader::UnloadMod, ClearDetoursWithContext).
void AimAssist::Init() {
    LoadUiSettings();

    Hooks::ZInputAction_Analog->AddDetour(this, &AimAssist::ZInputAction_Analog);
    Hooks::ZEntitySceneContext_ClearScene->AddDetour(this, &AimAssist::OnClearScene);
}

void AimAssist::OnEngineInitialized() {
    // Head bone: the build gate reads HITMAN3.exe's PE timestamp once, before the frame update runs.
    m_Bones.Init(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
    Logger::Info(
        "[AimAssist] head bone: HITMAN3.exe PE timestamp 0x{:08X}, {}", m_Bones.PeTimestamp(),
        m_Bones.IsRightBuild() ? "the build the bone offsets are for" : "not 0x6B128685, head bone off (foot + height)"
    );
    LoadStoredGain();
    LoadStoredURef();
    Spin::Start(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)), m_Bones.IsRightBuild());

    const ZMemberDelegate<AimAssist, void(const SGameUpdateEvent&)> s_Delegate(this, &AimAssist::OnFrameUpdate);
    Globals::GameLoopManager->RegisterFrameUpdate(s_Delegate, 1, EUpdateMode::eUpdatePlayMode);

    // Adds our own right-mouse action, the way FreeCam adds its keys (FreeCam.cpp:136-147). AddBindings is the SDK's
    // mechanism for this and writes the input manager's binding state; AddBindings dereferences these three globals.
    if (Globals::InputActionManager && Globals::InputActionManager_BindMem && Globals::InputActionManager_Seq) {
        m_AimKeyBound.store(ZInputActionManager::AddBindings(c_AimKeyBindings));
    }

    Logger::Info(
        "[AimAssist] key bindings (hold right mouse, tap End for panic): {}", m_AimKeyBound.load() ? "added" : "failed"
    );
}

// Everything is in the one window (Ui.cpp). The probe and nudge test windows are no longer opened from here.
void AimAssist::OnDrawMenu() {}

// Game thread. Every game pointer is read and dropped inside this call; only values leave it.
void AimAssist::OnFrameUpdate(const SGameUpdateEvent&) {
    const auto s_Now = std::chrono::steady_clock::now();
    FrameInput s_Frame;
    s_Frame.m_Now = s_Now;
    s_Frame.m_FrameSeconds = m_LastFrameUpdate == std::chrono::steady_clock::time_point {}
                                 ? 0.f
                                 : std::chrono::duration<float>(s_Now - m_LastFrameUpdate).count();
    s_Frame.m_FrameGap = UpdateFrameTiming(s_Now);
    s_Frame.m_SceneCleared = m_SceneClearRequested.exchange(false);
    s_Frame.m_HasFocus = m_UiHasFocus.load();
    s_Frame.m_AimKey = ReadAimKeyEdge(s_Frame.m_HasFocus);
    s_Frame.m_Look = TakeLookFrame();

    HarvestLookInputs(s_Now, s_Frame.m_AimKey.m_Held);
    UpdateNudge(s_Frame);
    HandlePanicKey();
    ReadShootKey(s_Now);
    ReadGameAimKey();
    UpdateAimbot(s_Frame);
    UpdateActorTypeCheck();

    const bool s_EspEnabled = m_EspEnabled.load();
    const float s_EspMaxDistance = m_EspMaxDistance.load();

    if (s_EspEnabled) {
        CollectActors(s_EspMaxDistance, m_ActorFrame);
        UpdateEspFrame(s_EspMaxDistance);
    }

    UpdateSkeletonEsp(s_EspEnabled, s_Frame.m_SceneCleared);

    if (!m_ShowWindow.load()) {
        return;
    }

    ProbeSnapshot s_Snapshot;
    s_Snapshot.m_Time = std::chrono::steady_clock::now();

    ReadPlayer(s_Snapshot);
    ReadCamera(s_Snapshot);
    ReadActors(s_Snapshot);

    std::scoped_lock s_Lock(m_SnapshotMutex);
    m_Snapshot = std::move(s_Snapshot);
}

// Game thread, once per frame. Returns true after a gap over 100 ms (pause, menu, loading).
bool AimAssist::UpdateFrameTiming(std::chrono::steady_clock::time_point p_Now) {
    const bool s_FrameGap =
        m_LastFrameUpdate != std::chrono::steady_clock::time_point {} && p_Now - m_LastFrameUpdate > c_MaxFrameGap;

    m_LastFrameUpdate = p_Now;
    return s_FrameGap;
}

// Game thread. The ESP's part of this frame's actors: those within its own range, in the same order.
void AimAssist::UpdateEspFrame(float p_MaxDistance) {
    EspFrame s_Frame;
    s_Frame.m_Time = std::chrono::steady_clock::now();

    const float s_MaxDistanceSquared = p_MaxDistance * p_MaxDistance;

    for (size_t i = 0; i < m_ActorFrame.m_Count && s_Frame.m_Count < s_Frame.m_FootPositions.size(); ++i) {
        const ActorSample& s_Actor = m_ActorFrame.m_Actors[i];

        if (s_Actor.m_PlayerDistanceSquared <= s_MaxDistanceSquared) {
            s_Frame.m_DistancesSquared[s_Frame.m_Count] = s_Actor.m_PlayerDistanceSquared;
            s_Frame.m_FootPositions[s_Frame.m_Count++] = s_Actor.m_Foot;
        }
    }

    std::scoped_lock s_Lock(m_EspMutex);
    m_EspFrame = s_Frame;
}

// eUpdatePlayMode stops in menus, loading and pause, so an old snapshot means "no live data".
ProbeSnapshot AimAssist::CopyLiveSnapshot() {
    std::scoped_lock s_Lock(m_SnapshotMutex);

    if (std::chrono::steady_clock::now() - m_Snapshot.m_Time > c_SnapshotMaxAge) {
        return {};
    }

    return m_Snapshot;
}

// The settings live in atomics and behind m_EspMutex because the game and render threads read them.
void AimAssist::DrawEspControls() {
    bool s_IsEnabled = m_EspEnabled.load();

    if (ImGui::Checkbox("ESP on", &s_IsEnabled)) {
        m_EspEnabled.store(s_IsEnabled);
    }

    if (s_IsEnabled) {
        ImGui::SameLine();
        ImGui::Text(
            "Alive NPCs in range: %zu, boxes drawn: %zu", m_EspTargetCount.load(), m_EspDrawnCount.load()
        );
    }

    if (ImGui::Checkbox("Tracers", &m_Ui.m_Tracers)) {
        m_Ui.m_Dirty = true;
    }

    float s_MaxDistance = m_EspMaxDistance.load();

    // A NaN cap would make every squared-distance test false, so IsAlive would run on every actor.
    if (ImGui::SliderFloat(
        "Max distance", &s_MaxDistance, c_EspMinDistance, c_EspMaxDistanceLimit, "%.0f m",
        ImGuiSliderFlags_AlwaysClamp
    ) && std::isfinite(s_MaxDistance)) {
        m_EspMaxDistance.store(s_MaxDistance);
    }

    float s_Color[4];

    {
        std::scoped_lock s_Lock(m_EspMutex);
        std::ranges::copy(m_EspColor, s_Color);
    }

    if (ImGui::ColorEdit4("Box colour", s_Color)) {
        std::scoped_lock s_Lock(m_EspMutex);
        std::ranges::copy(s_Color, m_EspColor);
    }
}

// Render thread. Our window only while the SDK UI has focus (Insert). The cost is timed open and closed; closed,
// DrawWindow returns at once.
void AimAssist::OnDrawUI(bool p_HasFocus) {
    m_UiHasFocus.store(p_HasFocus);
    m_ShowAimbotWindow.store(p_HasFocus && m_Ui.m_Tab == UiTab::Aimbot);

    const auto s_Start = std::chrono::steady_clock::now();
    DrawWindow(p_HasFocus);
    const auto s_End = std::chrono::steady_clock::now();
    const float s_Micros = std::chrono::duration<float, std::micro>(s_End - s_Start).count();

    (p_HasFocus ? m_Ui.m_OpenCost : m_Ui.m_ClosedCost).Record(s_Micros, s_End);

    // The probe window is no longer opened from the UI (m_ShowWindow stays false); its code is kept.
    if (!m_ShowWindow.load()) {
        return;
    }

    const ProbeSnapshot s_Snapshot = CopyLiveSnapshot();
    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    const bool s_IsExpanded = ImGui::Begin(ICON_MD_GPS_FIXED " AIM ASSIST PROBE", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    if (s_IsExpanded) {
        DrawProbeWindow(s_Snapshot);
    }

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowWindow.store(false);
    }
}

// Render thread. ModSDK::OnPresent only runs OnDraw3D while the SDK UI is visible, so F11 hides the boxes too.
// ImGui draw lists would also hide with F11, and are faded to 30% alpha while the SDK panel is closed.
void AimAssist::DrawEspBoxes(IRenderer* p_Renderer) {
    if (!m_EspEnabled.load()) {
        return;
    }

    EspFrame s_Frame;
    SVector4 s_Color;

    {
        std::scoped_lock s_Lock(m_EspMutex);
        s_Frame = m_EspFrame;
        s_Color = SVector4(m_EspColor[0], m_EspColor[1], m_EspColor[2], m_EspColor[3]);
    }

    const bool s_IsLive = std::chrono::steady_clock::now() - s_Frame.m_Time <= c_EspFrameMaxAge;
    const std::optional<RenderCameraAxes> s_Axes = s_IsLive ? ReadRenderCameraAxes() : std::nullopt;
    size_t s_DrawnCount = 0;

    if (s_Axes) {
        // The cap counts boxes drawn, so actors off screen or behind the camera don't use up the slots.
        for (size_t i = 0; i < s_Frame.m_Count && s_DrawnCount < c_EspMaxBoxes; ++i) {
            s_DrawnCount += DrawEspBox(p_Renderer, s_Frame.m_FootPositions[i], *s_Axes, s_Color) ? 1 : 0;
        }
    }

    if (s_IsLive && m_Ui.m_Tracers) {
        DrawTracers(p_Renderer, s_Frame, s_Color);
    }

    m_EspTargetCount.store(s_IsLive ? s_Frame.m_Count : 0);
    m_EspDrawnCount.store(s_DrawnCount);
}

// ---- Skeleton ESP ----

namespace {
    constexpr float c_SkeletonMinRange = 5.f;
    constexpr float c_SkeletonMaxRange = 100.f;
    constexpr int c_SkeletonMaxThickness = 4;
    // A line shorter than this on screen gets no thickness copies (no direction to offset across).
    constexpr float c_SkeletonMinLinePixels = 0.5f;

    // The stick figure: spine and head, shoulders and arms, hips and legs. A line whose joint the rig lacks is skipped.
    constexpr std::pair<SkeletonJoint, SkeletonJoint> c_SkeletonLines[] = {
        { SkeletonJoint::Head, SkeletonJoint::Neck },
        { SkeletonJoint::Neck, SkeletonJoint::Chest },
        { SkeletonJoint::Chest, SkeletonJoint::Pelvis },
        { SkeletonJoint::Chest, SkeletonJoint::LeftUpperArm },
        { SkeletonJoint::LeftUpperArm, SkeletonJoint::LeftForearm },
        { SkeletonJoint::LeftForearm, SkeletonJoint::LeftHand },
        { SkeletonJoint::Chest, SkeletonJoint::RightUpperArm },
        { SkeletonJoint::RightUpperArm, SkeletonJoint::RightForearm },
        { SkeletonJoint::RightForearm, SkeletonJoint::RightHand },
        { SkeletonJoint::Pelvis, SkeletonJoint::LeftThigh },
        { SkeletonJoint::LeftThigh, SkeletonJoint::LeftCalf },
        { SkeletonJoint::LeftCalf, SkeletonJoint::LeftFoot },
        { SkeletonJoint::Pelvis, SkeletonJoint::RightThigh },
        { SkeletonJoint::RightThigh, SkeletonJoint::RightCalf },
        { SkeletonJoint::RightCalf, SkeletonJoint::RightFoot },
    };

    // Render thread. DrawLine3D between the world joints, so the GPU projects them with the same matrices as the
    // boxes. A line with an end behind the camera (WorldToScreen fails) is skipped. DrawLine3D is 1 px wide, so a
    // thickness of t draws t copies spaced 1 px apart across the line's screen direction, the offsets turned into
    // metres on the pelvis's screen plane (MakeScreenPlane, as the boxes). Returns the lines drawn.
    int DrawSkeletonFigure(
        IRenderer* p_Renderer, const SkeletonPose& p_Pose, const std::optional<RenderCameraAxes>& p_Axes,
        const SVector4& p_Color, int p_Thickness
    ) {
        std::array<SVector2, c_SkeletonJointCount> s_Pixels {};
        std::array<bool, c_SkeletonJointCount> s_InFront {};

        for (size_t i = 0; i < c_SkeletonJointCount; ++i) {
            s_InFront[i] = p_Pose.Has(static_cast<SkeletonJoint>(i)) &&
                SDK()->WorldToScreen(p_Pose.m_Joints[i], s_Pixels[i]);
        }

        const size_t s_Pelvis = static_cast<size_t>(SkeletonJoint::Pelvis);
        std::optional<ScreenPlane> s_Plane;

        if (p_Thickness > 1 && p_Axes && s_InFront[s_Pelvis]) {
            s_Plane = MakeScreenPlane(p_Pose.m_Joints[s_Pelvis], s_Pixels[s_Pelvis], *p_Axes);
        }

        const int s_Copies = s_Plane ? p_Thickness : 1;
        int s_Drawn = 0;

        for (const auto& [s_From, s_To] : c_SkeletonLines) {
            const auto a = static_cast<size_t>(s_From);
            const auto b = static_cast<size_t>(s_To);

            if (!s_InFront[a] || !s_InFront[b]) {
                continue;
            }

            const float s_DeltaX = s_Pixels[b].x - s_Pixels[a].x;
            const float s_DeltaY = s_Pixels[b].y - s_Pixels[a].y;
            const float s_Length = std::sqrt(s_DeltaX * s_DeltaX + s_DeltaY * s_DeltaY);
            const int s_LineCopies = s_Length > c_SkeletonMinLinePixels ? s_Copies : 1;

            for (int k = 0; k < s_LineCopies; ++k) {
                SVector3 s_Offset(0.f, 0.f, 0.f);

                if (s_LineCopies > 1) {
                    // Pixels across the line, centred: 2 copies at -0.5 and +0.5, 3 at -1, 0, +1.
                    const float s_Across = static_cast<float>(k) - static_cast<float>(s_LineCopies - 1) * 0.5f;
                    const float s_NormalX = -s_DeltaY / s_Length * s_Across;
                    const float s_NormalY = s_DeltaX / s_Length * s_Across;
                    s_Offset = s_Plane->m_Axes.m_Right * (s_NormalX / s_Plane->m_PixelsPerMetreRight) +
                        s_Plane->m_Axes.m_Up * (s_NormalY / s_Plane->m_PixelsPerMetreUp);
                }

                p_Renderer->DrawLine3D(
                    p_Pose.m_Joints[a] + s_Offset, p_Pose.m_Joints[b] + s_Offset, p_Color, p_Color
                );
            }

            ++s_Drawn;
        }

        return s_Drawn;
    }
}

// Game thread, after UpdateAimbot (which starts the bone reader's frame: counters and the one VirtualQuery a frame,
// which the aimbot gets first) and after the box ESP's CollectActors, so the skeletons are read for the same actors
// the boxes are drawn for. Nothing is read while either toggle is off.
void AimAssist::UpdateSkeletonEsp(bool p_EspEnabled, bool p_SceneCleared) {
    const bool s_On = p_EspEnabled && m_SkeletonEnabled.load();

    if (p_SceneCleared || !s_On) {
        m_Skeleton.Clear();
    }

    if (!s_On) {
        return;
    }

    size_t s_Count = 0;

    if (m_ActorFrame.m_Valid) {
        for (size_t i = 0; i < m_ActorFrame.m_Count && s_Count < m_SkeletonActors.size(); ++i) {
            const ActorSample& s_Actor = m_ActorFrame.m_Actors[i];
            m_SkeletonActors[s_Count++] = SkeletonActor { s_Actor.m_Id, s_Actor.m_PlayerDistanceSquared, s_Actor.m_World };
        }
    }

    // No usable camera (none, or pitch past 80 deg): no cone test, range only.
    const char* s_CameraProblem = nullptr;
    const std::optional<CameraPose> s_Camera = s_Count > 0 ? ReadCameraPose(s_CameraProblem) : std::nullopt;

    m_Skeleton.Update(
        m_Bones, m_SkeletonActors.data(), s_Count, m_SkeletonRange.load(), m_SkeletonReads.load(),
        s_Camera ? &s_Camera->m_Position : nullptr, s_Camera ? &s_Camera->m_Forward : nullptr, m_SkeletonWork
    );

    std::scoped_lock s_Lock(m_EspMutex);
    m_SkeletonFrame = m_SkeletonWork;
    m_SkeletonTime = std::chrono::steady_clock::now();
}

// Render thread, in the ESP tab below the box settings.
void AimAssist::DrawSkeletonControls() {
    ImGui::Separator();

    bool s_Enabled = m_SkeletonEnabled.load();

    if (ImGui::Checkbox("Skeleton ESP", &s_Enabled)) {
        m_SkeletonEnabled.store(s_Enabled);
    }

    float s_Color[4];

    {
        std::scoped_lock s_Lock(m_EspMutex);
        std::ranges::copy(m_SkeletonColor, s_Color);
    }

    if (ImGui::ColorEdit4("Skeleton colour", s_Color)) {
        std::scoped_lock s_Lock(m_EspMutex);
        std::ranges::copy(s_Color, m_SkeletonColor);
    }

    int s_Thickness = m_SkeletonThickness.load();

    if (ImGui::SliderInt("Skeleton thickness", &s_Thickness, 1, c_SkeletonMaxThickness, "%d px",
                         ImGuiSliderFlags_AlwaysClamp)) {
        m_SkeletonThickness.store(std::clamp(s_Thickness, 1, c_SkeletonMaxThickness));
    }

    float s_Range = m_SkeletonRange.load();

    if (ImGui::SliderFloat("Skeleton range", &s_Range, c_SkeletonMinRange, c_SkeletonMaxRange, "%.0f m",
                           ImGuiSliderFlags_AlwaysClamp) && std::isfinite(s_Range)) {
        m_SkeletonRange.store(std::clamp(s_Range, c_SkeletonMinRange, c_SkeletonMaxRange));
    }

    int s_Reads = m_SkeletonReads.load();

    if (ImGui::SliderInt("Skeleton reads per frame", &s_Reads, c_SkeletonMinReads, c_SkeletonMaxReads, "%d",
                         ImGuiSliderFlags_AlwaysClamp)) {
        m_SkeletonReads.store(std::clamp(s_Reads, c_SkeletonMinReads, c_SkeletonMaxReads));
    }

    ImGui::TextDisabled("Also limited by Max distance above. A figure not read for 3 frames is not drawn.");
}

// Render thread, under the ESP tab's Advanced: the skeleton cost readout.
void AimAssist::DrawSkeletonStats() {
    if (!m_SkeletonEnabled.load() || !m_EspEnabled.load()) {
        return;
    }

    SkeletonStats s_Stats;
    BoneFailCounts s_Fails;
    size_t s_Kept = 0;
    float s_PassMax = 0.f;
    float s_ReadMax = 0.f;

    {
        std::scoped_lock s_Lock(m_EspMutex);
        s_Stats = m_SkeletonFrame.m_Stats;
        s_Fails = m_SkeletonFrame.m_FailCounts;
        s_Kept = m_SkeletonFrame.m_Count;
        s_PassMax = m_SkeletonFrame.m_PassMicrosMax;
        s_ReadMax = m_SkeletonFrame.m_ReadMicrosMax;
    }

    ImGui::Text(
        "Skeletons drawn: %zu (of %zu kept, %u in range and view); from a held pose %u, nothing to draw %u",
        m_SkeletonDrawnCount.load(), s_Kept, s_Stats.m_Candidates, s_Stats.m_Held, s_Stats.m_NoPose
    );
    ImGui::Text(
        "Reads this frame: %u (%u failed), pose copies %u, page queries %u, VirtualQuery %u", s_Stats.m_Reads,
        s_Stats.m_ReadsFailed, s_Stats.m_PoseCopies, s_Stats.m_PageQueries, s_Stats.m_VirtualQueries
    );
    ImGui::Text(
        "Time: pass %.1f us (largest %.1f), largest read %.1f us (largest %.1f)", s_Stats.m_PassMicros, s_PassMax,
        s_Stats.m_ReadMicrosMax, s_ReadMax
    );
    // One line per reason, no string building: this runs every frame the window is open.
    bool s_AnyFail = false;

    for (size_t i = 0; i < s_Fails.size(); ++i) {
        if (s_Fails[i] != 0) {
            ImGui::Text("%s %s: %d", s_AnyFail ? "                     " : "Failed reads since on:",
                        BoneFailName(static_cast<BoneFail>(i)), s_Fails[i]);
            s_AnyFail = true;
        }
    }

    if (!s_AnyFail) {
        ImGui::Text("Failed reads since on: none");
    }

    if (ImGui::Button("Dump skeleton ESP to log")) {
        LogSkeletonEsp();
    }
}

// Render thread. Same gates as the boxes: "ESP on", the SDK UI visible (OnDraw3D), a frame from the last 200 ms.
void AimAssist::DrawSkeletons(IRenderer* p_Renderer) {
    if (!m_EspEnabled.load() || !m_SkeletonEnabled.load()) {
        m_SkeletonDrawnCount.store(0);
        return;
    }

    // 14 KB; the render thread's stack holds it as DrawEspBoxes holds its frame.
    SkeletonFrame s_Frame;
    SVector4 s_Color;
    std::chrono::steady_clock::time_point s_Time;

    {
        std::scoped_lock s_Lock(m_EspMutex);
        s_Frame = m_SkeletonFrame;
        s_Time = m_SkeletonTime;
        s_Color = SVector4(m_SkeletonColor[0], m_SkeletonColor[1], m_SkeletonColor[2], m_SkeletonColor[3]);
    }

    size_t s_Drawn = 0;

    if (std::chrono::steady_clock::now() - s_Time <= c_EspFrameMaxAge) {
        const int s_Thickness = std::clamp(m_SkeletonThickness.load(), 1, c_SkeletonMaxThickness);
        const std::optional<RenderCameraAxes> s_Axes = s_Thickness > 1 ? ReadRenderCameraAxes() : std::nullopt;

        for (size_t i = 0; i < s_Frame.m_Count && i < s_Frame.m_Figures.size(); ++i) {
            if (s_Frame.m_Figures[i].m_Drawable) {
                s_Drawn += DrawSkeletonFigure(p_Renderer, s_Frame.m_Figures[i].m_World, s_Axes, s_Color, s_Thickness) > 0;
            }
        }
    }

    m_SkeletonDrawnCount.store(s_Drawn);
}

// Render thread, on the dump button only.
void AimAssist::LogSkeletonEsp() {
    SkeletonFrame s_Frame;

    {
        std::scoped_lock s_Lock(m_EspMutex);
        s_Frame = m_SkeletonFrame;
    }

    const SkeletonStats& s_Stats = s_Frame.m_Stats;

    Logger::Info(
        "[AimAssist] skeleton ESP: range {:.0f} m, {} reads per frame, thickness {} px; drawn {} of {} kept ({} in "
        "range and view), held {}, nothing to draw {}",
        m_SkeletonRange.load(), m_SkeletonReads.load(), m_SkeletonThickness.load(), m_SkeletonDrawnCount.load(),
        s_Frame.m_Count, s_Stats.m_Candidates, s_Stats.m_Held, s_Stats.m_NoPose
    );
    Logger::Info(
        "[AimAssist] skeleton cost: {} reads last frame ({} failed), {} pose copies, {} page queries, {} VirtualQuery; "
        "pass {:.1f} us (largest {:.1f}), largest read {:.1f} us (largest {:.1f})",
        s_Stats.m_Reads, s_Stats.m_ReadsFailed, s_Stats.m_PoseCopies, s_Stats.m_PageQueries, s_Stats.m_VirtualQueries,
        s_Stats.m_PassMicros, s_Frame.m_PassMicrosMax, s_Stats.m_ReadMicrosMax, s_Frame.m_ReadMicrosMax
    );
    Logger::Info("[AimAssist] skeleton fails since on: {}", DescribeFails(s_Frame.m_FailCounts));

    for (size_t i = 0; i < s_Frame.m_Count && i < s_Frame.m_Figures.size(); ++i) {
        const SkeletonFigure& s_Figure = s_Frame.m_Figures[i];
        const SkeletonPose& s_Pose = s_Figure.m_World;
        int s_Joints = 0;

        for (size_t j = 0; j < c_SkeletonJointCount; ++j) {
            s_Joints += s_Pose.Has(static_cast<SkeletonJoint>(j)) ? 1 : 0;
        }

        Logger::Info(
            "[AimAssist] skeleton {:2}: {:5.1f} m, {}, last read: {}{}", i, s_Figure.m_Distance,
            s_Figure.m_Drawable
                ? std::format(
                    "drawn ({}, {} joints, head {:.2f} m above the pelvis)",
                    s_Figure.m_Age == 0 ? std::string("read this frame") : std::format("held, {} frames old", s_Figure.m_Age),
                    s_Joints,
                    s_Pose.m_Joints[static_cast<size_t>(SkeletonJoint::Head)].z -
                        s_Pose.m_Joints[static_cast<size_t>(SkeletonJoint::Pelvis)].z
                )
                : std::string("not drawn"),
            BoneFailName(s_Figure.m_LastRead),
            s_Figure.m_Placed != BoneFail::None ? std::format(", stored pose rejected: {}", BoneFailName(s_Figure.m_Placed))
                                                : std::string()
        );
    }
}

// Markers are drawn here, not with ImGui, so projection and drawing share the renderer's swapchain pixel space.
void AimAssist::OnDraw3D(IRenderer* p_Renderer) {
    // Review A6: for the aimbot's settle, trace and gain cache, so only read while the aimbot is ticked. Stale while
    // F11 hides the SDK UI (no OnDraw3D then).
    m_RenderFovYDeg.store(m_AimbotEnabled.load() ? ReadRenderFovYDeg().value_or(c_NotMeasured) : c_NotMeasured);

    DrawEspBoxes(p_Renderer);
    DrawSkeletons(p_Renderer);
    DrawNudgeMarker(p_Renderer);
    DrawAimbotMarker(p_Renderer);

    if (!m_ShowWindow.load()) {
        return;
    }

    const ProbeSnapshot s_Snapshot = CopyLiveSnapshot();

    if (!s_Snapshot.HasCamera()) {
        return;
    }

    for (const ProbeActorRow& s_Row : s_Snapshot.m_NearestActors) {
        DrawActorMarker(p_Renderer, s_Row);
    }

    if (const auto s_ForwardScreen = ProjectToScreen(ForwardMarkerPosition(s_Snapshot))) {
        DrawScreenText(p_Renderer, "o", *s_ForwardScreen, c_ForwardColor, TextAlignment::Middle);
    }
}

// Runs on whatever thread calls ZInputAction::Analog (unknown). Reads only atomics, our own slot table and the
// action's name; calls no other game function and no ImGui. With "Find look inputs" and Aimbot off and no look output
// it returns at once and the game's call goes on untouched. With only Aimbot ticked (tick and go) every call costs a
// name copy and up to four hash compares (FindWatchedSlot), and only the two look names are recorded. The value only
// changes for the two look names while the output is live (FindLookDelta): by each publish's delta at most once per
// axis (review A5), or, under the hard lock, replaced by that delta (0 once taken). Every other call gets the original
// value back.
DEFINE_PLUGIN_DETOUR(AimAssist, float, ZInputAction_Analog, ZInputAction* th, int32_t controllerId) {
    const bool s_Find = m_FindLookInputs.load(std::memory_order_acquire);
    const bool s_Watch = !s_Find && m_AimbotEnabled.load(std::memory_order_acquire);
    const int64_t s_OutputTicks = m_LookOutputTicks.load(std::memory_order_acquire);

    if (!s_Find && !s_Watch && s_OutputTicks == 0) {
        return HookResult<float>(HookAction::Continue());
    }

    if (!th || !th->m_szName) {
        return HookResult<float>(HookAction::Continue());
    }

    const ActionName s_Name = CopyActionName(th->m_szName);

    // Review F4: two long names sharing their first 47 characters would otherwise compare equal.
    if (s_Name.m_Truncated) {
        return HookResult<float>(HookAction::Continue());
    }

    const int s_WatchSlot = s_Watch ? FindWatchedSlot(s_Name) : -1;
    const std::optional<LookDelta> s_Delta = s_OutputTicks != 0 ? FindLookDelta(s_Name, s_OutputTicks) : std::nullopt;

    if (!s_Find && s_WatchSlot < 0 && !s_Delta) {
        return HookResult<float>(HookAction::Continue());
    }

    const float s_Value = p_Hook->CallOriginal(th, controllerId);

    // The raw value: the table and u_ref never see our own delta.
    if (s_Find) {
        RecordLookInput(s_Name, s_Value);
    }
    else if (s_WatchSlot >= 0) {
        RecordSlotInput(s_WatchSlot, s_Value);
    }

    if (!s_Delta) {
        return HookResult<float>(HookAction::Return(), s_Value);
    }

    // Hard lock: the game gets our value only, on every call to the two names while the output is live: the delta the
    // first time, 0 after it was taken (later calls, dead-zone and calibration zero frames). The user's value goes
    // nowhere, so it isn't counted as user input either; it is only recorded as ignored.
    if (s_Delta->m_Replace) {
        StoreMax(m_LookIgnoredInput, std::fabs(s_Value));

        const float s_Ours = std::isfinite(s_Delta->m_Value) ? s_Delta->m_Value : 0.f;

        if (s_Ours != 0.f) {
            (s_Delta->m_IsVertical ? m_LookConsumedVertical : m_LookConsumedHorizontal)
                .fetch_add(s_Ours, std::memory_order_relaxed);
        }

        return HookResult<float>(HookAction::Return(), s_Ours);
    }

    // Review A3: the user's own input on the two names on every call while the output is live, whether or not this
    // call adds a delta, so a hand on the mouse is accounted for instead of switching the checks off.
    StoreMax(m_LookUserInput, std::fabs(s_Value));

    if (std::isfinite(s_Value)) {
        (s_Delta->m_IsVertical ? m_LookUserVertical : m_LookUserHorizontal)
            .fetch_add(s_Value, std::memory_order_relaxed);
    }

    if (s_Delta->m_Value == 0.f || !std::isfinite(s_Delta->m_Value)) {
        return HookResult<float>(HookAction::Return(), s_Value);
    }

    // What the game actually received, for the calibration and the progress check (review F1, F2).
    (s_Delta->m_IsVertical ? m_LookConsumedVertical : m_LookConsumedHorizontal)
        .fetch_add(s_Delta->m_Value, std::memory_order_relaxed);

    return HookResult<float>(HookAction::Return(), s_Value + s_Delta->m_Value);
}

// Any thread. The delta for this call, or nothing when the name isn't one of the two look names, the output is over
// 50 ms old (no game-thread update means pause, menu or loading), the owning feature is off, right mouse isn't held
// (as read at the start of the last game frame) or the SDK UI has focus. The delta is 0 once this publish was added.
// The replace flag is read after the delta: PublishLookOutput stores it before the deltas, ClearLookOutput clears it
// before anything else.
std::optional<LookDelta> AimAssist::FindLookDelta(const ActionName& p_Name, int64_t p_OutputTicks) {
    if (!IsLookOwnerEnabled(m_LookOwner.load()) || m_AimKeyState.load() != AimKeyState::Held ||
        m_UiHasFocus.load()) {
        return std::nullopt;
    }

    const int64_t s_Age = std::chrono::steady_clock::now().time_since_epoch().count() - p_OutputTicks;

    if (s_Age > std::chrono::duration_cast<std::chrono::steady_clock::duration>(c_MaxOutputAge).count()) {
        return std::nullopt;
    }

    const ActionName* s_Horizontal = FindReadyName(m_LookHorizontalSlot.load());

    if (s_Horizontal && IsSameName(*s_Horizontal, p_Name)) {
        const float s_Delta = TakeLookOutput(m_LookOutputHorizontal, m_LookTakenHorizontal, m_LookHitsHorizontal);
        return LookDelta { s_Delta, false, m_LookReplace.load() };
    }

    const ActionName* s_Vertical = FindReadyName(m_LookVerticalSlot.load());

    if (s_Vertical && IsSameName(*s_Vertical, p_Name)) {
        const float s_Delta = TakeLookOutput(m_LookOutputVertical, m_LookTakenVertical, m_LookHitsVertical);
        return LookDelta { s_Delta, true, m_LookReplace.load() };
    }

    return std::nullopt;
}

// Game thread, once per frame: what the detour did since the last frame.
LookFrame AimAssist::TakeLookFrame() {
    return LookFrame {
        m_LookConsumedHorizontal.exchange(0.f), m_LookConsumedVertical.exchange(0.f), m_LookUserInput.exchange(0.f),
        m_LookUserHorizontal.exchange(0.f), m_LookUserVertical.exchange(0.f), m_LookIgnoredInput.exchange(0.f)
    };
}

// Any thread.
bool AimAssist::IsLookOwnerEnabled(LookOwner p_Owner) const {
    switch (p_Owner) {
        case LookOwner::Nudge: return m_NudgeEnabled.load();
        case LookOwner::Aimbot: return m_AimbotEnabled.load();
        default: return false;
    }
}

// Thread unknown. Atomics only: the output goes to 0 at once and the game thread ends any run on its next update.
DEFINE_PLUGIN_DETOUR(AimAssist, void, OnClearScene, ZEntitySceneContext* th, bool p_FullyUnloadScene) {
    ClearLookOutput();
    m_SceneClearRequested.store(true);

    return HookResult<void>(HookAction::Continue());
}

// Any thread. A name takes a slot on its first non-zero value, so the 64 slots go to names that ever moved. From
// then on every call is counted. NaN never claims a slot and never becomes the peak.
void AimAssist::RecordLookInput(const ActionName& p_Name, float p_Value) {
    const int s_Slot = FindOrClaimLookSlot(p_Name, std::fabs(p_Value) > 0.f);

    if (s_Slot >= 0) {
        RecordSlotInput(s_Slot, p_Value);
    }
}

// Any thread. p_Slot is a ready slot.
void AimAssist::RecordSlotInput(int p_Slot, float p_Value) {
    LookInputSlot& s_Entry = m_LookInputs[p_Slot];
    s_Entry.m_Calls.fetch_add(1, std::memory_order_relaxed);
    StoreMax(s_Entry.m_FramePeak, std::fabs(p_Value));
}

// Any thread, tick and go: the slot to record this call in while only Aimbot is ticked, -1 for any other name. The
// chosen names first (a name picked in the combos wins), then the two default names. Each test is a hash and length
// compare that fails at once for other names. A default name gets its slot on its first call, value 0 or not: the game
// calls both every frame (the 2026-12-16 dump shows 1.0 calls per frame at a peak of 0), so they are ready on the
// first frame after the tick, and the scan in FindOrClaimLookSlot runs only until each slot index is cached.
int AimAssist::FindWatchedSlot(const ActionName& p_Name) {
    const int s_Horizontal = m_HorizontalChoice.load(std::memory_order_relaxed);

    if (const ActionName* s_Chosen = FindReadyName(s_Horizontal); s_Chosen && IsSameName(*s_Chosen, p_Name)) {
        return s_Horizontal;
    }

    const int s_Vertical = m_VerticalChoice.load(std::memory_order_relaxed);

    if (const ActionName* s_Chosen = FindReadyName(s_Vertical); s_Chosen && IsSameName(*s_Chosen, p_Name)) {
        return s_Vertical;
    }

    if (IsSameName(p_Name, c_DefaultHorizontalAction)) {
        return WatchDefaultName(m_DefaultHorizontalSlot, p_Name);
    }

    if (IsSameName(p_Name, c_DefaultVerticalAction)) {
        return WatchDefaultName(m_DefaultVerticalSlot, p_Name);
    }

    return -1;
}

// Any thread. The default name's slot, claimed on its first call. -1 while another thread is still writing a slot.
int AimAssist::WatchDefaultName(std::atomic<int>& p_Slot, const ActionName& p_Name) {
    int s_Slot = p_Slot.load(std::memory_order_relaxed);

    if (s_Slot < 0) {
        s_Slot = FindOrClaimLookSlot(p_Name, true);

        if (s_Slot >= 0) {
            p_Slot.store(s_Slot, std::memory_order_relaxed);
        }
    }

    return s_Slot;
}

// Any thread. Slots fill in order: an empty slot is claimed with one compare-exchange, and a slot another thread is
// still writing ends the search for this call. So a name never gets two slots and there are no gaps.
int AimAssist::FindOrClaimLookSlot(const ActionName& p_Name, bool p_MayClaim) {
    for (size_t i = 0; i < m_LookInputs.size(); ++i) {
        LookInputSlot& s_Slot = m_LookInputs[i];
        auto s_State = s_Slot.m_State.load(std::memory_order_acquire);

        if (s_State == LookInputSlotState::Empty) {
            if (!p_MayClaim) {
                return -1;
            }

            if (s_Slot.m_State.compare_exchange_strong(
                s_State, LookInputSlotState::Writing, std::memory_order_acquire
            )) {
                s_Slot.m_Name = p_Name;
                s_Slot.m_State.store(LookInputSlotState::Ready, std::memory_order_release);
                return static_cast<int>(i);
            }

            // Another thread claimed it first. s_State now holds its state.
        }

        if (s_State != LookInputSlotState::Ready) {
            return -1;
        }

        if (IsSameName(s_Slot.m_Name, p_Name)) {
            return static_cast<int>(i);
        }
    }

    if (p_MayClaim) {
        m_LookInputTableFull.store(true);
    }

    return -1;
}

// Any thread. Null for -1, out of range, or a slot that isn't ready.
const ActionName* AimAssist::FindReadyName(int p_Slot) const {
    if (p_Slot < 0 || p_Slot >= static_cast<int>(m_LookInputs.size())) {
        return nullptr;
    }

    const LookInputSlot& s_Slot = m_LookInputs[p_Slot];

    return s_Slot.m_State.load(std::memory_order_acquire) == LookInputSlotState::Ready ? &s_Slot.m_Name : nullptr;
}

// Game thread, every frame update. Takes the detour's counts since the last update ("one frame"), keeps one-second
// totals per name, publishes them once a second, and feeds u_ref from the chosen horizontal name.
void AimAssist::HarvestLookInputs(std::chrono::steady_clock::time_point p_Now, bool p_AimKeyHeld) {
    const int s_HorizontalSlot = m_HorizontalChoice.load();
    const int s_VerticalSlot = m_VerticalChoice.load();
    // Frozen while the nudge test is on, so u_ref can't change under a nudge or pick up fast aiming moves, and while
    // right mouse is held (review F1). Tick and go: also sampled while Aimbot is ticked, from the user's own moves.
    const bool s_SampleURef =
        (m_FindLookInputs.load() || m_AimbotEnabled.load()) && !m_NudgeEnabled.load() && !p_AimKeyHeld;
    float s_HorizontalPeak = 0.f;
    float s_VerticalPeak = 0.f;

    if (s_HorizontalSlot != m_URefSlot) {
        m_URefSlot = s_HorizontalSlot;
        m_URefSampleCount = 0;
        m_URefNextSample = 0;
        m_URef.store(0.f);
        m_URefSamplesUsed.store(0);
    }

    ++m_LookWindowFrames;
    const bool s_WindowDone = p_Now - m_LookWindowStart >= c_LookStatsWindow;

    for (size_t i = 0; i < m_LookInputs.size(); ++i) {
        LookInputSlot& s_Slot = m_LookInputs[i];

        // Slots fill in order and are never cleared, so the first one that isn't ready ends the list.
        if (s_Slot.m_State.load(std::memory_order_acquire) != LookInputSlotState::Ready) {
            break;
        }

        const float s_FramePeak = s_Slot.m_FramePeak.exchange(0.f, std::memory_order_relaxed);
        s_Slot.m_WindowCalls += s_Slot.m_Calls.exchange(0, std::memory_order_relaxed);
        s_Slot.m_WindowPeak = std::max(s_Slot.m_WindowPeak, s_FramePeak);

        if (static_cast<int>(i) == s_HorizontalSlot) {
            s_HorizontalPeak = s_FramePeak;
        }
        else if (static_cast<int>(i) == s_VerticalSlot) {
            s_VerticalPeak = s_FramePeak;
        }

        ChooseDefaultName(static_cast<int>(i), s_Slot.m_Name);

        if (s_WindowDone) {
            s_Slot.m_CallsPerFrame.store(
                static_cast<float>(s_Slot.m_WindowCalls) / static_cast<float>(m_LookWindowFrames)
            );
            s_Slot.m_PeakLastSecond.store(s_Slot.m_WindowPeak);
            s_Slot.m_WindowCalls = 0;
            s_Slot.m_WindowPeak = 0.f;
        }
    }

    if (s_WindowDone) {
        m_LookWindowStart = p_Now;
        m_LookWindowFrames = 0;
    }

    // Only frames where the hand clearly moves sideways: an up-down move also leaks small horizontal values, and
    // those would drag the median down. Before a vertical name is picked, s_VerticalPeak stays 0.
    if (s_SampleURef && s_HorizontalPeak > 0.f && s_HorizontalPeak > c_URefDominance * s_VerticalPeak) {
        AddURefSample(s_HorizontalPeak);
    }

    UpdateAimbotURef(p_Now);
}

// Game thread. Picks the two eIAKBMLook* names the first time they are seen, unless a name was picked already.
void AimAssist::ChooseDefaultName(int p_Slot, const ActionName& p_Name) {
    int s_None = -1;

    if (p_Name.View() == c_DefaultHorizontalName) {
        m_HorizontalChoice.compare_exchange_strong(s_None, p_Slot);
    }
    else if (p_Name.View() == c_DefaultVerticalName) {
        m_VerticalChoice.compare_exchange_strong(s_None, p_Slot);
    }
}

// Game thread. u_ref = median of the last 128 sideways frames' |values| of the horizontal look name, so a few fast
// flicks don't move it. Fixed arrays, no allocation.
void AimAssist::AddURefSample(float p_Value) {
    m_URefSamples[m_URefNextSample] = p_Value;
    m_URefNextSample = (m_URefNextSample + 1) % m_URefSamples.size();
    m_URefSampleCount = std::min(m_URefSampleCount + 1, m_URefSamples.size());

    std::array<float, c_URefSampleCapacity> s_Sorted = m_URefSamples;
    const auto s_Middle = s_Sorted.begin() + m_URefSampleCount / 2;
    std::nth_element(s_Sorted.begin(), s_Middle, s_Sorted.begin() + m_URefSampleCount);

    m_URefSamplesUsed.store(static_cast<uint32_t>(m_URefSampleCount));
    m_URef.store(m_URefSampleCount >= c_URefMinSamples ? *s_Middle : 0.f);
}

// Game thread, every frame after the harvest (tick and go). Publishes the u_ref the aimbot uses: the live median once
// it has its 30 frames, else the stored one if it was measured on the chosen horizontal name, else none. A live median
// is also queued for the ini when it is more than 5% off the value last written (QueueURefSave).
void AimAssist::UpdateAimbotURef(std::chrono::steady_clock::time_point p_Now) {
    const ActionName* s_Horizontal = FindReadyName(m_HorizontalChoice.load());
    const float s_Live = m_URef.load();

    if (s_Horizontal && s_Live > 0.f) {
        m_AimbotURef.store(s_Live);
        m_AimbotURefSource.store(URefSource::Live);
        QueueURefSave(s_Live, *s_Horizontal, p_Now);
        return;
    }

    const bool s_UseStored =
        s_Horizontal && m_StoredURef.m_Value > 0.f && IsSameName(m_StoredURef.m_Name, *s_Horizontal);

    m_AimbotURef.store(s_UseStored ? m_StoredURef.m_Value : 0.f);
    m_AimbotURefSource.store(s_UseStored ? URefSource::Stored : URefSource::None);
}

// Game thread. Compared with the value last written, not last frame's median, so a median that wobbles by a unit
// doesn't write; and at most one queued write a minute, so a session writes at most once a minute however it moves.
// The write itself waits until no press runs (UpdateAimbot).
void AimAssist::QueueURefSave(float p_Live, const ActionName& p_Name, std::chrono::steady_clock::time_point p_Now) {
    StoredURef& s_Stored = m_StoredURef;

    if (s_Stored.m_Value > 0.f && IsSameName(s_Stored.m_Name, p_Name) &&
        std::fabs(p_Live - s_Stored.m_Value) <= c_URefSaveChange * s_Stored.m_Value) {
        return;
    }

    if (s_Stored.m_LastWrite != std::chrono::steady_clock::time_point {} &&
        p_Now - s_Stored.m_LastWrite < c_URefMinWriteGap) {
        return;
    }

    s_Stored.m_LastWrite = p_Now;

    const char* s_Problem = m_Bones.PeTimestamp() == 0 ? "game build unknown" : FindStoredURefProblem(p_Live);

    if (!s_Problem && !IsStorableName(p_Name.View())) {
        s_Problem = "the look name can't be stored";
    }

    // The live median is the one in use either way; a stored value it replaced must not come back next launch.
    if (s_Problem) {
        DropStoredURef("not saved", s_Problem);
        return;
    }

    s_Stored.m_Value = p_Live;
    s_Stored.m_Name = p_Name;
    s_Stored.m_FileHasEntry = true;
    s_Stored.m_FileOp = GainFileOp::Save;
    s_Stored.m_FileNote = "the live median (written when no press runs)";
    s_Stored.m_FileReason = "";
}

// Game thread. The stored value stops being used, and its line is deleted if the ini holds one.
void AimAssist::DropStoredURef(const char* p_Note, const char* p_Reason) {
    StoredURef& s_Stored = m_StoredURef;

    s_Stored.m_Value = 0.f;
    s_Stored.m_FileNote = p_Note;
    s_Stored.m_FileReason = p_Reason;

    if (s_Stored.m_FileHasEntry) {
        s_Stored.m_FileHasEntry = false;
        s_Stored.m_FileOp = GainFileOp::Remove;
    }
}

// Game thread. Reads our right-mouse action while the nudge test or the aimbot is on, while their windows are open so
// they can show the key before anything is armed, and while look inputs are recorded so u_ref skips aimed frames.
// Digital is called with our own ZInputAction only.
bool AimAssist::ReadAimKey() {
    const bool s_Read = m_AimKeyBound.load() &&
                        (m_NudgeEnabled.load() || m_ShowNudgeWindow.load() || m_FindLookInputs.load() ||
                         m_AimbotEnabled.load() || m_ShowAimbotWindow.load());
    const bool s_Held = s_Read && Functions::ZInputAction_Digital->Call(&m_AimKeyAction, -1);

    m_AimKeyState.store(!s_Read ? AimKeyState::NotRead : s_Held ? AimKeyState::Held : AimKeyState::Released);

    return s_Held;
}

// Game thread, while the AIMBOT window is open and the check is ticked: the actor the aimbot would pick now (current
// sliders), and the unconfirmed type read on it. Its own actor pass; the ESP's comes after.
void AimAssist::UpdateActorTypeCheck() {
    ActorTypeCheck s_Check;
    const char* s_CameraProblem = "";
    const std::optional<CameraPose> s_Pose = m_ShowAimbotWindow.load() && m_CheckActorType.load()
                                                 ? ReadCameraPose(s_CameraProblem)
                                                 : std::nullopt;

    if (s_Pose) {
        const AimbotSettings s_Settings {
            m_AimbotFovDeg.load(), m_AimbotRange.load(), m_AimbotStrength.load(), m_AimbotHeadHeight.load()
        };

        CollectActors(s_Settings.m_Range, m_ActorFrame);

        // Foot + head height points only (no reader): this runs every frame while the window is open, outside the
        // aimbot's own cost readout.
        BonePass s_NoBones;
        const TargetChoice s_Choice =
            m_ActorFrame.m_Valid ? ChooseTarget(m_ActorFrame, *s_Pose, s_Settings, s_NoBones) : TargetChoice {};

        if (s_Choice.m_Actor) {
            s_Check = ReadActorType(s_Choice.m_Actor->m_Id);
            s_Check.m_Distance = s_Choice.m_Distance;
            s_Check.m_Angle = s_Choice.m_Angle;
        }
    }

    std::scoped_lock s_Lock(m_AimbotMutex);
    m_ActorTypeCheck = s_Check;
}

// Game thread, every frame while the aimbot is on (so with it off, End does nothing). Spec: the panic key switches the
// toggle off and stops any turn. Digital is called with our own ZInputAction only.
void AimAssist::HandlePanicKey() {
    if (!m_AimKeyBound.load() || !m_AimbotEnabled.load() ||
        !Functions::ZInputAction_Digital->Call(&m_PanicKeyAction, -1)) {
        return;
    }

    m_AimbotEnabled.store(false);

    if (IsAimbotActive(m_Aimbot.m_Status.m_Phase)) {
        StopAimbot("stopped: panic key (End)", "Aimbot unticked");
    }
    else {
        m_Aimbot.m_Status.m_Phase = AimbotPhase::Stopped;
        m_Aimbot.m_Status.m_Message = "panic key (End)";
        m_Aimbot.m_Status.m_Detail = "Aimbot unticked";
    }
}

// Game thread, while the AIMBOT window is open. Review F7: the game's own aim action, shown next to ours as a
// cross-check only; nothing acts on it.
void AimAssist::ReadGameAimKey() {
    if (!m_ShowAimbotWindow.load()) {
        m_GameAimState.store(AimKeyState::NotRead);
        return;
    }

    const bool s_Held = Functions::ZInputAction_Digital->Call(&m_GameAimAction, -1);
    m_GameAimState.store(s_Held ? AimKeyState::Held : AimKeyState::Released);
}

// Game thread, every frame while the aimbot is ticked. Review A2: the game's own shoot action, read-only through Digital
// as eIAKBMAim is (F7). Firing kicks the camera, so the tracking checks give recoil a grace window (c_RecoilGrace).
// Works whether the game binds it as hold or tap: every frame it reads held restarts the window.
void AimAssist::ReadShootKey(std::chrono::steady_clock::time_point p_Now) {
    if (!m_AimbotEnabled.load()) {
        m_ShootHeld = false;
        m_ShootState.store(AimKeyState::NotRead);
        return;
    }

    const bool s_Held = Functions::ZInputAction_Digital->Call(&m_ShootAction, -1);

    if (s_Held) {
        m_LastShotTime = p_Now;

        if (!m_ShootHeld) {
            ++m_ShootPressCount;
            m_ShootPresses.store(m_ShootPressCount);
        }
    }

    m_ShootHeld = s_Held;
    m_ShootState.store(s_Held ? AimKeyState::Held : AimKeyState::Released);
}

// Game thread. The shoot action read held within p_Window before p_Now.
bool AimAssist::ShotWithin(std::chrono::steady_clock::time_point p_Now, std::chrono::milliseconds p_Window) const {
    return m_LastShotTime != std::chrono::steady_clock::time_point {} && p_Now - m_LastShotTime <= p_Window;
}

// Game thread, once per frame. Review F3: while the SDK panel has focus the game's input is off and the key reads
// "released", so the last-held state isn't updated then. Closing the panel while still holding is not a new press: a
// real release has to come first.
AimKeyEdge AimAssist::ReadAimKeyEdge(bool p_HasFocus) {
    const bool s_Held = ReadAimKey();
    const AimKeyEdge s_Edge { s_Held, s_Held && !m_AimKeyWasHeld };

    if (!p_HasFocus) {
        m_AimKeyWasHeld = s_Held;
    }

    return s_Edge;
}

// Render thread. Lists every recorded name; picking one stores its slot index.
void AimAssist::DrawNameCombo(const char* p_Label, std::atomic<int>& p_Choice) {
    const int s_Choice = p_Choice.load();
    const ActionName* s_Current = FindReadyName(s_Choice);

    if (!ImGui::BeginCombo(p_Label, s_Current ? s_Current->m_Chars : "<pick a name>")) {
        return;
    }

    for (size_t i = 0; i < m_LookInputs.size(); ++i) {
        const ActionName* s_Name = FindReadyName(static_cast<int>(i));

        if (!s_Name) {
            break;
        }

        const bool s_IsSelected = static_cast<int>(i) == s_Choice;

        ImGui::PushID(static_cast<int>(i));

        if (ImGui::Selectable(s_Name->m_Chars, s_IsSelected)) {
            p_Choice.store(static_cast<int>(i));
        }

        if (s_IsSelected) {
            ImGui::SetItemDefaultFocus();
        }

        ImGui::PopID();
    }

    ImGui::EndCombo();
}

// Render thread. Our right-mouse action as the game thread last read it.
void AimAssist::DrawAimKeyState() {
    switch (m_AimKeyState.load()) {
        case AimKeyState::Held:
            ImGui::TextUnformatted("Aim key (right mouse) held: yes");
            break;
        case AimKeyState::Released:
            ImGui::TextUnformatted("Aim key (right mouse) held: no");
            break;
        default:
            ImGui::TextUnformatted("Aim key (right mouse) held: not read (no game update)");
            break;
    }
}

// Render thread. The checkbox can't be ticked until both names, u_ref and the binding are there; it can always be
// unticked. The game thread checks the same things again when a press starts a nudge.
void AimAssist::DrawNudgeControls() {
    DrawNameCombo("Horizontal look name", m_HorizontalChoice);
    DrawNameCombo("Vertical look name", m_VerticalChoice);

    if (!m_AimKeyBound.load()) {
        ImGui::TextUnformatted("Aim key binding failed (see log): the nudge test can't run.");
        return;
    }

    DrawAimKeyState();

    const int s_Horizontal = m_HorizontalChoice.load();
    const int s_Vertical = m_VerticalChoice.load();
    const bool s_IsReady = FindReadyName(s_Horizontal) && FindReadyName(s_Vertical) && s_Horizontal != s_Vertical &&
        m_URef.load() > 0.f;
    bool s_IsEnabled = m_NudgeEnabled.load();

    ImGui::BeginDisabled(!s_IsEnabled && !s_IsReady);

    // The nudge test and the aimbot share the look output, so ticking one unticks the other.
    if (ImGui::Checkbox("Nudge test", &s_IsEnabled)) {
        m_NudgeEnabled.store(s_IsEnabled);

        if (s_IsEnabled) {
            m_AimbotEnabled.store(false);
        }
    }

    ImGui::EndDisabled();

    if (!s_IsReady && !s_IsEnabled) {
        ImGui::TextUnformatted("Needs two different look names picked and u_ref measured.");
    }

    ImGui::TextUnformatted("While ticked: close the panel, then hold right mouse. One nudge per press, toward the x.");

    DrawNudgeStatus(CopyNudgeStatus());

    if (ImGui::Button("Dump nudge result to log")) {
        LogNudge();
    }
}

void AimAssist::DrawNudgeStatus(const NudgeStatus& p_Status) {
    const NudgeResult& s_Result = p_Status.m_Result;
    const ActionName* s_Horizontal = FindReadyName(s_Result.m_HorizontalSlot);
    const ActionName* s_Vertical = FindReadyName(s_Result.m_VerticalSlot);

    ImGui::Text(
        "Status: %s%s%s%s%s", NudgePhaseName(p_Status.m_Phase), *p_Status.m_Message ? ", " : "", p_Status.m_Message,
        *p_Status.m_Detail ? ": " : "", p_Status.m_Detail
    );

    if (p_Status.m_Phase == NudgePhase::Idle && !s_Horizontal) {
        return;
    }

    ImGui::Text(
        "Last nudge: names %s / %s, u_ref %s, %.2f s since the press", s_Horizontal ? s_Horizontal->m_Chars : "-",
        s_Vertical ? s_Vertical->m_Chars : "-", FormatMeasured(s_Result.m_URef, "").c_str(), s_Result.m_Seconds
    );
    ImGui::TextWrapped(
        "Horizontal pulse: %s", DescribeCalibration(s_Result.m_CalibrationYaw, "yaw", "pitch").c_str()
    );
    ImGui::TextWrapped(
        "Vertical pulse: %s", DescribeCalibration(s_Result.m_CalibrationPitch, "pitch", "yaw").c_str()
    );
    ImGui::Text(
        "Closed loop: %d frames, %s, last 30-frame turn ratio %s", s_Result.m_LoopFrames,
        s_Result.m_FramesToConverge >= 0 ? std::format("converged after {} frames", s_Result.m_FramesToConverge).c_str()
                                         : "not converged",
        FormatMeasured(s_Result.m_ProgressRatio, "").c_str()
    );
    ImGui::Text(
        "Error: yaw %s, pitch %s. Largest overshoot: yaw %.3f deg, pitch %.3f deg. Total turn %.2f deg",
        FormatMeasured(s_Result.m_ErrorYaw, " deg").c_str(), FormatMeasured(s_Result.m_ErrorPitch, " deg").c_str(),
        s_Result.m_OvershootYaw, s_Result.m_OvershootPitch, s_Result.m_TotalTurn
    );
    ImGui::Text(
        "Calls per frame (output frames the game took, 1 = all): horizontal %s, vertical %s. Your mouse input while it "
        "ran: calibration %.4g, loop %.4g",
        FormatMeasured(s_Result.m_CallsPerFrameHorizontal, "").c_str(),
        FormatMeasured(s_Result.m_CallsPerFrameVertical, "").c_str(), s_Result.m_CalibrationMouseInput,
        s_Result.m_LoopMouseInput
    );
}

// Render thread. Ready slot names never change, so they are read without a lock; everything else is atomics.
void AimAssist::DrawLookInputs() {
    bool s_Find = m_FindLookInputs.load();

    if (ImGui::Checkbox("Find look inputs", &s_Find)) {
        m_FindLookInputs.store(s_Find);
    }

    ImGui::TextUnformatted("Close the panel (Insert) before moving the mouse: while it has focus the game gets no input.");
    ImGui::TextUnformatted("Action names with a non-zero value in the last second (yellow: names from SDK history):");

    size_t s_Recorded = 0;
    size_t s_Listed = 0;

    if (ImGui::BeginTable(
        "AimAssistLookInputs", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit
    )) {
        for (const char* s_Header : { "Action name", "Calls per frame", "Peak |value|, last second" }) {
            ImGui::TableSetupColumn(s_Header);
        }

        ImGui::TableHeadersRow();

        for (const LookInputSlot& s_Slot : m_LookInputs) {
            if (s_Slot.m_State.load(std::memory_order_acquire) != LookInputSlotState::Ready) {
                break;
            }

            ++s_Recorded;
            const float s_Peak = s_Slot.m_PeakLastSecond.load();

            if (!(s_Peak > 0.f)) {
                continue;
            }

            ++s_Listed;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();

            if (IsHistoryLookName(s_Slot.m_Name.View())) {
                ImGui::TextColored(c_HistoryNameColor, "%s", s_Slot.m_Name.m_Chars);
            }
            else {
                ImGui::TextUnformatted(s_Slot.m_Name.m_Chars);
            }

            ImGui::TableNextColumn();
            ImGui::Text("%.1f", s_Slot.m_CallsPerFrame.load());
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", s_Peak);
        }

        ImGui::EndTable();
    }

    if (s_Listed == 0) {
        ImGui::TextUnformatted("none");
    }

    ImGui::Text(
        "%zu of %zu name slots used%s", s_Recorded, m_LookInputs.size(),
        m_LookInputTableFull.load() ? ", table full: later names are not recorded" : ""
    );

    const ActionName* s_Horizontal = FindReadyName(m_HorizontalChoice.load());
    const float s_URef = m_URef.load();
    const uint32_t s_Samples = m_URefSamplesUsed.load();

    if (!s_Horizontal) {
        ImGui::TextUnformatted("u_ref: no horizontal look name picked yet.");
    }
    else if (s_URef > 0.f) {
        ImGui::Text(
            "u_ref: %.4g (median per-frame |value| of %s over its last %u moving frames)%s", s_URef,
            s_Horizontal->m_Chars, s_Samples,
            m_NudgeEnabled.load() ? ", frozen while Nudge test is on" : ", not sampled while right mouse is held"
        );
    }
    else {
        ImGui::Text(
            "u_ref: not measured yet (%u of %u moving frames of %s). Move the mouse slowly left and right.", s_Samples,
            c_URefMinSamples, s_Horizontal->m_Chars
        );
    }

    if (ImGui::Button("Dump look inputs to log")) {
        LogLookInputs();
    }
}

// Render thread, on the dump button. Same reads as DrawLookInputs, but lists every recorded name.
void AimAssist::LogLookInputs() {
    Logger::Info("[AimAssist] ---- look inputs ----");
    Logger::Info(
        "[AimAssist] Find look inputs: {}, table full: {}", m_FindLookInputs.load() ? "on" : "off",
        m_LookInputTableFull.load() ? "yes" : "no"
    );

    size_t s_Recorded = 0;

    for (const LookInputSlot& s_Slot : m_LookInputs) {
        if (s_Slot.m_State.load(std::memory_order_acquire) != LookInputSlotState::Ready) {
            break;
        }

        ++s_Recorded;
        Logger::Info(
            "[AimAssist] look input {} | calls/frame {:.1f} | peak |value| last second {:.4g}{}", s_Slot.m_Name.View(),
            s_Slot.m_CallsPerFrame.load(), s_Slot.m_PeakLastSecond.load(),
            IsHistoryLookName(s_Slot.m_Name.View()) ? " | SDK history name" : ""
        );
    }

    Logger::Info("[AimAssist] {} of {} name slots used", s_Recorded, m_LookInputs.size());

    const ActionName* s_Horizontal = FindReadyName(m_HorizontalChoice.load());
    Logger::Info(
        "[AimAssist] u_ref {:.4g} from {} moving frames of {} (0 = not measured)", m_URef.load(),
        m_URefSamplesUsed.load(), s_Horizontal ? s_Horizontal->View() : std::string_view("<none>")
    );
}

void AimAssist::DrawNudgeWindow() {
    bool s_ShowWindow = true;

    ImGui::PushFont(SDK()->GetImGuiBlackFont());
    const bool s_IsExpanded = ImGui::Begin(ICON_MD_MOUSE " AIM NUDGE TEST", &s_ShowWindow);
    ImGui::PushFont(SDK()->GetImGuiRegularFont());

    if (s_IsExpanded) {
        DrawLookInputs();
        ImGui::Separator();
        DrawNudgeControls();
    }

    ImGui::PopFont();
    ImGui::End();
    ImGui::PopFont();

    if (!s_ShowWindow) {
        m_ShowNudgeWindow.store(false);
    }
}

// Game thread, every frame update. Stops come first; a nudge only starts on a new right-mouse press with the toggle
// already on and the SDK UI not focused, so ticking the toggle with the button down, or holding it through a pause,
// starts nothing.
void AimAssist::UpdateNudge(const FrameInput& p_Frame) {
    const auto s_Now = p_Frame.m_Now;
    const bool s_Enabled = m_NudgeEnabled.load();
    const bool s_HasFocus = p_Frame.m_HasFocus;
    const bool s_Held = p_Frame.m_AimKey.m_Held;
    const bool s_Pressed = s_Enabled && m_NudgeWasEnabled && p_Frame.m_AimKey.m_Pressed;

    m_NudgeWasEnabled = s_Enabled;
    m_Nudge.m_OutputHorizontal = 0.f;
    m_Nudge.m_OutputVertical = 0.f;

    const bool s_WasActive = IsNudgeActive(m_Nudge.m_Status.m_Phase);

    if (s_WasActive) {
        NudgeResult& s_Result = m_Nudge.m_Status.m_Result;
        float& s_UserInput = m_Nudge.m_Status.m_Phase == NudgePhase::ClosedLoop ? s_Result.m_LoopMouseInput
                                                                                 : s_Result.m_CalibrationMouseInput;
        s_UserInput = std::max(s_UserInput, p_Frame.m_Look.m_UserInput);

        if (const char* s_Reason = FindStopReason(
                "stopped: Nudge test unticked", s_Enabled, p_Frame.m_SceneCleared, p_Frame.m_FrameGap, s_Held,
                s_HasFocus
            )) {
            StopNudge(s_Reason);
        }
        else {
            StepNudge(p_Frame);
        }
    }
    else if (s_Pressed && !s_HasFocus) {
        StartNudge(s_Now);
    }
    else if (!s_Held) {
        // The x stays until the button is let go after a stop.
        m_Nudge.m_Status.m_HasTarget = false;
    }

    PublishNudgeStatus(s_WasActive || IsNudgeActive(m_Nudge.m_Status.m_Phase), s_Now);
}

// Game thread. Checks what the window checks, plus the camera, then waits for the aim-in camera move to settle.
void AimAssist::StartNudge(std::chrono::steady_clock::time_point p_Now) {
    const int s_Horizontal = m_HorizontalChoice.load();
    const int s_Vertical = m_VerticalChoice.load();
    const float s_URef = m_URef.load();
    const char* s_CameraProblem = "";
    const std::optional<CameraPose> s_Pose = ReadCameraPose(s_CameraProblem);

    m_Nudge = NudgeRun {};
    m_Nudge.m_PressTime = p_Now;

    {
        std::scoped_lock s_Lock(m_NudgeMutex);
        m_NudgeTrace.m_Count = 0;
    }

    const char* s_Problem = nullptr;

    if (!FindReadyName(s_Horizontal) || !FindReadyName(s_Vertical)) {
        s_Problem = "can't start: pick both look names";
    }
    else if (s_Horizontal == s_Vertical) {
        s_Problem = "can't start: pick two different look names";
    }
    else if (!(s_URef > 0.f) || !std::isfinite(s_URef)) {
        s_Problem = "can't start: u_ref not measured";
    }
    else if (!s_Pose) {
        s_Problem = "can't start: camera not usable";
    }

    NudgeStatus& s_Status = m_Nudge.m_Status;

    if (s_Problem) {
        s_Status.m_Phase = NudgePhase::Stopped;
        s_Status.m_Message = s_Problem;
        s_Status.m_Detail = s_Pose ? "" : s_CameraProblem;
        return;
    }

    s_Status.m_Phase = NudgePhase::Settling;
    s_Status.m_Message = "waiting for the aim-in camera move to settle";
    s_Status.m_Result.m_HorizontalSlot = s_Horizontal;
    s_Status.m_Result.m_VerticalSlot = s_Vertical;
    s_Status.m_Result.m_URef = s_URef;
    m_Nudge.m_Settle.m_PreviousForward = s_Pose->m_Forward;
    m_Nudge.m_Yaw = s_Pose->m_Yaw;
    m_Nudge.m_Pitch = s_Pose->m_Pitch;

    // Set before the first output is published, which happens frames later.
    m_LookHorizontalSlot.store(s_Horizontal);
    m_LookVerticalSlot.store(s_Vertical);
    m_LookHitsHorizontal.store(0);
    m_LookHitsVertical.store(0);
}

// Game thread. The checks that apply once turning has begun (total turn, 2 s), then the current phase's step.
void AimAssist::StepNudge(const FrameInput& p_Frame) {
    const auto p_Now = p_Frame.m_Now;
    const char* s_CameraProblem = "";
    const std::optional<CameraPose> s_Pose = ReadCameraPose(s_CameraProblem);

    if (!s_Pose) {
        StopNudge("stopped: camera not usable", s_CameraProblem);
        return;
    }

    m_Nudge.m_Yaw = s_Pose->m_Yaw;
    m_Nudge.m_Pitch = s_Pose->m_Pitch;

    if (m_Nudge.m_Status.m_Phase == NudgePhase::Settling) {
        if (!StepSettleCheck(m_Nudge.m_Settle, *s_Pose, p_Now - m_Nudge.m_PressTime >= c_SettleMaxTime)) {
            return;
        }

        BeginCalibration(*s_Pose, p_Now);
    }

    NudgeResult& s_Result = m_Nudge.m_Status.m_Result;
    const std::optional<AimError> s_Error = ComputeAimError(*s_Pose, m_Nudge.m_Status.m_Target);

    if (!s_Error) {
        StopNudge("stopped: target too close to the camera");
        return;
    }

    s_Result.m_ErrorYaw = s_Error->m_Yaw;
    s_Result.m_ErrorPitch = s_Error->m_Pitch;
    s_Result.m_TotalTurn = AngleBetweenDeg(m_Nudge.m_StartForward, s_Pose->m_Forward);

    if (!(s_Result.m_TotalTurn <= c_MaxTotalTurnDeg)) {
        StopNudge("stopped: total turn over 15 deg");
        return;
    }

    if (p_Now - m_Nudge.m_CalibrationStart > c_NudgeMaxTime) {
        StopNudge("stopped: 2 s elapsed");
        return;
    }

    if (m_Nudge.m_Status.m_Phase == NudgePhase::ClosedLoop) {
        StepClosedLoop(*s_Pose, p_Frame);
    }
    else {
        StepCalibration(*s_Pose, p_Frame);
    }
}

// Game thread. Fixes the target in the world from the settled camera; the total-turn and 2 s limits count from here.
void AimAssist::BeginCalibration(const CameraPose& p_Pose, std::chrono::steady_clock::time_point p_Now) {
    m_Nudge.m_Status.m_Target = MakeNudgeTarget(p_Pose);
    m_Nudge.m_Status.m_HasTarget = true;
    m_Nudge.m_StartForward = p_Pose.m_Forward;
    m_Nudge.m_CalibrationStart = p_Now;
    m_Nudge.m_Status.m_Phase = NudgePhase::CalibrateYaw;
    m_Nudge.m_Status.m_Message = "horizontal pulse";

    BeginCalibrationRun(m_Nudge.m_Calibration, p_Pose, m_Nudge.m_Status.m_Result.m_URef);
}

// Game thread. The shared calibration (yaw, then pitch); the closed loop starts on the frame it finishes.
void AimAssist::StepCalibration(const CameraPose& p_Pose, const FrameInput& p_Frame) {
    CalibrationRun& s_Run = m_Nudge.m_Calibration;
    NudgeResult& s_Result = m_Nudge.m_Status.m_Result;
    const CalibrationStep s_Step = StepCalibrationRun(s_Run, p_Pose, p_Frame.m_Look);

    s_Result.m_CalibrationYaw = s_Run.m_Yaw;
    s_Result.m_CalibrationPitch = s_Run.m_Pitch;

    if (s_Step.m_Outcome == CalibrationOutcome::NotConsumed) {
        StopNudge(
            "stopped: look input not consumed",
            s_Run.m_IsPitch ? "vertical pulse turned the camera less than the threshold (0.05 deg or 3x drift)"
                            : "horizontal pulse turned the camera less than the threshold (0.05 deg or 3x drift)"
        );
        return;
    }

    if (s_Step.m_Outcome == CalibrationOutcome::Running) {
        m_Nudge.m_Status.m_Phase = s_Run.m_IsPitch ? NudgePhase::CalibratePitch : NudgePhase::CalibrateYaw;
        m_Nudge.m_Status.m_Message = s_Run.m_IsPitch ? "vertical pulse" : "horizontal pulse";
        PublishNudgeOutput(s_Step.m_Horizontal, s_Step.m_Vertical, p_Frame.m_Now);
        return;
    }

    m_Nudge.m_Status.m_Phase = NudgePhase::ClosedLoop;
    m_Nudge.m_Status.m_Message = "turning toward the x";
    StepClosedLoop(p_Pose, p_Frame);
}

// Game thread. The shared control law with k = 0.3, using this frame's errors (review F1: at most 0.5 deg a frame).
void AimAssist::StepClosedLoop(const CameraPose& p_Pose, const FrameInput& p_Frame) {
    NudgeResult& s_Result = m_Nudge.m_Status.m_Result;
    const float s_ErrorYaw = s_Result.m_ErrorYaw;
    const float s_ErrorPitch = s_Result.m_ErrorPitch;
    const float s_GainYaw = s_Result.m_CalibrationYaw.m_Gain;
    const float s_GainPitch = s_Result.m_CalibrationPitch.m_Gain;

    if (s_Result.m_LoopFrames == 0) {
        m_Nudge.m_InitialErrorSignYaw = s_ErrorYaw < 0.f ? -1.f : 1.f;
        m_Nudge.m_InitialErrorSignPitch = s_ErrorPitch < 0.f ? -1.f : 1.f;
        BeginProgressWindow(m_Nudge.m_Progress, p_Pose);
    }

    ++s_Result.m_LoopFrames;

    const ProgressVerdict s_Progress =
        StepProgressWindow(m_Nudge.m_Progress, p_Pose, p_Frame.m_Look, s_GainYaw, s_GainPitch, c_MaxGainRatio, false);
    s_Result.m_ProgressRatio = m_Nudge.m_Progress.m_LastRatio;

    if (s_Progress == ProgressVerdict::NotConsumed) {
        StopNudge("stopped: look input not consumed", "camera turned under 10% of the expected turn over 30 frames");
        return;
    }
    s_Result.m_OvershootYaw = std::max(s_Result.m_OvershootYaw, -m_Nudge.m_InitialErrorSignYaw * s_ErrorYaw);
    s_Result.m_OvershootPitch = std::max(s_Result.m_OvershootPitch, -m_Nudge.m_InitialErrorSignPitch * s_ErrorPitch);

    if (std::fabs(s_ErrorYaw) < c_ConvergedDeg && std::fabs(s_ErrorPitch) < c_ConvergedDeg) {
        s_Result.m_FramesToConverge = s_Result.m_LoopFrames;
        StopNudge("done: both errors under 0.3 deg");
        return;
    }

    // NaN on the first frame, so the comparison is false and the count starts at 0.
    const float s_ErrorSize = std::hypot(s_ErrorYaw, s_ErrorPitch);
    m_Nudge.m_GrowingFrames = s_ErrorSize > m_Nudge.m_PreviousErrorSize ? m_Nudge.m_GrowingFrames + 1 : 0;
    m_Nudge.m_PreviousErrorSize = s_ErrorSize;

    if (m_Nudge.m_GrowingFrames >= c_MaxGrowingFrames) {
        StopNudge("stopped: error grew 6 frames in a row");
        return;
    }

    const float s_URef = s_Result.m_URef;

    PublishNudgeOutput(
        ComputeLookOutput(c_LoopGain, s_ErrorYaw, s_GainYaw, s_URef),
        ComputeLookOutput(c_LoopGain, s_ErrorPitch, s_GainPitch, s_URef), p_Frame.m_Now
    );
}

// Game thread. Replace flag, owner and deltas (each with this publish's sequence number) first, then the time stamp the
// detour checks. The flag only changes between presses (read once per press), and every press ends in a clear.
void AimAssist::PublishLookOutput(
    LookOwner p_Owner, float p_Horizontal, float p_Vertical, bool p_Replace,
    std::chrono::steady_clock::time_point p_Now
) {
    m_LookSequence = m_LookSequence == UINT32_MAX ? 1 : m_LookSequence + 1;

    m_LookReplace.store(p_Replace);
    m_LookOwner.store(p_Owner);
    m_LookOutputHorizontal.store(PackLookOutput(m_LookSequence, p_Horizontal));
    m_LookOutputVertical.store(PackLookOutput(m_LookSequence, p_Vertical));
    m_LookOutputTicks.store(p_Now.time_since_epoch().count());
}

// Game thread.
void AimAssist::PublishNudgeOutput(float p_Horizontal, float p_Vertical, std::chrono::steady_clock::time_point p_Now) {
    PublishLookOutput(LookOwner::Nudge, p_Horizontal, p_Vertical, false, p_Now);

    m_Nudge.m_OutputHorizontal = p_Horizontal;
    m_Nudge.m_OutputVertical = p_Vertical;
    ++m_Nudge.m_OutputFrames;
}

// Any thread. Replace flag first, so a detour call that reads it after this starts returns the user's own value; then
// the deltas (sequence 0, delta 0), then the stamp: a detour call that starts after this returns adds exactly 0 and
// returns the user's value untouched. A call already past its stamp check can still add the last delta, if it wasn't
// added yet, or replace the user's value once if it read the flag before this started.
void AimAssist::ClearLookOutput() {
    m_LookReplace.store(false);
    m_LookOutputHorizontal.store(0);
    m_LookOutputVertical.store(0);
    m_LookOutputTicks.store(0);
}

// Game thread. Output to 0 first, then the numbers for the window and the dump.
void AimAssist::StopNudge(const char* p_Reason, const char* p_Detail) {
    ClearLookOutput();

    NudgeStatus& s_Status = m_Nudge.m_Status;
    NudgeResult& s_Result = s_Status.m_Result;

    if (m_Nudge.m_OutputFrames > 0) {
        const auto s_Frames = static_cast<float>(m_Nudge.m_OutputFrames);
        s_Result.m_CallsPerFrameHorizontal = static_cast<float>(m_LookHitsHorizontal.load()) / s_Frames;
        s_Result.m_CallsPerFrameVertical = static_cast<float>(m_LookHitsVertical.load()) / s_Frames;
    }

    s_Status.m_Phase = NudgePhase::Stopped;
    s_Status.m_Message = p_Reason;
    s_Status.m_Detail = p_Detail;
}

// Game thread. One short lock per frame: the status copy and, while a nudge runs, one trace row.
void AimAssist::PublishNudgeStatus(bool p_AppendTrace, std::chrono::steady_clock::time_point p_Now) {
    if (p_AppendTrace) {
        m_Nudge.m_Status.m_Result.m_Seconds = std::chrono::duration<float>(p_Now - m_Nudge.m_PressTime).count();
    }

    std::scoped_lock s_Lock(m_NudgeMutex);
    m_NudgeStatus = m_Nudge.m_Status;

    if (p_AppendTrace) {
        const NudgeResult& s_Result = m_Nudge.m_Status.m_Result;

        m_NudgeTrace.Append(
            {
                s_Result.m_Seconds, NudgePhaseName(m_Nudge.m_Status.m_Phase), m_Nudge.m_Yaw, m_Nudge.m_Pitch,
                s_Result.m_ErrorYaw, s_Result.m_ErrorPitch, m_Nudge.m_OutputHorizontal, m_Nudge.m_OutputVertical
            }
        );
    }
}

NudgeStatus AimAssist::CopyNudgeStatus() {
    std::scoped_lock s_Lock(m_NudgeMutex);
    return m_NudgeStatus;
}

// Render thread, on a dump button.
void AimAssist::LogOutputLifetime() {
    Logger::Info(
        "[AimAssist] delta: each frame's value added to the game at most once per axis, never when over {} ms old",
        c_MaxOutputAge.count()
    );
}

// Render thread, on the button. Copies under the lock, logs outside it.
void AimAssist::LogNudge() {
    NudgeStatus s_Status;
    std::vector<TraceRow> s_Trace;

    {
        std::scoped_lock s_Lock(m_NudgeMutex);
        s_Status = m_NudgeStatus;
        s_Trace.assign(m_NudgeTrace.m_Rows.begin(), m_NudgeTrace.m_Rows.begin() + m_NudgeTrace.m_Count);
    }

    const NudgeResult& s_Result = s_Status.m_Result;
    const ActionName* s_Horizontal = FindReadyName(s_Result.m_HorizontalSlot);
    const ActionName* s_Vertical = FindReadyName(s_Result.m_VerticalSlot);

    Logger::Info("[AimAssist] ---- nudge test ----");
    Logger::Info(
        "[AimAssist] status: {}, {}{}{}", NudgePhaseName(s_Status.m_Phase), s_Status.m_Message,
        *s_Status.m_Detail ? ": " : "", s_Status.m_Detail
    );
    Logger::Info(
        "[AimAssist] names {} / {}, u_ref {}, {:.3f} s since the press",
        s_Horizontal ? s_Horizontal->View() : std::string_view("-"),
        s_Vertical ? s_Vertical->View() : std::string_view("-"), FormatMeasured(s_Result.m_URef, ""), s_Result.m_Seconds
    );
    Logger::Info(
        "[AimAssist] horizontal pulse: {}", DescribeCalibration(s_Result.m_CalibrationYaw, "yaw", "pitch")
    );
    Logger::Info(
        "[AimAssist] vertical pulse: {}", DescribeCalibration(s_Result.m_CalibrationPitch, "pitch", "yaw")
    );
    Logger::Info(
        "[AimAssist] closed loop {} frames, frames to converge {}, final error yaw {} pitch {}, overshoot yaw {:.3f} "
        "pitch {:.3f} deg, total turn {:.2f} deg, last 30-frame turn ratio {}",
        s_Result.m_LoopFrames, s_Result.m_FramesToConverge, FormatMeasured(s_Result.m_ErrorYaw, " deg"),
        FormatMeasured(s_Result.m_ErrorPitch, " deg"), s_Result.m_OvershootYaw, s_Result.m_OvershootPitch,
        s_Result.m_TotalTurn, FormatMeasured(s_Result.m_ProgressRatio, "")
    );
    Logger::Info(
        "[AimAssist] calls per frame (output frames the game took, 1 = all) horizontal {} vertical {}, user mouse input "
        "calibration {:.4g} loop {:.4g}",
        FormatMeasured(s_Result.m_CallsPerFrameHorizontal, ""), FormatMeasured(s_Result.m_CallsPerFrameVertical, ""),
        s_Result.m_CalibrationMouseInput, s_Result.m_LoopMouseInput
    );
    LogOutputLifetime();
    LogTrace(s_Trace);
}

// Render thread. The x sits at the nudge target from the end of settling until right mouse is let go.
void AimAssist::DrawNudgeMarker(IRenderer* p_Renderer) {
    SVector3 s_Target;

    {
        std::scoped_lock s_Lock(m_NudgeMutex);

        if (!m_NudgeStatus.m_HasTarget) {
            return;
        }

        s_Target = m_NudgeStatus.m_Target;
    }

    if (const auto s_Screen = ProjectToScreen(s_Target)) {
        DrawScreenText(p_Renderer, "x", *s_Screen, c_TargetMarkerColor, TextAlignment::Middle);
    }
}

DEFINE_ZHM_PLUGIN(AimAssist);

// Game thread, every frame update. Mirrors UpdateNudge: stops first; a press only starts with the toggle already on
// and the SDK UI not focused. A new scene stops a press but keeps the cached gain: its key (the two look names, the
// render FOV) is checked again at every press, and the stops still drop it.
void AimAssist::UpdateAimbot(const FrameInput& p_Frame) {
    const auto s_CostStart = std::chrono::steady_clock::now();
    const bool s_Enabled = m_AimbotEnabled.load();
    const bool s_Held = p_Frame.m_AimKey.m_Held;
    const bool s_Pressed = s_Enabled && m_AimbotWasEnabled && p_Frame.m_AimKey.m_Pressed;

    m_AimbotWasEnabled = s_Enabled;
    m_Bones.BeginFrame();
    m_BoneMicros = 0.f;
    m_Aimbot.m_OutputHorizontal = 0.f;
    m_Aimbot.m_OutputVertical = 0.f;
    m_Aimbot.m_IgnoredInput = p_Frame.m_Look.m_IgnoredInput;

    const bool s_WasActive = IsAimbotActive(m_Aimbot.m_Status.m_Phase);

    if (s_WasActive) {
        AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;
        s_Result.m_Shots = static_cast<int>(m_ShootPressCount - m_Aimbot.m_ShootPressesAtStart);
        ++m_Aimbot.m_PressFrames;

        if (m_Aimbot.m_Status.m_Phase == AimbotPhase::Tracking) {
            s_Result.m_TrackingMouseInput = std::max(s_Result.m_TrackingMouseInput, p_Frame.m_Look.m_UserInput);
        }

        s_Result.m_IgnoredMouseInput = std::max(s_Result.m_IgnoredMouseInput, p_Frame.m_Look.m_IgnoredInput);

        if (const char* s_Reason = FindStopReason(
                "stopped: Aimbot unticked", s_Enabled, p_Frame.m_SceneCleared, p_Frame.m_FrameGap, s_Held,
                p_Frame.m_HasFocus
            )) {
            StopAimbot(s_Reason);
        }
        else {
            StepAimbot(p_Frame);
        }
    }
    else if (s_Pressed && !p_Frame.m_HasFocus) {
        StartAimbot(p_Frame.m_Now);

        // A cached gain locks and turns on the press frame itself (StepAimbot skips the settle wait for it). A frame
        // gap is left to next frame's stop check.
        if (m_Aimbot.m_Status.m_Phase == AimbotPhase::Settling && m_Aimbot.m_Cached && !p_Frame.m_FrameGap) {
            StepAimbot(p_Frame);
        }
    }
    else if (!s_Held) {
        // The x stays until the button is let go after a stop.
        m_Aimbot.m_Status.m_HasTarget = false;
    }

    const bool s_InPress = s_WasActive || IsAimbotActive(m_Aimbot.m_Status.m_Phase);

    if (s_InPress) {
        AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;
        const float s_Micros =
            std::chrono::duration<float, std::micro>(std::chrono::steady_clock::now() - s_CostStart).count();

        s_Result.m_FrameMicros = s_Micros;
        s_Result.m_MaxFrameMicros = std::max(s_Result.m_MaxFrameMicros, s_Micros);
        s_Result.m_TotalMicros += s_Micros;
        ++s_Result.m_TimedFrames;

        const BoneReadStats& s_Bones = m_Bones.FrameStats();
        s_Result.m_BoneReadsLastFrame = static_cast<int>(s_Bones.m_Calls);
        s_Result.m_BoneReadsMaxFrame = std::max(s_Result.m_BoneReadsMaxFrame, s_Result.m_BoneReadsLastFrame);
        s_Result.m_BoneMicrosLast = m_BoneMicros;
        s_Result.m_BoneMicrosMax = std::max(s_Result.m_BoneMicrosMax, m_BoneMicros);
        s_Result.m_BonePageQueriesLast = s_Bones.m_PageQueries;
        s_Result.m_BoneVirtualQueries += s_Bones.m_VirtualQueries;
    }

    // Gain persist: the ini is written at most once per accepted measurement or drop, on the frame the press ends
    // (after the cost above, so the write isn't counted in it). Combined review C2: not a frame later, and not in
    // ~AimAssist, where the SDK holds the mod loader's mutex and SetSetting would wait on it forever.
    // Tick and go: a u_ref write waits for a frame with no gain write, so one frame never rewrites the file twice.
    if (!IsAimbotActive(m_Aimbot.m_Status.m_Phase)) {
        if (m_GainFileOp != GainFileOp::None) {
            FlushGainFile();
        }
        else if (m_StoredURef.m_FileOp != GainFileOp::None) {
            FlushURefFile();
        }
    }

    PublishAimbotStatus(s_InPress, p_Frame.m_Now);
}

// Game thread. The checks the nudge test makes at a press, then the settle wait (skipped with a cached gain).
void AimAssist::StartAimbot(std::chrono::steady_clock::time_point p_Now) {
    const int s_Horizontal = m_HorizontalChoice.load();
    const int s_Vertical = m_VerticalChoice.load();
    const float s_URef = m_AimbotURef.load();
    const URefSource s_URefSource = m_AimbotURefSource.load();
    const char* s_CameraProblem = "";
    const std::optional<CameraPose> s_Pose = ReadCameraPose(s_CameraProblem);

    m_Aimbot = AimbotRun {};
    m_Aimbot.m_PressTime = p_Now;
    m_Aimbot.m_ReactStart = p_Now;
    m_Aimbot.m_ShootPressesAtStart = m_ShootPressCount;

    {
        std::scoped_lock s_Lock(m_AimbotMutex);
        m_AimbotTrace.m_Count = 0;
    }

    AimbotStatus& s_Status = m_Aimbot.m_Status;
    AimbotResult& s_Result = s_Status.m_Result;
    const char* s_Problem = nullptr;
    const char* s_Detail = "";

    // Tick and go: nothing is sent until the names and u_ref are there, and the message says what to do.
    if (!FindReadyName(s_Horizontal) || !FindReadyName(s_Vertical)) {
        s_Problem = "not ready: move the mouse sideways a little, then hold right mouse";
        s_Detail = "look names not seen yet";
    }
    else if (s_Horizontal == s_Vertical) {
        s_Problem = "can't start: pick two different look names";
    }
    else if (!(s_URef > 0.f) || !std::isfinite(s_URef)) {
        s_Problem = "not ready: move the mouse sideways a little, then hold right mouse";
        s_Detail = "u_ref not measured yet (30 sideways frames)";
    }
    else if (!s_Pose) {
        s_Problem = "can't start: camera not usable";
        s_Detail = s_CameraProblem;
    }
    else if (!ReadPlayerSpatial()) {
        s_Problem = "can't start: no player";
    }

    if (s_Problem) {
        s_Status.m_Phase = AimbotPhase::Stopped;
        s_Status.m_Message = s_Problem;
        s_Status.m_Detail = s_Detail;
        return;
    }

    s_Status.m_Phase = AimbotPhase::Settling;
    s_Status.m_Message = "waiting for the aim-in camera move to settle";
    s_Result.m_HorizontalSlot = s_Horizontal;
    s_Result.m_VerticalSlot = s_Vertical;
    s_Result.m_URef = s_URef;
    s_Result.m_URefSource = s_URefSource;
    // Keyed on the names, not the slot indices (GainCache). A ready slot's name never changes.
    const ActionName* s_HorizontalName = FindReadyName(s_Horizontal);
    const ActionName* s_VerticalName = FindReadyName(s_Vertical);
    m_Aimbot.m_Cached = s_HorizontalName && s_VerticalName && std::isfinite(m_GainCache.m_Yaw) &&
        std::isfinite(m_GainCache.m_Pitch) && IsSameName(m_GainCache.m_HorizontalName, *s_HorizontalName) &&
        IsSameName(m_GainCache.m_VerticalName, *s_VerticalName);
    s_Result.m_Settings = AimbotSettings {
        m_AimbotFovDeg.load(), m_AimbotRange.load(), m_AimbotStrength.load(), m_AimbotHeadHeight.load(),
        m_AimbotHardLock.load(), m_AimbotLockSpeed.load(), m_AimbotAutoSwitch.load(), m_AimbotRetargetDelay.load(),
        m_AimbotLead.load(), m_AimbotHeadBone.load(), m_AimbotBoneOffset.load()
    };
    s_Result.m_BoneRightBuild = m_Bones.IsRightBuild();
    s_Result.m_BonePeTimestamp = m_Bones.PeTimestamp();
    m_Aimbot.m_Settle.m_PreviousForward = s_Pose->m_Forward;
    m_Aimbot.m_Yaw = s_Pose->m_Yaw;
    m_Aimbot.m_Pitch = s_Pose->m_Pitch;

    // Set before the first output is published: later this frame with a cached gain, else frames later.
    m_LookHorizontalSlot.store(s_Horizontal);
    m_LookVerticalSlot.store(s_Vertical);
    m_LookHitsHorizontal.store(0);
    m_LookHitsVertical.store(0);
}

// Game thread. Camera and player every frame; then the settle wait and the lock, then, every frame after the lock,
// the locked target and the total turn before the phase's own step.
void AimAssist::StepAimbot(const FrameInput& p_Frame) {
    const char* s_CameraProblem = "";
    const std::optional<CameraPose> s_Pose = ReadCameraPose(s_CameraProblem);

    if (!s_Pose) {
        StopAimbot("stopped: camera not usable", s_CameraProblem);
        return;
    }

    const ZSpatialEntity* s_Player = ReadPlayerSpatial();

    if (!s_Player) {
        StopAimbot("stopped: no player");
        return;
    }

    const SVector3 s_PlayerFoot = s_Player->m_mTransform.Trans;
    AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;

    m_Aimbot.m_Yaw = s_Pose->m_Yaw;
    m_Aimbot.m_Pitch = s_Pose->m_Pitch;
    s_Result.m_RenderFovDeg = m_RenderFovYDeg.load();

    if (!CheckCamera(*s_Pose, s_PlayerFoot, p_Frame.m_Look, ShotWithin(p_Frame.m_Now, c_RecoilGrace))) {
        return;
    }

    if (m_Aimbot.m_Status.m_Phase == AimbotPhase::Settling) {
        // Hard lock fix: with a cached gain nothing is measured, so the lock doesn't wait for the aim-in (StepAimIn
        // keeps what the wait protected). A press with no cached gain still waits: the calibration needs it (A6).
        const bool s_Settled = m_Aimbot.m_Cached ||
            StepAimbotSettleCheck(
                m_Aimbot.m_Settle, *s_Pose, s_Result.m_CameraToPlayer, s_Result.m_RenderFovDeg,
                p_Frame.m_Now - m_Aimbot.m_PressTime
            );

        if (!s_Settled || !LockTarget(*s_Pose, s_PlayerFoot, p_Frame.m_Now)) {
            return;
        }
    }
    else if (m_Aimbot.m_Status.m_Phase == AimbotPhase::Waiting && !StepWaiting(*s_Pose, s_PlayerFoot, p_Frame.m_Now)) {
        return;
    }

    if (!UpdateLockedTarget(*s_Pose, s_PlayerFoot, p_Frame.m_Now)) {
        return;
    }

    const float s_LargerError = std::max(std::fabs(s_Result.m_ErrorYaw), std::fabs(s_Result.m_ErrorPitch));

    if (s_Result.m_OneDegFrame < 0 && s_LargerError <= 1.f) {
        s_Result.m_OneDegFrame = m_Aimbot.m_PressFrames;
        s_Result.m_OneDegSeconds = std::chrono::duration<float>(p_Frame.m_Now - m_Aimbot.m_PressTime).count();
    }

    if (ReactEntry* s_React = CurrentReactEntry(); s_React && s_React->m_OnTargetFrames < 0 &&
        s_LargerError <= c_OnTargetDeg) {
        s_React->m_OnTargetFrames = m_Aimbot.m_PressFrames - m_Aimbot.m_ReactStartFrame;
        s_React->m_OnTargetMs =
            std::chrono::duration<float, std::milli>(p_Frame.m_Now - m_Aimbot.m_ReactStart).count();
        s_React->m_OnTargetSource = s_Result.m_HeadSource;
    }

    s_Result.m_TotalTurn = AngleBetweenDeg(m_Aimbot.m_StartForward, s_Pose->m_Forward);

    if (!(s_Result.m_TotalTurn <= c_AimbotTurnFovFactor * s_Result.m_Settings.m_FovDeg + c_AimbotTurnMarginDeg)) {
        StopAimbot("stopped: total turn over 2x FOV + 20 deg");
        return;
    }

    if (!m_Aimbot.m_AimInDone && !StepAimIn(*s_Pose, p_Frame.m_Now)) {
        return;
    }

    if (m_Aimbot.m_Status.m_Phase == AimbotPhase::Calibrating) {
        StepAimbotCalibration(*s_Pose, p_Frame);
    }
    else {
        StepTracking(*s_Pose, p_Frame);
    }
}

// Game thread, the press's first lock. Picks the target (PickTarget), then uses the cached gain if StartAimbot found one
// for the same two look names (its render FOV is checked when the aim-in is over, StepAimIn), else starts the
// calibration. False when nothing was locked (the press stopped, or waits for a target).
bool AimAssist::LockTarget(
    const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now
) {
    AimbotStatus& s_Status = m_Aimbot.m_Status;
    AimbotResult& s_Result = s_Status.m_Result;

    if (!PickTarget(p_Pose, p_PlayerFoot, p_Now)) {
        return false;
    }

    if (m_Aimbot.m_Cached) {
        s_Result.m_GainYaw = m_GainCache.m_Yaw;
        s_Result.m_GainPitch = m_GainCache.m_Pitch;
        s_Result.m_GainSource = m_GainCache.m_FromFile ? "loaded from file" : "cached";
        s_Status.m_Phase = AimbotPhase::Tracking;
        s_Status.m_Message = "tracking the head";
        m_Aimbot.m_TrackingStart = p_Now;
        m_Aimbot.m_AimInDone = false;
        m_Aimbot.m_CacheFovDeg = m_GainCache.m_FovDeg;
        m_Aimbot.m_Verified = false;
        m_Aimbot.m_GainConfirmed = false;
        m_Aimbot.m_VerifyStartYaw = p_Pose.m_Yaw;
        m_Aimbot.m_VerifyStartPitch = p_Pose.m_Pitch;
        return true;
    }

    s_Status.m_Phase = AimbotPhase::Calibrating;
    s_Status.m_Message = "measuring the look gain";
    m_Aimbot.m_WideCone = true;
    // Tick and go guard: a stored u_ref no live median has confirmed yet (another fps, mouse or sensitivity, or an
    // edited file) may be too big, and before the gain is known nothing bounds a pulse in degrees; the 2 deg pulse stop
    // sees a turn only after the lag. Half-size pulses halve that overshoot. Tracking doesn't use u_ref.
    const float s_PulseURef =
        s_Result.m_URefSource == URefSource::Stored ? c_StoredURefPulseFactor * s_Result.m_URef : s_Result.m_URef;
    BeginCalibrationRun(m_Aimbot.m_Calibration, p_Pose, s_PulseURef);
    RestartCalibrationStage(m_Aimbot.m_Calibration, CalibrationStage::Quiet, p_Pose);
    return true;
}

// Game thread, for the press's first lock and every re-lock (fight tracking). A fresh actor pass (CollectActors: one
// bounded pass, at most 500 entries) and the spec's pick (ChooseTarget). No candidate: with auto switch the press waits
// for one (Waiting, nothing sent, the user's mouse works), else it stops ("no target"). False when nothing was locked.
bool AimAssist::PickTarget(
    const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now
) {
    AimbotStatus& s_Status = m_Aimbot.m_Status;
    AimbotResult& s_Result = s_Status.m_Result;

    CollectActors(s_Result.m_Settings.m_Range, m_ActorFrame);
    ++s_Result.m_ActorPasses;
    s_Result.m_ActorsInRange = static_cast<int>(m_ActorFrame.m_Count);

    const char* s_Problem = m_ActorFrame.m_Problem;
    TargetChoice s_Choice;

    if (m_ActorFrame.m_Valid) {
        // CollectActors read the player again; use the same position for the whole frame.
        m_ActorFrame.m_PlayerFoot = p_PlayerFoot;

        BonePass s_Bones { &m_Bones };
        s_Choice = ChooseTarget(m_ActorFrame, p_Pose, s_Result.m_Settings, s_Bones);
        s_Problem = "no living NPC inside the FOV cone and range";
        m_BoneMicros += s_Bones.m_Micros;

        for (size_t i = 0; i < s_Bones.m_Fails.size(); ++i) {
            s_Result.m_CandidateFails[i] += s_Bones.m_Fails[i];
        }
    }

    s_Result.m_Candidates = s_Choice.m_Candidates;

    if (!s_Choice.m_Actor) {
        if (!s_Result.m_Settings.m_AutoSwitch) {
            StopAimbot("no target", s_Problem);
            return false;
        }

        s_Status.m_Phase = AimbotPhase::Waiting;
        s_Status.m_Message = "no target yet, your mouse is free";
        s_Status.m_Detail = s_Problem;
        return false;
    }

    const float s_SincePress = std::chrono::duration<float>(p_Now - m_Aimbot.m_PressTime).count();

    m_Aimbot.m_TargetId = s_Choice.m_Actor->m_Id;
    m_Aimbot.m_TargetFoot = s_Choice.m_Actor->m_Foot;
    m_Aimbot.m_StartForward = p_Pose.m_Forward;
    m_Aimbot.m_Lead = LeadEstimate { SVector3(), 0, p_Now };
    m_Aimbot.m_HasBoneOffset = s_Choice.m_HasBone;
    m_Aimbot.m_BoneOffset = s_Choice.m_BoneOffset;
    m_Aimbot.m_BoneHeldFrames = 0;
    m_Aimbot.m_InFallback = false;
    m_Aimbot.m_GoodReads = 0;
    m_Aimbot.m_HasAimOffset = false;
    m_Aimbot.m_Blending = false;
    s_Result.m_FailBits = 0;
    s_Result.m_FailBitsFrames = 0;

    OpenReactEntry(s_Choice.m_Angle, p_Now);

    if (s_Result.m_Locks == 0) {
        s_Result.m_LockFrame = m_Aimbot.m_PressFrames;
        s_Result.m_LockSeconds = s_SincePress;
    }
    else if (s_Result.m_SwitchCount > 0) {
        s_Result.m_Switches[s_Result.m_SwitchCount - 1].m_NextLockSeconds = s_SincePress;
    }

    ++s_Result.m_Locks;
    s_Result.m_LockAngle = s_Choice.m_Angle;
    s_Result.m_LockDistance = s_Choice.m_Distance;
    s_Status.m_HasTarget = true;
    return true;
}

// Game thread, every frame of Waiting (fight tracking). Nothing is sent: the output was cleared when the target was lost,
// so the user's own mouse works. After the retarget delay, one actor pass a frame looks for the next target by the
// press's rule. True when a target was locked this frame; tracking then goes on in the same frame.
bool AimAssist::StepWaiting(
    const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now
) {
    const AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;

    // No lock yet this press (auto switch, nothing in the cone at the press): the first lock, with its gain choice.
    if (s_Result.m_Locks == 0) {
        return LockTarget(p_Pose, p_PlayerFoot, p_Now);
    }

    const std::chrono::duration<float> s_Delay(s_Result.m_Settings.m_RetargetDelaySeconds);

    if (p_Now - m_Aimbot.m_LostTime < s_Delay) {
        m_Aimbot.m_Status.m_Message = "retarget delay";
        return false;
    }

    if (!PickTarget(p_Pose, p_PlayerFoot, p_Now)) {
        return false;
    }

    RelockTarget(p_Pose);
    return true;
}

// Game thread, every frame after the lock, once the target is alive this frame. The head point the tracking aims at:
// - the head joint (plus the offset up) when the read works;
// - after a failed read, the last good joint, kept as an offset from the foot so it moves with the target, for up to
//   c_BoneHoldFrames frames;
// - then, or with no good read since the lock, foot + head height, until c_BoneReturnReads good reads in a row.
// A change between the joint and foot + head height ramps the aimed point at c_HeadBlendSpeed (p_Seconds: since last
// frame) instead of jumping; joint-to-joint motion is followed as read. Values only: the offsets are vectors, and
// m_TargetId is only a number to BoneReader.
SVector3 AimAssist::ResolveLockedHead(const SVector3& p_Foot, const SMatrix43& p_World, float p_Seconds) {
    AimbotRun& s_Run = m_Aimbot;
    AimbotResult& s_Result = s_Run.m_Status.m_Result;
    const AimbotSettings& s_Settings = s_Result.m_Settings;
    const SVector3 s_Up(0.f, 0.f, s_Settings.m_BoneOffsetUp);
    SVector3 s_Bone;
    BoneFail s_Why = BoneFail::Disabled;
    const bool s_Ok = s_Settings.m_UseHeadBone &&
        ReadHeadBone(m_Bones, s_Run.m_TargetId, p_World, s_Bone, s_Why, m_BoneMicros);
    SVector3 s_Target; // aimed point minus the foot

    ++s_Result.m_LockedFails[static_cast<size_t>(s_Why)];
    s_Result.m_HeadFail = s_Why;
    s_Result.m_FailBits = (s_Result.m_FailBits << 1) | (s_Ok ? 0u : 1u);
    s_Result.m_FailBitsFrames = std::min(s_Result.m_FailBitsFrames + 1, c_BoneFailHistory);
    s_Run.m_GoodReads = s_Ok ? std::min(s_Run.m_GoodReads + 1, c_BoneReturnReads) : 0;
    s_Result.m_BoneAboveFoot = s_Ok ? s_Bone.z - p_Foot.z : c_NotMeasured;

    if (s_Ok && (!s_Run.m_InFallback || s_Run.m_GoodReads >= c_BoneReturnReads)) {
        s_Run.m_InFallback = false;
        s_Run.m_HasBoneOffset = true;
        s_Run.m_BoneOffset = s_Bone - p_Foot;
        s_Run.m_BoneHeldFrames = 0;
        s_Result.m_HeadSource = HeadSource::Bone;
        s_Target = s_Run.m_BoneOffset + s_Up;
    }
    else if (!s_Ok && s_Run.m_HasBoneOffset && s_Run.m_BoneHeldFrames < c_BoneHoldFrames) {
        ++s_Run.m_BoneHeldFrames;
        s_Result.m_HeadSource = HeadSource::BoneHeld;
        s_Result.m_BoneAboveFoot = s_Run.m_BoneOffset.z;
        s_Target = s_Run.m_BoneOffset + s_Up;
    }
    else {
        s_Run.m_InFallback = true;
        s_Run.m_HasBoneOffset = false;
        s_Result.m_HeadSource = HeadSource::Fallback;
        s_Target = SVector3(0.f, 0.f, s_Settings.m_HeadHeight);
    }

    const bool s_IsFallback = s_Result.m_HeadSource == HeadSource::Fallback;

    if (!s_Run.m_HasAimOffset) {
        s_Run.m_AimOffset = s_Target;
    }
    else {
        s_Run.m_Blending = s_Run.m_Blending || s_IsFallback != s_Run.m_AimWasFallback;

        const SVector3 s_Step = s_Target - s_Run.m_AimOffset;
        const float s_Length = s_Step.Length();
        const float s_Limit = c_HeadBlendSpeed * std::clamp(p_Seconds, 0.f, c_MaxSpeedFrameSeconds);

        if (s_Run.m_Blending && s_Length > s_Limit) {
            s_Run.m_AimOffset = s_Run.m_AimOffset + s_Step * (s_Limit / s_Length);
        }
        else {
            s_Run.m_AimOffset = s_Target;
            s_Run.m_Blending = false;
        }
    }

    s_Run.m_HasAimOffset = true;
    s_Run.m_AimWasFallback = s_IsFallback;
    s_Result.m_HeldFrames = s_Run.m_BoneHeldFrames;
    s_Result.m_GoodReads = s_Run.m_GoodReads;
    s_Result.m_AimAboveFoot = s_Run.m_AimOffset.z;
    return p_Foot + s_Run.m_AimOffset;
}

// Game thread, fight tracking: a new target was just picked (PickTarget) in a press that already had one. The gain the
// press used (cached or measured) is kept. What belonged to the last target starts over as on a fresh lock: the total
// turn (from this forward), the camera-jump history (the user's mouse moved the camera while waiting), the turned-away,
// oscillation and dead-zone state, the progress window and the soft start. Press-wide state stays: the press time, the
// aim-in watch, the settings, the shot count.
void AimAssist::RelockTarget(const CameraPose& p_Pose) {
    AimbotRun& s_Run = m_Aimbot;

    s_Run.m_Status.m_Phase = AimbotPhase::Tracking;
    s_Run.m_Status.m_Message = "tracking the head";
    s_Run.m_Status.m_Detail = "";
    s_Run.m_WideCone = false;
    s_Run.m_Verified = false;
    s_Run.m_VerifyStartYaw = p_Pose.m_Yaw;
    s_Run.m_VerifyStartPitch = p_Pose.m_Pitch;
    s_Run.m_VerifyExpectedYaw = 0.f;
    s_Run.m_VerifyExpectedPitch = 0.f;
    s_Run.m_HasLastCamera = false;
    s_Run.m_LastExpectedTurns = {};
    s_Run.m_LastYaw = c_NotMeasured;
    s_Run.m_LastPitch = c_NotMeasured;
    s_Run.m_LastErrorYaw = c_NotMeasured;
    s_Run.m_LastErrorPitch = c_NotMeasured;
    s_Run.m_LastConsumedHorizontal = 0.f;
    s_Run.m_LastConsumedVertical = 0.f;
    s_Run.m_LastUserHorizontal = 0.f;
    s_Run.m_LastUserVertical = 0.f;
    s_Run.m_SentHistory = 0;
    s_Run.m_AwayFrames = 0;
    s_Run.m_SignsYaw = SignChanges {};
    s_Run.m_SignsPitch = SignChanges {};
    s_Run.m_InDeadZone = false;
    s_Run.m_RelockHold = c_RelockHoldFrames;
    BeginProgressWindow(s_Run.m_Progress, p_Pose, c_FirstProgressFrames);
}

// Game thread, from UpdateLockedTarget: the locked target died, vanished, left the range or left the cone. Spec v1, and
// with auto switch off or before the gain is known (calibrating): stop for this press. Auto switch: the output is
// cleared at once (the user's mouse is back), and the press waits (Waiting) and picks the next target after the
// retarget delay. Caps: c_AimbotMaxLocksPerPress targets a press, c_AimbotMaxLostAlive losses of a target still
// alive (p_StillAlive). Combined review C1: a live target lost before the cached gain was confirmed may have been pushed
// out by a wrong gain, before any stop that drops the gain could see it. The press stops and the next one measures.
void AimAssist::LoseTarget(
    const char* p_Reason, const char* p_StopReason, bool p_StillAlive, std::chrono::steady_clock::time_point p_Now
) {
    AimbotRun& s_Run = m_Aimbot;
    AimbotResult& s_Result = s_Run.m_Status.m_Result;

    if (p_StillAlive && !s_Run.m_GainConfirmed) {
        DropCachedGain("dropped: target lost before the gain was confirmed");
        StopAimbot(p_StopReason, "the stored gain wasn't confirmed yet, so it's measured again on the next press");
        return;
    }

    if (!s_Result.m_Settings.m_AutoSwitch || s_Run.m_Status.m_Phase != AimbotPhase::Tracking) {
        StopAimbot(p_StopReason);
        return;
    }

    if (s_Result.m_Locks >= c_AimbotMaxLocksPerPress) {
        StopAimbot(p_StopReason, "auto switch: 10 targets in this press, let go and press again");
        return;
    }

    if (p_StillAlive && s_Result.m_LostAlive >= c_AimbotMaxLostAlive) {
        StopAimbot(p_StopReason, "auto switch: 3 live targets lost in this press, let go and press again");
        return;
    }

    ClearLookOutput();
    CloseReactEntry(p_Reason);
    s_Run.m_ReactStart = p_Now;
    s_Run.m_ReactStartFrame = s_Run.m_PressFrames;

    if (p_StillAlive) {
        ++s_Result.m_LostAlive;
    }

    if (s_Result.m_SwitchCount < static_cast<int>(s_Result.m_Switches.size())) {
        AimbotSwitch& s_Switch = s_Result.m_Switches[s_Result.m_SwitchCount++];
        s_Switch.m_Reason = p_Reason;
        s_Switch.m_LostSeconds = std::chrono::duration<float>(p_Now - s_Run.m_PressTime).count();
    }

    s_Run.m_Status.m_Phase = AimbotPhase::Waiting;
    s_Run.m_Status.m_Message = "retarget delay";
    s_Run.m_Status.m_Detail = p_Reason;
    s_Run.m_Status.m_HasTarget = false;
    s_Run.m_TargetId = 0;
    s_Run.m_LostTime = p_Now;
    s_Run.m_HasLastCamera = false;
}

// Game thread, every frame of a press. The cutscene backstop: camera far from 47 in every phase; from the first frame
// after the lock, a camera jump in position, or in forward beyond what the input explains (once the gain is known).
// A change of camera entity is only counted. Review A2: the forward check is off within the recoil grace (p_Recoil).
// False when it stopped the press.
bool AimAssist::CheckCamera(
    const CameraPose& p_Pose, const SVector3& p_PlayerFoot, const LookFrame& p_Look, bool p_Recoil
) {
    AimbotRun& s_Run = m_Aimbot;
    AimbotResult& s_Result = s_Run.m_Status.m_Result;

    s_Result.m_CameraToPlayer =
        (p_Pose.m_Position - HeadPosition(p_PlayerFoot, s_Result.m_Settings.m_HeadHeight)).Length();

    if (!(s_Result.m_CameraToPlayer <= c_MaxCameraToPlayer)) {
        StopAimbot("stopped: camera far from 47", "over 10 m away: cutscene or another camera?");
        return false;
    }

    const bool s_IsLocked = s_Run.m_Status.m_Phase == AimbotPhase::Calibrating ||
        s_Run.m_Status.m_Phase == AimbotPhase::Tracking;

    if (!s_IsLocked) {
        return true;
    }

    // What this frame's reported input will turn: our output and, on either axis, the user's own mouse. Unknown
    // until the gain is (first calibration), and then the forward check is skipped.
    const bool s_GainKnown = std::isfinite(s_Result.m_GainYaw) && std::isfinite(s_Result.m_GainPitch);
    const float s_ExpectedTurn = s_GainKnown
                                     ? std::hypot(
                                           std::fabs(s_Result.m_GainYaw) *
                                               (std::fabs(p_Look.m_ConsumedHorizontal) + p_Look.m_UserInput),
                                           std::fabs(s_Result.m_GainPitch) *
                                               (std::fabs(p_Look.m_ConsumedVertical) + p_Look.m_UserInput)
                                       )
                                     : 0.f;

    if (s_Run.m_HasLastCamera) {
        if (p_Pose.m_CameraId != s_Run.m_CameraId) {
            ++s_Result.m_CameraChanges;
        }

        if (!((p_Pose.m_Position - s_Run.m_LastCameraPosition).Length() <= c_MaxCameraStep)) {
            StopAimbot("stopped: camera jumped", "moved over 1 m in one frame: cut or another camera?");
            return false;
        }

        const float s_Limit = std::max(
            c_MinCameraJumpDeg,
            c_CameraJumpFactor * std::max({ s_ExpectedTurn, s_Run.m_LastExpectedTurns[0], s_Run.m_LastExpectedTurns[1] })
        );

        if (s_GainKnown && !p_Recoil && s_Run.m_RelockHold == 0 &&
            AngleBetweenDeg(s_Run.m_LastForward, p_Pose.m_Forward) > s_Limit) {
            StopAimbot("stopped: camera jumped", "turned more in one frame than the input explains: cut?");
            return false;
        }
    }

    s_Run.m_HasLastCamera = true;
    s_Run.m_LastCameraPosition = p_Pose.m_Position;
    s_Run.m_LastForward = p_Pose.m_Forward;
    s_Run.m_LastExpectedTurns = { s_ExpectedTurn, s_Run.m_LastExpectedTurns[0] };
    s_Run.m_CameraId = p_Pose.m_CameraId;
    return true;
}

// Game thread, every frame of a cached press until the aim-in is over: the render FOV still (under 0.05 deg a frame) for
// 5 frames and 0.3 s since the press, or 0.5 s, as the A6 settle. Then review A1's check, moved here from the lock: the
// FOV is compared with the one the cached gain was measured at, and over 10% apart stops the press and drops the cache
// (the next press measures again). Either FOV unknown (NaN): the cache is used. False when it stopped the press.
bool AimAssist::StepAimIn(const CameraPose& p_Pose, std::chrono::steady_clock::time_point p_Now) {
    AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;
    SettleCheck& s_Check = m_Aimbot.m_AimIn;
    const float s_FovStep = std::fabs(s_Result.m_RenderFovDeg - s_Check.m_PreviousFovDeg);
    const auto s_SincePress = p_Now - m_Aimbot.m_PressTime;

    s_Check.m_PreviousFovDeg = s_Result.m_RenderFovDeg;
    s_Check.m_StableFrames = !(s_FovStep >= c_SettleMaxFovStepDeg) ? s_Check.m_StableFrames + 1 : 0;

    if (!((s_Check.m_StableFrames >= c_SettleFrames && s_SincePress >= c_AimbotSettleMinTime) ||
          s_SincePress >= c_SettleMaxTime)) {
        return true;
    }

    m_Aimbot.m_AimInDone = true;

    if (std::isfinite(m_Aimbot.m_CacheFovDeg) && std::isfinite(s_Result.m_RenderFovDeg) &&
        std::fabs(s_Result.m_RenderFovDeg - m_Aimbot.m_CacheFovDeg) > c_GainCacheFovTolerance * m_Aimbot.m_CacheFovDeg) {
        DropCachedGain("dropped: render FOV changed since it was measured (scope or precision aim?)");
        StopAimbot(
            "stopped: render FOV differs from the cached gain's",
            "scope or precision aim? Press again to measure the gain at this FOV"
        );
        return false;
    }

    // The windows so far gave no verdict (the aim-in may have moved the camera); a short one starts now.
    BeginProgressWindow(m_Aimbot.m_Progress, p_Pose, c_FirstProgressFrames);
    return true;
}

// Game thread, every tracking frame of a cached press until the soft start is over (c_SoftStartMaxTurnDeg). This frame's
// input is added after the check: it shows in the next frame's pose, as in the progress window. False when it stopped
// the press.
bool AimAssist::StepSoftStart(const CameraPose& p_Pose, const FrameInput& p_Frame) {
    AimbotRun& s_Run = m_Aimbot;
    AimbotResult& s_Result = s_Run.m_Status.m_Result;

    if (ShotWithin(p_Frame.m_Now, c_RecoilProgressGrace)) {
        s_Run.m_VerifyStartYaw = p_Pose.m_Yaw;
        s_Run.m_VerifyStartPitch = p_Pose.m_Pitch;
        s_Run.m_VerifyExpectedYaw = 0.f;
        s_Run.m_VerifyExpectedPitch = 0.f;
    }
    else {
        const float s_ExpectedSquared = s_Run.m_VerifyExpectedYaw * s_Run.m_VerifyExpectedYaw +
            s_Run.m_VerifyExpectedPitch * s_Run.m_VerifyExpectedPitch;

        if (s_ExpectedSquared >= c_SoftStartMinExpectedDeg * c_SoftStartMinExpectedDeg) {
            const float s_Ratio = (WrapDegrees(p_Pose.m_Yaw - s_Run.m_VerifyStartYaw) * s_Run.m_VerifyExpectedYaw +
                                   (p_Pose.m_Pitch - s_Run.m_VerifyStartPitch) * s_Run.m_VerifyExpectedPitch) /
                s_ExpectedSquared;

            if (s_Ratio >= c_SoftStartMinRatio && s_Ratio <= c_SoftStartMaxRatio) {
                s_Run.m_Verified = true;
                s_Run.m_GainConfirmed = true;

                // The press's first soft start (a re-lock re-arms it, RelockTarget).
                if (std::isnan(s_Result.m_SoftStartSeconds)) {
                    s_Result.m_SoftStartSeconds =
                        std::chrono::duration<float>(p_Frame.m_Now - s_Run.m_PressTime).count();
                }

                if (ReactEntry* s_React = CurrentReactEntry()) {
                    s_React->m_SoftStartMs =
                        std::chrono::duration<float, std::milli>(p_Frame.m_Now - s_Run.m_ReactStart).count();
                }

                return true;
            }

            if (s_Ratio <= c_SoftStartWrongWayRatio) {
                DropCachedGain("dropped: turned the wrong way at the start");
                StopAimbot("stopped: turned the wrong way at the start", "the cached gain's sign looks wrong");
                return false;
            }
        }
    }

    s_Run.m_VerifyExpectedYaw +=
        s_Result.m_GainYaw * (p_Frame.m_Look.m_ConsumedHorizontal + p_Frame.m_Look.m_UserHorizontal);
    s_Run.m_VerifyExpectedPitch +=
        s_Result.m_GainPitch * (p_Frame.m_Look.m_ConsumedVertical + p_Frame.m_Look.m_UserVertical);
    return true;
}

// Game thread, every frame after the lock. Spec: stop for this press if the target dies, vanishes, leaves range or
// goes outside twice the FOV cone (wider around a calibration, review A4); with auto switch, LoseTarget waits for the
// next target instead. Fills in the distances, angle and errors. False when the target was lost or the press stopped.
bool AimAssist::UpdateLockedTarget(
    const CameraPose& p_Pose, const SVector3& p_PlayerFoot, std::chrono::steady_clock::time_point p_Now
) {
    AimbotStatus& s_Status = m_Aimbot.m_Status;
    AimbotResult& s_Result = s_Status.m_Result;
    const AimbotSettings& s_Settings = s_Result.m_Settings;
    const TargetRead s_Target = ReadLockedTarget(m_Aimbot.m_TargetId);

    if (s_Target.m_State == TargetState::Gone) {
        LoseTarget("target gone (no longer in the actor list)", "stopped: target gone", false, p_Now);
        return false;
    }

    if (s_Target.m_State == TargetState::Dead) {
        LoseTarget("target died", "stopped: target died", false, p_Now);
        return false;
    }

    const SVector3 s_Step = s_Target.m_Foot - m_Aimbot.m_TargetFoot;

    if (!(s_Step.Length() <= c_AimbotMaxTargetStep)) {
        LoseTarget("target gone (moved over 2 m in one frame)", "stopped: target gone", true, p_Now);
        return false;
    }

    LeadEstimate& s_Lead = m_Aimbot.m_Lead;
    const float s_Seconds = std::chrono::duration<float>(p_Now - s_Lead.m_LastTime).count();

    if (StepLeadEstimate(s_Lead, s_Step, s_Seconds)) {
        ++s_Result.m_LeadRestarts;
    }

    s_Lead.m_LastTime = p_Now;
    s_Result.m_TargetSpeed = s_Lead.m_Velocity.Length();
    m_Aimbot.m_TargetFoot = s_Target.m_Foot;
    s_Status.m_Head = ResolveLockedHead(s_Target.m_Foot, s_Target.m_World, s_Seconds);

    const SVector3 s_ToHead = s_Status.m_Head - p_Pose.m_Position;
    const float s_PlayerCameraDistance =
        (HeadPosition(p_PlayerFoot, s_Settings.m_HeadHeight) - p_Pose.m_Position).Length();

    s_Result.m_Distance = (s_Target.m_Foot - p_PlayerFoot).Length();
    s_Result.m_CameraDistance = s_ToHead.Length();
    s_Result.m_Angle = AngleBetweenDeg(p_Pose.m_Forward, s_ToHead);

    if (!(s_Result.m_Distance <= s_Settings.m_Range)) {
        LoseTarget("target out of range", "stopped: target out of range", true, p_Now);
        return false;
    }

    if (!(s_Result.m_Distance >= c_AimbotMinDistance) ||
        !(s_Result.m_CameraDistance >= s_PlayerCameraDistance + c_AimbotMinDistance)) {
        LoseTarget(
            "target too close (under 1.5 m from 47, or between the camera and 47)", "stopped: target too close", true,
            p_Now
        );
        return false;
    }

    const float s_Cone = c_AimbotLostConeFactor * s_Settings.m_FovDeg;
    const float s_ConeLimit =
        m_Aimbot.m_WideCone ? std::max(s_Cone, s_Settings.m_FovDeg + c_CalibrationConeMarginDeg) : s_Cone;

    if (!(s_Result.m_Angle <= s_ConeLimit)) {
        // Combined review C3: pulses from a too large stored u_ref can swing the target out of the calibration cone.
        if (s_Status.m_Phase == AimbotPhase::Calibrating && s_Result.m_URefSource == URefSource::Stored &&
            m_Aimbot.m_Calibration.m_Yaw.m_PulseFrames > 0) {
            DropStoredURef("deleted", "the target left the cone during calibration pulses sized from it");
        }

        LoseTarget(
            "target left the cone (over twice the FOV angle from the crosshair)", "stopped: target left the cone", true,
            p_Now
        );
        return false;
    }

    if (m_Aimbot.m_WideCone && s_Status.m_Phase == AimbotPhase::Tracking &&
        (s_Result.m_Angle <= s_Cone || p_Now - m_Aimbot.m_TrackingStart > c_WideConeMaxTime)) {
        m_Aimbot.m_WideCone = false;
    }

    const std::optional<AimError> s_Error = ComputeAimError(p_Pose, s_Status.m_Head);

    if (!s_Error) {
        StopAimbot("stopped: target too close to the camera");
        return false;
    }

    s_Result.m_ErrorYaw = s_Error->m_Yaw;
    s_Result.m_ErrorPitch = s_Error->m_Pitch;
    return true;
}

// Game thread. The both-axes calibration (hard lock fix); the gain is cached for later presses unless the user's own
// mouse moved the camera during the pulses (with the hard lock on it can't). Tracking starts on the frame it finishes.
void AimAssist::StepAimbotCalibration(const CameraPose& p_Pose, const FrameInput& p_Frame) {
    CalibrationRun& s_Run = m_Aimbot.m_Calibration;
    AimbotStatus& s_Status = m_Aimbot.m_Status;
    AimbotResult& s_Result = s_Status.m_Result;
    const CalibrationStep s_Step = StepBothAxesCalibration(s_Run, p_Pose, p_Frame.m_Look);

    s_Result.m_CalibrationYaw = s_Run.m_Yaw;
    s_Result.m_CalibrationPitch = s_Run.m_Pitch;
    s_Result.m_CalibrationMouseInput = s_Run.m_UserInput;
    m_Aimbot.m_ShotDuringCalibration =
        m_Aimbot.m_ShotDuringCalibration || ShotWithin(p_Frame.m_Now, c_RecoilProgressGrace);

    // Combined review C3. Once per press: the drop is checked on the frame the pulses' outcome is known.
    if (s_Step.m_Outcome != CalibrationOutcome::Running && s_Result.m_URefSource == URefSource::Stored &&
        s_Run.m_UserInput == 0.f && !m_Aimbot.m_ShotDuringCalibration &&
        std::min(s_Run.m_Yaw.m_PulseFrames, s_Run.m_Pitch.m_PulseFrames) <= c_StoredURefEarlyStopFrames) {
        DropStoredURef("deleted", "calibration pulses sized from it turned the camera too far");
    }

    if (s_Step.m_Outcome == CalibrationOutcome::NotConsumed) {
        // A stored u_ref whose pulse didn't turn the camera isn't trusted again: the press after it waits for the live
        // median.
        if (s_Result.m_URefSource == URefSource::Stored) {
            DropStoredURef("deleted", "a calibration pulse sized from it didn't turn the camera");
        }

        StopAimbot(
            "stopped: look input not consumed",
            std::isnan(s_Run.m_Yaw.m_Gain)
                ? "horizontal pulse turned the camera less than the threshold (0.05 deg or 3x drift)"
                : "vertical pulse turned the camera less than the threshold (0.05 deg or 3x drift)"
        );
        return;
    }

    if (s_Step.m_Outcome == CalibrationOutcome::Running) {
        s_Status.m_Message = "measuring the look gain, both axes at once";
        PublishAimbotOutput(s_Step.m_Horizontal, s_Step.m_Vertical, p_Frame.m_Now);
        return;
    }

    s_Result.m_GainYaw = s_Run.m_Yaw.m_Gain;
    s_Result.m_GainPitch = s_Run.m_Pitch.m_Gain;
    s_Result.m_GainSource = "measured this press";

    if (s_Run.m_UserInput != 0.f) {
        DropCachedGain("not kept: your mouse moved during the pulses");
    }
    else if (m_Aimbot.m_ShotDuringCalibration) {
        DropCachedGain("not kept: a shot's recoil may have moved the camera during the pulses");
    }
    else {
        KeepMeasuredGain(s_Result);
    }

    s_Status.m_Phase = AimbotPhase::Tracking;
    s_Status.m_Message = "tracking the head";
    m_Aimbot.m_TrackingStart = p_Frame.m_Now;
    StepTracking(p_Pose, p_Frame);
}

// Game thread, every frame while tracking. Spec "Turning", with the hard lock fix's predictor law (below) in place of the
// shared one, k from the strength slider, no "done" stop. The dead zone, the turned-away growth stop, the oscillation stop and the progress check (first window
// 10 frames, then 30) are the aimbot's own; each of those stops drops the cached gain so the next press measures it
// again.
void AimAssist::StepTracking(const CameraPose& p_Pose, const FrameInput& p_Frame) {
    AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;
    const float s_ErrorYaw = s_Result.m_ErrorYaw;
    const float s_ErrorPitch = s_Result.m_ErrorPitch;
    const float s_GainYaw = s_Result.m_GainYaw;
    const float s_GainPitch = s_Result.m_GainPitch;

    if (s_Result.m_TrackingFrames == 0) {
        BeginProgressWindow(m_Aimbot.m_Progress, p_Pose, c_FirstProgressFrames);
    }

    ++s_Result.m_TrackingFrames;

    const bool s_Recoil = ShotWithin(p_Frame.m_Now, c_RecoilGrace);

    // Fight tracking, right after a re-lock (c_RelockHoldFrames): both measurements start from this frame's pose.
    if (m_Aimbot.m_RelockHold > 0) {
        --m_Aimbot.m_RelockHold;
        BeginProgressWindow(m_Aimbot.m_Progress, p_Pose, c_FirstProgressFrames);
        m_Aimbot.m_VerifyStartYaw = p_Pose.m_Yaw;
        m_Aimbot.m_VerifyStartPitch = p_Pose.m_Pitch;
        m_Aimbot.m_VerifyExpectedYaw = 0.f;
        m_Aimbot.m_VerifyExpectedPitch = 0.f;
    }

    if (!m_Aimbot.m_Verified && !StepSoftStart(p_Pose, p_Frame)) {
        return;
    }

    const float s_MaxRatio = std::min(c_MaxGainRatio, c_StableLoopGain / s_Result.m_Settings.m_Strength);
    const ProgressVerdict s_Progress = StepProgressWindow(
        m_Aimbot.m_Progress, p_Pose, p_Frame.m_Look, s_GainYaw, s_GainPitch, s_MaxRatio,
        ShotWithin(p_Frame.m_Now, c_RecoilProgressGrace) || !m_Aimbot.m_AimInDone
    );
    s_Result.m_ProgressRatio = m_Aimbot.m_Progress.m_LastRatio;

    if (s_Progress == ProgressVerdict::NotConsumed) {
        DropCachedGain("dropped: look input not consumed while tracking");
        StopAimbot("stopped: look input not consumed", "camera turned under 10% of the expected turn over 30 frames");
        return;
    }

    if (s_Progress == ProgressVerdict::GainOff) {
        DropCachedGain("dropped: gain no longer fit");
        StopAimbot(
            "stopped: gain no longer fits",
            "camera turned under 40% of the expected turn, or over the smaller of 250% and 90%/strength"
        );
        return;
    }

    const float s_EnterDeg = DeadZoneDeg(c_DeadZoneEnterMetres, s_Result.m_CameraDistance, c_DeadZoneEnterDeg);
    const float s_RestartDeg = DeadZoneDeg(c_DeadZoneRestartMetres, s_Result.m_CameraDistance, c_DeadZoneRestartDeg);

    // Review A3: this frame's camera turn shows last frame's reported input. The user's own part is taken out of the
    // turn, and the turned-away and oscillation counts skip a frame only when the user's part was the larger.
    const float s_OurPart = std::hypot(
        s_GainYaw * m_Aimbot.m_LastConsumedHorizontal, s_GainPitch * m_Aimbot.m_LastConsumedVertical
    );
    const float s_UserPart =
        std::hypot(s_GainYaw * m_Aimbot.m_LastUserHorizontal, s_GainPitch * m_Aimbot.m_LastUserVertical);
    const bool s_UserLeads = s_UserPart > s_OurPart;

    // Turned away: the camera moved against last frame's error, less the user's own turn.
    const float s_LastErrorSize = std::hypot(m_Aimbot.m_LastErrorYaw, m_Aimbot.m_LastErrorPitch);

    if (s_LastErrorSize > s_RestartDeg && m_Aimbot.m_SentHistory != 0 && !s_UserLeads && !s_Recoil) {
        const float s_TurnYaw =
            WrapDegrees(p_Pose.m_Yaw - m_Aimbot.m_LastYaw) - s_GainYaw * m_Aimbot.m_LastUserHorizontal;
        const float s_TurnPitch = p_Pose.m_Pitch - m_Aimbot.m_LastPitch - s_GainPitch * m_Aimbot.m_LastUserVertical;
        const float s_Along =
            (s_TurnYaw * m_Aimbot.m_LastErrorYaw + s_TurnPitch * m_Aimbot.m_LastErrorPitch) / s_LastErrorSize;

        m_Aimbot.m_AwayFrames = s_Along < -c_TurnedAwayDeg ? m_Aimbot.m_AwayFrames + 1 : 0;
    }
    else {
        m_Aimbot.m_AwayFrames = 0;
    }

    if (m_Aimbot.m_AwayFrames >= c_MaxGrowingFrames) {
        DropCachedGain("dropped: growth stop");
        StopAimbot("stopped: camera turned away from the target 6 frames in a row", "gain sign or size wrong");
        return;
    }

    // Review A1: a gain too small for this camera gives a steady shake around the head that the checks above miss
    // (its turn sums to about 0 over a window, and it never turns away 6 frames in a row).
    const float s_SignFloor = std::max(s_RestartDeg, c_OscillationFloorDeg);
    const bool s_CountSigns = m_Aimbot.m_SentHistory != 0 && !s_UserLeads && !s_Recoil;
    const int s_YawChanges = StepSignChanges(m_Aimbot.m_SignsYaw, s_ErrorYaw, s_SignFloor, s_CountSigns);
    const int s_PitchChanges = StepSignChanges(m_Aimbot.m_SignsPitch, s_ErrorPitch, s_SignFloor, s_CountSigns);
    s_Result.m_MostSignChanges = std::max({ s_Result.m_MostSignChanges, s_YawChanges, s_PitchChanges });

    if (s_YawChanges >= c_OscillationChanges || s_PitchChanges >= c_OscillationChanges) {
        DropCachedGain("dropped: view shook around the head");
        StopAimbot(
            "stopped: view shaking around the head",
            "error changed sign 4 times in 16 frames: gain too small for this camera, or Strength too high for its lag"
        );
        return;
    }

    // Dead zone, per spec on the larger of the two errors. Entering also needs the error to have stopped moving, so
    // it isn't entered halfway through an overshoot. NaN last error on the first frame: not settled.
    const float s_ErrorSize = std::max(std::fabs(s_ErrorYaw), std::fabs(s_ErrorPitch));
    const float s_ErrorChange = std::max(
        std::fabs(s_ErrorYaw - m_Aimbot.m_LastErrorYaw), std::fabs(s_ErrorPitch - m_Aimbot.m_LastErrorPitch)
    );
    const bool s_WasInDeadZone = m_Aimbot.m_InDeadZone;

    if (m_Aimbot.m_InDeadZone) {
        m_Aimbot.m_InDeadZone = !(s_ErrorSize > s_RestartDeg);
    }
    else {
        m_Aimbot.m_InDeadZone = s_ErrorSize < s_EnterDeg && s_ErrorChange < c_DeadZoneSettledDeg;
    }

    if (m_Aimbot.m_InDeadZone != s_WasInDeadZone) {
        ++s_Result.m_DeadZoneChanges;
    }

    if (m_Aimbot.m_InDeadZone) {
        ++s_Result.m_DeadZoneFrames;

        if (std::isnan(s_Result.m_FirstOnTargetSeconds)) {
            s_Result.m_FirstOnTargetSeconds =
                std::chrono::duration<float>(p_Frame.m_Now - m_Aimbot.m_TrackingStart).count();
            s_Result.m_OnHeadFrame = m_Aimbot.m_PressFrames;
            s_Result.m_OnHeadSeconds = std::chrono::duration<float>(p_Frame.m_Now - m_Aimbot.m_PressTime).count();
        }

        if (ReactEntry* s_React = CurrentReactEntry(); s_React && std::isnan(s_React->m_OnHeadMs)) {
            s_React->m_OnHeadMs =
                std::chrono::duration<float, std::milli>(p_Frame.m_Now - m_Aimbot.m_ReactStart).count();
        }
    }

    if (!std::isnan(s_Result.m_FirstOnTargetSeconds)) {
        s_Result.m_MaxErrorAfterOnTarget = std::max(s_Result.m_MaxErrorAfterOnTarget, s_ErrorSize);
    }

    m_Aimbot.m_LastYaw = p_Pose.m_Yaw;
    m_Aimbot.m_LastPitch = p_Pose.m_Pitch;
    m_Aimbot.m_LastErrorYaw = s_ErrorYaw;
    m_Aimbot.m_LastErrorPitch = s_ErrorPitch;
    m_Aimbot.m_LastConsumedHorizontal = p_Frame.m_Look.m_ConsumedHorizontal;
    m_Aimbot.m_LastConsumedVertical = p_Frame.m_Look.m_ConsumedVertical;
    m_Aimbot.m_LastUserHorizontal = p_Frame.m_Look.m_UserHorizontal;
    m_Aimbot.m_LastUserVertical = p_Frame.m_Look.m_UserVertical;
    m_Aimbot.m_Status.m_Message = m_Aimbot.m_InDeadZone ? "on the head" : "tracking the head";

    // Lead (fight tracking). Degrees per frame, yaw and pitch as the errors: how far the head's direction from the camera
    // turns over this frame if the target keeps its velocity (the error to head + v t minus the error to the head, t =
    // this frame's time capped at 1/30 s as the lock speed is). The camera orbits 47, so turning it 1 deg closes only
    // rho = 1 - (camera to 47) / (camera to head) deg of the error; the feed-forward is divided by rho, at most
    // c_LeadMaxOrbitFactor times. Assumed valid: the head, camera distances and errors of this frame (UpdateLockedTarget),
    // the velocity (finite, clamped). The Lead slider scales it; 0 leaves the law below exactly as before.
    const AimbotSettings& s_Settings = s_Result.m_Settings;
    float s_LeadYaw = 0.f;
    float s_LeadPitch = 0.f;

    if (s_Settings.m_Lead > 0.f && m_Aimbot.m_Lead.m_Samples >= c_LeadMinSamples) {
        const float s_Seconds = std::min(p_Frame.m_FrameSeconds, c_MaxSpeedFrameSeconds);
        const std::optional<AimError> s_Ahead =
            ComputeAimError(p_Pose, m_Aimbot.m_Status.m_Head + m_Aimbot.m_Lead.m_Velocity * s_Seconds);
        const float s_Rho = 1.f - s_Result.m_CameraToPlayer / s_Result.m_CameraDistance;
        const float s_Factor = s_Rho > 1.f / c_LeadMaxOrbitFactor ? 1.f / s_Rho : c_LeadMaxOrbitFactor;

        if (s_Ahead) {
            s_LeadYaw = s_Settings.m_Lead * s_Factor * WrapDegrees(s_Ahead->m_Yaw - s_ErrorYaw);
            s_LeadPitch = s_Settings.m_Lead * s_Factor * (s_Ahead->m_Pitch - s_ErrorPitch);
        }

        if (!std::isfinite(s_LeadYaw) || !std::isfinite(s_LeadPitch)) {
            s_LeadYaw = 0.f;
            s_LeadPitch = 0.f;
        }
    }

    // Hard lock fix: a predictor replaces u = k e / g. The turn still on its way (the input the game took since the last
    // frame, ours and the user's applied part, by the gain) comes off the error before k: v = k (e - g c). The turn is
    // then capped at the lock speed for this frame, u = v / g, no u_ref cap. Scratch model at k = 0.4: stable at 1, 2
    // and 3 frames of lag while the real gain is up to 2.3 times the used one (k e alone rings at 0.6 and up).
    // Lead: v = k (e - g c + w) + w, w the lead turn above; in the dead zone only w is sent (0 without a lead), so a
    // walking target stays on the head instead of drifting out of the zone. Scratch model (fight_model.py), Lead 1, 2
    // frames of lag, crossing at 1.5 m/s, 10 m: miss 1.1 cm at 60 fps (11.8 without), 5.2 cm at 165 fps (4.3 without,
    // both inside the 6 cm restart), dead-zone changes 1 in 2 s; at 4 m/s 1.3 cm (27.8 without).
    float s_TurnYaw = s_LeadYaw;
    float s_TurnPitch = s_LeadPitch;

    if (!m_Aimbot.m_InDeadZone) {
        s_TurnYaw = s_Settings.m_Strength *
                (s_ErrorYaw - s_GainYaw * (p_Frame.m_Look.m_ConsumedHorizontal + p_Frame.m_Look.m_UserHorizontal) +
                 s_LeadYaw) +
            s_LeadYaw;
        s_TurnPitch = s_Settings.m_Strength *
                (s_ErrorPitch - s_GainPitch * (p_Frame.m_Look.m_ConsumedVertical + p_Frame.m_Look.m_UserVertical) +
                 s_LeadPitch) +
            s_LeadPitch;
    }

    const float s_Turn = std::hypot(s_TurnYaw, s_TurnPitch);
    const float s_SpeedTurn = s_Settings.m_LockSpeed * std::min(p_Frame.m_FrameSeconds, c_MaxSpeedFrameSeconds);
    const float s_MaxTurn = m_Aimbot.m_Verified ? s_SpeedTurn : std::min(s_SpeedTurn, c_SoftStartMaxTurnDeg);
    const float s_Scale = s_Turn > s_MaxTurn ? s_MaxTurn / s_Turn : 1.f;

    if (ReactEntry* s_React = CurrentReactEntry(); s_React && s_MaxTurn < s_SpeedTurn && s_Turn > s_MaxTurn) {
        ++s_React->m_CappedFrames;
    }
    const float s_Horizontal = s_TurnYaw * s_Scale / s_GainYaw;
    const float s_Vertical = s_TurnPitch * s_Scale / s_GainPitch;

    s_Result.m_LeadTurn = std::hypot(s_LeadYaw, s_LeadPitch) * s_Scale;

    const bool s_Sent = s_Horizontal != 0.f || s_Vertical != 0.f;

    m_Aimbot.m_SentHistory = ((m_Aimbot.m_SentHistory << 1) | (s_Sent ? 1u : 0u)) & c_SentHistoryMask;
    PublishAimbotOutput(s_Horizontal, s_Vertical, p_Frame.m_Now);
}

// Game thread.
void AimAssist::PublishAimbotOutput(float p_Horizontal, float p_Vertical, std::chrono::steady_clock::time_point p_Now) {
    PublishLookOutput(
        LookOwner::Aimbot, p_Horizontal, p_Vertical, m_Aimbot.m_Status.m_Result.m_Settings.m_HardLock, p_Now
    );

    m_Aimbot.m_OutputHorizontal = p_Horizontal;
    m_Aimbot.m_OutputVertical = p_Vertical;
    ++m_Aimbot.m_OutputFrames;

    float& s_MaxOutput = m_Aimbot.m_Status.m_Result.m_MaxOutput;
    s_MaxOutput = std::max({ s_MaxOutput, std::fabs(p_Horizontal), std::fabs(p_Vertical) });
}

// Game thread. Output to 0 first, then the numbers for the window and the dump.
void AimAssist::StopAimbot(const char* p_Reason, const char* p_Detail) {
    ClearLookOutput();
    CloseReactEntry(p_Reason);

    AimbotStatus& s_Status = m_Aimbot.m_Status;
    AimbotResult& s_Result = s_Status.m_Result;

    if (m_Aimbot.m_OutputFrames > 0) {
        const auto s_Frames = static_cast<float>(m_Aimbot.m_OutputFrames);
        s_Result.m_CallsPerFrameHorizontal = static_cast<float>(m_LookHitsHorizontal.load()) / s_Frames;
        s_Result.m_CallsPerFrameVertical = static_cast<float>(m_LookHitsVertical.load()) / s_Frames;
    }

    s_Status.m_Phase = AimbotPhase::Stopped;
    s_Status.m_Message = p_Reason;
    s_Status.m_Detail = p_Detail;
}

// Game thread. The ini follows the cache: the entry it holds, or was going to get, is deleted once no press runs
// (FlushGainFile), so a gain a stop rejected never comes back on the next launch.
void AimAssist::DropCachedGain(const char* p_Note) {
    const bool s_WasFromFile = m_GainCache.m_FromFile;

    m_GainCache = GainCache {};
    m_GainCache.m_Note = p_Note;

    if (m_GainFileHasEntry) {
        m_GainFileHasEntry = false;
        m_GainFileOp = GainFileOp::Remove;
        m_GainCache.m_FileNote = s_WasFromFile ? "stored gain rejected, deleted" : "deleted";
        m_GainCache.m_FileReason = p_Note;
    }
}

// Game thread, at an accepted calibration. Into the cache, and into the ini once no press runs (FlushGainFile). A gain
// that can't be stored still goes into the cache, and the ini's old entry is deleted, so the file never holds a gain
// other than the cache's.
void AimAssist::KeepMeasuredGain(const AimbotResult& p_Result) {
    const ActionName* s_HorizontalName = FindReadyName(p_Result.m_HorizontalSlot);
    const ActionName* s_VerticalName = FindReadyName(p_Result.m_VerticalSlot);

    if (!s_HorizontalName || !s_VerticalName) {
        DropCachedGain("not kept: look names not ready");
        return;
    }

    m_GainCache = GainCache {
        p_Result.m_GainYaw, p_Result.m_GainPitch, *s_HorizontalName, *s_VerticalName, "measured, kept across scenes",
        p_Result.m_RenderFovDeg
    };

    const char* s_Problem = FindStoredGainProblem(p_Result.m_GainYaw, p_Result.m_GainPitch, p_Result.m_RenderFovDeg);

    if (!s_Problem && !(IsStorableName(s_HorizontalName->View()) && IsStorableName(s_VerticalName->View()))) {
        s_Problem = "a look name has characters the file can't hold";
    }

    if (!s_Problem && m_Bones.PeTimestamp() == 0) {
        s_Problem = "game build unknown (HITMAN3.exe PE timestamp not read)";
    }

    if (s_Problem) {
        m_GainCache.m_FileNote = "not saved";
        m_GainCache.m_FileReason = s_Problem;

        if (m_GainFileHasEntry) {
            m_GainFileHasEntry = false;
            m_GainFileOp = GainFileOp::Remove;
        }

        return;
    }

    m_GainFileHasEntry = true;
    m_GainFileOp = GainFileOp::Save;
    m_GainCache.m_FileNote = "this gain (written when the press ends)";
}

// OnEngineInitialized, once, after the PE timestamp is read and before the frame update is registered, so nothing else
// touches the cache yet. A line that fails any check is ignored and deleted, so a bad value can't come back; one that
// can't be checked (build unknown) is ignored and left alone.
void AimAssist::LoadStoredGain() {
    const ZString s_Setting = GetSetting(c_GainSection, c_GainKey, "");
    const std::string s_Line(s_Setting.ToStringView());

    if (s_Line.empty()) {
        Logger::Info("[AimAssist] stored gain: none in the ini, the first press measures it");
        return;
    }

    if (m_Bones.PeTimestamp() == 0) {
        m_GainCache.m_FileNote = "ignored at startup";
        m_GainCache.m_FileReason = "game build unknown (HITMAN3.exe PE timestamp not read)";
        Logger::Info("[AimAssist] stored gain: ignored, game build unknown (PE timestamp not read)");
        return;
    }

    StoredGain s_Stored;
    const char* s_Problem = ParseStoredGain(s_Line, s_Stored);

    if (!s_Problem && s_Stored.m_PeTimestamp != m_Bones.PeTimestamp()) {
        s_Problem = "saved under another game build";
    }

    if (!s_Problem) {
        s_Problem = FindStoredGainProblem(s_Stored.m_Yaw, s_Stored.m_Pitch, s_Stored.m_FovDeg);
    }

    if (!s_Problem && !(IsStorableName(s_Stored.m_Horizontal) && IsStorableName(s_Stored.m_Vertical))) {
        s_Problem = "a look name is unreadable";
    }

    if (s_Problem) {
        m_GainCache.m_FileNote = "ignored and deleted at startup";
        m_GainCache.m_FileReason = s_Problem;
        RemoveSetting(c_GainSection, c_GainKey);
        Logger::Info("[AimAssist] stored gain: ignored and deleted, {} (line: {})", s_Problem, s_Line);
        return;
    }

    // CopyActionName reads up to a NUL: the views into s_Line have none.
    const std::string s_Horizontal(s_Stored.m_Horizontal);
    const std::string s_Vertical(s_Stored.m_Vertical);

    m_GainCache = GainCache {
        s_Stored.m_Yaw, s_Stored.m_Pitch, CopyActionName(s_Horizontal.c_str()), CopyActionName(s_Vertical.c_str()),
        "loaded from file", s_Stored.m_FovDeg, true, "this gain (loaded at startup)"
    };
    m_GainFileHasEntry = true;
    Logger::Info(
        "[AimAssist] stored gain: loaded, yaw {:.6g} pitch {:.6g} deg per unit at render FOV {:.4g} deg, names {} / {}",
        s_Stored.m_Yaw, s_Stored.m_Pitch, s_Stored.m_FovDeg, s_Horizontal, s_Vertical
    );
}

// OnEngineInitialized, once, after LoadStoredGain and before the frame update is registered. Same rules as the gain: a
// line that fails any check is ignored and deleted, one that can't be checked (build unknown) is ignored and left.
void AimAssist::LoadStoredURef() {
    StoredURef& s_Stored = m_StoredURef;
    const ZString s_Setting = GetSetting(c_GainSection, c_URefKey, "");
    const std::string s_Line(s_Setting.ToStringView());

    if (s_Line.empty()) {
        Logger::Info("[AimAssist] stored u_ref: none in the ini, measured from the first sideways mouse moves");
        return;
    }

    if (m_Bones.PeTimestamp() == 0) {
        s_Stored.m_FileNote = "ignored at startup";
        s_Stored.m_FileReason = "game build unknown (HITMAN3.exe PE timestamp not read)";
        Logger::Info("[AimAssist] stored u_ref: ignored, game build unknown (PE timestamp not read)");
        return;
    }

    StoredURefLine s_Parsed;
    const char* s_Problem = ParseStoredURef(s_Line, s_Parsed);

    if (!s_Problem && s_Parsed.m_PeTimestamp != m_Bones.PeTimestamp()) {
        s_Problem = "saved under another game build";
    }

    if (!s_Problem) {
        s_Problem = FindStoredURefProblem(s_Parsed.m_Value);
    }

    if (!s_Problem && !IsStorableName(s_Parsed.m_Name)) {
        s_Problem = "the look name is unreadable";
    }

    if (s_Problem) {
        s_Stored.m_FileNote = "ignored and deleted at startup";
        s_Stored.m_FileReason = s_Problem;
        RemoveSetting(c_GainSection, c_URefKey);
        Logger::Info("[AimAssist] stored u_ref: ignored and deleted, {} (line: {})", s_Problem, s_Line);
        return;
    }

    // CopyActionName reads up to a NUL: the view into s_Line has none.
    const std::string s_Name(s_Parsed.m_Name);

    s_Stored.m_Value = s_Parsed.m_Value;
    s_Stored.m_Name = CopyActionName(s_Name.c_str());
    s_Stored.m_FileHasEntry = true;
    s_Stored.m_FileNote = "loaded at startup";
    Logger::Info("[AimAssist] stored u_ref: loaded, {:.6g} for {}", s_Parsed.m_Value, s_Name);
}

// Game thread, once no press runs and a u_ref write is due: one SetSetting or RemoveSetting.
void AimAssist::FlushURefFile() {
    StoredURef& s_Stored = m_StoredURef;
    const GainFileOp s_Op = std::exchange(s_Stored.m_FileOp, GainFileOp::None);

    if (s_Op == GainFileOp::Save) {
        const std::string s_Line = std::format(
            "{}|{:08X}|{:.9g}|{}", c_URefFormat, m_Bones.PeTimestamp(), s_Stored.m_Value, s_Stored.m_Name.View()
        );

        SetSetting(c_GainSection, c_URefKey, s_Line);
        s_Stored.m_FileNote = "the live median (saved)";
        Logger::Info("[AimAssist] stored u_ref: saved, {}", s_Line);
    }
    else if (s_Op == GainFileOp::Remove) {
        RemoveSetting(c_GainSection, c_URefKey);
        Logger::Info("[AimAssist] stored u_ref: deleted from the ini (if it was there)");
    }
}

// Game thread, once no press runs and an ini write is due: one SetSetting or RemoveSetting, each a whole-file rewrite.
void AimAssist::FlushGainFile() {
    const GainFileOp s_Op = std::exchange(m_GainFileOp, GainFileOp::None);

    if (s_Op == GainFileOp::Save) {
        const std::string s_Line = std::format(
            "{}|{:08X}|{:.9g}|{:.9g}|{:.9g}|{}|{}", c_GainFormat, m_Bones.PeTimestamp(), m_GainCache.m_Yaw,
            m_GainCache.m_Pitch, m_GainCache.m_FovDeg, m_GainCache.m_HorizontalName.View(),
            m_GainCache.m_VerticalName.View()
        );

        SetSetting(c_GainSection, c_GainKey, s_Line);
        Logger::Info("[AimAssist] stored gain: saved, {}", s_Line);
    }
    else if (s_Op == GainFileOp::Remove) {
        RemoveSetting(c_GainSection, c_GainKey);
        Logger::Info("[AimAssist] stored gain: deleted from the ini (if it was there)");
    }
}

// Game thread. One short lock per frame: the status copy (with the gain cache) and, while a press runs, one trace row.
void AimAssist::PublishAimbotStatus(bool p_AppendTrace, std::chrono::steady_clock::time_point p_Now) {
    if (p_AppendTrace) {
        m_Aimbot.m_Status.m_Result.m_Seconds = std::chrono::duration<float>(p_Now - m_Aimbot.m_PressTime).count();
    }

    std::scoped_lock s_Lock(m_AimbotMutex);
    m_AimbotStatus = m_Aimbot.m_Status;
    m_AimbotStatus.m_Cache = m_GainCache;
    m_AimbotStatus.m_StoredURef = m_StoredURef;
    m_AimbotReact = m_ReactLog;

    if (p_AppendTrace) {
        const AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;
        const bool s_OnTarget = m_Aimbot.m_Status.m_Phase == AimbotPhase::Tracking && m_Aimbot.m_InDeadZone;

        m_AimbotTrace.Append(
            {
                s_Result.m_Seconds, s_OnTarget ? "on head" : AimbotPhaseName(m_Aimbot.m_Status.m_Phase), m_Aimbot.m_Yaw,
                m_Aimbot.m_Pitch, s_Result.m_ErrorYaw, s_Result.m_ErrorPitch, m_Aimbot.m_OutputHorizontal,
                m_Aimbot.m_OutputVertical, m_ShootHeld, s_Result.m_CameraToPlayer, s_Result.m_RenderFovDeg,
                m_Aimbot.m_IgnoredInput
            }
        );
    }
}

AimbotStatus AimAssist::CopyAimbotStatus() {
    std::scoped_lock s_Lock(m_AimbotMutex);
    return m_AimbotStatus;
}

// Render thread, the Aimbot tab's basic part. Tick and go: the toggle can be ticked whenever the aim key is bound (and
// always unticked). Ticked, the detour finds the look names and u_ref is sampled; until both are there a press does
// nothing, and the line under the toggle says what is missing.
void AimAssist::DrawAimbotControls() {
    const bool s_IsBound = m_AimKeyBound.load();

    if (!s_IsBound) {
        ImGui::TextUnformatted("Aim key binding failed (see log): the aimbot can't run.");
    }

    bool s_IsEnabled = m_AimbotEnabled.load();

    ImGui::BeginDisabled(!s_IsEnabled && !s_IsBound);

    // The nudge test and the aimbot share the look output, so ticking one unticks the other.
    if (ImGui::Checkbox("Aimbot", &s_IsEnabled)) {
        m_AimbotEnabled.store(s_IsEnabled);

        if (s_IsEnabled) {
            m_NudgeEnabled.store(false);
        }
    }

    ImGui::EndDisabled();

    if (s_IsBound) {
        DrawAimbotReadiness(s_IsEnabled);
    }

    ImGui::TextUnformatted("While ticked: close the panel, then hold right mouse. It locks on the head nearest the");
    ImGui::TextUnformatted("crosshair inside the cone. Sliders and tickboxes apply from the next press.");
    ImGui::TextUnformatted("Panic key: End (unticks Aimbot and stops any turn).");

    DrawClampedSlider("FOV half-angle (deg)", m_AimbotFovDeg, c_AimbotMinFovDeg, c_AimbotMaxFovDeg, "%.0f");
    DrawClampedSlider("Lock speed (deg/s)", m_AimbotLockSpeed, c_AimbotMinLockSpeed, c_AimbotMaxLockSpeed, "%.0f");

    bool s_HeadBone = m_AimbotHeadBone.load();

    if (ImGui::Checkbox("Use head bone", &s_HeadBone)) {
        m_AimbotHeadBone.store(s_HeadBone);
    }

    DrawClampedSlider(
        "Aim offset up (m)", m_AimbotBoneOffset, c_AimbotMinBoneOffset, c_AimbotMaxBoneOffset, "%.2f"
    );
    ImGui::TextUnformatted(
        s_HeadBone ? "Ticked: aims at each NPC's head joint from its skeleton (seated, crouched and leaning NPCs too), "
                     "raised by the offset. A read that fails uses foot + Head height for that NPC. The 0.06 m offset "
                     "is a guess (the joint is probably below the middle of the head): tune it on a seated NPC."
                   : "Unticked: foot + Head height for every NPC (the old behaviour)."
    );

    bool s_HardLock = m_AimbotHardLock.load();

    if (ImGui::Checkbox("Hard lock (ignore my mouse while locked)", &s_HardLock)) {
        m_AimbotHardLock.store(s_HardLock);
    }

    ImGui::TextUnformatted(
        s_HardLock ? "While locked the game gets the aimbot's look value only. Let go of right mouse or press End to get"
                     " your mouse back."
                   : "Unticked: your mouse adds to the aimbot's turn (the old behaviour)."
    );

    bool s_AutoSwitch = m_AimbotAutoSwitch.load();

    if (ImGui::Checkbox("Auto switch target", &s_AutoSwitch)) {
        m_AimbotAutoSwitch.store(s_AutoSwitch);
    }

    DrawClampedSlider(
        "Retarget delay (s)", m_AimbotRetargetDelay, c_AimbotMinRetargetDelay, c_AimbotMaxRetargetDelay, "%.2f"
    );
    DrawClampedSlider("Lead (0 off, 1 full)", m_AimbotLead, c_AimbotMinLead, c_AimbotMaxLead, "%.2f");
    ImGui::TextUnformatted(
        s_AutoSwitch ? "Ticked: when the target dies or is lost, your mouse is free for the delay, then it locks the next"
                       " one in the cone while right mouse is held (up to 10 a press)."
                     : "Unticked: one target per press; after a kill let go and press again."
    );

    ImGui::Separator();
    DrawReactLog();

    if (ImGui::Button("Dump aimbot result to log")) {
        LogAimbot();
    }
}

// Render thread, tick and go. Any thread could call it: atomics and ready slots only.
bool AimAssist::IsAimbotReady() const {
    const int s_Horizontal = m_HorizontalChoice.load();
    const int s_Vertical = m_VerticalChoice.load();

    return FindReadyName(s_Horizontal) && FindReadyName(s_Vertical) && s_Horizontal != s_Vertical &&
        m_AimbotURef.load() > 0.f;
}

// Render thread, under the Aimbot tickbox (tick and go): what is still missing, in plain words, or where the names and
// u_ref came from.
void AimAssist::DrawAimbotReadiness(bool p_IsEnabled) {
    const ActionName* s_Horizontal = FindReadyName(m_HorizontalChoice.load());
    const ActionName* s_Vertical = FindReadyName(m_VerticalChoice.load());
    const float s_URef = m_AimbotURef.load();
    const uint32_t s_Samples = m_URefSamplesUsed.load();

    if (IsAimbotReady() && s_Horizontal && s_Vertical) {
        if (m_AimbotURefSource.load() == URefSource::Live) {
            ImGui::Text(
                "Ready: look names %s / %s, u_ref %.4g (measured live, %u frames).", s_Horizontal->m_Chars,
                s_Vertical->m_Chars, s_URef, s_Samples
            );
        }
        else {
            ImGui::Text(
                "Ready: look names %s / %s, u_ref %.4g (stored; the live value takes over at %u sideways frames, %u so "
                "far).", s_Horizontal->m_Chars, s_Vertical->m_Chars, s_URef, c_URefMinSamples, s_Samples
            );
        }

        return;
    }

    if (!p_IsEnabled) {
        ImGui::TextUnformatted(
            "Tick it, close the panel (Insert) and hold right mouse. The first time ever, move the mouse sideways a "
            "little before holding right mouse."
        );
    }
    else if (!s_Horizontal || !s_Vertical) {
        ImGui::TextUnformatted(
            "Not ready: close the panel, move the mouse sideways a little, then hold right mouse (look names not seen "
            "yet)."
        );
    }
    else if (s_Horizontal == s_Vertical) {
        ImGui::TextUnformatted("Not ready: the two look names picked under Advanced, Look inputs are the same name.");
    }
    else {
        ImGui::Text(
            "Not ready: close the panel, move the mouse sideways a little, then hold right mouse (u_ref: %u of %u "
            "sideways frames).", s_Samples, c_URefMinSamples
        );
    }
}

// Render thread, under the Aimbot tab's Advanced: the look-input finder (debugging), key cross-checks, the other
// sliders, the full status.
void AimAssist::DrawAimbotAdvanced() {
    // Tick and go: the aimbot no longer needs these; kept for debugging, the nudge test and the dump.
    if (ImGui::CollapsingHeader("Look inputs (debugging: Aimbot finds the names and u_ref by itself)")) {
        DrawLookInputs();
        DrawNameCombo("Horizontal look name", m_HorizontalChoice);
        DrawNameCombo("Vertical look name", m_VerticalChoice);
        ImGui::Separator();
    }

    if (m_AimKeyBound.load()) {
        DrawAimKeyState();
    }

    switch (m_GameAimState.load()) {
        case AimKeyState::Held:
            ImGui::TextUnformatted("Game's own aim (eIAKBMAim, cross-check only) held: yes");
            break;
        case AimKeyState::Released:
            ImGui::TextUnformatted("Game's own aim (eIAKBMAim, cross-check only) held: no");
            break;
        default:
            ImGui::TextUnformatted("Game's own aim (eIAKBMAim, cross-check only): not read (no game update)");
            break;
    }

    if (const AimKeyState s_Shoot = m_ShootState.load(); s_Shoot != AimKeyState::NotRead) {
        ImGui::Text(
            "Game's shoot (eIAKBMShoot, read-only, for recoil) held: %s, presses seen %u",
            s_Shoot == AimKeyState::Held ? "yes" : "no", m_ShootPresses.load()
        );
    }

    DrawClampedSlider("Range (m from 47)", m_AimbotRange, c_AimbotMinRange, c_AimbotMaxRange, "%.0f");
    DrawClampedSlider("Strength", m_AimbotStrength, c_AimbotMinStrength, c_AimbotMaxStrength, "%.2f");
    DrawClampedSlider("Head height (m)", m_AimbotHeadHeight, c_AimbotMinHeadHeight, c_AimbotMaxHeadHeight, "%.2f");

    // Spec "Target filter": no confirmed read for hostile or civilian, so Everyone only.
    if (ImGui::BeginCombo("Aim at", "Everyone")) {
        ImGui::Selectable("Everyone", true);
        ImGui::Selectable("Hostiles only (not available)", false, ImGuiSelectableFlags_Disabled);
        ImGui::Selectable("Civilians only (not available)", false, ImGuiSelectableFlags_Disabled);
        ImGui::EndCombo();
    }

    bool s_CheckType = m_CheckActorType.load();

    if (ImGui::Checkbox("Check actor type read (unconfirmed, read-only)", &s_CheckType)) {
        m_CheckActorType.store(s_CheckType);
    }

    if (s_CheckType) {
        ActorTypeCheck s_Check;

        {
            std::scoped_lock s_Lock(m_AimbotMutex);
            s_Check = m_ActorTypeCheck;
        }

        ImGui::TextWrapped("Would pick: %s", DescribeActorTypeCheck(s_Check).c_str());
    }

    ImGui::Separator();
    DrawAimbotStatus(CopyAimbotStatus());
}

void AimAssist::DrawAimbotStatus(const AimbotStatus& p_Status) {
    const AimbotResult& s_Result = p_Status.m_Result;
    const GainCache& s_Cache = p_Status.m_Cache;

    ImGui::Text(
        "Status: %s%s%s%s%s", AimbotPhaseName(p_Status.m_Phase), *p_Status.m_Message ? ", " : "",
        p_Status.m_Message, *p_Status.m_Detail ? ": " : "", p_Status.m_Detail
    );
    ImGui::Text(
        "Cached gain: yaw %s, pitch %s deg per unit at render FOV %s (%s)", FormatMeasured(s_Cache.m_Yaw, "").c_str(),
        FormatMeasured(s_Cache.m_Pitch, "").c_str(), FormatMeasured(s_Cache.m_FovDeg, " deg").c_str(), s_Cache.m_Note
    );
    ImGui::TextWrapped(
        "Stored gain (mods\\AimAssist.ini): %s%s%s", s_Cache.m_FileNote, *s_Cache.m_FileReason ? ": " : "",
        s_Cache.m_FileReason
    );

    const float s_URefNow = m_AimbotURef.load();
    const StoredURef& s_StoredURef = p_Status.m_StoredURef;

    ImGui::TextWrapped(
        "u_ref now: %s (%s; %u live sideways frames, %u needed, sampled while Aimbot or Find look inputs is ticked, "
        "not while right mouse is held)", s_URefNow > 0.f ? FormatMeasured(s_URefNow, "").c_str() : "none",
        URefSourceName(m_AimbotURefSource.load()), m_URefSamplesUsed.load(), c_URefMinSamples
    );
    ImGui::TextWrapped(
        "Stored u_ref (mods\\AimAssist.ini): %s%s%s; value %s for %s", s_StoredURef.m_FileNote,
        *s_StoredURef.m_FileReason ? ": " : "", s_StoredURef.m_FileReason,
        s_StoredURef.m_Value > 0.f ? FormatMeasured(s_StoredURef.m_Value, "").c_str() : "none",
        s_StoredURef.m_Name.m_Length > 0 ? s_StoredURef.m_Name.m_Chars : "-"
    );

    if (p_Status.m_Phase == AimbotPhase::Idle) {
        return;
    }

    ImGui::Text(
        "Last press: %.2f s, %d in the cone, locked %s from 47 and %s off the crosshair", s_Result.m_Seconds,
        s_Result.m_Candidates, FormatMeasured(s_Result.m_LockDistance, " m").c_str(),
        FormatMeasured(s_Result.m_LockAngle, " deg").c_str()
    );
    ImGui::Text(
        "Target: %s from 47, %s from the camera, %s off the crosshair, error yaw %s pitch %s",
        FormatMeasured(s_Result.m_Distance, " m").c_str(), FormatMeasured(s_Result.m_CameraDistance, " m").c_str(),
        FormatMeasured(s_Result.m_Angle, " deg").c_str(), FormatMeasured(s_Result.m_ErrorYaw, " deg").c_str(),
        FormatMeasured(s_Result.m_ErrorPitch, " deg").c_str()
    );
    ImGui::Text(
        "Gain used: yaw %s, pitch %s deg per unit (%s)", FormatMeasured(s_Result.m_GainYaw, "").c_str(),
        FormatMeasured(s_Result.m_GainPitch, "").c_str(), s_Result.m_GainSource
    );
    ImGui::Text(
        "u_ref this press: %s (%s%s)", FormatMeasured(s_Result.m_URef, "").c_str(),
        URefSourceName(s_Result.m_URefSource),
        s_Result.m_URefSource == URefSource::Stored ? ", calibration pulses halved" : ""
    );
    ImGui::TextWrapped(
        "Tracking: %d frames, %d on the head, %d dead-zone changes, first on the head after %s, largest error after "
        "that %.3f deg, total turn %.2f deg, last turn ratio %s, most error sign changes in 16 frames %d (stop at 4)",
        s_Result.m_TrackingFrames, s_Result.m_DeadZoneFrames, s_Result.m_DeadZoneChanges,
        FormatMeasured(s_Result.m_FirstOnTargetSeconds, " s").c_str(), s_Result.m_MaxErrorAfterOnTarget,
        s_Result.m_TotalTurn, FormatMeasured(s_Result.m_ProgressRatio, "").c_str(), s_Result.m_MostSignChanges
    );
    ImGui::Text(
        "From the press: lock %s (frame %d), within 1 deg %s (frame %d), on the head %s (frame %d), soft start over %s",
        FormatMeasured(s_Result.m_LockSeconds, " s").c_str(), s_Result.m_LockFrame,
        FormatMeasured(s_Result.m_OneDegSeconds, " s").c_str(), s_Result.m_OneDegFrame,
        FormatMeasured(s_Result.m_OnHeadSeconds, " s").c_str(), s_Result.m_OnHeadFrame,
        FormatMeasured(s_Result.m_SoftStartSeconds, " s").c_str()
    );
    ImGui::Text("Largest look value sent in one frame: %.4g units", s_Result.m_MaxOutput);
    ImGui::TextWrapped("Head point: %s", DescribeHeadPoint(s_Result).c_str());
    ImGui::TextWrapped(
        "Head bone reads that failed: %d of the last %d frames on this target. This press, locked target: %s. "
        "Candidates: %s",
        std::popcount(s_Result.m_FailBits), s_Result.m_FailBitsFrames, DescribeFails(s_Result.m_LockedFails).c_str(),
        DescribeFails(s_Result.m_CandidateFails).c_str()
    );
    ImGui::TextWrapped("Head bone reads: %s", DescribeBoneCost(s_Result).c_str());
    ImGui::Text(
        "Lead: target speed %s, lead turn %.3f deg last frame, estimate restarted %d times (jumps)",
        FormatMeasured(s_Result.m_TargetSpeed, " m/s").c_str(), s_Result.m_LeadTurn, s_Result.m_LeadRestarts
    );
    ImGui::Text(
        "Aimbot cost per frame: last %.1f us, largest %.1f us, average %.1f us over %d frames; %d actor passes, %d alive "
        "in range at the last",
        s_Result.m_FrameMicros, s_Result.m_MaxFrameMicros,
        s_Result.m_TimedFrames > 0 ? s_Result.m_TotalMicros / s_Result.m_TimedFrames : 0.0, s_Result.m_TimedFrames,
        s_Result.m_ActorPasses, s_Result.m_ActorsInRange
    );
    ImGui::Text(
        "Auto switch: %d targets locked this press, %d switches (%d lost while still alive)", s_Result.m_Locks,
        s_Result.m_SwitchCount, s_Result.m_LostAlive
    );

    for (int i = 0; i < s_Result.m_SwitchCount && i < static_cast<int>(s_Result.m_Switches.size()); ++i) {
        const AimbotSwitch& s_Switch = s_Result.m_Switches[i];

        ImGui::Text(
            "  %d: %s at %.2f s, next lock %s", i + 1, s_Switch.m_Reason, s_Switch.m_LostSeconds,
            DescribeNextLock(s_Switch).c_str()
        );
    }

    ImGui::Text(
        "Your mouse input while it ran: calibration %.4g, tracking %.4g, ignored by the hard lock %.4g. Shots seen: %d",
        s_Result.m_CalibrationMouseInput, s_Result.m_TrackingMouseInput, s_Result.m_IgnoredMouseInput, s_Result.m_Shots
    );
    ImGui::Text(
        "Camera: %s from 47's head point, render FOV %s, camera entity changed %d times after the lock",
        FormatMeasured(s_Result.m_CameraToPlayer, " m").c_str(), FormatMeasured(s_Result.m_RenderFovDeg, " deg").c_str(),
        s_Result.m_CameraChanges
    );
}

// Render thread, on the button. Copies under the lock, logs outside it.
void AimAssist::LogAimbot() {
    AimbotStatus s_Status;
    std::vector<TraceRow> s_Trace;

    {
        std::scoped_lock s_Lock(m_AimbotMutex);
        s_Status = m_AimbotStatus;
        s_Trace.assign(m_AimbotTrace.m_Rows.begin(), m_AimbotTrace.m_Rows.begin() + m_AimbotTrace.m_Count);
    }

    const AimbotResult& s_Result = s_Status.m_Result;
    const AimbotSettings& s_Settings = s_Result.m_Settings;
    const ActionName* s_Horizontal = FindReadyName(s_Result.m_HorizontalSlot);
    const ActionName* s_Vertical = FindReadyName(s_Result.m_VerticalSlot);

    Logger::Info("[AimAssist] ---- aimbot ----");
    Logger::Info(
        "[AimAssist] status: {}, {}{}{}", AimbotPhaseName(s_Status.m_Phase), s_Status.m_Message,
        *s_Status.m_Detail ? ": " : "", s_Status.m_Detail
    );
    Logger::Info(
        "[AimAssist] settings: FOV {:.1f} deg, range {:.0f} m, strength {:.2f}, head height {:.2f} m, hard lock {}, "
        "lock speed {:.0f} deg/s, lead {:.2f}, head bone {}, aim offset up {:.2f} m",
        s_Settings.m_FovDeg, s_Settings.m_Range, s_Settings.m_Strength, s_Settings.m_HeadHeight,
        s_Settings.m_HardLock ? "on" : "off", s_Settings.m_LockSpeed, s_Settings.m_Lead,
        s_Settings.m_UseHeadBone ? "on" : "off", s_Settings.m_BoneOffsetUp
    );
    Logger::Info("[AimAssist] head point: {}", DescribeHeadPoint(s_Result));
    Logger::Info(
        "[AimAssist] head bone fails: {} of the last {} frames on this target; this press, locked target: {}; "
        "candidates: {}",
        std::popcount(s_Result.m_FailBits), s_Result.m_FailBitsFrames, DescribeFails(s_Result.m_LockedFails),
        DescribeFails(s_Result.m_CandidateFails)
    );
    Logger::Info("[AimAssist] head bone reads: {}", DescribeBoneCost(s_Result));
    Logger::Info(
        "[AimAssist] lead: target speed {}, lead turn {:.3f} deg last frame, estimate restarted {} times (jumps)",
        FormatMeasured(s_Result.m_TargetSpeed, " m/s"), s_Result.m_LeadTurn, s_Result.m_LeadRestarts
    );
    Logger::Info(
        "[AimAssist] aimbot cost per frame: last {:.1f} us, largest {:.1f} us, average {:.1f} us over {} frames; {} "
        "actor passes, {} alive in range at the last",
        s_Result.m_FrameMicros, s_Result.m_MaxFrameMicros,
        s_Result.m_TimedFrames > 0 ? s_Result.m_TotalMicros / s_Result.m_TimedFrames : 0.0, s_Result.m_TimedFrames,
        s_Result.m_ActorPasses, s_Result.m_ActorsInRange
    );
    Logger::Info(
        "[AimAssist] names {} / {}, u_ref {} ({}), {:.3f} s since the press",
        s_Horizontal ? s_Horizontal->View() : std::string_view("-"),
        s_Vertical ? s_Vertical->View() : std::string_view("-"), FormatMeasured(s_Result.m_URef, ""),
        URefSourceName(s_Result.m_URefSource), s_Result.m_Seconds
    );
    Logger::Info(
        "[AimAssist] u_ref now: {:.4g} ({}, {} live sideways frames); stored u_ref (mods\\AimAssist.ini): {}{}{}, {:.4g} "
        "for {}",
        m_AimbotURef.load(), URefSourceName(m_AimbotURefSource.load()), m_URefSamplesUsed.load(),
        s_Status.m_StoredURef.m_FileNote, *s_Status.m_StoredURef.m_FileReason ? ": " : "",
        s_Status.m_StoredURef.m_FileReason, s_Status.m_StoredURef.m_Value, s_Status.m_StoredURef.m_Name.View()
    );
    Logger::Info(
        "[AimAssist] lock: {} candidates in the cone, target {} from 47, {} off the crosshair",
        s_Result.m_Candidates, FormatMeasured(s_Result.m_LockDistance, " m"),
        FormatMeasured(s_Result.m_LockAngle, " deg")
    );
    Logger::Info(
        "[AimAssist] target last frame: {} from 47, {} from the camera, {} off the crosshair, error yaw {} pitch {}",
        FormatMeasured(s_Result.m_Distance, " m"), FormatMeasured(s_Result.m_CameraDistance, " m"),
        FormatMeasured(s_Result.m_Angle, " deg"), FormatMeasured(s_Result.m_ErrorYaw, " deg"),
        FormatMeasured(s_Result.m_ErrorPitch, " deg")
    );
    Logger::Info(
        "[AimAssist] gain used: yaw {} pitch {} deg per unit ({}); cache now: yaw {} pitch {} at render FOV {} ({})",
        FormatMeasured(s_Result.m_GainYaw, ""), FormatMeasured(s_Result.m_GainPitch, ""), s_Result.m_GainSource,
        FormatMeasured(s_Status.m_Cache.m_Yaw, ""), FormatMeasured(s_Status.m_Cache.m_Pitch, ""),
        FormatMeasured(s_Status.m_Cache.m_FovDeg, " deg"), s_Status.m_Cache.m_Note
    );
    Logger::Info(
        "[AimAssist] stored gain (mods\\AimAssist.ini): {}{}{}; cache names {} / {}", s_Status.m_Cache.m_FileNote,
        *s_Status.m_Cache.m_FileReason ? ": " : "", s_Status.m_Cache.m_FileReason,
        s_Status.m_Cache.m_HorizontalName.View(), s_Status.m_Cache.m_VerticalName.View()
    );
    Logger::Info(
        "[AimAssist] horizontal pulse: {}", DescribeCalibration(s_Result.m_CalibrationYaw, "yaw", "pitch")
    );
    Logger::Info(
        "[AimAssist] vertical pulse: {}", DescribeCalibration(s_Result.m_CalibrationPitch, "pitch", "yaw")
    );
    Logger::Info(
        "[AimAssist] tracking {} frames, {} on the head, {} dead-zone changes, first on the head after {}, largest "
        "error after that {:.3f} deg, total turn {:.2f} deg, last turn ratio {}, most error sign changes in 16 frames "
        "{} (stop at 4)",
        s_Result.m_TrackingFrames, s_Result.m_DeadZoneFrames, s_Result.m_DeadZoneChanges,
        FormatMeasured(s_Result.m_FirstOnTargetSeconds, " s"), s_Result.m_MaxErrorAfterOnTarget, s_Result.m_TotalTurn,
        FormatMeasured(s_Result.m_ProgressRatio, ""), s_Result.m_MostSignChanges
    );
    Logger::Info(
        "[AimAssist] from the press: lock {} (frame {}), within 1 deg {} (frame {}), on the head {} (frame {}), soft "
        "start over {}; largest look value sent in one frame {:.4g} units",
        FormatMeasured(s_Result.m_LockSeconds, " s"), s_Result.m_LockFrame,
        FormatMeasured(s_Result.m_OneDegSeconds, " s"), s_Result.m_OneDegFrame,
        FormatMeasured(s_Result.m_OnHeadSeconds, " s"), s_Result.m_OnHeadFrame,
        FormatMeasured(s_Result.m_SoftStartSeconds, " s"), s_Result.m_MaxOutput
    );
    Logger::Info(
        "[AimAssist] auto switch {}, retarget delay {:.2f} s: {} targets locked this press, {} switches ({} lost "
        "while still alive)",
        s_Settings.m_AutoSwitch ? "on" : "off", s_Settings.m_RetargetDelaySeconds, s_Result.m_Locks,
        s_Result.m_SwitchCount, s_Result.m_LostAlive
    );

    for (int i = 0; i < s_Result.m_SwitchCount && i < static_cast<int>(s_Result.m_Switches.size()); ++i) {
        const AimbotSwitch& s_Switch = s_Result.m_Switches[i];

        Logger::Info(
            "[AimAssist] switch {}: {} at {:.3f} s since the press, next lock {}", i + 1, s_Switch.m_Reason,
            s_Switch.m_LostSeconds, DescribeNextLock(s_Switch)
        );
    }

    Logger::Info(
        "[AimAssist] calls per frame (output frames the game took, 1 = all) horizontal {} vertical {}, user mouse input "
        "that reached the game: calibration {:.4g} tracking {:.4g}, ignored by the hard lock {:.4g}, shots seen {}",
        FormatMeasured(s_Result.m_CallsPerFrameHorizontal, ""), FormatMeasured(s_Result.m_CallsPerFrameVertical, ""),
        s_Result.m_CalibrationMouseInput, s_Result.m_TrackingMouseInput, s_Result.m_IgnoredMouseInput, s_Result.m_Shots
    );
    Logger::Info(
        "[AimAssist] camera: {} from 47's head point last frame, render FOV {} (stale while F11 hides the SDK UI), "
        "camera entity changed {} times after the lock",
        FormatMeasured(s_Result.m_CameraToPlayer, " m"), FormatMeasured(s_Result.m_RenderFovDeg, " deg"),
        s_Result.m_CameraChanges
    );
    if (m_CheckActorType.load()) {
        ActorTypeCheck s_Check;

        {
            std::scoped_lock s_Lock(m_AimbotMutex);
            s_Check = m_ActorTypeCheck;
        }

        Logger::Info("[AimAssist] actor type check (unconfirmed read), would pick: {}", DescribeActorTypeCheck(s_Check));
    }

    LogReactLog();

    LogOutputLifetime();
    LogTrace(s_Trace);
}

// Game thread, at every lock (PickTarget). Opens the next reactivity entry; the start (m_ReactStart) is the press, or
// the loss before a re-lock (LoseTarget).
void AimAssist::OpenReactEntry(float p_LockAngle, std::chrono::steady_clock::time_point p_Now) {
    CloseReactEntry("replaced");

    const AimbotResult& s_Result = m_Aimbot.m_Status.m_Result;
    ReactEntry& s_Entry = m_ReactLog.m_Entries[static_cast<size_t>(m_ReactLog.m_Count) % c_ReactLogSize];

    s_Entry = ReactEntry {};
    s_Entry.m_Relock = s_Result.m_Locks > 0;
    s_Entry.m_LockIndex = s_Result.m_Locks + 1;
    const char* s_CachedSource = m_GainCache.m_FromFile ? "loaded from file" : "cached";
    s_Entry.m_GainSource = s_Result.m_Locks > 0 ? s_Result.m_GainSource
                                                : (m_Aimbot.m_Cached ? s_CachedSource : "measured this press");
    s_Entry.m_CacheNote = s_Result.m_Locks == 0 && !m_Aimbot.m_Cached ? m_GainCache.m_Note : "";
    s_Entry.m_LockAngle = p_LockAngle;
    s_Entry.m_LockMs = std::chrono::duration<float, std::milli>(p_Now - m_Aimbot.m_ReactStart).count();

    if (m_LastShotTime != std::chrono::steady_clock::time_point {}) {
        s_Entry.m_SinceShotMs = std::chrono::duration<float, std::milli>(p_Now - m_LastShotTime).count();
    }

    ++m_ReactLog.m_Count;
    m_Aimbot.m_ReactOpen = true;
}

// Game thread: the open entry's lock ended (stop, loss, or a new lock).
void AimAssist::CloseReactEntry(const char* p_End) {
    if (ReactEntry* s_Entry = CurrentReactEntry()) {
        s_Entry->m_End = p_End;
        m_Aimbot.m_ReactOpen = false;
    }
}

// Game thread. The latest entry while this press's lock is open, else null. Valid until the next Open.
ReactEntry* AimAssist::CurrentReactEntry() {
    if (!m_Aimbot.m_ReactOpen || m_ReactLog.m_Count <= 0) {
        return nullptr;
    }

    return &m_ReactLog.m_Entries[static_cast<size_t>(m_ReactLog.m_Count - 1) % c_ReactLogSize];
}

// Render thread. The last c_ReactLogSize locks, newest first. The text is rebuilt every c_UiTextRefresh, not every
// frame; the frames in between draw the stored lines.
void AimAssist::DrawReactLog() {
    ReactText& s_Text = m_ReactText;
    const auto s_Now = std::chrono::steady_clock::now();

    if (s_Now - s_Text.m_Time >= c_UiTextRefresh) {
        ReactLog s_Log;

        {
            std::scoped_lock s_Lock(m_AimbotMutex);
            s_Log = m_AimbotReact;
        }

        s_Text.m_Time = s_Now;
        snprintf(
            s_Text.m_Header, sizeof(s_Text.m_Header),
            "Time to on target (last %d locks, newest first; from the press, or from the loss for a re-lock):",
            static_cast<int>(std::min<size_t>(static_cast<size_t>(std::max(s_Log.m_Count, 0)), c_ReactLogSize))
        );
        s_Text.m_Count = 0;

        for (int i = 0; i < s_Log.m_Count && i < static_cast<int>(c_ReactLogSize); ++i) {
            const ReactEntry& s_Entry = s_Log.m_Entries[static_cast<size_t>(s_Log.m_Count - 1 - i) % c_ReactLogSize];

            snprintf(
                s_Text.m_Lines[s_Text.m_Count], sizeof(s_Text.m_Lines[0]), "  %d. %s", i + 1,
                DescribeReactEntry(s_Entry).c_str()
            );
            ++s_Text.m_Count;
        }
    }

    ImGui::TextUnformatted(s_Text.m_Header);

    for (int i = 0; i < s_Text.m_Count; ++i) {
        ImGui::TextWrapped("%s", s_Text.m_Lines[i]);
    }
}

// Render thread, every c_UiTextRefresh: the window's status bar. Plain values only, no allocation.
void AimAssist::FormatStatusLine(char* p_Buffer, size_t p_Size) {
    AimbotPhase s_Phase;
    const char* s_Message;
    ReactEntry s_Last;
    bool s_HasLast;

    {
        std::scoped_lock s_Lock(m_AimbotMutex);
        s_Phase = m_AimbotStatus.m_Phase;
        s_Message = m_AimbotStatus.m_Message;
        s_HasLast = m_AimbotReact.m_Count > 0;
        s_Last = s_HasLast
                     ? m_AimbotReact.m_Entries[static_cast<size_t>(m_AimbotReact.m_Count - 1) % c_ReactLogSize]
                     : ReactEntry {};
    }

    // Tick and go: before the first press, say what is missing instead of "idle".
    if (s_Phase == AimbotPhase::Idle && m_AimbotEnabled.load() && !IsAimbotReady()) {
        s_Message = "not ready: move the mouse sideways a little, then hold right mouse";
    }

    char s_LastLock[96] = "no lock yet";

    if (s_HasLast) {
        if (s_Last.m_OnTargetFrames < 0) {
            snprintf(s_LastLock, sizeof(s_LastLock), "last lock: not on target yet");
        }
        else {
            snprintf(
                s_LastLock, sizeof(s_LastLock), "last lock: on target in %.0f ms (%s)", s_Last.m_OnTargetMs,
                ReactSourceName(s_Last.m_OnTargetSource)
            );
        }
    }

    snprintf(
        p_Buffer, p_Size, "Aimbot %s | %s%s%s | %s | ESP %s | %.0f fps", m_AimbotEnabled.load() ? "on" : "off",
        AimbotPhaseName(s_Phase), *s_Message ? ", " : "", s_Message, s_LastLock, m_EspEnabled.load() ? "on" : "off",
        ImGui::GetIO().Framerate
    );
}

// Render thread, from LogAimbot.
void AimAssist::LogReactLog() {
    ReactLog s_Log;

    {
        std::scoped_lock s_Lock(m_AimbotMutex);
        s_Log = m_AimbotReact;
    }

    for (int i = 0; i < s_Log.m_Count && i < static_cast<int>(c_ReactLogSize); ++i) {
        const ReactEntry& s_Entry = s_Log.m_Entries[static_cast<size_t>(s_Log.m_Count - 1 - i) % c_ReactLogSize];

        Logger::Info("[AimAssist] react {}: {}", i + 1, DescribeReactEntry(s_Entry));
    }
}

void AimAssist::DrawAimbotMarker(IRenderer* p_Renderer) {
    SVector3 s_Head;

    {
        std::scoped_lock s_Lock(m_AimbotMutex);

        if (!m_AimbotStatus.m_HasTarget) {
            return;
        }

        s_Head = m_AimbotStatus.m_Head;
    }

    if (const auto s_Screen = ProjectToScreen(s_Head)) {
        DrawScreenText(p_Renderer, "x", *s_Screen, c_TargetMarkerColor, TextAlignment::Middle);
    }
}
