@echo off
setlocal EnableDelayedExpansion
rem BarryShape standalone: configure (if needed), build Release, stage the
rem .ofx.bundle and install it into the OFX Plugins folder. Every path is
rem derived from this script's own folder, so it works both standalone
rem (Plugins\BarryShape\build-install.bat) and as copied to the workspace
rem root (build-install.bat, which builds all enabled plugins).
rem Optional env vars:
rem   OFX_SDK_DIR       path to the OpenFX SDK (default: D:\DavinciWorkspace\openfx)
rem                     override with the OFX_SDK_DIR environment variable
rem   OFX_PLUGIN_DIR    install parent folder (default: %CommonProgramFiles%\OFX\Plugins)

set "PROJ=%~dp0"
rem Remove trailing backslash: a quoted path ending in \ escapes
rem the closing quote, breaking cmake -S "%PROJ%".
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"
set "BUNDLE_ROOT=%PROJ%\build\bundle"
set "BUNDLE_SRC=%BUNDLE_ROOT%\BarryShape.ofx.bundle"

if not defined OFX_PLUGIN_DIR set "OFX_PLUGIN_DIR=%CommonProgramFiles%\OFX\Plugins"

if not defined OFX_SDK_DIR set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
set "SDK_ARG=-DOFX_SDK_DIR=%OFX_SDK_DIR%"

echo [1/5] Configuring...
rem Always configure (it is fast): with a cached build folder, configure
rem would otherwise re-run inside `cmake --build`, and with the VS
rem generator that failure does not always reach this script's
rem errorlevel - the build then looks successful and a stale bundle
rem gets installed. Configuring here makes failures stop the script.
if not exist "%PROJ%\build\CMakeCache.txt" (
    cmake -S "%PROJ%" -B "%PROJ%\build" -A x64 "%SDK_ARG%"
) else (
    cmake -S "%PROJ%" -B "%PROJ%\build" "%SDK_ARG%"
)
if errorlevel 1 goto fail

echo [2/5] Building Release...
rem Remove the staged bundle binary first: after a successful build
rem it must be restaged by this build (CMake POST_BUILD or step 3
rem below), never silently reused from an older build.
if exist "%BUNDLE_SRC%\Contents\Win64\BarryShape.ofx" del "%BUNDLE_SRC%\Contents\Win64\BarryShape.ofx"
cmake --build "%PROJ%\build" --config Release
if errorlevel 1 goto fail

echo [3/5] Staging into the bundle...
rem CMake's POST_BUILD step normally stages this already; build it here too
rem in case an older build folder produced only the bare .ofx.
if not exist "%BUNDLE_SRC%\Contents\Win64\BarryShape.ofx" (
    set "OFX_BIN="
    if exist "%PROJ%\build\Release\BarryShape.ofx" set "OFX_BIN=%PROJ%\build\Release\BarryShape.ofx"
    if not defined OFX_BIN if exist "%PROJ%\build\BarryShape.ofx" set "OFX_BIN=%PROJ%\build\BarryShape.ofx"
    if not defined OFX_BIN if exist "%PROJ%\build\Plugins\BarryShape\Release\BarryShape.ofx" set "OFX_BIN=%PROJ%\build\Plugins\BarryShape\Release\BarryShape.ofx"
    if not defined OFX_BIN if exist "%PROJ%\build\Plugins\BarryShape\BarryShape.ofx" set "OFX_BIN=%PROJ%\build\Plugins\BarryShape\BarryShape.ofx"
    if not defined OFX_BIN (
        echo ERROR: BarryShape.ofx not found under "%PROJ%\build".
        goto fail
    )
    mkdir "%BUNDLE_SRC%\Contents\Win64" 2>nul
    copy /Y "!OFX_BIN!" "%BUNDLE_SRC%\Contents\Win64\BarryShape.ofx" >nul
    if errorlevel 1 goto fail
    if not exist "%BUNDLE_SRC%\Contents\Info.plist" (
        echo ERROR: Info.plist missing from the bundle. Re-run CMake configure.
        goto fail
    )
)

echo [4/5] Installing into "%OFX_PLUGIN_DIR%"...
if not exist "%OFX_PLUGIN_DIR%" mkdir "%OFX_PLUGIN_DIR%"
if errorlevel 1 goto fail
rem Install every staged bundle (standalone build: just BarryShape;
rem workspace build: every enabled plugin).
set "INSTALLED="
for /d %%D in ("%BUNDLE_ROOT%\*.ofx.bundle") do (
    echo     %%~nxD
    xcopy /E /I /Y "%%D" "%OFX_PLUGIN_DIR%\%%~nxD" >nul
    if errorlevel 1 goto fail
    set "INSTALLED=1"
)
if not defined INSTALLED (
    echo ERROR: no .ofx.bundle found under "%BUNDLE_ROOT%".
    goto fail
)

echo [5/5] Clearing the old debug log...
if exist "%TEMP%\BarryShape.log" del "%TEMP%\BarryShape.log"

echo.
echo DONE: built, staged and installed to "%OFX_PLUGIN_DIR%".
echo Restart DaVinci Resolve - it only scans OFX plugins at startup -
echo then find BarryShape under Effects ^> OFX ^> BarryOFXPlugin.
exit /b 0

:fail
echo.
echo FAILED. Read the message above. Later steps were not run.
exit /b 1
