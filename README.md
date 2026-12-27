# FNaF World for PS Vita

An unofficial PS Vita port of **FNaF World** (Android version 1.0).

This is not an emulator. It is a Clickteam Fusion runtime written from scratch in C++ (the same engine as the FNaF 3 Vita port). It loads the original game data from the Android APK and runs the game's events, animations, movements and collisions the way the official runtime does. Rendering uses SDL2 on the Vita GPU, and audio goes through a custom mixer.

**This repository contains no game files.** You need your own legally obtained copy of the FNaF World Android APK (and, optionally, the PC version for its extra animations).

## Features (v1.0.4)

- Full game: overworld, battles, chips, bytes, shops, party select, dungeons
- 60 fps, stretched to the full Vita screen
- **Extra animations from the PC version** (optional): enemies, your party, challengers and shopkeepers move like on PC
- **PC OPTIONS**: everything taken from the PC version, each with its own switch (see below)
- **Pause menu** (START): Resume, FPS counter, PC OPTIONS, Quit to title
- Touch controls and physical buttons
- Your own LiveArea icon, background and start button (optional)
- Saves to `ux0:data/fnafworld/` (kept when you reinstall)

### PC OPTIONS

On the NEW GAME / CONTINUE screen (□) and in the pause menu:

| Switch | What it does |
|---|---|
| PC INTRO * | The PC version's intro before the title screen: off, on the first start, or always (START skips it) |
| PC ENDING SCENE * | The scene after Chica's Magic Rainbow that the Android version cut |
| PC ANIMATIONS * | The PC version's extra animation frames |
| PC EFFECTS | Tilted map, warped glitched world, tunnels, foxy.exe and Freddy in Space |
| PC DIALOGUE * | The PC version's lines for 8-bit Fredbear and the endings |
| PC MUSIC * | Full-length music instead of the short Android cuts, and the tracks, voice lines and gun sounds Android left out |
| PC PLATFORMS | The four extra platforms in Rainbow Adventure |
| JOYSTICK | On-screen joystick; off puts PARTY / CHIPS / BYTES / SAVE bottom-left, as on the PC |
| SHOW FPS | FPS counter in the corner |

\* needs your PC `.exe` in the data tool.

### Coming in v2.0: Vita Options

The **VITA OPTIONS** button is already on the NEW GAME / CONTINUE screen and unlocks in v2.0:

- **Auto battle**: your party attacks on its own
- **Fast battles**: battles run at double speed
- **Enemy HP bars** above every enemy
- **Fazpedia**: every enemy, boss and challenger, filled in as you meet them, with moves, HP, how often you met and beat each one and where
- **Statistics** and **12 trophies**
- Frame skip, loading icon and port credit switches

## Controls

| Button | Action |
|---|---|
| D-pad / left stick | Walk |
| □ / △ / ○ | Attack 1 / 2 / 3 in battle |
| □ / Down | Fire / crouch in Freddy in Space |
| □ | PC OPTIONS on the NEW GAME / CONTINUE screen |
| △ | Mute the voices in Rainbow Adventure |
| L | Switch party in battle |
| R (hold) | RUN in battle |
| ✕ | Continue dialogue; jump in platform minigames (hold for a higher jump); drop the line when fishing |
| SELECT | Open / close the map |
| START | Pause menu |

Everything else works with the touch screen, like on Android. With the on-screen joystick hidden, touching that corner still walks.

## Installation

You need a Vita with HENkaku/Ensō and VitaShell, Python 3 on a computer (Windows, Mac or Linux) or on an Android phone (Termux), and **your own** FNaF World Android APK.

**Step-by-step guide for every system: [tools/TUTORIAL.md](tools/TUTORIAL.md).**

In short:

1. From the [Releases](../../releases) page download **`FNaFWorld_Vita.vpk`** and **`FNaFWorld_Vita_v1.0.4_DataTool.zip`**.
2. Unzip the DataTool and put into its folder:
   - `FNaFWorld_Vita.vpk`
   - your FNaF World Android APK
   - optional: your PC FNaF World `.exe` (for the PC intro, ending scene, animations, dialogue and full-length music; just copy it, don't run it)
   - optional: `icon.png` and `bg.png` (your own LiveArea icon and background) and `startup.png` (the start button; made from `bg.png` if missing)
3. Run the convert script:
   - **Windows:** double-click `convert.bat` (install Python from python.org first and tick *"Add python.exe to PATH"*)
   - **Mac:** double-click `convert.command` (if macOS blocks it: right-click → Open → Open)
   - **Linux / Android (Termux):** `sh convert.sh`
4. Copy `fnafworld_data/FNaFWorld_Vita_full.vpk` to the Vita and install it with VitaShell.

`FNaFWorld_Vita_full.vpk` contains the game's files: keep it for yourself, don't share it.

### Manual way

```
pip install numpy pillow soundfile miniaudio
python tools/build_data.py fnaf-world.apk [--pc "FNaF World.exe"] [--vpk FNaFWorld_Vita.vpk]
python tools/customize_vpk.py FNaFWorld_Vita.vpk icon.png bg.png [startup.png]   # optional, before --vpk
```

`build_data.py` writes `fnafworld_data/game/` (the game data) and, with `--vpk`, `fnafworld_data/FNaFWorld_Vita_full.vpk`. Instead of the full VPK you can also install `FNaFWorld_Vita.vpk` and copy the `game` folder to `ux0:data/fnafworld/`, so that `ux0:data/fnafworld/game/game.ccn` exists. If the game says *"Game data not found"*, check that path.

## Known limitations

- **Fonts are substituted.** The game's own fonts aren't in the APK, so text uses DejaVu Sans.
- The game data is large (about 400 MB of pictures); the first time an area is entered takes a moment to load.
- Two PC-only places are still missing: the house in Fazbear Hills and the second cinematic.

## Building from source

The **Vita build** needs [VitaSDK](https://vitasdk.org) and SDL2 for Vita with `patches/sdl2-vita-rgba4444.patch` applied (adds RGBA4444 textures, which halve texture memory). The **PC build** is a Linux SDL2 build used for testing and debugging.

```
make -f Makefile.vita LOCKED=1   # build/fnafworld.vpk: the v1.x release (Vita Options locked)
make -f Makefile.vita            # same, with Vita Options unlocked (v2.0 features, for testing)
make                             # ./fnafworld: Linux test build (FNAF_DATA=fnafworld_data/game/)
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
| `tools/build_data.py` | APK (+ PC .exe) → Vita data: texture pack, OGG audio, PC animations, dialogue, scenes and music |
| `tools/pcanim.py` | Reads pictures, texts and sounds out of the PC version's .exe |
| `tools/customize_vpk.py` | Puts your own icon, LiveArea background and start button into the VPK |
| `tools/convert.bat`, `tools/convert.command`, `tools/convert.sh` | One-click data tool for Windows / Mac / Linux and Android |
| `tools/TUTORIAL.md` | Step-by-step installation guide |
| `tools/dev/` | Analysis scripts: `evdump.py` dumps a frame's events in readable form |

### Third-party code

| Library | Used for | License |
|---|---|---|
| SDL2 | Rendering, input, audio output | zlib |
| stb_truetype, stb_vorbis, stb_image_write | Fonts, OGG audio, screenshots | Public domain / MIT |
| DejaVu Sans | Font | Free license, see `third/dejavu/LICENSE` |
| Noto Sans CJK (subset) | CJK text | SIL OFL 1.1, see `third/noto/LICENSE` |

## Credits

- Port by **Nox**. See [CHANGELOG.md](CHANGELOG.md) for what changed.
- *FNaF World* © Scott Cawthon. This is a non-commercial fan project, not affiliated with or endorsed by Scott Cawthon or Clickteam. Please buy the game.
