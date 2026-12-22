@echo off
REM Times the spin hooks, and runs the spin hook tests built with the flags the mod ships with. Output goes to a folder.
REM Arguments: the SDK worktree, the mod's Src folder, the HITMAN3.exe copy, the output folder, then "old" for the flags before the performance pass.
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
if not exist "%~4" mkdir "%~4"
cd /d "%~4"
set VCPKG=%~1\_build\x64-Release\vcpkg_installed\x64-windows-zhm
set SPIN=%~dp0..\spin
set OPT=/O2 /Ob2 /GL
set LNK=/LTCG /INCREMENTAL:NO /OPT:REF /OPT:ICF
if "%~5"=="old" set OPT=/O2 /Ob1
if "%~5"=="old" set LNK=/INCREMENTAL:NO
set FLAGS=/nologo /std:c++latest %OPT% /EHsc /MT /DNDEBUG /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I "%~2" /I "%SPIN%\include" /I "%VCPKG%\include"
cl %FLAGS% "%~dp0spin_bench.cpp" /Fe:spin_bench.exe /link %LNK% /LIBPATH:"%VCPKG%\lib" minhook.x64.lib || exit /b 1
.\spin_bench.exe "%~3" || exit /b 1
if "%~5"=="old" exit /b 0
cl %FLAGS% "%SPIN%\spin_hook_test.cpp" /Fe:spin_hook_test.exe /link %LNK% /LIBPATH:"%VCPKG%\lib" minhook.x64.lib || exit /b 1
cl %FLAGS% "%SPIN%\spin_create_test.cpp" /Fe:spin_create_test.exe /link %LNK% /LIBPATH:"%VCPKG%\lib" minhook.x64.lib || exit /b 1
.\spin_hook_test.exe "%~3" || exit /b 1
for %%s in (late early early-fails inner-fails reload bad-pattern wrong-build) do .\spin_create_test.exe "%~3" %%s || exit /b 1
