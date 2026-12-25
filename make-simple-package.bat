@echo off
setlocal EnableDelayedExpansion
rem Packages the single-folder BarryShape plugin for sharing.
rem The package IS Plugins\BarryShape (self-contained: paste the OpenFX
rem SDK into its SDK\ folder, double-click its build-install.bat).
rem This script only zips that folder - excluding build output (build\)
rem and any SDK already pasted in (SDK\ contents) - into
rem Distribution\BarryShape.zip, ready to upload/share.
rem
rem Usage:  make-simple-package.bat
rem Output: Distribution\BarryShape.zip   (contains one BarryShape\ folder)

set "PROJ=%~dp0"
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"
set "SRC=%PROJ%\Plugins\BarryShape"
set "OUTDIR=%PROJ%\Distribution"
set "ZIP=%OUTDIR%\BarryShape.zip"
set "STAGE=%TEMP%\BarryShapePkg"

if not exist "%SRC%\CMakeLists.txt" (
    echo ERROR: %SRC% not found. Run this from the DaVinciPlugins root.
    goto fail
)
if not exist "%OUTDIR%" mkdir "%OUTDIR%"

echo Staging %SRC% ...
if exist "%STAGE%" rmdir /S /Q "%STAGE%"
mkdir "%STAGE%\BarryShape" 2>nul
rem /XD build SDK : never zip build output or a pasted SDK (folders)
rem /XF *.log     : never zip debug logs
robocopy "%SRC%" "%STAGE%\BarryShape" /E /XD build SDK /XF *.log >nul
if errorlevel 8 goto fail
mkdir "%STAGE%\BarryShape\SDK" 2>nul
copy /Y "%SRC%\SDK\.gitkeep" "%STAGE%\BarryShape\SDK\.gitkeep" >nul
copy /Y "%SRC%\SDK\README.md" "%STAGE%\BarryShape\SDK\README.md" >nul

echo Zipping to %ZIP% ...
if exist "%ZIP%" del "%ZIP%"
powershell -NoProfile -Command "Compress-Archive -Path '%STAGE%\BarryShape' -DestinationPath '%ZIP%'"
if errorlevel 1 goto fail
rmdir /S /Q "%STAGE%"

echo.
echo DONE: %ZIP%
echo The package folder inside the zip is BarryShape\ - its home in
echo this repo is Plugins\BarryShape.
echo User steps:
echo   1. Unzip anywhere
echo   2. Paste the OpenFX SDK into BarryShape\SDK\  (SDK\include\ofxImageEffect.h must exist)
echo   3. Double-click BarryShape\build-install.bat
echo   4. Restart DaVinci Resolve
exit /b 0

:fail
echo.
echo FAILED. Read the message above.
exit /b 1
