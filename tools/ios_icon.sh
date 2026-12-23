#!/bin/sh
# Makes the iPad app's icons from a picture: ios_icon.sh PICTURE APP_DIR
# A picture that isn't square is cropped to its middle. macOS only (sips).
set -eu
picture=$1 app=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
sips -s format png "$picture" --out "$tmp/in.png" >/dev/null
w=$(sips -g pixelWidth "$tmp/in.png" | awk 'END { print $2 }')
h=$(sips -g pixelHeight "$tmp/in.png" | awk 'END { print $2 }')
side=$w
[ "$h" -lt "$w" ] && side=$h
sips -c "$side" "$side" "$tmp/in.png" >/dev/null
# Info.plist.in's CFBundleIconFiles: the size in points, @2x twice that.
for icon in AppIcon20x20@2x~ipad:40 AppIcon29x29@2x~ipad:58 AppIcon40x40@2x~ipad:80 \
            AppIcon76x76@2x~ipad:152 AppIcon83.5x83.5@2x~ipad:167; do
    sips -z "${icon#*:}" "${icon#*:}" "$tmp/in.png" --out "$app/${icon%:*}.png" >/dev/null
done
