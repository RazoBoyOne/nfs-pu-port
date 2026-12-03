#!/bin/sh
# Link the runtime with the recompiled game objects (build/obj_* from recomp/build_nfs5.sh) -> build/nfspu.
# EXTRACT=1: link without the game code instead (tools/builder/extract_stub.c) -> build/nfspu_extract, which
# only extracts nfs5.dll's patches (recomp/build_nfs5.sh needs them before it can generate the game code).
# JOBS=<n>: compile at most n files at a time (default: all at once).
set -e
cd "$(dirname "$0")/.."
. tools/build_env.sh
CFLAGS="-O2 -g -frounding-math -ffp-contract=off -Wall -Wno-unused-function -Wno-unused-variable -Wunguarded-availability-new"
JOBS=${JOBS:-64}
rm -rf build/rt; mkdir -p build/rt
n=0; total=$(ls runtime/*.c runtime/*.m | wc -l | tr -d ' ')
for f in runtime/*.c; do
  clang $CFLAGS -c -I recomp/include -I runtime -I "$SDL_PREFIX/include" -o build/rt/$(basename $f .c).o $f &
  n=$((n + 1)); [ $((n % JOBS)) = 0 ] && { wait; echo "SUB $n $total"; }
done
for f in runtime/*.m; do
  clang -O2 -g -fobjc-arc -Wunguarded-availability-new -Wall -Wno-unused-function -Wno-unused-variable -c -I runtime -I "$SDL_PREFIX/include" -o build/rt/$(basename $f .m)_m.o $f &
  n=$((n + 1)); [ $((n % JOBS)) = 0 ] && { wait; echo "SUB $n $total"; }
done
wait; echo "SUB $total $total"
if [ "${EXTRACT:-0}" = 1 ]; then
  clang $CFLAGS -c -I recomp/include -o build/rt_extract_stub.o tools/builder/extract_stub.c
  GAME_OBJS="build/rt_extract_stub.o"; OUT=build/nfspu_extract
else
  GAME_OBJS="build/obj_nfs5/*.o"; OUT=build/nfspu
fi
clang -o $OUT build/rt/*.o $GAME_OBJS build/obj_glide/*.o build/obj_nfs5dll/*.o -framework OpenGL -framework Metal -framework QuartzCore -framework Foundation -framework IOKit -framework CoreFoundation -framework CoreText -framework CoreGraphics -lobjc -L"$SDL_PREFIX/lib" -lSDL3 -Wl,-rpath,"$SDL_PREFIX/lib"
echo "built $OUT"
