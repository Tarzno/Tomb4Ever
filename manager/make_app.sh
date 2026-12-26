#!/bin/zsh
# Builds Tomb4Ever.app: the manager, the engine and the libraries the engine needs, in one bundle.
#
#   manager/make_app.sh [output folder]        default: manager/build
#
#   T4P_ENGINE=<binary>   another engine than Tomb4Plus/build/TOMB4/tomb4ever-cli (its shaders/ beside it)
#   T4P_SDL2=<dylib> T4P_SDL3=<dylib>   other SDL libraries (both) than the SDL project's own, which tools/fetch_sdl.sh downloads once
#
# Layout (a signed bundle keeps code and data apart):
#   Contents/MacOS/Tomb4Ever                  the manager
#   Contents/Helpers/Tomb4Ever Game.app       the engine as a small app of its own, started by the manager as a child
#                                             process: its Contents/MacOS/tomb4ever-cli, the two SDL libraries in its
#                                             Contents/Frameworks, the icon - so a running game has a name and the icon
#                                             in the Dock, and macOS knows it for a game (Game Mode)
#     .../Frameworks/libSDL2-2.0.0.dylib      sdl2-compat; it opens SDL 3 itself as "@loader_path/libSDL3.dylib"
#     .../Frameworks/libSDL3.dylib
#   Contents/Resources/engine/shaders/metal   the engine's working directory: it reads shaders/metal/*.bin
#   Contents/Resources/manifests              the manifest library (manager/Resources/manifests, tools/collect_manifests.py)
#   Contents/Resources/splash                 the start-up pictures (manager/Resources/splash, tools/make_splash.sh)
#   Contents/Resources/fonts                  Cinzel for the words over them, with its licence (SIL OFL 1.1)
#   Contents/Resources/licences               LICENSE (GPL-3.0), THIRD_PARTY_NOTICES.md, ACKNOWLEDGEMENTS.txt: the License window
#   Contents/Resources/guide                  README.txt (the player's guide) and notes_index.json: the info pane's notes on a game
#   (The manifest generator is part of the program since log 1290: no Python in the bundle.)
#
# The bundle is put together in a fresh temporary folder and then mirrored into
# <output>/Tomb4Ever.app, so a file dropped from the bundle does not linger there. It is signed
# ad hoc ("-"): enough to run on this Mac; a release needs a Developer ID (plan, "Open").
set -eu
HERE="${0:A:h}"
ROOT="${HERE:h}"
OUT="${1:-$HERE/build}"
OUT="${OUT:A}"
APP="$OUT/Tomb4Ever.app"
ENGINE="${T4P_ENGINE:-$ROOT/Tomb4Plus/build/TOMB4/tomb4ever-cli}"
ENGINE="${ENGINE:A}"
VERSION="0.1.0"
MINIMUM="14.0"      # the oldest macOS: also in Package.swift and in Tomb4Plus/CMakeLists.txt; checked at the end

[[ -x "$ENGINE" ]] || { print -u2 "no engine at $ENGINE - build it first"; exit 1; }
[[ -d "${ENGINE:h}/shaders/metal" ]] || { print -u2 "no shaders/metal beside $ENGINE"; exit 1; }

print -r -- "== manager (swift build -c release)"
swift build -c release --package-path "$HERE"
MANAGER="$(swift build -c release --package-path "$HERE" --show-bin-path)/Tomb4Ever"
[[ -x "$MANAGER" ]] || { print -u2 "swift build left no $MANAGER"; exit 1; }

# The engine's SDL 2 (sdl2-compat) as the engine names it - Homebrew's, which it was built with. Into the app go the same libraries as
# the SDL project releases them: Homebrew's run only on the macOS they were built for, or later ones.
SDL2_NAME="$(otool -L "$ENGINE" | awk '/libSDL2/ {print $1; exit}')"
[[ -n "$SDL2_NAME" ]] || { print -u2 "the engine names no libSDL2"; exit 1; }
SDL2_FILE="${T4P_SDL2:-}"
SDL3_FILE="${T4P_SDL3:-}"
if [[ -z "$SDL2_FILE" || -z "$SDL3_FILE" ]]; then
    "$HERE/tools/fetch_sdl.sh" "$HERE/build/sdl"
    SDL2_FILE="$HERE/build/sdl/libSDL2-2.0.0.dylib"
    SDL3_FILE="$HERE/build/sdl/libSDL3.dylib"
fi
[[ -f "$SDL2_FILE" && -f "$SDL3_FILE" ]] || { print -u2 "no SDL libraries: '$SDL2_FILE' '$SDL3_FILE'"; exit 1; }

STAGE="$(mktemp -d -t tomb4ever-app)"
C="$STAGE/Tomb4Ever.app/Contents"
G="$C/Helpers/Tomb4Ever Game.app/Contents"
mkdir -p "$C/MacOS" "$G/MacOS" "$G/Frameworks" "$G/Resources" "$C/Resources/engine/shaders"

print -r -- "== bundle"
cp "$MANAGER" "$C/MacOS/Tomb4Ever"
cp "$ENGINE" "$G/MacOS/tomb4ever-cli"
cp "$SDL2_FILE" "$G/Frameworks/libSDL2-2.0.0.dylib"
cp "$SDL3_FILE" "$G/Frameworks/libSDL3.dylib"
chmod u+w "$G/MacOS/tomb4ever-cli" "$G/Frameworks/libSDL2-2.0.0.dylib" "$G/Frameworks/libSDL3.dylib"
# The debugger's notes go (they name the folders of the Mac it was built on); the functions' names stay, a crash report needs them.
strip -S "$C/MacOS/Tomb4Ever" "$G/MacOS/tomb4ever-cli" 2>/dev/null
cp -R "${ENGINE:h}/shaders/metal" "$C/Resources/engine/shaders/metal"
cp -R "$HERE/Resources/manifests" "$C/Resources/manifests"
# The start-up pictures (tools/make_splash.sh makes them from <project>/resources/images) and the font over them.
[[ -n "$(print -l "$HERE"/Resources/splash/*.jpg(N))" ]] || print -u2 "note: no pictures in $HERE/Resources/splash (manager/tools/make_splash.sh) - this app shows no start-up picture"
[[ -d "$HERE/Resources/splash" ]] && cp -R "$HERE/Resources/splash" "$C/Resources/splash"
cp -R "$HERE/Resources/fonts" "$C/Resources/fonts"
# The player's guide, for the notes on a game in the info pane: the project's README.txt and the list of which of its
# "GAME BY GAME" headings is about which game (Resources/guide/notes_index.json; a unit test keeps the two in step).
mkdir -p "$C/Resources/guide"
cp "$ROOT/README.txt" "$C/Resources/guide/README.txt"
cp "$HERE/Resources/guide/notes_index.json" "$C/Resources/guide/notes_index.json"
# The icon (manager/tools/make_icon.swift draws it; Resources/AppIcon.icns is its result, kept in the project).
[[ -f "$HERE/Resources/AppIcon.icns" ]] && cp "$HERE/Resources/AppIcon.icns" "$C/Resources/AppIcon.icns" && cp "$HERE/Resources/AppIcon.icns" "$G/Resources/AppIcon.icns"
# The License window's texts: the GPL, every notice, and the page of acknowledgements.
mkdir -p "$C/Resources/licences"
cp "$ROOT/Tomb4Plus/LICENSE" "$C/Resources/licences/LICENSE"
cp "$ROOT/Tomb4Plus/THIRD_PARTY_NOTICES.md" "$C/Resources/licences/THIRD_PARTY_NOTICES.md"
cp "$HERE/Resources/licences/ACKNOWLEDGEMENTS.txt" "$C/Resources/licences/ACKNOWLEDGEMENTS.txt"

# The engine finds SDL 2 in the bundle; SDL 2 loses its path into Homebrew's cellar.
install_name_tool -change "$SDL2_NAME" "@executable_path/../Frameworks/libSDL2-2.0.0.dylib" "$G/MacOS/tomb4ever-cli" 2>/dev/null
install_name_tool -id "@rpath/libSDL2-2.0.0.dylib" "$G/Frameworks/libSDL2-2.0.0.dylib" 2>/dev/null
install_name_tool -id "@rpath/libSDL3.dylib" "$G/Frameworks/libSDL3.dylib" 2>/dev/null
otool -l "$G/Frameworks/libSDL2-2.0.0.dylib" | awk '/LC_RPATH/ {r=1} r && /path / {print $2; r=0}' | while read -r rpath; do
    install_name_tool -delete_rpath "$rpath" "$G/Frameworks/libSDL2-2.0.0.dylib" 2>/dev/null
done

cat > "$C/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Tomb4Ever</string>
    <key>CFBundleDisplayName</key><string>Tomb4Ever</string>
    <key>CFBundleExecutable</key><string>Tomb4Ever</string>
    <key>CFBundleIconFile</key><string>AppIcon</string>
    <key>CFBundleIdentifier</key><string>io.github.tarzno.Tomb4Ever</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
    <key>CFBundleShortVersionString</key><string>$VERSION</string>
    <key>CFBundleVersion</key><string>$VERSION</string>
    <key>LSMinimumSystemVersion</key><string>$MINIMUM</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
    <key>NSHumanReadableCopyright</key><string>GPL-3.0. Based on Tomb4Plus by SaracenOne and TOMB4 by Troye.</string>
</dict>
</plist>
PLIST
print -n "APPL????" > "$C/PkgInfo"

# The engine's own small bundle: what the Dock and macOS show of a running game.
cat > "$G/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Tomb4Ever Game</string>
    <key>CFBundleDisplayName</key><string>Tomb4Ever Game</string>
    <key>CFBundleExecutable</key><string>tomb4ever-cli</string>
    <key>CFBundleIconFile</key><string>AppIcon</string>
    <key>CFBundleIdentifier</key><string>io.github.tarzno.Tomb4Ever.game</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
    <key>CFBundleShortVersionString</key><string>$VERSION</string>
    <key>CFBundleVersion</key><string>$VERSION</string>
    <key>LSMinimumSystemVersion</key><string>$MINIMUM</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
    <key>LSSupportsGameMode</key><true/>
    <key>GCSupportsGameMode</key><true/>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
    <key>NSHumanReadableCopyright</key><string>GPL-3.0. Based on Tomb4Plus by SaracenOne and TOMB4 by Troye.</string>
</dict>
</plist>
PLIST
print -n "APPL????" > "$G/PkgInfo"

# Mirror the staged bundle into place. --delete acts inside $APP only, and $APP is this name:
[[ "$APP" == */Tomb4Ever.app ]] || { print -u2 "refusing to write to $APP"; exit 1; }
# Never under a running copy: the app that is open would keep its old program and lose the files it reaches for
# (an open app has lost its engine this way). T4P_REPLACE_RUNNING=1 overrides.
if [[ -z "${T4P_REPLACE_RUNNING:-}" ]] && pgrep -f "^${APP:A}/Contents/MacOS/Tomb4Ever" > /dev/null; then
    print -u2 "$APP is running - quit it first (the new bundle is ready in $STAGE/Tomb4Ever.app; nothing was changed)"
    exit 3
fi
mkdir -p "$APP"
rsync -a --delete "$STAGE/Tomb4Ever.app/" "$APP/"

print -r -- "== sign (ad hoc)"
A="$APP/Contents"
GA="$A/Helpers/Tomb4Ever Game.app"
codesign --force --sign - "$GA/Contents/Frameworks/libSDL3.dylib" "$GA/Contents/Frameworks/libSDL2-2.0.0.dylib"
codesign --force --sign - "$GA"
codesign --force --sign - "$APP"
codesign --verify --deep --strict "$APP"

# The gate: nothing in the bundle may name a library outside the system.
print -r -- "== libraries named by the bundle's programs (outside /System and /usr/lib)"
bad=0
for f in "$A/MacOS/Tomb4Ever" "$GA/Contents/MacOS/tomb4ever-cli" "$GA/Contents/Frameworks/libSDL2-2.0.0.dylib" "$GA/Contents/Frameworks/libSDL3.dylib"; do
    otool -L "$f" | tail -n +2 | awk '{print $1}' | while read -r lib; do
        case "$lib" in
            /System/*|/usr/lib/*) ;;
            @rpath/*|@executable_path/*|@loader_path/*) print -r -- "  ${f:t}: $lib" ;;
            *) print -r -- "  ${f:t}: $lib   <-- OUTSIDE THE BUNDLE"; print bad >> "$STAGE/bad" ;;
        esac
    done
done
[[ -f "$STAGE/bad" ]] && { print -u2 "the bundle is not self-contained"; exit 1; }
# The second gate: nothing in it may ask for a newer macOS than Info.plist promises.
autoload -Uz is-at-least
for f in "$A/MacOS/Tomb4Ever" "$GA/Contents/MacOS/tomb4ever-cli" "$GA/Contents/Frameworks/libSDL2-2.0.0.dylib" "$GA/Contents/Frameworks/libSDL3.dylib"; do
    needs="$(otool -l "$f" | awk '/LC_BUILD_VERSION/ {r=1} r && /minos/ {print $2; exit}')"
    print -r -- "  ${f:t}: macOS $needs or later"
    [[ -n "$needs" ]] && is-at-least "$needs" "$MINIMUM" || { print -u2 "${f:t} needs macOS $needs, the app promises $MINIMUM"; exit 1; }
done
# The third: nothing in it may name the home folder of whoever built it.
if /usr/bin/grep -rlaF "$HOME/" "$APP"; then print -u2 "the files above name $HOME"; exit 1; fi
# The fourth: the engine starts with the libraries it has in there (no window; it only says which FFmpeg it would use).
(cd "$A/Resources/engine" && "$GA/Contents/MacOS/tomb4ever-cli" INFO=ffmpeg > /dev/null 2>&1) || { print -u2 "the engine does not start inside the bundle"; exit 1; }
print -r -- "== $APP  ($(du -sh "$APP" | cut -f1))"
