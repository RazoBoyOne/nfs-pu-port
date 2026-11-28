#!/bin/sh
# Coverage build: build/gen_nfs5 with a cov_hit() call at every function entry -> build/nfspu_cov
set -e
cd "$(dirname "$0")/../.."
rm -rf build/gen_cov build/obj_cov; mkdir -p build/gen_cov build/obj_cov
cp build/gen_nfs5/*.h build/gen_cov/
for f in build/gen_nfs5/*.c; do
  sed -E 's/^void f_([0-9a-f]{8})\(CPU \*c\) \{$/void cov_hit(uint32_t); void f_\1(CPU *c) { cov_hit(0x\1u);/' "$f" > build/gen_cov/$(basename $f)
done
CFLAGS="-O2 -frounding-math -ffp-contract=off -w"
n=0
for f in build/gen_cov/*.c; do
  nice -n 10 clang $CFLAGS -c -I recomp/include -I build/gen_cov -o build/obj_cov/$(basename $f .c).o $f &
  n=$((n + 1)); [ $((n % 4)) = 0 ] && wait
done
clang -O2 -c -o build/obj_cov/zz_cov.o tools/cov/cov.c
wait
[ -d build/rt ] || runtime/build.sh
clang -o build/nfspu_cov build/rt/*.o build/obj_cov/*.o build/obj_glide/*.o build/obj_nfs5dll/*.o -framework OpenGL -framework IOKit -framework CoreFoundation -framework CoreText -framework CoreGraphics -lobjc -L/opt/homebrew/opt/sdl3/lib -lSDL3 -Wl,-rpath,/opt/homebrew/opt/sdl3/lib
echo "built build/nfspu_cov"
