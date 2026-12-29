@echo off
REM Builds the menu preview from the mod's own menu files into out\. Close a running preview first.
REM Argument: the SDK worktree, built at least once (its ImGui library is used).
REM Run: out\menu_preview.exe, see the top of preview.cpp for --shots and --test.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist out mkdir out
set SDK=%~1
set VCPKG=%SDK%\_build\x64-Release\vcpkg_installed\x64-windows-zhm
set RENDERERS=%SDK%\ZHMModSDK\Src\Rendering\Renderers
for %%f in (RobotoRegular RobotoMedium RobotoBold RobotoBlack MaterialIconsRegular) do (
    if not exist out\%%f.gen.obj cl /nologo /c /O2 /MT /I "%RENDERERS%" "%RENDERERS%\Fonts\%%f.gen.cpp" /Fo"out\%%f.gen.obj" || exit /b 1
)
cl /nologo /std:c++latest /O2 /Zi /EHsc /MT /W4 /utf-8 /MP /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DIMGUI_EXPORTS ^
    /I "%~dp0..\..\Mods\AimAssist\Src" /I "%RENDERERS%" /I "%SDK%\External\IconFontCppHeaders" /external:I "%VCPKG%\include" /external:W0 ^
    preview.cpp menu_test.cpp gpu.cpp "%~dp0..\..\Mods\AimAssist\Src\Menu.cpp" "%~dp0..\..\Mods\AimAssist\Src\MenuWidgets.cpp" "%~dp0..\..\Mods\AimAssist\Src\MenuFigure.cpp" out\*.gen.obj ^
    /Fo"out\\" /Fd"out\menu_preview.pdb" /Fe"out\menu_preview.exe" /link /LIBPATH:"%VCPKG%\lib" ^
    imgui.lib d3d12.lib dxgi.lib d3dcompiler.lib ole32.lib windowscodecs.lib user32.lib gdi32.lib dwmapi.lib imm32.lib shell32.lib || exit /b 1
echo BUILD OK
