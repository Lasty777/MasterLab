#!/usr/bin/env bash
# Usage: bash tools/package-linux.sh build/bin out/linux
set -euo pipefail
bin=$(cd "$1"; pwd)
mkdir -p "$2"
out=$(cd "$2"; pwd)
work=$(mktemp -d "$out/.linux.XXXXXX")
root="$work/debian"
dest="$work/MasterLab"
mkdir -p "$root"/{DEBIAN,opt,usr/share/{applications,mime/packages,icons/hicolor/256x256/apps}} "$dest/modules"
cp "$bin"/{MasterLab,MasterLabHost,MasterLabCtl,ffmpeg,libmp3lame.so} "$dest/"
cp -L "$bin"/modules/{htdemucs6-fft.onnx,libonnxruntime.so,libonnxruntime_providers_shared.so} "$dest/modules/"
cp -R assets licenses "$dest/"
strip --strip-unneeded "$dest/MasterLab" "$dest/MasterLabHost" "$dest/MasterLabCtl" "$dest/libmp3lame.so"
chmod 755 "$dest"/{MasterLab,MasterLabHost,MasterLabCtl,ffmpeg}
chmod 644 "$dest"/{licenses,assets,modules}/* "$dest"/libmp3lame.so
for file in "$dest"/{MasterLab,MasterLabHost,MasterLabCtl,ffmpeg,libmp3lame.so} "$dest"/modules/libonnxruntime.so; do
  echo "$file"
  readelf --version-info "$file" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1
  if ldd "$file" | grep 'not found'; then exit 1;fi
done
tar -C "$work" --owner=0 --group=0 -czf "$out/MasterLab-2.0.0-Linux-x86_64.tar.gz" MasterLab
mv "$dest" "$root/opt/masterlab"
cp installer/masterlab.desktop "$root/usr/share/applications/studio.masterlab.Desktop.desktop"
cp assets/masterlab.png "$root/usr/share/icons/hicolor/256x256/apps/studio.masterlab.Desktop.png"
cp installer/masterlab.xml "$root/usr/share/mime/packages/"
size=$(du -sk "$root" | cut -f1)
cat > "$root/DEBIAN/control" <<CONTROL
Package: masterlab-studio
Version: 2.0.0
Architecture: amd64
Priority: optional
Section: sound
Maintainer: MasterLab <masterlab@localhost>
Installed-Size: $size
Depends: libc6 (>= 2.35), libstdc++6 (>= 12), libgcc-s1, libx11-6, libxext6, libasound2 | libasound2t64, libpulse0 | libasound2 | libasound2t64
Recommends: libgl1, libxcursor1, libxfixes3, libxi6, libxrandr2, xdg-utils, zenity, libpulse0
Description: MasterLab audio recording, mixing and mastering studio
 Multitrack audio and MIDI workstation with VST 2 and VST 3 hosting.
CONTROL
chmod -R u+rwX,go+rX,go-w "$root"
dpkg-deb --build --root-owner-group -Zxz -z3 --threads-max=2 "$root" "$out/masterlab-studio_2.0.0_amd64.deb"
dpkg-deb --info "$out/masterlab-studio_2.0.0_amd64.deb"
echo "Test copy remains at $root/opt/masterlab"
