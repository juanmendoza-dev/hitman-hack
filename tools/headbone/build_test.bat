@echo off
REM Builds and runs the off-game test of Mods/AimAssist/Src/BoneRead.cpp and SkeletonEsp.cpp. No arguments.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
cl /nologo /std:c++20 /O2 /EHsc /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I include /I "%~dp0..\..\Mods\AimAssist\Src" bone_read_test.cpp "%~dp0..\..\Mods\AimAssist\Src\BoneRead.cpp" "%~dp0..\..\Mods\AimAssist\Src\SkeletonEsp.cpp" /Fe:bone_read_test.exe || exit /b 1
.\bone_read_test.exe
