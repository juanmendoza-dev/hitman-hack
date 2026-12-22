@echo off
REM Builds and runs the empty UI submit benchmark in %TEMP%.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
cl /nologo /std:c++20 /EHsc /O2 "%~dp0empty_submit.cpp" /Fo"%TEMP%\empty_submit.obj" /Fe"%TEMP%\empty_submit.exe" /link d3d12.lib dxgi.lib || exit /b 1
"%TEMP%\empty_submit.exe"
