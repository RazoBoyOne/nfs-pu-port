# Porsche Unleashed for Apple Silicon

A native macOS (arm64) port of *Need for Speed: Porsche Unleashed* (2000), made by **static recompilation**:
the original x86 game code is translated to C and compiled for Apple Silicon. Nothing runs through an emulator
or a Windows compatibility layer: the game code runs natively, with a small native runtime in place of Windows.

> Unofficial, non-commercial, personal project. Not affiliated with or endorsed by Electronic Arts or Porsche.
> This repository holds no game files: the port reads them from your own copy of the game.

<p align="center">
  <img src="docs/screenshots/race-autumn.webp" width="49%" alt="A race through an autumn forest, 8 cars, widescreen">
  <img src="docs/screenshots/quick-race.webp" width="49%" alt="Quick race menu with a 911 Carrera 4">
</p>

## Getting the game running

You need an Apple silicon Mac (M1 or newer) with macOS 13 or newer, your own copy of the game and Verok's
community patch 1.06. The port carries no game files: **NFS Porsche Builder** makes the app from your copy, on your Mac.

1. **Download the builder** (`NFS-Porsche-Builder-<version>.zip`) from [Releases](https://github.com/RazoBoyOne/nfs-pu-port/releases) and unzip it.
2. **Open it.** It is not notarized by Apple, so macOS stops it the first time: open
   **System Settings → Privacy & Security** and click **Open Anyway** next to "NFS Porsche Builder".
3. **Choose your game:** the original CD (in a USB drive), an image of it (`.iso`, `.bin/.cue`, `.mdf/.mds`),
   or a game folder installed on a PC. Any language.
4. **Add the patch 1.06** if your copy doesn't have it yet:
   [download it from PCGamingWiki](https://community.pcgamingwiki.com/files/file/2708-veroks-verokster-need-for-speed-v-porsche-unleashed-patch-v106/)
   (`nfs5_pu_patch_1.06.zip`) and choose the zip. The builder installs it into a copy; your game is not changed.
5. **Pick the language** (menus and texts; speech is English on every disc) and press **Build the game**.
   A first build takes a few minutes. If Apple's Command Line Tools are missing, macOS offers to install them.

`NFS Porsche.app` appears in `~/Applications` (or a folder you choose). Saves are kept in
`~/Library/Application Support/NFS Porsche`, so building again (an update) keeps them. The builder checks GitHub
for a newer version when it starts. More in [tools/builder/README.md](tools/builder/README.md).

As far as we know, there's no official digital edition of the original PC game
for sale. If you're looking for a copy, try a second-hand PC CD.

And of course, please steer clear of these unofficial uploads on Internet Archive.

- [Porsche Unleashed (EU, multilingual)](https://archive.org/details/need-for-speed-porsche-unleashed-eu-multi)
- [Porsche 2000 v3.5 (PC, Multi6)](https://archive.org/details/need-for-speed-porsche-multi)

## Highlights

- **Runs natively on Apple Silicon.** 85–90 FPS with 7 opponents on an M5 Pro, about 2 W of CPU power for the game itself.
- **Widescreen.** The game's wide mode is reshaped to your display, so there are no side bars, and the game draws its own HUD for that shape.
- **Metal rendering.** The game's 3dfx Glide graphics are drawn with Apple's Metal.
- **Sharp rendering.** The 3D is drawn at the window's full Retina resolution, whatever resolution the game itself runs at.
- **Smooth frame pacing.** An even 60 FPS lock in races, while menus run at the display's refresh rate.
- **Better sound.** Audio is mixed at the output device's own rate (48 kHz) with cubic interpolation.
- **Gamepads.** Any controller macOS knows works through SDL3, including both sticks and the triggers.
- **Performance overlay.** Shows chip, macOS, display, CPU/GPU load and temperatures, RAM, power draw, FPS and a frame-time graph.
- **Standalone app.** A single `.app` with the game inside it, so it can run from any folder or a USB drive.

## Screenshots

<p align="center">
  <img src="docs/screenshots/cockpit.webp" width="49%" alt="Cockpit view in the mountains">
  <img src="docs/screenshots/race-hills.webp" width="49%" alt="A race on a wooded mountain road">
  <img src="docs/screenshots/race-forest.webp" width="49%" alt="A race in a forest, the field ahead">
  <img src="docs/screenshots/factory-driver.webp" width="49%" alt="Factory driver menu with the 911 GT1">
  <img src="docs/screenshots/menu-hud.jpg" width="49%" alt="Quick race menu with the performance overlay">
  <img src="docs/screenshots/builder.png" width="49%" alt="NFS Porsche Builder building the game">
</p>

## Displays and resolution

Widescreen mode adapts to the usable area of your display so the game can fill it in full screen.

- **16:9 display.** For a display set to 1920 × 1080, 2560 × 1440, or 3840 × 2160, choose **852 × 480** in the game's video settings. This is the widescreen entry, rounded to a width the game can use.
- **MacBook with a notch.** The usable area below the notch is typically close to 16:10. The same widescreen entry can show **764 × 480** or **768 × 480**, depending on the display.

The dimensions shown in the game's settings control the layout of the HUD and menus. The port draws the 3D scene at the window's available pixel resolution, including the extra pixels on Retina displays.

## Controls

| Keys  | Action                                  |
|-------|-----------------------------------------|
| Cmd+J | Show / hide the performance overlay     |
| Cmd+L | Toggle the 60 FPS lock                  |
| Cmd+F | Toggle full screen                      |

Everything else is the game's own controls (keyboard, mouse, gamepad); key bindings are changed in the in-game Controls menu.

## How it works

```
Porsche.exe / nfs5.exe  ──►  discover.py  ──►  lift.py / gen.py  ──►  C  ──►  clang (arm64)
   (x86 code)                (functions)        (x86 → C)                          │
                                                                                   ▼
                    runtime/: Windows APIs, DirectInput, DirectSound, Glide → Metal, SDL3
```

- **`recomp/`** is the static recompiler.
  - It finds every function, then translates each x86 instruction to C.
  - x87 floating point is emulated on doubles.
  - 64-bit integer loads and stores through the FPU are kept exact.
  - CPU flags are computed lazily.
  - 3dfx Glide driver code and the community patch DLL (`nfs5.dll`) are recompiled the same way.
- **`runtime/`** is the native environment that replaces Windows:
  - windows and input through SDL3;
  - the Win32 API subset the game uses;
  - DirectInput and DirectSound;
  - a Glide 3 implementation on Metal (batched draws, a specialized pipeline per render state; OpenGL kept for debugging).
- **`recomp/tests/`** checks the translation against the Unicorn CPU emulator, both per instruction and per function on random inputs
  (8132 of 8322 functions match; the rest differ or could not be compared, see `docs/FINDINGS.md`).
- **`docs/`** holds the plan (`PLAN.md`) and the findings about the game's code (`FINDINGS.md`).

## Building from source (developers)

The builder runs `tools/builder/build_app.sh`, which works on its own too:

```sh
tools/builder/build_app.sh --game "<CD, disc image or game folder>" [--patch nfs5_pu_patch_1.06.zip] [--language german]
```

It needs only Apple's Command Line Tools: it sets up `tools/venv` (capstone, pefile, and CMake when missing, from
PyPI), builds SDL3 3.4.22 from its release source for macOS 13+, copies the game to `build/builder/game`, installs
the patch there and runs the steps below. The address tables for the patch's `nfs5.exe` are in
`recomp/data/nfs5-1.06`, so neither `Porsche.exe` nor Ghidra is needed.

The steps one by one, with a patched game in `NFS PU/Need For Speed - Porsche Unleashed/` (or `NFS_GAME=<folder>`):

```sh
python3 -m venv tools/venv && tools/venv/bin/pip install capstone pefile   # once
tools/deps/build_sdl3.sh             # SDL3 from source (checksum checked)
recomp/build_nfs5.sh                 # recompile the game code, the patch DLL and the Glide driver (output in build/)
runtime/build.sh                     # link the runtime -> build/nfspu
tools/app/make_app.sh --standalone   # self-contained build/NFS Porsche.app
tools/builder/make_builder_app.sh    # the builder window -> build/NFS Porsche Builder.app
```

Rendering is Metal; the OpenGL backend is kept for debugging only (`NFS_RENDERER=gl`).

## Status

[Changelog](CHANGELOG.md)

Menus, races with opponents (quick race, knockout, evolution), the cockpit view, replays and saves work; not every
track and mode has been played through yet. Runs on macOS 13 and newer (Apple silicon only).
Thin light lines can show through the main menu's movie window and the track map picture (to be fixed).
One player reported a blank screen in a quick race before the first Evolution race; it has not been reproduced.

Next: online multiplayer, then visuals (anti-aliasing, HD textures) and mods.
