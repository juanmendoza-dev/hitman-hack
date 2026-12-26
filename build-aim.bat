@echo off
REM Builds ZHMModSDK with the mods from this repo, using VS's bundled cmake/ninja. Output: <SDK>\_build\x64-Release.
REM Does NOT install into the game folder. Argument: the SDK clone, set up as in sdk\README.md.
REM The SDK's Rust helper only builds on nightly.
set "RUSTUP_TOOLCHAIN=nightly"
set "REPO=%~dp0."
set "SDK=%~1"
if "%SDK%"=="" set "SDK=%USERPROFILE%\projects\hitman-aim\ZHMModSDK"
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
set "PATH=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cd /d "%SDK%" || exit /b 1
cmake --preset x64-Release "-DHITMAN_HACK_DIR:PATH=%REPO%" "-DVCPKG_INSTALL_OPTIONS=--clean-buildtrees-after-build;--clean-packages-after-build" || exit /b 1
cmake --build _build\x64-Release || exit /b 1
echo BUILD OK
