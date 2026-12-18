@echo off
REM Builds and runs the off-game test of Mods/AimAssist/Src/BoneRead.cpp and SkeletonEsp.cpp. Pass the SDK worktree as the first argument.
REM Example: build_test.bat C:\Users\superCookie\projects\hitman-aim\ZHMModSDK-headbone
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /std:c++20 /O2 /EHsc /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I include /I %1\Mods\AimAssist\Src bone_read_test.cpp %1\Mods\AimAssist\Src\BoneRead.cpp %1\Mods\AimAssist\Src\SkeletonEsp.cpp /Fe:bone_read_test.exe || exit /b 1
.\bone_read_test.exe
