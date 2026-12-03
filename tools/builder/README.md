# Builder (draft)

Makes `NFS Porsche.app` from your own copy of the game. No game files come with it.

- **`NFS Porsche Builder.app`** (`make_builder_app.sh` packages it) is the window: choose the game folder or a disc
  image, add the community patch 1.06 if the game lacks it, press Build. It carries the port's source (as of
  the commit it was made from) and builds in `~/Library/Application Support/NFS Porsche Builder`; the game
  goes to `~/Applications`.
- **`build_app.sh`** does the work and runs on its own too:

  ```sh
  tools/builder/build_app.sh --game "<game folder or .iso>" [--patch nfs5_pu_patch_1.06.zip] [--out <dir>]
  ```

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

## Not done yet

- Install CDs: only an installed game folder or an image with the game files unpacked works; reading the
  installer's archives is to do.
- `.bin/.cue`, `.mdf/.mds` images (macOS opens only `.iso`, `.dmg`, `.cdr`).
- A check that the generated code matches the tested build.
- Game language setting (`nfs5.ini Language=`).
- `BUILDER_SNAPSHOT=<dir>` draws the window in a few states to PNG files without showing it (design checks).
