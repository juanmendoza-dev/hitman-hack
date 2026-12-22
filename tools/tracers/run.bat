@echo off
REM Builds and runs the tracer maths test in %TEMP%. Uses the header from the code worktree.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 /W4 /I "%USERPROFILE%\projects\hitman-aim\ZHMModSDK-headbone\Mods\AimAssist\Src" "%~dp0tracer_test.cpp" /Fo"%TEMP%\tracer_test.obj" /Fe"%TEMP%\tracer_test.exe" || exit /b 1
"%TEMP%\tracer_test.exe"
