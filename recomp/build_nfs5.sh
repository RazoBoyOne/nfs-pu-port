#!/bin/sh
# Full rebuild of the game code from the community-patched nfs5.exe + nfs5.dll (+ its Glide driver):
#   recompile nfs5.dll -> run its DllMain on nfs5.exe (patches) -> synthesize relocations from
#   Porsche.exe -> discover -> generate C -> compile.  Output in build/ (derived from EA's and the
#   patch author's code: never commit or distribute).
# Run again after changing nfs5.ini (nfs5.dll patches the game according to it).
#   NFS_GAME=<dir>     the game folder (default: NFS PU/Need For Speed - Porsche Unleashed)
#   JOBS=<n>           compile at most n files at a time (default 12)
#   NFS_FROM_PORSCHE=1 make nfs5.exe's address tables from Porsche.exe and Ghidra's function list
#                      (ghidra/functions.tsv) instead of taking them from recomp/data/nfs5-1.06
# Progress for tools/builder: "PHASE <name>" when a part starts, "SUB <done> <total>" within it.
set -e
cd "$(dirname "$0")/.."
. tools/build_env.sh
PY=${PY:-tools/venv/bin/python}
GAME="${NFS_GAME:-NFS PU/Need For Speed - Porsche Unleashed}"
JOBS=${JOBS:-12}
DATA=recomp/data/nfs5-1.06
CFLAGS="-O2 -frounding-math -ffp-contract=off -Wall -Wno-unused-label -Wno-unused-variable -Wno-unused-function"

compile_dir() {   # gen_dir obj_dir
  rm -rf "$2"; mkdir -p "$2"; cp recomp/include/functable.h "$1/"
  n=0; total=$(ls "$1"/*.c | wc -l | tr -d ' ')
  for f in "$1"/*.c; do
    clang $CFLAGS -c -I recomp/include -I "$1" -o "$2/$(basename "$f" .c).o" "$f" 2>>"$2/errors.log" &
    n=$((n + 1)); [ $((n % JOBS)) = 0 ] && { wait; echo "SUB $n $total"; }
  done
  wait; echo "SUB $total $total"
  if [ -s "$2/errors.log" ]; then echo "COMPILER DIAGNOSTICS in $1:"; head -20 "$2/errors.log"; exit 1; fi
}

sum_of() { shasum -a 256 "$1" | cut -d' ' -f1; }
want() { grep " $1\$" $DATA/SHA256SUMS | cut -d' ' -f1; }
if [ "${NFS_FROM_PORSCHE:-0}" = 1 ]; then
  echo "== Porsche.exe discovery (reference for nfs5.exe)"
  [ -f recomp/discovered.json ] || $PY recomp/discover.py "$GAME/Porsche.exe" ghidra/functions.tsv recomp/discovered.json >/dev/null
else
  echo "== checking the game's code files (community patch 1.06)"
  for f in nfs5.exe nfs5.dll Drivers/glide3x/voodoo2z.dll; do
    [ "$(sum_of "$GAME/$f")" = "$(want "$f")" ] || { echo "$f is not the one from the community patch 1.06: install the patch over the game"; exit 1; }
  done
fi

echo "PHASE glide"
echo "== Glide driver (voodoo2z.dll)"
$PY recomp/discover.py "$GAME/Drivers/glide3x/voodoo2z.dll" - build/voodoo2z.json | grep -E "must be|functions:"
rm -rf build/gen_glide; $PY recomp/gen.py "$GAME/Drivers/glide3x/voodoo2z.dll" build/voodoo2z.json build/gen_glide glide | grep -E "cycles"
compile_dir build/gen_glide build/obj_glide

echo "PHASE dll"
echo "== nfs5.dll"
$PY recomp/discover.py "$GAME/nfs5.dll" - build/nfs5dll.json | grep -E "must be|functions:"
rm -rf build/gen_nfs5dll; $PY recomp/gen.py "$GAME/nfs5.dll" build/nfs5dll.json build/gen_nfs5dll nfs5dll | grep -E "cycles"
compile_dir build/gen_nfs5dll build/obj_nfs5dll

echo "PHASE extract"
echo "== extracting nfs5.dll's patches (a runtime build with nfs5.dll and without the game code)"
EXTRACT=1 JOBS=$JOBS runtime/build.sh
rm -rf build/patches; mkdir -p build/patches
NFS_EXE=nfs5.exe NFS_EXTRACT_PATCHES=build/patches/nfs5.bin NFS_LOGFILE=1 build/nfspu_extract "$GAME" 2>/dev/null || true
[ -s build/patches/nfs5.bin ] || { echo "patch extraction failed (see ~/Library/Logs/nfspu.log)"; exit 1; }

echo "PHASE tables"
echo "== relocations and entry points for nfs5.exe"
if [ "${NFS_FROM_PORSCHE:-0}" = 1 ]; then
  SRC_DISCOVERED=recomp/discovered.json GHIDRA_TSV=ghidra/functions.tsv \
    $PY recomp/synth_relocs.py "$GAME/Porsche.exe" "$GAME/nfs5.exe" build/nfs5_relocs.json build/patches/nfs5.bin | tail -3
  $PY recomp/nfs5_seeds.py "$GAME" build/patches/nfs5.bin build/nfs5_relocs_functions.tsv build/nfs5_patch_returns.txt
else
  [ "$(sum_of build/patches/nfs5.bin)" = "$(want patches.bin)" ] || {
    echo "nfs5.dll patched the game differently than expected: nfs5.ini needs ThrashDriver=nglide and CpuLimit=2000"; exit 1; }
  cp $DATA/relocs.json build/nfs5_relocs.json
  cp $DATA/relocs_functions.tsv build/nfs5_relocs_functions.tsv
  cp $DATA/patch_returns.txt build/nfs5_patch_returns.txt
  echo "tables from $DATA"
fi

echo "PHASE nfs5gen"
echo "== nfs5.exe"
export NFS_RELOCS=build/nfs5_relocs.json NFS_PATCH_OVERLAY=build/patches/nfs5.bin NFS_EXTERNAL=10000000-10009000 \
       NFS_SECONDARY_SEEDS=build/nfs5_patch_returns.txt
$PY recomp/discover.py "$GAME/nfs5.exe" build/nfs5_relocs_functions.tsv build/nfs5_discovered.json | grep -E "must be|functions:"
rm -rf build/gen_nfs5; $PY recomp/gen.py "$GAME/nfs5.exe" build/nfs5_discovered.json build/gen_nfs5 main | grep -E "cycles"
$PY recomp/embed_patches.py build/patches/nfs5.bin build/gen_nfs5/patch_check.c
echo "PHASE nfs5cc"
compile_dir build/gen_nfs5 build/obj_nfs5
echo "PHASE tso"
echo "== x86 memory order for the threaded code (files, sound, streams, movies, CRT)"
rm -rf build/gen_nfs5_tso; n=0
TSO=$($PY recomp/tso_select.py build/gen_nfs5 build/gen_nfs5_tso); total=$(echo $TSO | wc -w | tr -d ' ')
for f in $TSO; do
  clang $CFLAGS -DGUEST_TSO -c -I recomp/include -I build/gen_nfs5_tso -o build/obj_nfs5/$f.o build/gen_nfs5_tso/$f.c 2>>build/obj_nfs5/errors.log &
  n=$((n + 1)); [ $((n % 2)) = 0 ] && { wait; echo "SUB $n $total"; }
done
wait; echo "SUB $total $total"
[ ! -s build/obj_nfs5/errors.log ] || { head -20 build/obj_nfs5/errors.log; exit 1; }
unset NFS_RELOCS NFS_PATCH_OVERLAY NFS_EXTERNAL NFS_SECONDARY_SEEDS

echo "PHASE runtime"
echo "== runtime"
JOBS=$JOBS runtime/build.sh
