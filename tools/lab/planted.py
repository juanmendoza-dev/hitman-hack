"""Shows that the lab catches bugs: puts one bug at a time into a copy of the mod's source and runs the suites on it.

    python -I tools/lab/planted.py [--only <bug> ...]

First the untouched source has to pass. A bug counts as caught when the copy builds and a suite then fails. Exit code 0:
every bug caught. At the end it lists the suites no bug could turn red. The worktree is only read.
"""
import argparse
import ctypes
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build import TOOLS, Builder, compiler_environment
from lab import CLIPS, EXE, EXE_SHA, OUT, RECORDER, SDK, copy_recorder, copy_source, exe_problem, fresh, run_all, verdict
from suites import FAIL, PASS, all_suites

# Which built programs contain a source file. Spin and Recoil are in the DLL too, but their hooks need the game's code,
# which the stand-in doesn't have.
BONES = {"headbone", "bench", "scenarios", "replay"}
PROGRAMS = {
    "BoneRead.cpp": BONES, "SkeletonEsp.cpp": BONES, "AimAssist.cpp": {"bench", "scenarios", "replay", "mod_menu", "glow"},
    "TracerMath.h": {"tracers", "bench", "scenarios"}, "SightTracker.cpp": {"scenarios"},
    "SpinPose.h": {"spin_pose", "spin_hook", "spin_create"}, "Spin.cpp": {"spin_pose", "spin_hook", "spin_create"},
    "Recorder/RecordFormat.cpp": {"recorder"}, "Recorder/RecordHeader.cpp": {"recorder"}, "Recorder/RecordWriter.cpp": {"recorder"},
    "Recorder/recording.py": {"recorder"},
    "Recorder/Capture.cpp": {"recorder_scene"}, "Recorder/RayCaster.cpp": {"recorder_scene", "scenarios"}, "Recorder/Recorder.cpp": {"recorder_scene"},
    "Recoil.cpp": {"recoil"}, "RecoilMath.h": {"recoil"}, "Menu.cpp": {"menu"}, "MenuWidgets.cpp": {"menu"}, "Ui.cpp": {"mod_menu"},
    "ChamsSwitch.cpp": {"glow", "mod_menu"}, "Chams.cpp": {"glow"}, "GlowBodies.cpp": {"glow"}, "GlowLooks.cpp": {"glow"}, "SplitDraw.cpp": {"glow"},
}
BUGS_AT_ONCE = 5


@dataclass
class Bug:
    name: str
    what: str
    file: str
    old: str  # must be in the file exactly once
    new: str


BUGS = [
    Bug("bone-null", "null check on an NPC's bone data dropped", "BoneRead.cpp",
        "    if (s_BoneData == 0 || s_Network == 0) {\n        return BoneFail::NullPointer;\n    }\n", ""),
    Bug("bone-offset", "bone count read at the wrong offset", "BoneRead.cpp", "c_BoneDataCount = 0xB0", "c_BoneDataCount = 0xB8"),
    Bug("bone-busy", "pose read while the game is writing it", "BoneRead.cpp", "if (At<int32_t>(s_XBlock, c_XBusy) == 1) {", "if (false) {"),
    Bug("bone-no-handler", "memory that vanishes during a skeleton read isn't caught", "BoneRead.cpp",
        "ReadSkeleton(p_Actor, *p_World, p_Reuse, *p_Model, *p_WorldPose);\n    }\n    __except (EXCEPTION_EXECUTE_HANDLER) {",
        "ReadSkeleton(p_Actor, *p_World, p_Reuse, *p_Model, *p_WorldPose);\n    }\n    __except (EXCEPTION_CONTINUE_SEARCH) {"),
    Bug("skeleton-frozen", "old skeletons never dropped", "SkeletonEsp.cpp",
        "m_Frame - s_Slot.m_PoseFrame > c_SkeletonMaxAgeFrames", "false"),
    Bug("spin-sign", "a sign flipped in the turned rotation", "SpinPose.h", "p_Transform[2] = z * c - w * s;", "p_Transform[2] = z * c + w * s;"),
    Bug("spin-loop", "a looped bone table never ends", "SpinPose.h", "< p_Count && ++p_Step < p_Count ?", "< p_Count ?"),
    Bug("spin-offset", "47's body read at the wrong offset", "Spin.cpp", "c_PlayerLinked = 0xC0;", "c_PlayerLinked = 0xC8;"),
    Bug("spin-hook-late", "hooks created on the first tick, not at mod load (the MinHook failure of 2026-12-21)", "Spin.cpp",
        "if (!p_RightBuild || g_Created) {", "if (true) {"),
    Bug("spin-no-retry", "the box stays locked after a MinHook failure", "Spin.cpp",
        "p_Status == Status::On || p_Status == Status::HookFailed;", "p_Status == Status::On;"),
    Bug("spin-half-hooked", "the first hook stays when the second fails", "Spin.cpp",
        "                MH_RemoveHook(reinterpret_cast<void*>(s_Outer));\n", ""),
    Bug("spin-pattern", "only the first pattern has to be found", "Spin.cpp", "if (s_OuterCount == 0 || s_InnerCount == 0) {", "if (s_OuterCount == 0) {"),
    Bug("spin-any-build", "the box works on an unknown game build", "Spin.cpp",
        "g_Status.store(p_RightBuild ? Status::Off : Status::WrongBuild);", "g_Status.store(Status::Off);"),
    Bug("spin-stays-on", "hooks stay on when the mod unloads", "Spin.cpp",
        "            if (g_Created && g_Enabled.load()) {\n                ApplyHooks(false);\n            }\n", ""),
    Bug("recoil-sign", "the kick goes down instead of up", "RecoilMath.h", "std::lerp(p_Kick.m_Y, -c_DeagleUp, s_Blend)",
        "std::lerp(p_Kick.m_Y, c_DeagleUp, s_Blend)"),
    Bug("recoil-late-click", "a click held back fires after the lock ends", "RecoilMath.h",
        "return TriggerAction::Cancel;", "return TriggerAction::Pass;"),
    Bug("recoil-offset", "bullet direction hooked at the wrong address", "Recoil.cpp", "c_DirectionRva = 0x7077E0;", "c_DirectionRva = 0x7077F0;"),
    Bug("recoil-torn", "a shot can read half of a new head and half of the old one", "Recoil.cpp",
        "if (s_Before % 2 == 0 && s_Before == m_Sequence.load(std::memory_order_relaxed)) {", "if (true) {"),
    Bug("tracer-behind", "tracers to NPCs behind the camera go to the top", "TracerMath.h",
        "p_Forward > 0.f ? p_Up : std::min(p_Up, -std::fabs(p_Height))", "p_Up"),
    Bug("tracer-mirrored", "tracers to NPCs out of view go to the wrong side", "TracerMath.h",
        "s_X = p_Right * p_ScaleX;", "s_X = -p_Right * p_ScaleX;"),
    Bug("menu-writes-back", "the menu writes back switches the user didn't touch, so it can undo the panic key", "AimAssist.cpp",
        "        if (p_Model.Changed(p_Control)) {\n            p_Value.store(p_New);", "        if (true) {\n            p_Value.store(p_New);"),
    Bug("menu-swapped", "the strength slider changes the lead", "AimAssist.cpp",
        "p_Model.m_Strength, m_AimbotStrength);", "p_Model.m_Strength, m_AimbotLead);"),
    Bug("menu-saves-held", "a slider writes the ini all the time it is held", "Ui.cpp",
        "m_Ui.m_Dirty && !ImGui::IsAnyItemActive()", "m_Ui.m_Dirty"),
    Bug("menu-wrong-value", "the range slider changes the FOV", "Menu.cpp", '"Range##aimbot", m_Model.m_AimRange,', '"Range##aimbot", m_Model.m_AimFov,'),
    Bug("aim-sign", "sign flipped in the aim angle", "AimAssist.cpp",
        "WrapDegrees(s_TargetYaw - p_Pose.m_Yaw), s_TargetPitch", "WrapDegrees(p_Pose.m_Yaw - s_TargetYaw), s_TargetPitch"),
    Bug("dead-collected", "dead NPCs not skipped", "AimAssist.cpp",
        "if (!(s_DistanceSquared <= s_MaxDistanceSquared) || !s_Entry.m_pInterfaceRef->IsAlive()) {",
        "if (!(s_DistanceSquared <= s_MaxDistanceSquared)) {"),
    Bug("dead-kept", "the lock stays on a dead target", "AimAssist.cpp", "return TargetRead { TargetState::Dead };",
        "return TargetRead { TargetState::Alive, s_Spatial->m_mTransform.Trans, s_Spatial->m_mTransform };"),
    Bug("kill-keeps-mouse", "the last turn stays published after a kill", "AimAssist.cpp",
        "    ClearLookOutput();\n    CloseReactEntry(p_Reason);\n    s_Run.m_ReactStart = p_Now;",
        "    CloseReactEntry(p_Reason);\n    s_Run.m_ReactStart = p_Now;"),
    Bug("switch-always", "auto switch off is ignored", "AimAssist.cpp",
        "if (!s_Result.m_Settings.m_AutoSwitch || s_Run.m_Status.m_Phase", "if (s_Run.m_Status.m_Phase"),
    Bug("range-not-squared", "the squared distance is compared with the plain range", "AimAssist.cpp",
        "const float s_MaxDistanceSquared = p_MaxDistance * p_MaxDistance;\n\n        p_Frame.m_Valid = true;",
        "const float s_MaxDistanceSquared = p_MaxDistance;\n\n        p_Frame.m_Valid = true;"),
    Bug("cone-doubled", "the FOV is taken as the half angle twice over", "AimAssist.cpp",
        "s_Result.m_Settings = AimbotSettings {\n        m_AimbotFovDeg.load(),",
        "s_Result.m_Settings = AimbotSettings {\n        m_AimbotFovDeg.load() * 2.f,"),
    Bug("range-ignored", "the aimbot's range setting isn't used", "AimAssist.cpp",
        "s_Result.m_Settings = AimbotSettings {\n        m_AimbotFovDeg.load(), m_AimbotRange.load(),",
        "s_Result.m_Settings = AimbotSettings {\n        m_AimbotFovDeg.load(), 1000.f,"),
    Bug("output-too-short", "a turn expires before the next frame at 30 fps", "AimAssist.cpp",
        "c_MaxOutputAge = std::chrono::milliseconds(50);", "c_MaxOutputAge = std::chrono::milliseconds(20);"),
    Bug("lead-backwards", "aims behind a moving target, not ahead", "AimAssist.cpp",
        "m_Aimbot.m_Status.m_Head + m_Aimbot.m_Lead.m_Velocity * s_Seconds", "m_Aimbot.m_Status.m_Head - m_Aimbot.m_Lead.m_Velocity * s_Seconds"),
    Bug("mouse-not-replaced", "a hard lock adds the user's mouse to its turn", "AimAssist.cpp", "if (s_Delta->m_Replace) {", "if (false) {"),
    Bug("release-ignored", "letting go of the button doesn't end the press", "AimAssist.cpp",
        "        if (!p_Held) {\n            return \"stopped: right mouse released\";\n        }\n", ""),
    Bug("resume-locks", "the lock goes on after a pause", "AimAssist.cpp", "return s_FrameGap;", "return false;"),
    Bug("pause-turns", "a published turn never expires", "AimAssist.cpp", "if (s_Age > std::chrono::duration_cast", "if (false && s_Age > std::chrono::duration_cast"),
    Bug("menu-relocks", "closing the menu with the button held counts as a press", "AimAssist.cpp",
        "    if (!p_HasFocus) {\n        m_AimKeyWasHeld = s_Held;\n    }", "    m_AimKeyWasHeld = s_Held;"),
    Bug("scene-kept", "a scene change doesn't end the lock", "AimAssist.cpp", "    m_SceneClearRequested.store(true);\n", ""),
    Bug("panic-once", "the panic key stops the lock but leaves the aimbot on", "AimAssist.cpp", "    m_AimbotEnabled.store(false);\n", ""),
    Bug("camera-null", "null check on the camera dropped", "AimAssist.cpp",
        "        if (!s_Camera) {\n            p_Problem = \"no camera\";\n            return std::nullopt;\n        }\n", ""),
    Bug("player-null", "null check on the player dropped", "AimAssist.cpp",
        "        if (!s_PlayerSpatial) {\n            p_Frame.m_Problem = \"no player\";\n            return;\n        }\n", ""),
    Bug("fallback-feet", "aims at the feet when the head can't be read", "AimAssist.cpp",
        "s_Target = SVector3(0.f, 0.f, s_Settings.m_HeadHeight);", "s_Target = SVector3(0.f, 0.f, 0.f);"),
    Bug("held-dropped", "one failed head read moves the aim at once", "AimAssist.cpp", "s_Run.m_BoneHeldFrames < c_BoneHoldFrames", "false"),
    Bug("blend-dropped", "the aim jumps between head and fallback", "AimAssist.cpp", "if (s_Run.m_Blending && s_Length > s_Limit) {", "if (false) {"),
    Bug("gain-not-saved", "the measured gain is never written", "AimAssist.cpp", "        SetSetting(c_GainSection, c_GainKey, s_Line);\n", ""),
    Bug("gain-names", "the stored gain's look names are swapped, so it's never used", "AimAssist.cpp",
        "CopyActionName(s_Horizontal.c_str()), CopyActionName(s_Vertical.c_str()),",
        "CopyActionName(s_Vertical.c_str()), CopyActionName(s_Horizontal.c_str()),"),
    Bug("gain-any-build", "a gain from another game build is used", "AimAssist.cpp",
        "s_Stored.m_PeTimestamp != m_Bones.PeTimestamp()) {\n        s_Problem = \"saved under another game build\";\n    }\n\n    if (!s_Problem) {\n        s_Problem = FindStoredGainProblem",
        "false) {\n        s_Problem = \"saved under another game build\";\n    }\n\n    if (!s_Problem) {\n        s_Problem = FindStoredGainProblem"),
    Bug("gain-nan", "the bounds check lets NaN through", "AimAssist.cpp",
        "if (!(s_Size >= c_StoredGainMin && s_Size <= c_StoredGainMax)) {", "if (s_Size < c_StoredGainMin || s_Size > c_StoredGainMax) {"),
    Bug("gain-wrong-way", "turning the wrong way isn't noticed", "AimAssist.cpp", "if (s_Ratio <= c_SoftStartWrongWayRatio) {", "if (false) {"),
    Bug("gain-zoom", "a gain measured at another zoom is used", "AimAssist.cpp",
        "> c_GainCacheFovTolerance * m_Aimbot.m_CacheFovDeg) {", "> 1000.f) {"),
    Bug("box-height", "boxes are 1.08 m high, not 1.8", "AimAssist.cpp", "c_EspBoxHeight = 1.8f;", "c_EspBoxHeight = 1.08f;"),
    Bug("box-wide", "boxes are 2 pixels too wide on each side at 4 m", "AimAssist.cpp", "c_EspBoxWidthRatio = 0.45f;", "c_EspBoxWidthRatio = 0.46f;"),
    Bug("box-open", "a box has no left side", "AimAssist.cpp",
        "p_Renderer->DrawLine3D(s_Corners[i], s_Corners[(i + 1) % std::size(s_Corners)], p_Color, p_Color);",
        "if (i < 3) p_Renderer->DrawLine3D(s_Corners[i], s_Corners[(i + 1) % std::size(s_Corners)], p_Color, p_Color);"),
    Bug("box-color", "red and green swapped in the box colour", "AimAssist.cpp",
        "SVector4(m_EspColor[0], m_EspColor[1],", "SVector4(m_EspColor[1], m_EspColor[0],"),
    Bug("boxes-stay", "boxes stay on a loading screen", "AimAssist.cpp",
        "const bool s_IsLive = std::chrono::steady_clock::now() - s_Frame.m_Time <= c_EspFrameMaxAge;", "const bool s_IsLive = true;"),
    Bug("skeleton-crossed", "a skeleton line starts at the wrong arm", "AimAssist.cpp",
        "{ SkeletonJoint::LeftUpperArm, SkeletonJoint::LeftForearm },", "{ SkeletonJoint::RightUpperArm, SkeletonJoint::LeftForearm },"),
    Bug("chams-scene", "the chams go on drawing while the level is taken down", "AimAssist.cpp", "    m_Chams.OnClearScene();\n", ""),
    Bug("chams-reload", "a mod that is loaded again gets the deleted plugin object", "AimAssist.cpp", "    g_AimAssist_Instance = nullptr;\n", ""),
    Bug("chams-stays-hooked", "the drawing stays hooked when the mod unloads", "AimAssist.cpp", "    m_Chams.Stop();\n", ""),
    Bug("chams-foreign-hook", "somebody else's hook is written over", "SplitDraw.cpp",
        "        if (!Holds(g_ModuleBase + c_Draw, c_Entry)) {\n", "        if (false) {\n"),
    Bug("chams-types-stay", "the types stay changed after the drawing", "SplitDraw.cpp",
        "            g_Bodies.SetAll(c_VisibleType, c_CoveredType);\n", ""),
    Bug("chams-colours-stay", "our colours stay in the level", "ChamsSwitch.cpp", "m_IsOn ? LogState() : PutLooksBack();", "if (m_IsOn) LogState();"),
    Bug("chams-repaint", "what the game changed is written over when the colours are put back", "GlowLooks.cpp",
        "if (std::memcmp(At(p_Now), At(p_Ours), s_Size) == 0) {", "if (true) {"),
    Bug("chams-tick-refused", "a click in the menu doesn't reach the chams", "AimAssist.cpp", "        m_Chams.Tick(p_Model.m_Chams);\n", ""),
    Bug("chams-switch-stays-on", "the switch stays on when they couldn't go on", "ChamsSwitch.cpp",
        "        m_IsWanted = false;\n        SplitDraw::Stop();\n", "        SplitDraw::Stop();\n"),
    Bug("chams-no-retry", "a hook that failed at the start is never tried again", "ChamsSwitch.cpp",
        "SplitDraw::CreateHook(m_ModuleBase)", "m_Failure.load()"),
    Bug("chams-wrong-build", "chams can be ticked in another game build", "ChamsSwitch.cpp",
        "s_State.m_CanTick = s_Problem == nullptr;", "s_State.m_CanTick = true;"),
    Bug("chams-on-after-clear", "chams come back by themselves in the next level", "ChamsSwitch.cpp",
        "    m_IsWanted = false;\n    m_SettleUpdates", "    m_SettleUpdates"),
    Bug("chams-cleared-while-on", "a level cleared while they go on is drawn split", "ChamsSwitch.cpp",
        "    if (m_IsCleared) {\n        SplitDraw::Pause();\n    }\n", ""),
    Bug("chams-colour-late", "a new colour only shows after off and on", "ChamsSwitch.cpp", "        Recolor();\n", ""),
    Bug("chams-colour-every-frame", "the colours are written again and again", "GlowLooks.cpp",
        "    if (s_New == s_Ours) {\n        return nullptr;\n    }\n", ""),
    Bug("chams-colour-over-game", "a colour the game has changed is written over", "GlowLooks.cpp",
        "    if (s_Now != s_Ours) {\n        return nullptr;\n    }\n", ""),
    Bug("chams-colour-lost", "a colour that couldn't be written is forgotten", "ChamsSwitch.cpp",
        "        m_HasNewColors = true; // another try in the next update\n", ""),
    Bug("chams-colours-crossed", "seen and hidden are the wrong way round", "ChamsSwitch.cpp",
        "m_Looks.Recolor(SplitDraw::c_VisibleType, s_Colors.m_Seen)", "m_Looks.Recolor(SplitDraw::c_VisibleType, s_Colors.m_Hidden)"),
    Bug("chams-colour-not-saved", "the hidden colour isn't saved", "Ui.cpp",
        "    SaveColor(c_ChamsSection, c_HiddenKeys, s_Ui.m_ChamsColors.m_Hidden, s_Saved.m_ChamsColors.m_Hidden);\n", ""),
    Bug("chams-colour-unchecked", "a colour in the ini isn't checked", "Ui.cpp",
        "m_ChamsColors.m_Seen[i] = ClampFinite(p_Seen[i], 0.f, 1.f, c_Default.m_Seen[i]);", "m_ChamsColors.m_Seen[i] = p_Seen[i];"),
    Bug("chams-range-ignored", "the chams don't go by the range", "ChamsSwitch.cpp", "m_IsOn, m_Range, s_Now", "m_IsOn, Chams::c_MaxRange, s_Now"),
    Bug("chams-range-no-slack", "no slack at the edge of the range", "Chams.cpp", "c_KeepMargin : 0.f", "0.f : 0.f"),
    Bug("chams-range-log", "an NPC that is left alone is logged each time it comes into range", "Chams.cpp",
        "    if (!p_IsWanted && !p_Record.m_HasOurs) {\n        return;", "    if (!p_IsWanted && !p_Record.m_HasOurs) {\n        p_Record.m_Refusal = nullptr;\n        return;"),
    Bug("chams-range-menu-only", "the range changes in the menu and not for the chams", "Ui.cpp", "    m_Chams.SetRange(m_Ui.m_ChamsRange);\n", ""),
    Bug("chams-range-not-saved", "the range isn't saved", "Ui.cpp", "s_Saved.m_ChamsRange != s_Ui.m_ChamsRange", "false"),
    Bug("chams-range-not-loaded", "the saved range isn't used", "Ui.cpp",
        "    SetChamsRange(static_cast<float>(GetSettingDouble(c_ChamsSection, \"range\", Chams::c_DefaultRange)));\n", ""),
    Bug("chams-range-unchecked", "a range in the ini isn't checked", "Ui.cpp",
        "ClampFinite(p_Range, Chams::c_MinRange, Chams::c_MaxRange, Chams::c_DefaultRange)", "p_Range"),
    Bug("chams-range-reset", "the reset leaves the range", "Ui.cpp", "        SetChamsRange(Chams::c_DefaultRange);\n", ""),
    Bug("record-joint-axis", "a joint's Y is stored from its X", "Recorder/RecordFormat.cpp",
        "p_Point.y - p_Root.y", "p_Point.x - p_Root.y"),
    Bug("record-overflow", "a joint too far for 16 bits wraps around instead of being left out", "Recorder/RecordFormat.cpp",
        "if (!(std::fabs(s_Scaled) <= 32767.f)) {", "if (false) {"),
    Bug("record-count", "counts over the array's size are not cut", "Recorder/RecordFormat.cpp",
        "s_Head.m_JointCount = std::min<uint8_t>(s_Head.m_JointCount, c_RayJointCount);", ""),
    Bug("record-layer-table", "the layer table in the header is empty", "Recorder/RecordHeader.cpp",
        "for (const uint32_t s_Mask : p_Masks) {", "for (const uint32_t s_Mask : { 0u }) {"),
    Bug("record-wrap", "the buffer's end isn't handled", "Recorder/RecordWriter.cpp",
        "const size_t s_UntilEnd = std::min(p_Size, m_Capacity - s_Offset);", "const size_t s_UntilEnd = p_Size > m_Capacity - s_Offset ? 0 : p_Size;"),
    Bug("record-silent-drop", "a dropped frame isn't counted", "Recorder/RecordWriter.cpp", "            ++m_FramesDropped;\n", ""),
    Bug("record-drop-no-gap", "a dropped frame leaves no gap in the numbers", "Recorder/RecordWriter.cpp",
        "            ++m_FramesDropped;\n", "            ++m_FramesDropped;\n            --m_NextSequence;\n"),
    Bug("record-no-end", "the end mark is missing", "Recorder/RecordWriter.cpp",
        "s_IsGood = WriteChunk(s_File, ChunkType::End, m_NextSequence, &s_End, sizeof(s_End));", "(void)s_End;"),
    Bug("record-late-write", "nothing is written before the stop, so a crash loses all", "Recorder/RecordWriter.cpp",
        "s_IsGood = WriteQueued(s_File);", "s_IsGood = !s_IsLast || WriteQueued(s_File);"),
    Bug("record-overwrite", "an older recording is overwritten", "Recorder/RecordWriter.cpp", "CREATE_NEW", "CREATE_ALWAYS"),
    Bug("record-hides-error", "a failed write looks like a normal stop", "Recorder/RecordWriter.cpp",
        "        if (!s_IsGood) {\n            Fail(State::WriteFailed);\n        }\n", ""),
    Bug("record-allocates", "memory from the heap for every frame", "Recorder/RecordWriter.cpp",
        "const size_t s_Size = EncodeFrame(p_Frame, m_Packed);",
        "const auto s_Copy = std::make_unique<Frame>(p_Frame);\n        const size_t s_Size = EncodeFrame(*s_Copy, m_Packed);"),
    Bug("reader-no-checksum", "damaged frames are accepted", "Recorder/recording.py",
        "if zlib.crc32(self.data[start:start + size], zlib.crc32(self.data[at + 4:at + 16])) != crc:", "if False:"),
    Bug("reader-hides-cut", "a cut file isn't reported", "Recorder/recording.py", "        if recording.cut:\n", "        if False:\n"),
    Bug("reader-blind", "teleporting NPCs aren't noticed", "Recorder/recording.py", "if step > MIN_JUMP and", "if False and"),
    Bug("ray-entity-offset", "the hit entity read at the wrong offset", "Recorder/RayCaster.cpp", "c_HitEntity = 0x30;", "c_HitEntity = 0x40;"),
    Bug("ray-layer-ignored", "every ray on layer 0", "Recorder/RayCaster.cpp", "    s_Input.m_Layer = p_Layer;\n", ""),
    Bug("ray-unchecked", "an unknown ray function is called", "Recorder/RayCaster.cpp",
        "if (ReadAt<uintptr_t>(s_Vtable + c_RayCastSlot * sizeof(uintptr_t)) != p_ModuleBase + c_RayCastRva) {", "if (false) {"),
    Bug("ray-manager-null", "null check on the collision manager dropped", "Recorder/Capture.cpp",
        "const bool s_CanCast = m_Rays.CanCast();", "const bool s_CanCast = true;"),
    Bug("ray-keeps-hit", "the last hit's references are kept over the frame", "Recorder/Capture.cpp", "        m_Rays.Release();\n", ""),
    Bug("ray-starves", "the same NPCs are tested every frame", "Recorder/Capture.cpp", "LastRays(i) < LastRays(s_Next)", "false"),
    Bug("ray-no-parents", "a hit on an NPC's body isn't recognised as the NPC", "Recorder/Capture.cpp",
        "s_Ref = s_Ref.GetLogicalParent();", "s_Ref = {};"),
    Bug("ray-no-guard", "a hit that names nonsense crashes the game", "Recorder/Capture.cpp",
        "__except (EXCEPTION_EXECUTE_HANDLER) {", "__except (EXCEPTION_CONTINUE_SEARCH) {"),
    Bug("ray-silent-skip", "an NPC too far for rays counts as waiting", "Recorder/Capture.cpp",
        "!s_IsNear ? RayState::TooFar : RayState::NotItsTurn", "RayState::NotItsTurn"),
    Bug("record-same-id", "someone in a new level gets an old NPC's number", "Recorder/Capture.cpp",
        "static_cast<uint64_t>(s_Head.m_Scene) << 32 | ", ""),
    Bug("record-camera-null", "null check on the camera dropped", "Recorder/Capture.cpp",
        "    if (!s_Camera) {\n        return;\n    }\n", ""),
    Bug("record-player-null", "null check on the player dropped", "Recorder/Capture.cpp",
        "    if (!s_Player) {\n        return;\n    }\n\n    // m_mTransform itself: GetObjectToWorldMatrix can make the game update it, which writes.\n"
        "    const ZSpatialEntity* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();\n\n    if (!s_Spatial) {\n        return;\n    }\n",
        "    const ZSpatialEntity* s_Spatial = s_Player.m_entityRef.QueryInterface<ZSpatialEntity>();\n"),
    Bug("record-list-size", "the size of the NPC list isn't checked", "Recorder/Capture.cpp",
        "    if (s_ActorCount > c_MostActors) {\n        return;\n    }\n", ""),
    Bug("record-old-scene", "the level is read while it is taken down", "Recorder/Recorder.cpp",
        "m_SettleUpdates.load() > 0 || !IsScenePlaying()", "!IsScenePlaying()"),
    Bug("record-no-settling", "the level is read again right after a clear when the stage still says playing", "Recorder/Recorder.cpp",
        "        --m_SettleUpdates;\n", "        m_SettleUpdates = 0;\n"),
    Bug("record-eats-input", "the game doesn't get its mouse input", "Recorder/Recorder.cpp",
        "        ++m_LookReadsX;\n    }", "        ++m_LookReadsX;\n        return { HookAction::Return(), 0.f };\n    }"),
    Bug("record-always-on", "it reads the game without a recording", "Recorder/Recorder.cpp",
        "if (!m_IsRecording.load() || m_SettleUpdates", "if (m_SettleUpdates"),
    Bug("record-key-repeats", "a key held down counts every frame", "Recorder/Recorder.cpp", "s_IsDown && !m_WasDown[p_Key]", "s_IsDown"),
    Bug("record-other-window", "keys count when another window is in front", "Recorder/Recorder.cpp", "return s_IsPress && IsGameInFront();", "return s_IsPress;"),
    Bug("record-mark-lost", "a mark in a dropped frame is lost", "Recorder/Recorder.cpp",
        "        return; // counted by the writer, the marks stay for the next frame", "        m_MarkCount = 0;\n        return;"),
    Bug("record-mark-moves", "a late mark goes to whoever is at the crosshair by then", "Recorder/Recorder.cpp",
        "            m_Marks[i].m_HasTarget = true;\n", ""),
    Bug("record-mark-waits", "a mark pressed in the pause is used after it", "Recorder/Recorder.cpp", "    DropOldMarks();\n", ""),
    Bug("record-far-quiet", "the message doesn't flag a mark far off the crosshair", "Recorder/Recorder.cpp",
        'p_Mark.m_Angle <= c_FarMark ? "" : ". FAR OFF, mark again"', '""'),
    Bug("record-mark-angle", "the message shows the distance as the angle", "Recorder/Recorder.cpp",
        "p_Mark.m_Angle, p_Mark.m_Angle <= c_FarMark", "p_Mark.m_Distance, p_Mark.m_Angle <= c_FarMark"),
    Bug("reader-blind-layer", "a ray layer that never hits anything goes unnoticed", "Recorder/recording.py",
        "if rays >= ENOUGH_RAYS and self.hits[layer, NOTHING] == rays:", "if False:"),
    Bug("reader-no-npc-hit", "no ray ever recognising an NPC goes unnoticed", "Recorder/recording.py",
        "if rays >= ENOUGH_RAYS and not any(self.hits[layer, TARGET] for layer in layers):", "if False:"),
    Bug("reader-nan", "NaNs aren't noticed", "Recorder/recording.py", "return all(map(math.isfinite, values))", "return True"),
    Bug("reader-no-reads", "frames in which the game never read the mouse go unnoticed", "Recorder/recording.py", "if reads == 0:", "if False:"),
    Bug("reader-many-reads", "more than one mouse read in a frame goes unnoticed", "Recorder/recording.py", "elif reads > 1:", "elif False:"),
    Bug("reader-dead-mouse", "a mouse axis that is read but stays 0 goes unnoticed", "Recorder/recording.py",
        "if self.read and not self.has_moved:", "if False:"),
    Bug("reader-one-axis", "only left-right is checked", "Recorder/recording.py",
        'self.axes = AxisReads("left-right"), AxisReads("up-down")', 'self.axes = AxisReads("left-right"),'),
    Bug("reader-nan-mouse", "a NaN in the mouse input goes unnoticed", "Recorder/recording.py", "if not finite(frame.look):", "if False:"),
    Bug("reader-short-clip", "too little mouse movement to compare counts as good", "Recorder/recording.py",
        '"The mouse is not checked, record more turning"', '""'),
    Bug("reader-far-mark", "a mark far off the crosshair goes unnoticed", "Recorder/recording.py",
        "and not mark.angle <= FAR_MARK]", "and False]"),
    Bug("track-through-walls", "what the ray hits is ignored", "SightTracker.cpp", "    if (s_Hit.m_IsHit) {", "    if (false) {"),
    Bug("track-through-people", "somebody in the way is ignored", "SightTracker.cpp", "    if (IsBehindSomebody(", "    if (false && IsBehindSomebody("),
    Bug("track-glass", "a ray that glass stops", "SightTracker.cpp", "c_ActorVisibility = 13;", "c_ActorVisibility = 3;"),
    Bug("track-guess", "an unreadable head counts as open", "SightTracker.cpp",
        "s_Actor.m_World, s_Head, s_Why)) {\n        return {};", "s_Actor.m_World, s_Head, s_Why)) {\n        return { Sight::Open };"),
    Bug("track-sitting", "sitting people are as tall as standing ones", "SightTracker.cpp",
        "s_Head, s_Why) || IsThroughBody(p_Line, p_Actor.m_Foot, s_Head);", "s_Head, s_Why) || true;"),
    Bug("track-unread-body", "somebody whose head can't be read is never in the way", "SightTracker.cpp",
        "return !p_Bones.TryGetHeadBone(p_Actor.m_Id, p_Actor.m_World, s_Head, s_Why) || ",
        "return p_Bones.TryGetHeadBone(p_Actor.m_Id, p_Actor.m_World, s_Head, s_Why) && "),
    Bug("track-behind", "somebody right behind the head is in the way", "SightTracker.cpp", "c_LineEnd = 0.25f;", "c_LineEnd = 0.f;"),
    Bug("track-own-body", "an NPC's own body is in the way", "SightTracker.cpp", "if (i != p_Target && IsInTheWay(", "if (IsInTheWay("),
    Bug("track-starves", "the same NPCs are asked every update", "SightTracker.cpp",
        "return m_Entries[a].m_AskedAt < m_Entries[b].m_AskedAt;", "return false;"),
    Bug("track-slow", "everybody is asked twice a second only", "SightTracker.cpp", "c_RefreshSeconds = 0.085f;", "c_RefreshSeconds = 0.5f;"),
    Bug("track-no-budget", "everybody is asked every update", "SightTracker.cpp", "c_RefreshSeconds = 0.085f;", "c_RefreshSeconds = 0.001f;"),
    Bug("track-keeps-hit", "the last hit's references are kept over the frame", "SightTracker.cpp", "        m_Rays.Release();\n", ""),
    Bug("track-unchecked", "rays are cast with an unknown ray function", "SightTracker.cpp", "    return !s_Problem;\n", "    return true;\n"),
    Bug("track-no-settling", "rays right after a level change", "SightTracker.cpp",
        "void SightTracker::OnSceneCleared() {\n    m_SettleUpdates = c_SettleUpdates;", "void SightTracker::OnSceneCleared() {"),
    Bug("track-while-loading", "rays while a level loads", "SightTracker.cpp", "    if (!IsScenePlaying()) {", "    if (false) {"),
    Bug("track-wrong-npc", "the results go to whoever is in that place of the list", "SightTracker.cpp", "        s_Entry.m_Actor = p_Actor;\n", ""),
    Bug("track-stale", "the results of before ESP was off are shown again", "AimAssist.cpp", "        m_Sight.Forget();\n", ""),
    Bug("track-far-lock", "a locked NPC beyond the nearest 100 has no line", "AimAssist.cpp",
        "        if (s_Locked < s_Count) {\n", "        if (s_Locked < s_LineCount) {\n"),
    Bug("track-glow-opacity", "the lines take the chams' opacity", "AimAssist.cpp", "s_Seen[2], s_Color.w)", "s_Seen[2], s_Seen[3])"),
    Bug("track-ini", "an unknown saved value isn't Off", "Ui.cpp", "p_Saved >= 0 && p_Saved <=", "true || p_Saved <="),
    Bug("track-not-greyed", "the picker works with the tracers off", "Menu.cpp", "ImGui::BeginDisabled(!m_Model.m_Tracers);", "ImGui::BeginDisabled(false);"),
    Bug("picker-third", "the third option can't be reached", "MenuWidgets.cpp",
        "for (int i = 0; i < s_Count; ++i) {\n            ImGui::SetCursorScreenPos", "for (int i = 0; i < 2; ++i) {\n            ImGui::SetCursorScreenPos"),
    Bug("reader-nan-mark", "a mark whose angle is a NaN goes unnoticed", "Recorder/recording.py",
        "and not mark.angle <= FAR_MARK]", "and mark.angle > FAR_MARK]"),
]


def plant(bug: Bug, clean: Path, folder: Path) -> Path:
    source = folder / "src"
    shutil.copytree(clean, source)
    path = source / bug.file
    text = path.read_bytes().decode("utf-8").replace("\r\n", "\n")
    if text.count(bug.old) != 1:
        raise SystemExit(f"{bug.name}: its text is in {bug.file} {text.count(bug.old)} times, not once. The mod changed, update planted.py")
    path.write_bytes(text.replace(bug.old, bug.new).encode("utf-8"))
    return source


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=Path(SDK))
    parser.add_argument("--recorder", type=Path, default=Path(RECORDER))
    parser.add_argument("--exe", type=Path, default=Path(EXE))
    parser.add_argument("--only", nargs="+", choices=[b.name for b in BUGS], metavar="BUG")
    arguments = parser.parse_args()
    sdk, exe = arguments.sdk.resolve(), arguments.exe.resolve()
    ctypes.windll.kernel32.SetErrorMode(3)
    if exe_problem(exe):
        raise SystemExit(exe_problem(exe))

    start = time.monotonic()
    bugs = [b for b in BUGS if not arguments.only or b.name in arguments.only]
    top = fresh(OUT / "planted")
    clean = top / "none/src"
    commit = f"{copy_source(sdk, clean)}, recorder {copy_recorder(arguments.recorder, clean / 'Recorder')}"
    environment = compiler_environment()
    programs = set().union(*(PROGRAMS[b.file] for b in bugs))
    suites = [s for s in all_suites(str(exe), EXE_SHA, str(sdk), sys.executable, TOOLS, Path(CLIPS))
              if s.target in programs and (not s.clip or s.clip.exists())]
    base = Builder(sdk, clean, top / "none", environment)
    control = run_all(suites, base, fresh(top / "none/logs"), "")
    print(f"{commit}, no bug: {verdict(control)[0]}")
    if verdict(control)[1]:
        print("\n".join(f"  {r.name}: {r.note}" for r in control if r.state != PASS))
        return 1

    def try_bug(bug: Bug):
        folder = top / bug.name
        builder = Builder(sdk, plant(bug, clean, folder), folder, environment, base=base, changed=bug.file)
        results = run_all([s for s in suites if s.target in PROGRAMS[bug.file]], builder, fresh(folder / "logs"), "")
        for target in builder.outcomes:
            shutil.rmtree(folder / target)
        broken = next((r.note for r in results if r.note.startswith("didn't build")), "")
        red = [r for r in results if r.state == FAIL]
        print(f"{'NOT BUILT' if broken else 'caught' if red else 'MISSED':<10} {bug.name:<20} {broken or ', '.join(r.name for r in red)}", flush=True)
        return bug, broken, red

    with ThreadPoolExecutor(BUGS_AT_ONCE) as pool:
        tried = list(pool.map(try_bug, bugs))

    missed = [bug for bug, broken, red in tried if broken or not red]
    seen = {r.name for _, broken, red in tried if not broken for r in red}
    unproven = [s.name for s in suites if s.name not in seen]
    lines = [f"# Planted bugs: {len(tried) - len(missed)} of {len(tried)} caught", "", f"Mod: {commit}", "",
             "| Bug | File | Caught by | First sign |", "|---|---|---|---|"]
    lines += [f"| {bug.what} (`{bug.name}`) | {bug.file} | {broken or ', '.join(r.name for r in red) or '**nothing**'} | "
              f"{red[0].note.replace('|', '/') if red else ''} |" for bug, broken, red in tried]
    lines += ["", f"Suites no bug here turned red: {', '.join(unproven) or 'none'}"]
    (top / "report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"\n{len(tried) - len(missed)} of {len(tried)} caught, {time.monotonic() - start:.0f} s. Report: {top / 'report.md'}")
    print(lines[-1])
    return 1 if missed else 0


if __name__ == "__main__":
    raise SystemExit(main())
