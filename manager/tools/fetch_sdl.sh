#!/bin/zsh
# The two SDL libraries inside the app, as the SDL project itself releases them: they run on macOS 11 and later, while
# Homebrew builds its own for the macOS of the Mac it is installed on.
#
#   manager/tools/fetch_sdl.sh <folder>       leaves libSDL2-2.0.0.dylib (sdl2-compat) and libSDL3.dylib there, Apple silicon only
#
# Fixed versions, each checked against the SHA-256 that GitHub gives for it. Nothing is downloaded when the folder has them
# already. For another version: change the lines below and Tomb4Plus/THIRD_PARTY_NOTICES.md (section 4) together.
set -eu
SDL3_VERSION=3.4.22
SDL3_SHA=9f5e89a9280b25ed82fc74f647d56fc75e5aac10da3e79851db43c9725365231
SDL2_VERSION=2.32.76
SDL2_SHA=29083527ded9b0db92dee14f79bf5dbd3f4c9495b87b02310ba5996ec8a4c9d7
[[ $# == 1 ]] || { print -u2 "usage: $0 <folder>"; exit 2; }
OUT="${1:A}"
WANTED="SDL $SDL3_VERSION $SDL3_SHA, sdl2-compat $SDL2_VERSION $SDL2_SHA"
if [[ -f "$OUT/VERSIONS" && "$(<"$OUT/VERSIONS")" == "$WANTED" && -f "$OUT/libSDL2-2.0.0.dylib" && -f "$OUT/libSDL3.dylib" ]]; then exit 0; fi

WORK="$(mktemp -d -t tomb4ever-sdl)"
MOUNTED=()
finish() { local m; for m in $MOUNTED; do hdiutil detach -quiet "$m" 2>/dev/null || true; done }
trap finish EXIT
get() { # <address> <sha-256> <name>: downloads, checks and opens a disk image; it is then at $WORK/<name>
    curl -fsSL -o "$WORK/$3.dmg" "$1" || { print -u2 "cannot download $1"; exit 1; }
    [[ "$(shasum -a 256 "$WORK/$3.dmg" | cut -d' ' -f1)" == "$2" ]] || { print -u2 "$1 is not the file it should be (SHA-256)"; exit 1; }
    mkdir "$WORK/$3"
    hdiutil attach -quiet -nobrowse -readonly -mountpoint "$WORK/$3" "$WORK/$3.dmg" || { print -u2 "cannot open $3.dmg"; exit 1; }
    MOUNTED+=("$WORK/$3")
}
print -r -- "== SDL $SDL3_VERSION and sdl2-compat $SDL2_VERSION from github.com/libsdl-org"
get "https://github.com/libsdl-org/SDL/releases/download/release-$SDL3_VERSION/SDL3-$SDL3_VERSION.dmg" $SDL3_SHA sdl3
get "https://github.com/libsdl-org/sdl2-compat/releases/download/release-$SDL2_VERSION/sdl2-compat-$SDL2_VERSION.dmg" $SDL2_SHA sdl2
mkdir -p "$OUT"
lipo "$WORK/sdl3/SDL3.xcframework/macos-arm64_x86_64/SDL3.framework/Versions/A/SDL3" -thin arm64 -output "$OUT/libSDL3.dylib"
lipo "$WORK/sdl2/SDL2.framework/Versions/A/SDL2" -thin arm64 -output "$OUT/libSDL2-2.0.0.dylib"
print -rn -- "$WANTED" > "$OUT/VERSIONS"
