#!/bin/bash
# Builds "NFS Porsche.app" from your own copy of Need for Speed: Porsche Unleashed.
#
#   tools/builder/build_app.sh --game <folder | image> [--patch <patch 1.06 .zip | folder>] [--out <dir>]
#                              [--language english|german|french|italian|spanish|swedish]
#
#   --game   the installed game folder (from a Windows PC, CrossOver, Parallels, another Mac...), the original
#            CD (mounted, or a folder copied from it) or a disc image (.iso, .bin/.cue, .mdf/.mds, .img, .dmg);
#            any language. The folder that holds GameData and FEData is found inside.
#   --patch  Verok's community patch 1.06, needed when the game does not have it yet.
#   --out    where the app goes (default: ~/Applications).
#   --language  the game's language (menus and texts; speech is English on every disc). Default english.
#            Any copy has all six: they are columns of one text table, picked by nfs5.ini's Language.
#
# Nothing is downloaded but the build tools: the Python packages capstone and pefile, CMake when it is
# missing (all from PyPI) and the SDL3 source (GitHub, checksum checked). The game itself is never changed:
# it is copied to build/builder/game, the patch goes over the copy.
# Progress: "STEP <n>/<total> <text>" for each step, and within steps "PHASE <name>" and "SUB <done> <total>"
# (the builder window weighs the phases by how long they take).
set -e
cd "$(dirname "$0")/../.."
ROOT=$PWD
TOTAL=7
step() { echo "STEP $1/$TOTAL $2"; echo "PHASE $3"; }
fail() { echo "ERROR $*"; exit 1; }

GAME_IN=""; PATCH_IN=""; OUT="$HOME/Applications"; LANG_IN=english
while [ $# -gt 0 ]; do
  case "$1" in
    --game) GAME_IN=$2; shift 2;;
    --patch) PATCH_IN=$2; shift 2;;
    --out) OUT=$2; shift 2;;
    --language) LANG_IN=$(echo "$2" | tr '[:upper:]' '[:lower:]'); shift 2;;
    *) fail "unknown option $1";;
  esac
done
[ -n "$GAME_IN" ] || fail "no game given (--game <folder or disc image>)"
[ -e "$GAME_IN" ] || fail "not found: $GAME_IN"
case "$LANG_IN" in english|german|french|italian|spanish|swedish) ;; *) fail "unknown language $LANG_IN";; esac
JOBS=${JOBS:-$(sysctl -n hw.perflevel0.physicalcpu 2>/dev/null || sysctl -n hw.ncpu)}
DATA=recomp/data/nfs5-1.06
want() { grep " $1\$" $DATA/SHA256SUMS | cut -d' ' -f1; }
sum_of() { shasum -a 256 "$1" | cut -d' ' -f1; }
MOUNTS=()
cleanup() { for m in "${MOUNTS[@]}"; do hdiutil detach -quiet "$m" 2>/dev/null || true; done; }
trap cleanup EXIT

step 1 "Checking this Mac" check
[ "$(uname -m)" = arm64 ] || fail "this port needs a Mac with Apple silicon (M1 or newer)"
major=$(sw_vers -productVersion | cut -d. -f1)
[ "$major" -ge 13 ] || fail "this port needs macOS 13 or newer"
if ! xcode-select -p >/dev/null 2>&1 || ! xcrun --find clang >/dev/null 2>&1; then
  xcode-select --install 2>/dev/null || true
  fail "NEED_CLT Apple's Command Line Tools are missing. macOS is asking to install them: click Install, wait until it finishes, then build again."
fi
PY3=$(xcrun --find python3 2>/dev/null || command -v python3) || fail "python3 not found"

step 2 "Preparing the build tools" venv
if [ ! -x tools/venv/bin/python ] || ! tools/venv/bin/python -c "import capstone, pefile" 2>/dev/null; then
  "$PY3" -m venv tools/venv
  tools/venv/bin/pip install -q --disable-pip-version-check "capstone>=5.0.6,<6" "pefile>=2023.2.7"
fi
export PATH="$ROOT/tools/venv/bin:$PATH"
if [ ! -f build/deps/sdl3/lib/libSDL3.0.dylib ]; then
  command -v cmake >/dev/null || tools/venv/bin/pip install -q --disable-pip-version-check cmake
  echo "PHASE sdl3"
  JOBS=$JOBS tools/deps/build_sdl3.sh
fi

step 3 "Finding the game" copy
rm -rf build/builder; mkdir -p build/builder
SRC=$GAME_IN
mount_image() {
  M=$(mktemp -d /tmp/nfspu-disc.XXXXXX)
  hdiutil attach -readonly -nobrowse -noverify -mountpoint "$M" "$1" >/dev/null 2>&1 || return 1   # (stderr: a deprecation notice on macOS 27)
  MOUNTS+=("$M"); SRC=$M
}
case "$(echo "$GAME_IN" | tr '[:upper:]' '[:lower:]')" in
  *.iso|*.dmg|*.cdr)
    mount_image "$GAME_IN" || fail "macOS can't open this disc image";;
  *.bin|*.cue|*.img|*.mdf|*.mds)
    # raw CD images (2352-byte sectors): macOS opens only 2048-byte ones, so the data track is copied out first
    echo "converting the CD image"
    if ! mount_image "$GAME_IN" 2>/dev/null; then
      ISO=$("$PY3" tools/builder/rawcd.py "$GAME_IN" build/builder/disc.iso) || fail "can't read this CD image"
      mount_image "$ISO" || fail "macOS can't open this CD image"
    fi;;
esac
[ -d "$SRC" ] || fail "neither a folder nor a disc image (.iso, .bin/.cue, .mdf/.mds, .img, .dmg): $GAME_IN"
# the folder that holds GameData and FEData: the installed game, or the root of the original CD (where the
# installer copies them from)
GDIR=$(find "$SRC" -maxdepth 4 -type d -iname GameData 2>/dev/null | while read -r d; do
         p=$(dirname "$d"); [ -n "$(find "$p" -maxdepth 1 -type d -iname FEData)" ] && { echo "$p"; break; }; done)
[ -n "$GDIR" ] || fail "no Porsche Unleashed game files (GameData and FEData) in $GAME_IN"
echo "game files: $GDIR"
W=build/builder/game
mkdir -p "$W"
# from a CD, the installer's own folders aren't needed
rsync -a --exclude /DirectX --exclude /directx --exclude /setup --exclude /Setup --exclude /AutoRun --exclude /autorun \
  "$GDIR/" "$W/"
chmod -R u+w "$W"
rm -f build/builder/disc.iso
# an installed game has SaveData; a CD doesn't (the game fills it on the first start)
[ -n "$(find "$W" -maxdepth 1 -type d -iname SaveData)" ] || mkdir "$W/SaveData"

step 4 "Checking the community patch 1.06" patch
ok_patch() { [ "$(sum_of "$1/nfs5.exe" 2>/dev/null)" = "$(want nfs5.exe)" ] &&
             [ "$(sum_of "$1/nfs5.dll" 2>/dev/null)" = "$(want nfs5.dll)" ] &&
             [ "$(sum_of "$1/Drivers/glide3x/voodoo2z.dll" 2>/dev/null)" = "$(want Drivers/glide3x/voodoo2z.dll)" ]; }
if ok_patch "$W"; then
  echo "the game already has patch 1.06"
else
  [ -n "$PATCH_IN" ] || fail "NEED_PATCH this copy does not have the community patch 1.06 yet: choose the patch (nfs5_pu_patch_1.06.zip)"
  P=$PATCH_IN
  if [ -f "$PATCH_IN" ]; then
    P=build/builder/patch; mkdir -p "$P"
    ditto -x -k "$PATCH_IN" "$P" 2>/dev/null || fail "can't open the patch archive (a .zip is expected)"
  fi
  PD=$(find "$P" -maxdepth 3 -iname nfs5.exe 2>/dev/null | head -1)
  [ -n "$PD" ] && PD=$(dirname "$PD")
  [ -n "$PD" ] && ok_patch "$PD" || fail "this is not the community patch 1.06 (its nfs5.exe, nfs5.dll or Glide driver differ)"
  ditto "$PD" "$W"
  echo "patch 1.06 installed over the copy"
fi
# the port's settings for the patch (the address tables in $DATA belong to them), and the language (it
# changes no code: the patch writes the same bytes for every language)
"$PY3" - "$W/nfs5.ini" "$LANG_IN" <<'EOF'
import sys, re, os
p = sys.argv[1]
want = {'thrashdriver': 'ThrashDriver=nglide', 'cpulimit': 'CpuLimit=2000', 'language': 'Language=' + sys.argv[2]}
lines = open(p, newline='').read().splitlines() if os.path.exists(p) else []
out = []
for l in lines:
    k = l.split('=', 1)[0].strip().lower()
    out.append(want.pop(k) if k in want else l)
out += want.values()
open(p, 'w', newline='').write('\r\n'.join(out) + '\r\n')
EOF

step 5 "Translating the game code for Apple silicon" glide
NFS_GAME="$ROOT/$W" JOBS=$JOBS PY=tools/venv/bin/python recomp/build_nfs5.sh

step 6 "Building the app" app
rm -f "$W/nfspu_registry.reg" "$W/fe_out.txt"   # left by the patch extraction run, not part of the game
mkdir -p "$OUT"
NFS_GAME="$ROOT/$W" tools/app/make_app.sh --standalone --out="$OUT" | tail -1

step 7 "Cleaning up" cleanup
rm -rf build/builder
echo "DONE $OUT/NFS Porsche.app"
