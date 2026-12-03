#!/bin/sh
# SDL3 for the deployment target in tools/build_env.sh: the release source, checked against Homebrew's
# checksum, built into build/deps/sdl3 (shared library, arm64).
set -e
cd "$(dirname "$0")/../.."
. tools/build_env.sh
V=3.4.22; SUM=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
mkdir -p build/deps/dl build/deps/src
T=build/deps/dl/SDL3-$V.tar.gz
[ -f "$T" ] || curl -sSL -o "$T" "https://github.com/libsdl-org/SDL/releases/download/release-$V/SDL3-$V.tar.gz"
echo "$SUM  $T" | shasum -a 256 -c -
tar -xzf "$T" -C build/deps/src
cmake -S build/deps/src/SDL3-$V -B build/deps/sdl-build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=$MACOSX_DEPLOYMENT_TARGET \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DCMAKE_INSTALL_PREFIX="$PWD/build/deps/sdl3" >/dev/null
# progress for tools/builder: "SUB <percent> 100"
cmake --build build/deps/sdl-build -j "${JOBS:-2}" |
  awk '/^\[ *[0-9]+%\]/ { match($0, /[0-9]+/); p = substr($0, RSTART, RLENGTH); if (p != l) { print "SUB " p " 100"; fflush(); l = p } }'
cmake --install build/deps/sdl-build >/dev/null
[ -f build/deps/sdl3/lib/libSDL3.0.dylib ] || { echo "SDL3 build failed"; exit 1; }
echo "built build/deps/sdl3 (macOS $MACOSX_DEPLOYMENT_TARGET)"
