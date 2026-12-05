@echo off
rem SPDX-License-Identifier: GPL-3.0-only
rem Build script for Windows (MSVC).
rem Usage: build.bat [release ^| debug ^| test ^| preview ^| cover ^| clean]
rem   release  core tests, icon, resources, optimised program (default)
rem   debug    the same with debug information and no optimisation
rem   test     core tests only
rem   preview  build and start the overlay preview tool
rem   cover    draw docs\images\cover.png (README banner) with tools\mkcover.c
rem   clean    delete build\windows
rem Requires Visual Studio 2019+ or the free "Build Tools for Visual Studio"
rem with the "Desktop development with C++" workload. No other dependencies.

setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"

rem Executable name, without extension (keep in step with APP_EXE_W in src\version.h).
set "APP_EXE=Dosteer"

set "MODE=%~1"
if "%MODE%"=="" set "MODE=release"
set "KNOWN="
for %%m in (release debug test preview cover clean) do if /i "%MODE%"=="%%m" set "KNOWN=1"
if not defined KNOWN (
    echo Usage: build.bat [release ^| debug ^| test ^| preview ^| cover ^| clean]
    exit /b 1
)

if /i "%MODE%"=="clean" (
    if exist build\windows rmdir /s /q build\windows
    echo Cleaned.
    exit /b 0
)

rem --- Locate the compiler -------------------------------------------------
where cl >nul 2>nul
if not errorlevel 1 goto have_cl

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto no_vs
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul
if errorlevel 1 goto no_vs
where cl >nul 2>nul
if errorlevel 1 goto no_vs

:have_cl
set "OUT=build\windows"
for %%d in (obj\test obj\app obj\tools obj\preview) do if not exist "%OUT%\%%d" mkdir "%OUT%\%%d"

rem Every portable core source file.
set "CORE="
for %%f in (src\core\*.c) do set "CORE=!CORE! %%f"
if not defined CORE ( echo error: no files in src\core. & exit /b 1 )

set "WARN=/W4 /wd4100 /wd4996"
set "COMMON=/nologo /std:c11 /utf-8 %WARN% /Isrc /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /D_WIN32_WINNT=0x0A00"
set "LIBS=user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib dwmapi.lib xinput.lib comctl32.lib gdiplus.lib wtsapi32.lib shlwapi.lib"

if /i "%MODE%"=="debug" (
    set "OPT=/Od /Zi /MTd /D_DEBUG"
    set "LOPT=/DEBUG"
) else (
    set "OPT=/O2 /MT /GS /guard:cf /DNDEBUG"
    set "LOPT=/OPT:REF /OPT:ICF /GUARD:CF"
)

rem --- Overlay preview (separate path) -------------------------------------
if /i "%MODE%"=="preview" (
    set "UI="
    for %%f in (src\platform\win32\ui_*.c) do set "UI=!UI! %%f"
    echo Building overlay_preview.exe...
    cl %COMMON% %OPT% tools\overlay_preview.c !UI! %CORE% /Fo:%OUT%\obj\preview\ /Fd:%OUT%\obj\preview\ /Fe:%OUT%\overlay_preview.exe /link %LOPT% /SUBSYSTEM:CONSOLE %LIBS% >%OUT%\preview_build.log
    if errorlevel 1 ( type %OUT%\preview_build.log & echo Preview build failed. & exit /b 1 )
    start "" "%OUT%\overlay_preview.exe"
    exit /b 0
)

rem --- Cover image (separate path) ----------------------------------------
if /i "%MODE%"=="cover" (
    set "UI="
    for %%f in (src\platform\win32\ui_*.c) do set "UI=!UI! %%f"
    echo Building mkcover.exe...
    cl %COMMON% %OPT% tools\mkcover.c !UI! %CORE% /Fo:%OUT%\obj\preview\ /Fd:%OUT%\obj\preview\ /Fe:%OUT%\mkcover.exe /link %LOPT% /SUBSYSTEM:CONSOLE %LIBS% >%OUT%\mkcover_build.log
    if errorlevel 1 ( type %OUT%\mkcover_build.log & echo Cover tool build failed. & exit /b 1 )
    if not exist docs\images mkdir docs\images
    %OUT%\mkcover.exe docs\images\cover.png
    if errorlevel 1 ( echo Cover generation failed. & exit /b 1 )
    echo Done: docs\images\cover.png
    exit /b 0
)

rem --- [1/4] Core tests -----------------------------------------------------
echo [1/4] Building and running core tests...
cl %COMMON% %OPT% tests\test_core.c %CORE% /Fo:%OUT%\obj\test\ /Fd:%OUT%\obj\test\ /Fe:%OUT%\test_core.exe /link %LOPT% >%OUT%\test_build.log
if errorlevel 1 ( type %OUT%\test_build.log & echo Test build failed. & exit /b 1 )
%OUT%\test_core.exe
if errorlevel 1 ( echo Tests failed. & exit /b 1 )
if /i "%MODE%"=="test" exit /b 0

rem --- [2/4] Icon -----------------------------------------------------------
echo [2/4] Generating icon...
cl /nologo /O2 /W4 /utf-8 tools\mkicon.c /Fo:%OUT%\obj\tools\ /Fe:%OUT%\mkicon.exe >%OUT%\mkicon_build.log
if errorlevel 1 ( type %OUT%\mkicon_build.log & echo Icon tool build failed. & exit /b 1 )
%OUT%\mkicon.exe %OUT%\app.ico
if errorlevel 1 ( echo Icon generation failed. & exit /b 1 )

rem --- [3/4] Resources ------------------------------------------------------
echo [3/4] Compiling resources...
rc /nologo /i %OUT% /i src /i src\platform\win32 /fo %OUT%\app.res src\platform\win32\app.rc
if errorlevel 1 ( echo Resource compilation failed. & exit /b 1 )

rem --- [4/4] Program --------------------------------------------------------
echo [4/4] Building %APP_EXE%.exe...
set "APP="
for %%f in (src\platform\win32\*.c) do set "APP=!APP! %%f"
cl %COMMON% %OPT% %APP% %CORE% %OUT%\app.res /Fo:%OUT%\obj\app\ /Fd:%OUT%\obj\app\ /Fe:%OUT%\%APP_EXE%.exe /link %LOPT% /SUBSYSTEM:WINDOWS /MANIFEST:NO %LIBS%
if errorlevel 1 ( echo Build failed. & exit /b 1 )

echo.
echo Done: %OUT%\%APP_EXE%.exe
exit /b 0

:no_vs
echo error: MSVC was not found.
echo Install "Build Tools for Visual Studio" with the C++ workload, or run this
echo script from a "x64 Native Tools Command Prompt for VS".
exit /b 1
