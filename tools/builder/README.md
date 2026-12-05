# NFS Porsche Builder

Makes `NFS Porsche.app` from your own copy of the game. No game files come with it.

- **`NFS Porsche Builder.app`** (`make_builder_app.sh` packages it) is the window: choose the game folder or a disc
  image, add the community patch 1.06 if the game lacks it, press Build. It carries the port's source (as of
  the commit it was made from) and builds in `~/Library/Application Support/NFS Porsche Builder`; the game
  goes to `~/Applications` or a folder the player picks. With "Delete the build files when done" (on by
  default) that work folder is removed after a successful build; kept, it makes the next build faster.
  Saves are elsewhere (`~/Library/Application Support/NFS Porsche`) and never touched.
- **`build_app.sh`** does the work and runs on its own too:

  ```sh
  tools/builder/build_app.sh --game "<game folder or .iso>" [--patch nfs5_pu_patch_1.06.zip] [--out <dir>]
  ```

## Progress and updates

- The scripts print `PHASE <name>` when a part of the build starts and `SUB <done> <total>` inside it; the window
  weighs the parts by how long they take (`phases` in `Builder.swift`) and shows percent and the time left.
  A first build takes about 2 minutes on 2 cores of an M5 Pro.
- At start the window asks GitHub for the latest release (`releases/latest`, a public address; nothing about the
  Mac or its user is sent) and offers the download when it is newer than its own version (`VERSION`). The app
  menu has Check for Updates… and a switch to turn the automatic check off. When the game in Applications was
  built by an older version, the window says so.

## The original CD

No Windows and no installer are needed: the European disc has `GameData` and `FEData` at its root, and the
builder copies them like the installer does (without the disc's `setup`, `DirectX` and `AutoRun` folders), then
installs the patch over them. It reads the CD itself (a USB drive), a folder copied from it, or an image:
`.iso`, `.dmg`, `.cdr` are opened by macOS; raw CD images (`.bin/.cue`, `.mdf/.mds`, `.img`) are first turned into
an `.iso` by `rawcd.py`. A missing `SaveData` folder is created (the game fills it on its first start).

Tested (2026-12-04, again 2026-12-05 from a fresh clone: 2 min 8 s on 2 cores) with an image of the European disc (7 languages, version 3.2): it holds the same
GameData/FEData as an installed copy (with patch 1.06 on top, the files match), the build gives game code
byte-identical to the tested build, and the game runs: menus, profiles, races.

## Language

Every disc has the menu and HUD texts of English, German, French, Italian, Spanish and Swedish in one table
(`FEData/Locale`); `nfs5.ini`'s `Language=` picks one, and the builder writes it (`--language`; the window offers
the Mac's language when the game has it). Speech is English on every disc. The patch writes the same code
for every language, so the address tables fit all of them. The table has a Portuguese column too, but neither
the game nor the patch knows that language (it stays English). Tested: a German build from the European disc
image has German menus and HUD.

## Any copy of the game

The data (tracks, cars, sound, texts) can come from any copy, in any language. The code is always the same:
Verok's patch 1.06 brings its own `nfs5.exe`, `nfs5.dll` and Glide driver, so every patched copy has
byte-identical code (checked against `recomp/data/nfs5-1.06/SHA256SUMS`). The address tables for that
`nfs5.exe` are in `recomp/data/nfs5-1.06`, so the build needs neither `Porsche.exe` nor Ghidra.

The builder never changes the game: it copies it, installs the patch over the copy, and sets the two
`nfs5.ini` values the port is built for (`ThrashDriver=nglide`, `CpuLimit=2000`).

## What it downloads

Only build tools: the Python packages `capstone` and `pefile` (and CMake when it is missing) from PyPI, and the
SDL3 source from GitHub (checksum checked). Apple's Command Line Tools are needed; if they are missing, macOS
offers to install them.

## Cancel and errors

Cancel stops the whole build at once (the compilers and the code translator too) and detaches a disc image the
build opened. When a build stops with an error, the window shows the last line the build printed; Details has the
full log with times, and Copy log puts it on the clipboard for a bug report.

## Checking the window

`BUILDER_SNAPSHOT=<dir>` draws the window in a few states to PNG files without showing it (design checks).

## Not done yet

- Discs other than the European one: its root holds GameData and FEData as plain folders (the installer
  copies them), so the builder reads the CD or its image directly. A disc that keeps the game inside its
  installer would need that installer's format read.
- The builder is not notarized by Apple: macOS asks to confirm it once (System Settings → Privacy & Security →
  Open Anyway). The game app is built on your Mac, so macOS opens it without asking.
