#!/bin/bash
# FNaF World Vita - data tool (macOS). Double-click this file.
cd "$(dirname "$0")"
echo "Folder: $PWD"; echo
PY=python3
if ! command -v $PY >/dev/null 2>&1; then
  echo "Python 3 is not installed. Get it from python.org (macOS installer), then run this again."
  read -n1 -p "Press any key..."; exit 1
fi
APK=$(ls *.apk 2>/dev/null | head -1)
EXE=$(ls *.exe 2>/dev/null | head -1)
if [ -z "$APK" ]; then echo "No APK in this folder. Copy your FNaF World APK here."; read -n1 -p "Press any key..."; exit 1; fi
[ -f FNaFWorld_Vita.vpk ] || { echo "FNaFWorld_Vita.vpk is missing: download it from the Releases page and put it here."; read -n1 -p "Press any key..."; exit 1; }
echo "APK: $APK"; [ -n "$EXE" ] && echo "EXE: $EXE"; echo

echo "[1/3] Installing Python packages..."
$PY -m pip install --quiet --user numpy pillow soundfile miniaudio 2>/dev/null || \
$PY -m pip install --quiet --user --break-system-packages numpy pillow soundfile miniaudio || { echo "pip failed."; read -n1; exit 1; }

VPK=FNaFWorld_Vita.vpk
if [ -f icon.png ] && [ -f bg.png ]; then
  echo "[2/3] Adding your icon and background..."
  START=""; [ -f startup.png ] && START=startup.png
  $PY customize_vpk.py FNaFWorld_Vita.vpk icon.png bg.png $START || { echo "ERROR"; read -n1; exit 1; }
  VPK=FNaFWorld_Vita_custom.vpk
else
  echo "[2/3] No icon.png + bg.png, keeping the default icon."
fi

echo "[3/3] Building the game data and the full VPK (a few minutes)..."
if [ -n "$EXE" ]; then
  $PY build_data.py "$APK" --pc "$EXE" --vpk "$VPK" || { echo "ERROR - send a screenshot of this window."; read -n1; exit 1; }
else
  $PY build_data.py "$APK" --vpk "$VPK" || { echo "ERROR - send a screenshot of this window."; read -n1; exit 1; }
fi
echo; echo "DONE: fnafworld_data/FNaFWorld_Vita_full.vpk - install it with VitaShell (keep it for yourself)"
read -n1 -p "Press any key..."
