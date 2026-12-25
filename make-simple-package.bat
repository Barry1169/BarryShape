@echo off
setlocal EnableDelayedExpansion
rem Creates Distribution\BarryShape\ - ONE self-contained folder with
rem just the BarryShape plugin (no workspace, no other plugins), ready
rem to zip and share. A user only has to paste the OpenFX SDK into
rem BarryShape\SDK\ and double-click build-install.bat.
rem
rem Usage:  make-simple-package.bat
rem Output: Distribution\BarryShape\   (zip that folder to publish it)

set "PROJ=%~dp0"
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"
set "SRC=%PROJ%\Plugins\BarryShape"
set "DST=%PROJ%\Distribution\BarryShape"

if not exist "%SRC%\CMakeLists.txt" (
    echo ERROR: %SRC% not found. Run this from the DaVinciPlugins root.
    goto fail
)

echo Staging single-folder BarryShape package to Distribution\BarryShape ...
if exist "%DST%" rmdir /S /Q "%DST%"
rem /XD build SDK : never copy build output or a pasted SDK (folders)
rem /XF *.log     : never copy debug logs
robocopy "%SRC%" "%DST%" /E /XD build SDK /XF *.log >nul
if errorlevel 8 goto fail
mkdir "%DST%\SDK" 2>nul
copy /Y "%SRC%\SDK\.gitkeep" "%DST%\SDK\.gitkeep" >nul
copy /Y "%SRC%\SDK\README.md" "%DST%\SDK\README.md" >nul

echo.
echo DONE: %DST%
echo Zip that ONE folder and share it. User steps:
echo   1. Unzip anywhere
echo   2. Paste the OpenFX SDK into BarryShape\SDK\  (SDK\include\ofxImageEffect.h must exist)
echo   3. Double-click BarryShape\build-install.bat
echo   4. Restart DaVinci Resolve
exit /b 0

:fail
echo.
echo FAILED. Read the message above.
exit /b 1
