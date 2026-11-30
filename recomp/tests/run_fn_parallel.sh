#!/bin/sh
# Function-level differential test of the game as it runs (nfs5.exe with nfs5.dll's patches) on N cores.
# usage: run_fn_parallel.sh [N] [trials] [seed] [timeout_s] [obj_dir]   -> build/fn/K.jsonl, then fn_report.py
cd "$(dirname "$0")/../.."
N=${1:-2}; TRIALS=${2:-4}; SEED=${3:-7}; TO=${4:-10}; OBJ=${5:-build/obj_nfs5}
EXE="NFS PU/Need For Speed - Porsche Unleashed/nfs5.exe"
export NFS_PATCH_OVERLAY=build/patches/nfs5.bin
mkdir -p build/fn
k=0
while [ $k -lt $N ]; do
  FNSHARD="$k/$N" nice -n 10 tools/venv/bin/python -u recomp/tests/run_fn.py "$EXE" build/nfs5_discovered.json "$OBJ" $TRIALS 0 $SEED $TO build/fn/$k.jsonl &
  k=$((k + 1))
done
wait
tools/venv/bin/python recomp/tests/fn_report.py build/fn/*.jsonl
