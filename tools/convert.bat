@echo off
rem keep the window open whatever happens
if not "%FWKEEP%"=="1" (
  set FWKEEP=1
  cmd /k ""%~f0" %*"
  exit /b
)
cd /d "%~dp0"
title FNaF World Vita - data tool
echo Folder: %CD%
echo.

set PY=python
where python >nul 2>nul
if errorlevel 1 set PY=py
where %PY% >nul 2>nul
if errorlevel 1 goto nopython

rem files dragged onto convert.bat are copied into this folder
:args
if "%~1"=="" goto noargs
copy /y "%~1" . >nul
shift
goto args
:noargs

set APK=
for %%f in (*.apk) do set "APK=%%f"
if not defined APK goto noapk
if not exist FNaFWorld_Vita.vpk goto novpk
set EXE=
for %%f in (*.exe) do set "EXE=%%f"
echo APK: %APK%
if defined EXE echo EXE: %EXE%
echo.

echo [1/3] Installing Python packages...
%PY% -m pip install --quiet numpy pillow soundfile miniaudio
if errorlevel 1 goto fail

set VPK=FNaFWorld_Vita.vpk
if not exist icon.png goto noicon
if not exist bg.png goto noicon
echo [2/3] Adding your icon and background...
set START=
if exist startup.png set START=startup.png
%PY% customize_vpk.py FNaFWorld_Vita.vpk icon.png bg.png %START%
if errorlevel 1 goto fail
set VPK=FNaFWorld_Vita_custom.vpk
goto build
:noicon
echo [2/3] No icon.png + bg.png, keeping the default icon.

:build
echo [3/3] Building the game data and the full VPK (a few minutes)...
if defined EXE goto withpc
%PY% build_data.py "%APK%" --vpk "%VPK%"
if errorlevel 1 goto fail
goto done
:withpc
%PY% build_data.py "%APK%" --pc "%EXE%" --vpk "%VPK%"
if errorlevel 1 goto fail

:done
echo.
echo DONE: fnafworld_data\FNaFWorld_Vita_full.vpk - install it with VitaShell (keep it for yourself)
goto end
:nopython
echo Python is not installed. Get it from python.org and tick "Add python.exe to PATH".
goto end
:novpk
echo FNaFWorld_Vita.vpk is missing: download it from the Releases page and put it here.
goto end
:noapk
echo No APK in this folder: %CD%
echo Copy your FNaF World APK here ^(or drag it onto convert.bat^).
goto end
:fail
echo.
echo ERROR - see the message above.
:end
