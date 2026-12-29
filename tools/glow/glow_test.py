"""Builds GlowProbe.dll and runs it in a made-up level on the game's own code (scene.cpp).

    python glow_test.py [--sdk <SDK clone>] [--exe <copy of HITMAN3.exe 3.300.1.0>] [--dll <a built GlowProbe.dll>]

The lab runs the same test as its suite "glow". This is for that one alone, and with --dll for a finished build. Exit code
0: all passed. The programs and their output are in tools/glow/out.
"""
import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / "lab"))
import lab
from build import TOOLS, BuildError, Builder, Missing, compiler_environment
from suites import FAIL, all_suites, run_suite


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=Path(lab.SDK))
    parser.add_argument("--exe", type=Path, default=Path(lab.EXE))
    parser.add_argument("--dll", type=Path, help="test this file instead of compiling one")
    arguments = parser.parse_args()
    if problem := lab.exe_problem(arguments.exe):
        print(f"{FAIL}  {problem}")
        return 1

    sdk, exe = arguments.sdk.resolve(), arguments.exe.resolve()
    out = lab.fresh(HERE / "out")
    lab.copy_source(sdk, out / "src")  # the stand-in for the SDK uses parts of AimAssist and the recorder
    lab.copy_recorder(Path(lab.RECORDER), out / "src/Recorder")
    lab.copy_glow(out / "src/GlowProbe")
    builder = Builder(sdk, out / "src", out, compiler_environment())
    if arguments.dll:
        dll = arguments.dll.resolve()
        builder.build_glow = lambda folder: Builder.build_glow(builder, folder, dll)
    suite = next(s for s in all_suites(str(exe), lab.EXE_SHA, str(sdk), sys.executable, TOOLS, Path(lab.CLIPS)) if s.name == "glow")
    try:
        result = run_suite(suite, builder.need("glow"), out)
    except (BuildError, Missing) as error:
        print(f"{FAIL}  didn't build: {error}")
        return 1
    print((out / "glow.log").read_text(encoding="utf-8"))
    print(lab.line(result))
    return int(result.state == FAIL)


if __name__ == "__main__":
    raise SystemExit(main())
