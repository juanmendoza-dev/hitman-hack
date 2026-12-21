@echo off
REM Builds and runs the off-game test of Mods/AimAssist/Src/SpinPose.h against the game's own skinning code.
REM Arguments: the SDK worktree, then a copy of HITMAN3.exe 3.300.1.0. The exe is only read.
REM Example: build_test.bat C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone C:\Users\superCookie\projects\hitman-aim\re-work\HITMAN3.exe
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /std:c++20 /O2 /EHsc /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I %1\Mods\AimAssist\Src spin_pose_test.cpp /Fe:spin_pose_test.exe || exit /b 1
.\spin_pose_test.exe %2
