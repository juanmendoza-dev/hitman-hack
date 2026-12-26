@echo off
REM Builds and runs the off-game recoil test in %TEMP%: the maths, the three weapon hooks and the kick write, on a copy
REM of the game's own code. Arguments as tools\spin\build_test.bat: the SDK worktree, then a copy of HITMAN3.exe.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
set VCPKG=%1\_build\x64-Release\vcpkg_installed\x64-windows-zhm
cl /nologo /std:c++latest /O2 /EHsc /MT /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "%~dp0..\..\Mods\AimAssist\Src" /I include /I %VCPKG%\include recoil_test.cpp /Fo"%TEMP%\recoil_test.obj" /Fe"%TEMP%\recoil_test.exe" /link /LIBPATH:%VCPKG%\lib minhook.x64.lib || exit /b 1
"%TEMP%\recoil_test.exe" %2
