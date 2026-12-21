# FNaF World for PS Vita

An unofficial PS Vita port of **FNaF World** (Android version 1.0).

This is not an emulator. It is a Clickteam Fusion runtime written from scratch in C++ (the same engine as the FNaF 3 Vita port). It loads the original game data from the Android APK and runs the game's events, animations, movements and collisions the way the official runtime does. Rendering uses SDL2 on the Vita GPU, and audio goes through a custom mixer.

**This repository contains no game files.** You need your own legally obtained copy of the FNaF World Android APK (and, optionally, the PC version for its extra animations).

## Features

- Full game: overworld, battles, chips, bytes, shops, party select, dungeons
- 60 fps, stretched to the full Vita screen
- **Extra animations from the PC version** (optional): enemies, your party, challengers and shopkeepers move like on PC. Can be switched on or off in the pause menu.
- **Pause menu** (START)
- **Vita Options** *(coming in v2.0; the button is already there)* (port-only, on the NEW GAME / CONTINUE screen and in the pause menu): PC animations, auto battle, fast battles, enemy HP bars, frame skip, loading icon, port credit
  - **Fazpedia**: every enemy, boss and challenger, filled in as you meet them, with moves, HP, how often you met and beat each one and where
  - **Statistics** and **12 trophies**
- **Auto battle**: your party attacks on its own
- Touch controls and physical buttons
- Saves to `ux0:data/fnafworld/`

## Controls

| Button | Action |
|---|---|
| D-pad / left stick | Walk (presses the on-screen arrows) |
| □ / △ / ○ | Attack 1 / 2 / 3 in battle |
| L | Switch party in battle |
| R (hold) | RUN in battle |
| ✕ | Tap the middle of the screen (continue dialogue) |
| START | Pause menu: Resume / PC animations on-off / on-screen joystick on-off / Quit to title |
| △ | Vita Options (on the NEW GAME / CONTINUE screen) |

Everything else works with the touch screen, like on Android.

## Installation

You need a Vita with HENkaku/Ensō and VitaShell, and a PC with Python 3.8+.

### Easy way (Windows / Mac / Linux / Android)

Step-by-step guide for every system: **[tools/TUTORIAL.md](tools/TUTORIAL.md)**.

1. Download `FNaFWorld_Vita.vpk` from the [Releases](../../releases) page and put it in the `tools` folder, together with `build_data.py`, `ccn.py`, `imgdec.py`, `pcanim.py`, `customize_vpk.py` and the convert script (or download the ready-made DataTool zip from Releases).
2. Copy into the same folder:
   - your FNaF World Android APK
   - optional: your PC FNaF World `.exe` (for the PC animations; just copy it, don't run it)
   - optional: `icon.png` and `bg.png` (your own LiveArea icon and background)
3. Run the convert script:
   - **Windows:** double-click `convert.bat` (install Python from python.org first and tick *"Add python.exe to PATH"*)
   - **Mac:** double-click `convert.command` (if macOS blocks it: right-click → Open → Open)
   - **Linux / Android (Termux):** `sh convert.sh`
4. Install `fnafworld_data/FNaFWorld_Vita_full.vpk` with VitaShell. Keep it for yourself: it contains the game's files.

### Manual way

1. **Get the APK.** Use the FNaF World Android APK from your own copy.
2. **Build the game data on your PC.**
   ```
   pip install numpy pillow soundfile miniaudio
   python tools/build_data.py fnaf-world.apk
   ```
   With the PC version's extra animations (use your own copy of the PC game's .exe):
   ```
   python tools/build_data.py fnaf-world.apk --pc "FNaF World.exe"
   ```
   This creates `fnafworld_data/game/` and takes a minute or two.
3. **Copy the data to the Vita.** Copy the `game` folder to `ux0:data/fnafworld/`, so you end up with `ux0:data/fnafworld/game/game.ccn`.
4. **Install the VPK.** Install `FNaFWorld_Vita.vpk` from the [Releases](../../releases) page with VitaShell.

If the game says *"Game data not found"*, check the folder path from step 3.

**Optional: a single VPK.** If you'd rather install one file instead of copying a folder, run:
```
python tools/build_data.py fnaf-world.apk --vpk FNaFWorld_Vita.vpk
```
This also writes `fnafworld_data/FNaFWorld_Vita_full.vpk` with the data inside. Keep it for yourself. Don't share it, because it contains the game's files.

## Known limitations

- **Fonts are substituted.** The game's own fonts aren't in the APK, so text uses DejaVu Sans.
- **Content only in the PC version** (extra rooms, cutscenes and the PC-only endings) is not included; only animation frames are taken from the PC version.
- The data with PC animations is larger (about 600 MB instead of 400 MB).

## Building from source

The **Vita build** needs [VitaSDK](https://vitasdk.org) and SDL2 for Vita with `patches/sdl2-vita-rgba4444.patch` applied (adds RGBA4444 textures, which halve texture memory). The **PC build** is a Linux SDL2 build used for testing and debugging.

```
make -f Makefile.vita        # build/fnafworld.vpk: engine + fonts, no game data
make                         # ./fnafworld: Linux test build (FNAF_DATA=fnafworld_data/game/)
```

`make -f Makefile.vita DATA=fnafworld_data/game` builds an all-in-one VPK for personal use.

The Linux build also runs headless for automated tests: `FNAF_HEADLESS=1 FNAF_SCRIPT=script.txt FNAF_RUNMS=30000 ./fnafworld`. `FNAF_SEED=n` makes runs repeatable.

### Source layout

| Path | Contents |
|---|---|
| `src/ccn.cpp` | .ccn loader: frames, objects, events, image pack, sounds |
| `src/run.cpp` | Frames, objects, animations, movements, drawing, global objects |
| `src/run_ev.cpp` | Event engine: conditions, actions, expressions, object selection, fastloops |
| `src/ext.cpp` | Extensions: Ini, Clock and others |
| `src/plat_sdl.cpp` | SDL2 backend: rendering, input mapping, pause menu, audio mixer, fonts (Vita and Linux) |
| `patches/` | SDL2 Vita renderer patch for RGBA4444 textures |
| `tools/build_data.py` | APK (+ PC .exe) → Vita data: texture pack, OGG audio, PC animation table |
| `tools/pcanim.py` | Reads the animation frames out of the PC version's .exe |
| `tools/customize_vpk.py` | Puts your own icon and LiveArea background into the VPK |
| `tools/convert.bat`, `tools/convert.command`, `tools/convert.sh` | One-click data tool for Windows / Mac / Linux and Android |
| `tools/dev/` | Analysis scripts: `evdump.py` dumps a frame's events in readable form |

### Third-party code

| Library | Used for | License |
|---|---|---|
| SDL2 | Rendering, input, audio output | zlib |
| stb_truetype, stb_vorbis, stb_image_write | Fonts, OGG audio, screenshots | Public domain / MIT |
| DejaVu Sans | Font | Free license, see `third/dejavu/LICENSE` |
| Noto Sans CJK (subset) | CJK text | SIL OFL 1.1, see `third/noto/LICENSE` |

## Credits

- Port by **Nox**.
- *FNaF World* © Scott Cawthon. This is a non-commercial fan project, not affiliated with or endorsed by Scott Cawthon or Clickteam. Please buy the game.
