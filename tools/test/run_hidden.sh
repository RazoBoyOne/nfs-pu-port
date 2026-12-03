#!/bin/bash
# Hidden, silent scripted run of the game (NFS_INJECT, default script 1: quick race on Auvergne, 7 opponents).
#   run_hidden.sh NAME SECONDS [ENV=value ...]
# Uses build/test/game (an APFS clone of the game folder), saves from build/test/saves (the profile the
# scripts expect), output in build/test/NAME (out.log; shots/ when NFS_SHOT=1). BIN=... picks the binary.
# Never starts while the user's game runs; stops if it starts.
cd "$(dirname "$0")/../.."
n=$1; t=$2; shift 2
B=${BIN:-$PWD/build/nfspu}; O=build/test/$n
pgrep -x nfspu >/dev/null && { echo "the game is running: not starting"; exit 1; }
[ -d build/test/game ] || cp -Rc "NFS PU/Need For Speed - Porsche Unleashed" build/test/game
[ -d build/test/saves ] || { echo "build/test/saves missing"; exit 1; }
rm -rf "${O:?}"; mkdir -p "$O/shots"; cp -R build/test/saves "$O/SaveData"
SHOT=(); for a in "$@"; do [ "$a" = NFS_SHOT=1 ] && SHOT=(NFS_SHOT="$PWD/$O/shots"); done
${WRAP} env NFS_INJECT=${NFS_INJECT:-1} NFS_USERDIR="$PWD/$O" "$@" "${SHOT[@]}" "$B" "$PWD/build/test/game" > "$O/out.log" 2>&1 &
P=$!
for ((i = 0; i < t; i++)); do sleep 1; kill -0 $P 2>/dev/null || { echo "exited early"; break; }
  pgrep -x nfspu | grep -qv "^$P$" && { echo "the user started the game: stopped"; break; }; done
kill -9 $P 2>/dev/null; wait $P 2>/dev/null
echo "$n: $(ls "$O/shots" | wc -l | tr -d ' ') shots"
