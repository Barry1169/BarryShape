@echo off
setlocal EnableDelayedExpansion
rem BarryShape standalone: configure (if needed), build Release, stage the
rem .ofx.bundle and install it into the OFX Plugins folder. Every path is
rem derived from this script's own folder. This standalone script builds and
rem installs BarryShape only; the workspace root script handles all plugins.
rem Optional env vars:
rem   OFX_SDK_DIR       path to the OpenFX SDK (default: D:\DavinciWorkspace\openfx)
rem                     override with the OFX_SDK_DIR environment variable
rem   OFX_PLUGIN_DIR    install parent folder (default: %CommonProgramFiles%\OFX\Plugins)
rem   BARRY_CMAKE_GENERATOR  CMake generator (default: Visual Studio 18 2026)

set "PROJ=%~dp0"
rem Remove trailing backslash: a quoted path ending in \ escapes
rem the closing quote, breaking cmake -S "%PROJ%".
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"
set "BUNDLE_ROOT=%PROJ%\build\bundle"
set "BUNDLE_SRC=%BUNDLE_ROOT%\BarryShape.ofx.bundle"

if not defined OFX_PLUGIN_DIR set "OFX_PLUGIN_DIR=%CommonProgramFiles%\OFX\Plugins"

if not defined OFX_SDK_DIR set "OFX_SDK_DIR=D:\DavinciWorkspace\openfx"
set "SDK_ARG=-DOFX_SDK_DIR=%OFX_SDK_DIR%"
if not defined BARRY_CMAKE_GENERATOR set "BARRY_CMAKE_GENERATOR=Visual Studio 18 2026"
set "ARCH_ARG="
if "%BARRY_CMAKE_GENERATOR:~0,13%"=="Visual Studio" set "ARCH_ARG=-A x64"
set "REQUIRE_CMAKE_ARG="
if "%BARRY_CMAKE_GENERATOR%"=="Visual Studio 18 2026" set "REQUIRE_CMAKE_ARG=-DBARRY_REQUIRE_CMAKE_4_2=ON"

echo [1/5] Configuring...
rem Always configure (it is fast): with a cached build folder, configure
rem would otherwise re-run inside `cmake --build`, and with the VS
rem generator that failure does not always reach this script's
rem errorlevel - the build then looks successful and a stale bundle
rem gets installed. Configuring here makes failures stop the script.
if exist "%PROJ%\build\CMakeCache.txt" (
    findstr /c:"CMAKE_GENERATOR:INTERNAL=%BARRY_CMAKE_GENERATOR%" "%PROJ%\build\CMakeCache.txt" >nul
    if errorlevel 1 (
        echo ERROR: the cached build uses a different generator. Delete "%PROJ%\build" and rerun.
        goto fail
    )
)
if not exist "%PROJ%\build\CMakeCache.txt" (
    cmake -S "%PROJ%" -B "%PROJ%\build" -G "%BARRY_CMAKE_GENERATOR%" %ARCH_ARG% "%SDK_ARG%" -DBARRYSHAPE_BUILD_TESTS=ON %REQUIRE_CMAKE_ARG%
) else (
    cmake -S "%PROJ%" -B "%PROJ%\build" "%SDK_ARG%" -DBARRYSHAPE_BUILD_TESTS=ON %REQUIRE_CMAKE_ARG%
)
if errorlevel 1 goto fail

echo [2/5] Building Release and running standalone tests...
rem Remove the staged bundle binary first: after a successful build
rem it must be restaged by this build (CMake POST_BUILD or step 3
rem below), never silently reused from an older build.
if exist "%BUNDLE_SRC%\Contents\Win64\BarryShape.ofx" del "%BUNDLE_SRC%\Contents\Win64\BarryShape.ofx"
cmake --build "%PROJ%\build" --config Release
if errorlevel 1 goto fail
ctest --test-dir "%PROJ%\build" -C Release --output-on-failure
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
if not exist "%BUNDLE_SRC%\Contents\Info.plist" (
    echo ERROR: Info.plist missing from "%BUNDLE_SRC%".
    goto fail
)

echo [4/5] Installing into "%OFX_PLUGIN_DIR%"...
if not exist "%OFX_PLUGIN_DIR%" mkdir "%OFX_PLUGIN_DIR%"
if errorlevel 1 goto fail
rem This standalone script installs BarryShape only, never another plugin.
echo     BarryShape.ofx.bundle
xcopy /E /I /Y "%BUNDLE_SRC%" "%OFX_PLUGIN_DIR%\BarryShape.ofx.bundle" >nul
if errorlevel 1 goto fail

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
