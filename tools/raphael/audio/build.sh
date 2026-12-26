#!/bin/sh
# Build the SweetAudio HAL plugin bundle for iOS 18 arm64e.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$HERE/SweetAudio.driver}
SDK=$(xcrun --sdk iphoneos --show-sdk-path)
rm -rf "$OUT"
mkdir -p "$OUT"
cp "$HERE/SweetAudio-Info.plist" "$OUT/Info.plist"
xcrun --sdk iphoneos clang -arch arm64e -O2 -Wall -Wextra -bundle \
    -isysroot "$SDK" -miphoneos-version-min=15.0 \
    -framework CoreFoundation -framework CoreAudio \
    -o "$OUT/SweetAudio" "$HERE/SweetAudio.c"
codesign -s - --force "$OUT/SweetAudio"
echo "built $OUT"
