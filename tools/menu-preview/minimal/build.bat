@echo off
REM Builds the preview of the minimal menu design into out\. Close a running menu_min.exe first.
REM Argument: the SDK worktree, built at least once (its ImGui library is used).
REM Run: out\menu_min.exe, see the top of min_preview.cpp for --shots and --test.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
set SDK=%~1
set VCPKG=%SDK%\_build\x64-Release\vcpkg_installed\x64-windows-zhm
set RENDERERS=%SDK%\ZHMModSDK\Src\Rendering\Renderers
if not exist out\MaterialIconsRegular.gen.obj cl /nologo /c /O2 /MT /MP /I "%RENDERERS%" ^
    "%RENDERERS%\Fonts\RobotoRegular.gen.cpp" "%RENDERERS%\Fonts\RobotoMedium.gen.cpp" "%RENDERERS%\Fonts\RobotoBold.gen.cpp" ^
    "%RENDERERS%\Fonts\RobotoBlack.gen.cpp" "%RENDERERS%\Fonts\MaterialIconsRegular.gen.cpp" /Fo"out\\" || exit /b 1
cl /nologo /std:c++latest /O2 /Zi /EHsc /MT /W4 /utf-8 /MP /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DIMGUI_EXPORTS ^
    /I "%~dp0..\..\..\Mods\AimAssist\Src" /I "%~dp0.." /I "%RENDERERS%" /I "%SDK%\External\IconFontCppHeaders" /external:I "%VCPKG%\include" /external:W0 ^
    min_preview.cpp min_test.cpp MenuMin.cpp MenuMinWidgets.cpp MenuMinShapes.cpp ..\gpu.cpp out\*.gen.obj ^
    /Fo"out\\" /Fd"out\menu_min.pdb" /Fe"out\menu_min.exe" /link /LIBPATH:"%VCPKG%\lib" ^
    imgui.lib d3d12.lib dxgi.lib d3dcompiler.lib ole32.lib windowscodecs.lib user32.lib gdi32.lib dwmapi.lib imm32.lib shell32.lib || exit /b 1
echo BUILD OK
