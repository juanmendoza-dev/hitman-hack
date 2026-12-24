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
from lab import EXE, EXE_SHA, OUT, SDK, copy_source, exe_problem, fresh, run_all, verdict
from suites import FAIL, PASS, all_suites

# Which built programs contain a source file. Spin and Recoil are in the DLL too, but their hooks need the game's code,
# which the stand-in doesn't have.
BONES = {"headbone", "bench", "scenarios"}
PROGRAMS = {
    "BoneRead.cpp": BONES, "SkeletonEsp.cpp": BONES, "AimAssist.cpp": {"bench", "scenarios"},
    "TracerMath.h": {"tracers", "bench", "scenarios"},
    "SpinPose.h": {"spin_pose", "spin_hook", "spin_create"}, "Spin.cpp": {"spin_pose", "spin_hook", "spin_create"},
    "Recoil.cpp": {"recoil"}, "RecoilMath.h": {"recoil"}, "Menu.cpp": {"menu"}, "MenuWidgets.cpp": {"menu"},
}
BUGS_AT_ONCE = 4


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
    Bug("tracer-behind", "tracers to NPCs behind the camera go to the top", "TracerMath.h",
        "p_Forward > 0.f ? p_Up : std::min(p_Up, -std::fabs(p_Height))", "p_Up"),
    Bug("menu-wrong-value", "the range slider changes the FOV", "Menu.cpp", '"Range##aimbot", m.m_AimRange,', '"Range##aimbot", m.m_AimFov,'),
    Bug("aim-sign", "sign flipped in the aim angle", "AimAssist.cpp",
        "WrapDegrees(s_TargetYaw - p_Pose.m_Yaw), s_TargetPitch", "WrapDegrees(p_Pose.m_Yaw - s_TargetYaw), s_TargetPitch"),
    Bug("dead-collected", "dead NPCs not skipped", "AimAssist.cpp",
        "if (!(s_DistanceSquared <= s_MaxDistanceSquared) || !s_Entry.m_pInterfaceRef->IsAlive()) {",
        "if (!(s_DistanceSquared <= s_MaxDistanceSquared)) {"),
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
    commit = copy_source(sdk, clean)
    environment = compiler_environment()
    programs = set().union(*(PROGRAMS[b.file] for b in bugs))
    suites = [s for s in all_suites(str(exe), EXE_SHA, str(sdk), sys.executable, TOOLS) if s.target in programs]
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
