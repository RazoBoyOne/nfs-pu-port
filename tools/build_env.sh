# Sourced by the build scripts: the oldest macOS the build runs on, and the SDL3 to build with.
# MACOSX_DEPLOYMENT_TARGET is read by clang and ld. SDL3 from Homebrew requires the macOS it was built on,
# so tools/deps/build_sdl3.sh builds SDL3 into build/deps/sdl3 for this target (Homebrew's is the fallback).
export MACOSX_DEPLOYMENT_TARGET=13.0
if [ -f build/deps/sdl3/lib/libSDL3.0.dylib ]; then SDL_PREFIX="$PWD/build/deps/sdl3"; else SDL_PREFIX="$(brew --prefix sdl3)"; fi
