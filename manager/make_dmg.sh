#!/bin/zsh
# Builds the app and packs it into the disk image of a release, dist/Tomb4Ever-<version>-macos-arm64.dmg (0.1.0 -> 0.1; no spaces, which GitHub
# turns into dots): a window with the picture of tools/dmg_window.swift, the app beside a shortcut to Applications.
#
#   manager/make_dmg.sh [output folder]        default: dist
#
#   T4P_ENGINE=<binary>   as in make_app.sh. The app is built in a folder of its own: manager/build/Tomb4Ever.app is not touched.
#
# Finder lays the window out itself (by osascript), so a Finder window opens for a few seconds, and macOS may ask once whether Terminal may
# control Finder. What Finder stores depends on its settings of the moment: it is checked afterwards, and icons it moved are put back.
set -euo pipefail
HERE="${0:A:h}"
OUT="${1:-${HERE:h}/dist}"
OUT="${OUT:A}"
VOLUME="Tomb4Ever"
APP="Tomb4Ever.app"
[[ -e "/Volumes/$VOLUME" ]] && { print -u2 "a volume named $VOLUME is mounted - eject it first"; exit 1; }
eval "$(swift "$HERE/tools/dmg_window.swift" --layout)"

# Under /tmp: Finder notes the path of the writable image beside the picture, and that note ships.
WORK="$(mktemp -d /tmp/tomb4ever-dmg.XXXXXX)"
MOUNT=""
cleanup() {
    [[ -n "$MOUNT" ]] && hdiutil detach "$MOUNT" -quiet -force 2>/dev/null || true
    [[ "$WORK" == /tmp/tomb4ever-dmg.?????? ]] && rm -rf "$WORK"
}
trap cleanup EXIT

mkdir "$WORK/app"
"$HERE/make_app.sh" "$WORK/app"
VERSION="$(/usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" "$WORK/app/$APP/Contents/Info.plist")"
[[ "$VERSION" == *.*.0 ]] && VERSION="${VERSION%.0}"
DMG="$OUT/Tomb4Ever-$VERSION-macos-arm64.dmg"

print -r -- "== disk image"
# The picture for plain and for Retina displays, in one file.
swift "$HERE/tools/dmg_window.swift" "$WORK/background.png" 1
swift "$HERE/tools/dmg_window.swift" "$WORK/background@2x.png" 2
STAGE="$WORK/stage"
mkdir -p "$STAGE/.background"
tiffutil -cathidpicheck "$WORK/background.png" "$WORK/background@2x.png" -out "$STAGE/.background/background.tiff" 2>/dev/null
ditto "$WORK/app/$APP" "$STAGE/$APP"
ln -s /Applications "$STAGE/Applications"

# A writable image first: the window's layout is stored inside the volume.
SIZE=$(( $(du -sm "$STAGE" | cut -f1) + 20 ))
hdiutil create -quiet -srcfolder "$STAGE" -volname "$VOLUME" -fs HFS+ -format UDRW -size "${SIZE}m" "$WORK/rw.dmg"
MOUNT="$(hdiutil attach "$WORK/rw.dmg" -readwrite -noverify -noautoopen 2>/dev/null | awk -F'\t' '/\/Volumes\// { print $NF }')"
cp "$HERE/Resources/AppIcon.icns" "$MOUNT/.VolumeIcon.icns"
SetFile -a C "$MOUNT"

# The window is set up and opened again BEFORE the icons are placed: the first time it is opened after a change, Finder (seen on macOS 27) moves
# every icon 36 points down. The hidden files get places below the picture, for a Finder that shows them.
osascript <<OSA
tell application "Finder"
    tell disk "$VOLUME"
        open
        delay 1
        set current view of container window to icon view
        set toolbar visible of container window to false
        set statusbar visible of container window to false
        try
            set pathbar visible of container window to false
        end try
        set the bounds of container window to {200, 120, $((200 + WIN_W)), $((120 + WIN_H + 28))}
        set viewOptions to the icon view options of container window
        set arrangement of viewOptions to not arranged
        set icon size of viewOptions to $ICON
        set text size of viewOptions to $TEXT
        set label position of viewOptions to bottom
        set shows icon preview of viewOptions to true
        set shows item info of viewOptions to false
        set background picture of viewOptions to file ".background:background.tiff"
        close
        open
        delay 1
        set position of item "$APP" of container window to {$APP_X, $APP_Y}
        set position of item "Applications" of container window to {$APPS_X, $APPS_Y}
        set k to 0
        repeat with hiddenName in {".background", ".VolumeIcon.icns", ".fseventsd", ".Trashes"}
            try
                set position of item hiddenName of container window to {$APP_X + 140 * k, $HIDDEN_Y}
            end try
            set k to k + 1
        end repeat
        close
        open
        delay 1
        set the bounds of container window to {200, 120, $((200 + WIN_W)), $((120 + WIN_H + 28))}
        update without registering applications
        delay 2
        close
    end tell
end tell
OSA
# Finder writes the layout when it likes: wait for it.
for i in {1..20}; do [[ -s "$MOUNT/.DS_Store" ]] && break; sleep 0.5; done
[[ -s "$MOUNT/.DS_Store" ]] || { print -u2 "Finder did not save the window's layout"; exit 1; }
# Once more: Finder's "update" can take the volume's icon away.
cp "$HERE/Resources/AppIcon.icns" "$MOUNT/.VolumeIcon.icns"
SetFile -a C "$MOUNT"
sync
hdiutil detach "$MOUNT" -quiet
MOUNT=""

# What did Finder store? Looked at (and put right) where Finder does not look.
mkdir "$WORK/mnt"
hdiutil attach "$WORK/rw.dmg" -readwrite -noverify -noautoopen -nobrowse -mountpoint "$WORK/mnt" -quiet 2>/dev/null
MOUNT="$WORK/mnt"
swift "$HERE/tools/dmg_window.swift" --check "$MOUNT" --fix
[[ -d "$MOUNT/.fseventsd" ]] && rm -rf "$MOUNT/.fseventsd"
codesign --verify --deep --strict "$MOUNT/$APP"
if /usr/bin/grep -rlaF "$HOME/" "$MOUNT"; then print -u2 "the files above name $HOME"; exit 1; fi
sync
hdiutil detach "$MOUNT" -quiet
MOUNT=""

mkdir -p "$OUT"
hdiutil convert -quiet "$WORK/rw.dmg" -format ULMO -ov -o "$DMG"
hdiutil verify -quiet "$DMG"
print -r -- "== $DMG  ($(du -h "$DMG" | cut -f1 | tr -d ' '))"
shasum -a 256 "$DMG"
