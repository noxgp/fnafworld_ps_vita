# Building FNaF World for PS Vita: step by step

You need:
- a PS Vita with HENkaku/Ensō and **VitaShell**
- **your own** FNaF World Android APK
- optional: **your own** PC version `.exe` (adds the PC intro, ending scene, animations, dialogue and full-length music)
- optional: `icon.png` and `bg.png` (your own LiveArea icon and background, any size), and `startup.png` for the start button you tap in LiveArea (if you leave it out, it is made from `bg.png`)
- from the [Releases](../../../releases) page: `FNaFWorld_Vita.vpk` and `FNaFWorld_Vita_DataTool.zip`

In every case: unzip the DataTool, then put **FNaFWorld_Vita.vpk, the APK** (and the optional `.exe`, `icon.png`, `bg.png`) **into the `FNaFWorld_Vita_DataTool` folder**. Just copy the `.exe`, don't run it.

The result is always `fnafworld_data/FNaFWorld_Vita_full.vpk`. It contains the game's files: keep it for yourself.

---

## Windows

1. Install Python 3 from [python.org](https://www.python.org/downloads/). In the installer, tick **"Add python.exe to PATH"**.
2. Double-click **`convert.bat`** (or drag the APK and the `.exe` onto it).
3. Wait for `DONE`. The window stays open and shows any error.

Don't type anything into the window and don't drag files into it while it's waiting: that runs them instead.

## Mac

1. Install Python 3 from [python.org](https://www.python.org/downloads/macos/) (the macOS installer).
2. Double-click **`convert.command`**.
   - If macOS says it can't be opened: **right-click → Open → Open** (only the first time).
   - If it still won't run: open Terminal, type `chmod +x ` (with a space), drag `convert.command` into the window, press Enter, then double-click it again.
3. Wait for `DONE`. Warnings about `PATH` during the package install can be ignored.

## Linux

```
sudo apt install python3 python3-pip      # Debian/Ubuntu; use your distro's package manager otherwise
cd FNaFWorld_Vita_DataTool
sh convert.sh
```

## Android (Termux)

No PC needed: the tool also runs on an Android phone.

1. Install **Termux** from [F-Droid](https://f-droid.org/packages/com.termux/) (the Play Store version is outdated).
2. Open Termux and run once:
   ```
   termux-setup-storage
   pkg update
   pkg install python python-numpy python-pillow libsndfile clang
   pip install soundfile miniaudio
   ```
   (`termux-setup-storage` asks for permission to see your files: allow it.)
3. Put the unzipped `FNaFWorld_Vita_DataTool` folder (with the VPK, APK, …) in your phone's **Download** folder.
4. In Termux:
   ```
   cd ~/storage/downloads/FNaFWorld_Vita_DataTool
   sh convert.sh
   ```
   A phone takes longer than a PC (several minutes): keep the screen on.

---

## Putting the VPK on the Vita

- **Wi-Fi (FTP):** in VitaShell press **SELECT**. It shows an address like `ftp://192.168.1.5:1337`. Open it with an FTP client (Mac/Windows: [FileZilla](https://filezilla-project.org); Android: any FTP app or a file manager with FTP), and copy the VPK to `ux0:`.
- **USB:** in VitaShell press **START → USB device → Memory card**, connect the cable, copy the VPK.

Then in VitaShell select the VPK and press **✕ → Install**.

To change only the icon later: install the new VPK over the old one. Your save is kept. If the icon doesn't change, restart the Vita.

## Troubleshooting

| Problem | Fix |
|---|---|
| "Python is not installed" | Install Python 3 (see your system above) |
| "No APK in this folder" | The APK must be in the same folder as the convert script |
| "FNaFWorld_Vita.vpk is missing" | Download it from Releases into the same folder |
| "This does not look like the PC FNaF World .exe" | Use the real game `.exe`, not an installer |
| Black screen on the Vita | Make sure you installed the **full** VPK from `fnafworld_data` |
