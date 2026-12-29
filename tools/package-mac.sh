#!/usr/bin/env bash
# Package the outputs of mac-cross.sh and build-converter.sh in a universal .app.
# Run from the repository root. Base paths are documented in docs/BUILD.md.
set -euo pipefail
base=$(cd "$1";pwd)
mkdir -p "$2"
out=$(cd "$2";pwd)
root="$PWD"
: "${SDL_FRAMEWORK:?Path to SDL3.framework}"
: "${CODESIGN:=rcodesign}"
: "${MODEL:=$root/build/bin/modules/htdemucs6-fft.onnx}"
: "${ORT_MAC:=$base/stems/onnxruntime-osx-universal2-1.23.2/lib/libonnxruntime.dylib}"
temp=$(mktemp -d "$out/.mac.XXXXXX")
app="$temp/MasterLab.app"
contents="$app/Contents"
bin="$contents/MacOS"
fw="$contents/Frameworks"
res="$contents/Resources"
sdl="$fw/SDL3.framework"
mkdir -p "$bin" "$res" "$sdl/Versions/A"
cp installer/Info.plist "$contents/"
cp -R assets licenses "$res/"
cp installer/MasterLab.icns "$res/"
mkdir -p "$res/assets/modules" "$res/ru.lproj" "$res/en.lproj"
echo '"NSMicrophoneUsageDescription" = "MasterLab использует выбранный аудиовход при записи дорожки.";' > "$res/ru.lproj/InfoPlist.strings"
echo '"NSMicrophoneUsageDescription" = "MasterLab uses the selected audio input when you record a track.";' > "$res/en.lproj/InfoPlist.strings"
cp "$MODEL" "$res/assets/modules/htdemucs6-fft.onnx"
cp "$ORT_MAC" "$fw/libonnxruntime.dylib"
cp -R "$SDL_FRAMEWORK/Versions/A/Resources" "$SDL_FRAMEWORK/Versions/A/SDL3" "$sdl/Versions/A/"
ln -s A "$sdl/Versions/Current"
ln -s Versions/Current/Resources "$sdl/Resources"
ln -s Versions/Current/SDL3 "$sdl/SDL3"
for f in MasterLab MasterLabHost MasterLabCtl libmp3lame.dylib; do
  d="$bin"
  if [[ "$f" == *.dylib ]];then d="$fw";fi
  node tools/universal.mjs "$base/app-x86_64/$f" "$base/app-aarch64/$f" "$d/$f"
done
node tools/universal.mjs "$base/ff-mac-x64/ffmpeg" "$base/ff-mac-arm64/ffmpeg" "$bin/ffmpeg"
chmod 755 "$fw"/*.dylib "$sdl/Versions/A/SDL3"
"$CODESIGN" sign "$app"
for f in "$bin"/* "$fw"/*.dylib "$sdl/Versions/A/SDL3";do
  "$CODESIGN" print-signature-info "$f" >"$temp/last.txt"
  test -s "$temp/last.txt"
  file "$f"
done
cd "$temp"
zip -qry MasterLab-2.0.0-macOS-Universal.zip MasterLab.app
mv -f MasterLab-2.0.0-macOS-Universal.zip "$out/"
echo "Test copy remains at $app"
