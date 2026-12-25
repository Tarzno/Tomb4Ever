#!/bin/zsh
# The start-up pictures of the app: every picture in <project>/resources/images (2688 x 1792 PNG,
# 54 MB together) as a JPEG 1920 pixels wide in manager/Resources/splash/NN.jpg - what the bundle carries.
#
#   manager/tools/make_splash.sh [folder with pictures]        default: <project>/resources/images
#
# Run it again when a picture is added or replaced. It writes only into manager/Resources/splash,
# and only files named NN.jpg; a picture that is no longer in the source folder keeps its JPEG until
# that is removed by hand.
set -eu
HERE="${0:A:h}"
MANAGER="${HERE:h}"
SOURCE="${1:-${MANAGER:h}/resources/images}"
OUT="$MANAGER/Resources/splash"
[[ -d "$SOURCE" ]] || { print -u2 "no folder $SOURCE"; exit 1; }
mkdir -p "$OUT"
n=0
for picture in "$SOURCE"/*.(png|PNG|jpg|JPG|jpeg|JPEG|tif|tiff|heic)(N); do
    n=$((n + 1))
    target="$OUT/$(printf %02d $n).jpg"
    sips -Z 1920 -s format jpeg -s formatOptions 82 "$picture" --out "$target" > /dev/null
    print -r -- "${picture:t} -> ${target:t} ($(du -h "$target" | cut -f1 | tr -d ' '))"
done
(( n > 0 )) || { print -u2 "no picture in $SOURCE"; exit 1; }
print -r -- "$n pictures, $(du -sh "$OUT" | cut -f1 | tr -d ' ') in $OUT"
