@echo off
REM Builds the off-game benchmark into a folder. It runs a real AimAssist.dll, so build that first.
REM Arguments: the SDK worktree, the mod's Src folder the DLL was built from (its AimAssist.h must match), the AimAssist.dll, the output folder.
REM Run: <output>\bench.exe <AimAssist.dll> [npcs] [frames] [timing or faults]
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set HERE=%~dp0
set VCPKG=%~1\_build\x64-Release\vcpkg_installed\x64-windows-zhm
if not exist "%~4" mkdir "%~4"
cd /d "%~4"
(echo EXPORTS& for /f "tokens=2" %%s in ('dumpbin /imports:ZHMModSDK.dll "%~3" ^| findstr /r "@ImGui@@ @ImFont@@ @ImDrawList@@ @ImGuiStyle@@ @ImGuiIO@@"') do @echo %%s=ImGuiStub) > exports.def
cl /nologo /LD /std:c++latest /O2 /Zi /EHsc /MT /Zc:__cplusplus /utf-8 /w /DLOADER_EXPORTS /DNDEBUG /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DSPDLOG_FMT_EXTERNAL /DUSING_WINDOWS_GAMING_INPUT /I "%~2" /I "%~2\..\..\Recorder\Src" /I "%~1\ZHMModSDK\Include" /I "%~1\External\IconFontCppHeaders" /I "%VCPKG%\include" /I "%VCPKG%\include\directxtk12" /I "%~1\_build\x64-Release\_deps\zhmtools-src\Libraries\ResourceLib\Include" "%HERE%stand_in_sdk.cpp" "%~2\BoneRead.cpp" "%~2\SkeletonEsp.cpp" /Fe:ZHMModSDK.dll /link /DEF:exports.def /LIBPATH:"%VCPKG%\lib" fmt.lib dxguid.lib dbghelp.lib || exit /b 1
cl /nologo /O2 /MT "%HERE%host.cpp" /Fe:bench.exe || exit /b 1
