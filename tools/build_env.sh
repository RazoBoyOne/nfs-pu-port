# Sourced by the build scripts: the oldest macOS the build runs on, and the SDL3 to build with.
# MACOSX_DEPLOYMENT_TARGET is read by clang and ld. SDL3 from Homebrew requires the macOS it was built on,
# so tools/deps/build_sdl3.sh builds SDL3 into build/deps/sdl3 for this target. Homebrew's SDL3 is used only
# when that build is missing and Homebrew is installed (developers); a player's Mac needs no Homebrew.
export MACOSX_DEPLOYMENT_TARGET=13.0
SDL_PREFIX="$PWD/build/deps/sdl3"
if [ ! -f "$SDL_PREFIX/lib/libSDL3.0.dylib" ] && command -v brew >/dev/null 2>&1 && brew --prefix sdl3 >/dev/null 2>&1; then
  SDL_PREFIX="$(brew --prefix sdl3)"
fi
