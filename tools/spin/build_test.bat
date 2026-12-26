@echo off
REM Builds and runs the off-game spin tests against the game's own skinning code: the maths (SpinPose.h), then the
REM hooks and detours (Spin.cpp, with the SDK stand-ins in include\), then hook creation with the nearby memory full.
REM Arguments: the SDK worktree (built once, for MinHook), then a copy of HITMAN3.exe 3.300.1.0. The exe is only read.
REM Example: build_test.bat C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
set "FLAGS=/nologo /std:c++latest /O2 /EHsc /MT /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "%~dp0..\..\Mods\AimAssist\Src""
set VCPKG=%1\_build\x64-Release\vcpkg_installed\x64-windows-zhm
cl %FLAGS% spin_pose_test.cpp /Fe:spin_pose_test.exe || exit /b 1
cl %FLAGS% /I include /I %VCPKG%\include spin_hook_test.cpp /Fe:spin_hook_test.exe /link /LIBPATH:%VCPKG%\lib minhook.x64.lib || exit /b 1
cl %FLAGS% /I include /I %VCPKG%\include spin_create_test.cpp /Fe:spin_create_test.exe /link /LIBPATH:%VCPKG%\lib minhook.x64.lib || exit /b 1
.\spin_pose_test.exe %2 || exit /b 1
echo.
.\spin_hook_test.exe %2 || exit /b 1
for %%s in (late early early-fails inner-fails reload bad-pattern wrong-build) do .\spin_create_test.exe %2 %%s || exit /b 1
