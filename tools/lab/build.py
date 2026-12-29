"""Builds the mod's DLL and the test programs from one copy of the mod's source, into one folder.

The SDK worktree is only read. Everything in a run comes from the same copy, so a stand-in that reads the mod's private
fields through AimAssist.h always sits next to a DLL built from that same header.
"""
import os
import re
import shutil
import subprocess
import threading
from pathlib import Path

VCVARS = r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
KEPT_VARIABLES = ["SystemRoot", "SystemDrive", "windir", "ComSpec", "PATHEXT", "TEMP", "TMP", "OS", "PROCESSOR_ARCHITECTURE",
                  "NUMBER_OF_PROCESSORS", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles",
                  "CommonProgramFiles(x86)", "CommonProgramW6432", "ProgramData", "USERPROFILE", "APPDATA", "LOCALAPPDATA"]
TOOLS = Path(__file__).resolve().parent.parent
REPO = TOOLS.parent  # the mod's source is in REPO/Mods, the SDK it builds against is a separate clone
FONTS = ["RobotoRegular", "RobotoMedium", "RobotoBold", "RobotoBlack", "MaterialIconsRegular"]
IMGUI_NAMES = re.compile(r"@ImGui@@|@ImFont@@|@ImDrawList@@|@ImGuiStyle@@|@ImGuiIO@@")
TEST_FLAGS = ["/nologo", "/O2", "/EHsc", "/MT", "/W4", "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN"]


class BuildError(Exception):
    """A program that should build didn't. A failure."""


class Missing(Exception):
    """Something this PC has to provide isn't there. A skip."""

COMPILERS = threading.Semaphore(3)  # at once, over all builders: one can take several GB


def git(folder: Path, *arguments: str) -> str:
    return subprocess.run(["git", "-C", str(folder), *arguments], check=True, capture_output=True, text=True).stdout.strip()


def clean_environment() -> dict[str, str]:
    """What Windows itself sets. A terminal can have a PATH too long for vcvars, both a Path and a PATH, or another Visual
    Studio's variables, and each of those hides the compiler."""
    windows = os.environ["SystemRoot"]
    path = [rf"{windows}\System32", windows, rf"{windows}\System32\Wbem", rf"{windows}\System32\WindowsPowerShell\v1.0"]
    return {name: os.environ[name] for name in KEPT_VARIABLES if name in os.environ} | {"PATH": ";".join(path)}


def compiler_environment() -> dict[str, str]:
    if not Path(VCVARS).exists():
        raise Missing("no Visual Studio compiler")
    result = subprocess.run(f'cmd /d /s /c ""{VCVARS}" && set"', env=clean_environment(), capture_output=True, text=True, errors="replace")
    environment = dict(line.split("=", 1) for line in result.stdout.splitlines() if "=" in line)
    if not shutil.which("cl.exe", path=environment.get("Path", environment.get("PATH", ""))):
        said = result.stderr + (result.stdout if result.returncode else "")  # after exit 0 stdout is the variables
        raise Missing(f"compiler setup failed (exit {result.returncode}): {' '.join(said.replace('*', '').split())[:400]}")
    return environment


class Builder:
    """source: the copy of Mods/AimAssist/Src, with the recorder's files in source/Recorder and the chams' in source/GlowProbe (see lab.py). include: the SDK headers that go with it, the worktree's by default.
    base and changed: another build of the same source except for this one file, to reuse what the file isn't part of."""

    def __init__(self, sdk: Path, source: Path, out: Path, environment: dict[str, str], options: Path | None = None,
                 include: Path | None = None, base: "Builder | None" = None, changed: str = ""):
        self.base, self.changed = base, changed
        self.sdk, self.source, self.out, self.environment = sdk, source, out, environment
        self.options = options or REPO / "Mods/AimAssist/CMakeLists.txt"
        self.include = include or sdk / "ZHMModSDK/Include"
        self.build = sdk / "_build/x64-Release"
        self.vcpkg = self.build / "vcpkg_installed/x64-windows-zhm"
        self.locks: dict[str, threading.Lock] = {}
        self.outcomes: dict[str, Exception | None] = {}
        self.guard = threading.Lock()

    def need(self, target: str) -> Path:
        """Builds the target the first time it is asked for. Any thread."""
        with self.guard:
            lock = self.locks.setdefault(target, threading.Lock())
        folder = self.out / target
        with lock:
            if target not in self.outcomes:
                folder.mkdir(parents=True, exist_ok=True)
                try:
                    getattr(self, "build_" + target)(folder)
                    self.outcomes[target] = None
                except (BuildError, Missing) as error:
                    self.outcomes[target] = error
        if self.outcomes[target]:
            raise self.outcomes[target]
        return folder

    def run(self, folder: Path, program: str, *arguments) -> str:
        path = self.environment.get("Path", self.environment.get("PATH", ""))
        command = [shutil.which(program, path=path), *map(str, arguments)]
        try:
            with COMPILERS:
                done = subprocess.run(command, cwd=folder, env=self.environment, capture_output=True, text=True, errors="replace", timeout=400)
        except subprocess.TimeoutExpired:
            raise BuildError(f"{program} took over 400 s")
        with open(folder / "build.log", "a", encoding="utf-8") as log:
            log.write(done.stdout + done.stderr)
        if done.returncode:
            first = re.search(r"^.*error.*$", done.stdout, re.M)
            raise BuildError((first[0] if first else f"{program} failed").strip()[-200:])
        return done.stdout

    def need_sdk_build(self):
        if not (self.vcpkg / "lib/minhook.x64.lib").exists():
            raise Missing("the SDK worktree was never built (run build-aim.bat)")

    def build_none(self, folder: Path):
        pass

    # ---- The mod ----

    def ninja_block(self) -> tuple[dict[str, str], dict[str, str]]:
        """The variables CMake uses to compile AimAssist.cpp and to link AimAssist.dll."""
        ninja = self.build / "build.ninja"
        if not ninja.exists() or not (self.build / "ZHMModSDK/ZHMModSDK.lib").exists():
            raise Missing("the SDK worktree was never built (run build-aim.bat)")
        text = ninja.read_text(encoding="utf-8")
        blocks = []
        for start in (r"build Mods\AimAssist\CMakeFiles\AimAssist.dir\Src\AimAssist.cpp.obj:", r"build Mods\AimAssist\AimAssist.dll "):
            at = text.find("\n" + start)
            if at < 0:
                raise BuildError("build.ninja has no " + start)
            blocks.append(dict(re.findall(r"^  (\w+) = (.*)$", text[at:text.index("\n\n", at)], re.M)))
        return blocks[0], blocks[1]

    def mod_options(self, kind: str, cmake: Path) -> list[str]:
        found = re.search(rf"target_{kind}_options\(AimAssist PRIVATE ([^)]*)\)", cmake.read_text(encoding="utf-8"))
        return found[1].split() if found else []

    def build_mod(self, folder: Path):
        """AimAssist.dll with the shipped build's own flags. The options in Mods/AimAssist/CMakeLists.txt are this source's."""
        compile_with, link_with = self.ninja_block()
        shipped = REPO / "Mods/AimAssist/CMakeLists.txt"
        swap = lambda flags, kind: [f for f in flags.split() if f not in self.mod_options(kind, shipped)] + self.mod_options(kind, self.options)
        files = self.changed_files(folder, sorted(self.source.glob("*.cpp")))
        self.compile_mod(folder, compile_with["DEFINES"].split(), swap(compile_with["FLAGS"], "compile"), [self.source], files)
        self.link_mod(folder, "AimAssist.dll", swap(link_with["LINK_FLAGS"], "link"), link_with["LINK_LIBRARIES"].split())

    def changed_files(self, folder: Path, files: list[Path]) -> list[Path]:
        """What has to be compiled: with a base build only the changed file, the rest is copied from there."""
        if not (self.base and self.changed.endswith(".cpp")):
            return files
        for path in self.base.need(folder.name).glob("*.obj"):
            shutil.copy2(path, folder)
        return [self.source / self.changed]

    def compile_mod(self, folder: Path, defines: list[str], flags: list[str], includes: list[Path], files: list[Path]):
        includes = [*includes, self.include, self.sdk / "External/IconFontCppHeaders"]
        outside = [self.vcpkg / "include", self.vcpkg / "include/directxtk12", self.build / "_deps/zhmtools-src/Libraries/ResourceLib/Include"]
        self.run(folder, "cl.exe", "/nologo", "/MP4", "/c", *defines, *flags, *[f"/I{p}" for p in includes],
                 *[f"/external:I{p}" for p in outside], "/external:W0", *files)

    def link_mod(self, folder: Path, name: str, flags: list[str], libraries: list[str]):
        paths = [self.build / library if "\\" in library or library.startswith("ResourceLib") else library for library in libraries]
        self.run(folder, "link.exe", "/nologo", "/dll", f"/out:{name}", *flags, *sorted(p.name for p in folder.glob("*.obj")), *paths)

    def build_recorder_mod(self, folder: Path):
        """Recorder.dll, with AimAssist's defines and libraries. Both CMakeLists give the same, apart from AimAssist's extra options."""
        compile_with, link_with = self.ninja_block()
        shipped = REPO / "Mods/AimAssist/CMakeLists.txt"
        plain = lambda flags, kind: [f for f in flags.split() if f not in self.mod_options(kind, shipped)]
        source = self.recorder_source()
        self.compile_mod(folder, [d.replace("AimAssist", "Recorder") for d in compile_with["DEFINES"].split()], plain(compile_with["FLAGS"], "compile"),
                         [source, self.source], self.changed_files(folder, [*sorted(source.glob("*.cpp")), self.source / "BoneRead.cpp"]))
        self.link_mod(folder, "Recorder.dll", plain(link_with["LINK_FLAGS"], "link"), link_with["LINK_LIBRARIES"].split())

    def build_glow_mod(self, folder: Path):
        """GlowProbe.dll, like the recorder."""
        compile_with, link_with = self.ninja_block()
        shipped = REPO / "Mods/AimAssist/CMakeLists.txt"
        plain = lambda flags, kind: [f for f in flags.split() if f not in self.mod_options(kind, shipped)]
        source = self.source / "GlowProbe"
        if not source.exists():
            raise Missing("no chams source (Mods/GlowProbe)")
        self.compile_mod(folder, [d.replace("AimAssist", "GlowProbe") for d in compile_with["DEFINES"].split()], plain(compile_with["FLAGS"], "compile"),
                         [source], sorted(source.glob("*.cpp")))
        self.link_mod(folder, "GlowProbe.dll", plain(link_with["LINK_FLAGS"], "link"), link_with["LINK_LIBRARIES"].split())

    # ---- Programs that run the DLL, over the stand-in ZHMModSDK.dll ----

    def build_stand_in(self, folder: Path, source: Path, real_imgui: bool = False):
        mod = self.need("mod")
        # The stand-in has the headers and these two files in it, so any other .cpp only changes the DLL.
        if self.base and self.changed.endswith(".cpp") and self.changed not in ("BoneRead.cpp", "SkeletonEsp.cpp"):
            for name in ("ZHMModSDK.dll", "bench.exe"):
                shutil.copy2(self.base.need(folder.name) / name, folder)
            shutil.copy2(mod / "AimAssist.dll", folder)
            return
        for name in ("AimAssist.dll", "AimAssist.pdb"):
            shutil.copy2(mod / name, folder / name)
        self.compile_stand_in(folder, source, "AimAssist.dll", real_imgui)

    def compile_stand_in(self, folder: Path, source: Path, dll: str, real_imgui: bool = False):
        """The stand-in ZHMModSDK.dll with what this DLL imports, and the program that loads it. Without the real ImGui, calling it
        ends the program."""
        imports = self.run(folder, "dumpbin.exe", "/imports:ZHMModSDK.dll", dll)
        names = [line.split()[1] for line in imports.splitlines() if IMGUI_NAMES.search(line)]
        (folder / "exports.def").write_text("EXPORTS\n" + "".join(f"{n}\n" if real_imgui else f"{n}=ImGuiStub\n" for n in names))
        imgui = ["imgui.lib", "user32.lib", "imm32.lib", "shell32.lib"] if real_imgui else []
        includes = [self.source, self.source / "Recorder", self.include, self.sdk / "External/IconFontCppHeaders", self.vcpkg / "include",
                    self.vcpkg / "include/directxtk12", self.build / "_deps/zhmtools-src/Libraries/ResourceLib/Include"]
        self.run(folder, "cl.exe", "/nologo", "/LD", "/std:c++latest", "/O2", "/Zi", "/EHsc", "/MT", "/Zc:__cplusplus", "/utf-8", "/w",
                 "/DLOADER_EXPORTS", "/DNDEBUG", "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN", "/DSPDLOG_FMT_EXTERNAL", "/DUSING_WINDOWS_GAMING_INPUT",
                 *(["/DIMGUI_EXPORTS"] if real_imgui else []), *[f"/I{p}" for p in includes], source, self.source / "BoneRead.cpp", self.source / "SkeletonEsp.cpp",
                 "/Fe:ZHMModSDK.dll", "/link", "/DEF:exports.def", f"/LIBPATH:{self.vcpkg / 'lib'}", "fmt.lib", "dxguid.lib", "dbghelp.lib", *imgui)
        self.run(folder, "cl.exe", "/nologo", "/O2", "/MT", TOOLS / "perf/host.cpp", "/Fe:bench.exe")

    def build_bench(self, folder: Path):
        self.build_stand_in(folder, TOOLS / "perf/stand_in_sdk.cpp")

    def build_scenarios(self, folder: Path):
        self.build_stand_in(folder, TOOLS / "lab/scenarios.cpp")

    def build_mod_menu(self, folder: Path):
        self.build_stand_in(folder, TOOLS / "lab/mod_menu.cpp", real_imgui=True)

    def build_replay(self, folder: Path):
        source = self.recorder_source()
        self.build_stand_in(folder, TOOLS / "lab/replay.cpp")
        if self.base:
            shutil.copy2(self.base.need(folder.name) / "made_up.hmrec", folder)
            return
        self.run(folder, "cl.exe", *TEST_FLAGS, "/std:c++latest", f"/I{source}", f"/I{self.source}", f"/I{TOOLS / 'headbone/include'}",
                 TOOLS / "lab/made_up_clip.cpp", self.source / "BoneRead.cpp",
                 *[source / f"Record{part}.cpp" for part in ("Format", "Header", "Writer")], "/Fe:made_up_clip.exe")
        self.run(folder, str(folder / "made_up_clip.exe"), "made_up.hmrec")

    def build_recorder_scene(self, folder: Path):
        shutil.copy2(self.recorder_source() / "recording.py", folder)
        shutil.copy2(self.need("recorder_mod") / "Recorder.dll", folder)
        if self.base and self.changed.startswith("Recorder/"):  # none of the recorder's files is in the stand-in
            for name in ("ZHMModSDK.dll", "bench.exe"):
                shutil.copy2(self.base.need(folder.name) / name, folder)
            return
        self.compile_stand_in(folder, TOOLS / "recorder/scene.cpp", "Recorder.dll")

    def build_glow_host(self, folder: Path):
        self.run(folder, "cl.exe", "/nologo", "/O2", "/MT", TOOLS / "glow/host.cpp", "/Fe:glow.exe")

    def build_glow(self, folder: Path, dll: Path | None = None):
        shutil.copy2(self.need("glow_host") / "glow.exe", folder)
        shutil.copy2(dll or self.need("glow_mod") / "GlowProbe.dll", folder)
        self.compile_stand_in(folder, TOOLS / "glow/scene.cpp", "GlowProbe.dll")

    # ---- Programs that compile parts of the mod into themselves ----

    def build_test(self, folder: Path, standard: str, sources: list, includes: list, libraries: list = []):
        self.run(folder, "cl.exe", *TEST_FLAGS, f"/std:{standard}", *[f"/I{p}" for p in includes], *sources, "/Fe:test.exe",
                 "/link", f"/LIBPATH:{self.vcpkg / 'lib'}", *libraries)

    def build_headbone(self, folder: Path):
        here = TOOLS / "headbone"
        self.build_test(folder, "c++20", [here / "bone_read_test.cpp", self.source / "BoneRead.cpp", self.source / "SkeletonEsp.cpp"],
                        [here / "include", self.source])

    def build_spin(self, folder: Path, name: str, libraries: list):
        here = TOOLS / "spin"
        self.need_sdk_build()
        self.build_test(folder, "c++latest", [here / f"{name}_test.cpp"], [self.source, here / "include", self.vcpkg / "include"], libraries)

    def build_spin_pose(self, folder: Path):
        self.build_spin(folder, "spin_pose", [])

    def build_spin_hook(self, folder: Path):
        self.build_spin(folder, "spin_hook", ["minhook.x64.lib"])

    def build_spin_create(self, folder: Path):
        self.build_spin(folder, "spin_create", ["minhook.x64.lib"])

    def build_recoil(self, folder: Path):
        here = TOOLS / "recoil"
        self.need_sdk_build()
        self.build_test(folder, "c++latest", [here / "recoil_test.cpp"], [self.source, here / "include", self.vcpkg / "include"], ["minhook.x64.lib"])

    def build_tracers(self, folder: Path):
        self.build_test(folder, "c++20", [TOOLS / "tracers/tracer_test.cpp"], [self.source])

    def recorder_source(self) -> Path:
        folder = self.source / "Recorder"
        if not folder.exists():
            raise Missing("no recorder source (Mods/Recorder, see --recorder)")
        return folder

    def build_recorder(self, folder: Path):
        source = self.recorder_source()
        shutil.copy2(source / "recording.py", folder)
        self.build_test(folder, "c++latest", [TOOLS / "recorder/writer_test.cpp",
                        *[source / f"Record{part}.cpp" for part in ("Format", "Header", "Writer")]], [source])

    def build_menu(self, folder: Path):
        self.need_sdk_build()
        here, renderers = TOOLS / "menu-preview", self.sdk / "ZHMModSDK/Src/Rendering/Renderers"
        self.run(folder, "cl.exe", "/nologo", "/c", "/MP4", "/O2", "/MT", f"/I{renderers}", *[renderers / f"Fonts/{f}.gen.cpp" for f in FONTS])
        self.run(folder, "cl.exe", "/nologo", "/std:c++latest", "/O2", "/EHsc", "/MT", "/W4", "/utf-8", "/MP4", "/DNDEBUG", "/DUNICODE", "/D_UNICODE",
                 "/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN", "/DIMGUI_EXPORTS", f"/I{self.source}", f"/I{renderers}",
                 f"/I{self.sdk / 'External/IconFontCppHeaders'}", f"/external:I{self.vcpkg / 'include'}", "/external:W0",
                 here / "preview.cpp", here / "menu_test.cpp", here / "gpu.cpp", self.source / "Menu.cpp", self.source / "MenuWidgets.cpp",
                 self.source / "MenuFigure.cpp",
                 *[f"{f}.gen.obj" for f in FONTS], "/Fe:menu_preview.exe", "/link", f"/LIBPATH:{self.vcpkg / 'lib'}",
                 "imgui.lib", "d3d12.lib", "dxgi.lib", "d3dcompiler.lib", "ole32.lib", "windowscodecs.lib", "user32.lib", "gdi32.lib",
                 "dwmapi.lib", "imm32.lib", "shell32.lib")
