#!/usr/bin/env bash
# Build-time helper only. Run at the repository root in Linux, e.g.
# bash tools/fetch-modules.sh linux-x64 build/bin/modules /tmp/ml/stems
# Windows and Mac targets: win-x64, osx-universal2.
set -euo pipefail
platform=${1:?linux-x64, win-x64 or osx-universal2}
dst=${2:?module output directory}
cache=${3:-.tools/stems}
mkdir -p "$cache" "$dst"
cache=$(cd "$cache";pwd)
dst=$(cd "$dst";pwd)
version=1.23.2
name=onnxruntime-$platform-$version
case "$platform" in
  linux-x64) ext=tgz; hash=1fa4dcaef22f6f7d5cd81b28c2800414350c10116f5fdd46a2160082551c5f9b ;;
  win-x64) ext=zip; hash=0b38df9af21834e41e73d602d90db5cb06dbd1ca618948b8f1d66d607ac9f3cd ;;
  osx-universal2) ext=tgz; hash=49ae8e3a66ccb18d98ad3fe7f5906b6d7887df8a5edd40f49eb2b14e20885809 ;;
  *) exit 2 ;;
esac
verify(){
  local sum
  sum=$(sha256sum "$1")
  [[ "${sum:0:64}" = "$2" ]] || { echo "SHA-256 mismatch for $1" >&2; exit 1; }
}
fetch(){
  if [[ ! -f "$1" ]]; then
    curl -fsSL --retry 3 "$2" -o "$1.part"
    verify "$1.part" "$3"
    mv "$1.part" "$1"
  fi
  verify "$1" "$3"
}
fetch "$cache/$name.$ext" "https://github.com/microsoft/onnxruntime/releases/download/v$version/$name.$ext" "$hash"
if [[ ! -d "$cache/$name/lib" ]]; then
  if [[ $ext = zip ]]; then
    unzip -q "$cache/$name.zip" -d "$cache"
  else
    tar -xf "$cache/$name.tgz" -C "$cache"
  fi
fi
model=htdemucs_6s_fp16weights.onnx
fetch "$cache/$model" "https://huggingface.co/StemSplitio/htdemucs-6s-onnx/resolve/49df9b6989cf2150840ea65b0bef77a2e471b678/$model" 7ce55792e2231c93fbf92de95f5fd5b3a5e6c89f7db690dfd693e8f1dce56869
if [[ ! -f "$dst/htdemucs6-fft.onnx" ]];then
  node tools/prepare-model.mjs "$cache/$model" "$dst/htdemucs6-fft.onnx"
fi
verify "$dst/htdemucs6-fft.onnx" 3a855dbbf46557a5adc22d6ccbc7132f789620827a3661cbe04f23369ecf64ce
case "$platform" in
  linux-x64) cp -L "$cache/$name/lib"/{libonnxruntime.so,libonnxruntime_providers_shared.so} "$dst/" ;;
  win-x64) cp "$cache/$name/lib"/{onnxruntime.dll,onnxruntime_providers_shared.dll} "$dst/" ;;
  osx-universal2) echo "Use ORT_MAC=$cache/$name/lib/libonnxruntime.dylib when packaging" ;;
esac
