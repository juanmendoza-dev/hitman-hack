"""Builds GlowProbe.dll and runs it in a made-up level on the game's own code (scene.cpp).

    python glow_test.py [--sdk <SDK clone>] [--exe <copy of HITMAN3.exe 3.300.1.0>] [--dll <a built GlowProbe.dll>]

Without --dll it compiles Mods/GlowProbe itself, with the flags of the shipped build. Uses the lab's builder. Exit code 0:
all passed. The programs and their output are in tools/glow/out.
"""
import argparse
import shutil
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(HERE.parent / "lab"))
import lab
from build import REPO, BuildError, Builder, Missing, compiler_environment
from suites import FAIL, PassLines, Suite, run_suite

CHECKS = 72  # fewer is a failure: a test that stopped checking must not stay green


class GlowBuilder(Builder):
    def build_glow_mod(self, folder: Path):
        compile_with, link_with = self.ninja_block()
        shipped = REPO / "Mods/AimAssist/CMakeLists.txt"
        plain = lambda flags, kind: [f for f in flags.split() if f not in self.mod_options(kind, shipped)]
        source = REPO / "Mods/GlowProbe/Src"
        self.compile_mod(folder, [d.replace("AimAssist", "GlowProbe") for d in compile_with["DEFINES"].split()],
                         plain(compile_with["FLAGS"], "compile"), [source], sorted(source.glob("*.cpp")))
        self.link_mod(folder, "GlowProbe.dll", plain(link_with["LINK_FLAGS"], "link"), link_with["LINK_LIBRARIES"].split())

    def build_glow_host(self, folder: Path):
        self.run(folder, "cl.exe", "/nologo", "/O2", "/MT", HERE / "host.cpp", "/Fe:glow.exe")

    def build_glow(self, folder: Path, dll: Path | None = None):
        with ThreadPoolExecutor(1) as pool:
            host = pool.submit(self.need, "glow_host")
            shutil.copy2(dll or self.need("glow_mod") / "GlowProbe.dll", folder)
            self.compile_stand_in(folder, HERE / "scene.cpp", "GlowProbe.dll")
            shutil.copy2(host.result() / "glow.exe", folder)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=Path(lab.SDK))
    parser.add_argument("--exe", type=Path, default=Path(lab.EXE))
    parser.add_argument("--dll", type=Path, help="test this file instead of compiling one")
    arguments = parser.parse_args()
    if problem := lab.exe_problem(arguments.exe):
        print(f"{FAIL}  {problem}")
        return 1

    out = lab.fresh(HERE / "out")
    lab.copy_source(arguments.sdk, out / "src")  # the stand-in is built from AimAssist's bone reader
    builder = GlowBuilder(arguments.sdk.resolve(), out / "src", out, compiler_environment())
    if arguments.dll:
        dll = arguments.dll.resolve()
        builder.build_glow = lambda folder: GlowBuilder.build_glow(builder, folder, dll)
    suite = Suite("glow", "glow", ["glow.exe", str(arguments.exe.resolve())], CHECKS, PassLines("ALL PASSED"), timeout=120)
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
