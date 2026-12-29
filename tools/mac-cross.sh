#!/usr/bin/env bash
# Optional SDK-free cross build for macOS. Run at the repository root.
# Supply the universal macOS SDL3.framework and the path to Zig 0.15.2.
set -euo pipefail
arch="$1"
work="$2"
root="$PWD"
mkdir -p "$work"/{include,obj,libs}
ln -sfn "$SDL_FRAMEWORK/Headers" "$work/include/SDL3"
lame="$work/libs/lame-3.100"
flac="$work/libs/flac-1.5.0"
if [ ! -f "$lame/README" ]; then tar -xf third_party/packages/lame-3.100.tar.gz -C "$work/libs";fi
if [ ! -f "$flac/CMakeLists.txt" ]; then tar -xf third_party/packages/flac-1.5.0.tar.gz -C "$work/libs";fi
target=(-target "$arch-macos.12.0" -O2 -DNDEBUG -ffunction-sections -fdata-sections -fno-sanitize=all)
inc=(-I"$work/include" -Ithird_party -Ithird_party/imgui -Ithird_party/imgui/backends -Isrc -I"$flac/include" -I"$lame/include" -DMA_NO_DEVICE_IO -DFLAC__NO_DLL -DIMGUI_DISABLE_DEMO_WINDOWS)
cpp=("$ZIG" c++ "${target[@]}" -std=c++20 "${inc[@]}")
cc=("$ZIG" cc "${target[@]}" -w)
if [ ! -f "$work/libmp3lame.dylib" ] || [ "$0" -nt "$work/libmp3lame.dylib" ]; then
  "${cc[@]}" -DHAVE_CONFIG_H -Itools/lame -I"$lame/include" -I"$lame/libmp3lame" -fno-strict-aliasing -shared "$lame"/libmp3lame/*.c -o "$work/libmp3lame.dylib" -Wl,-headerpad,0x1000 -install_name @rpath/libmp3lame.dylib
fi
objects=()
for f in bitmath bitreader bitwriter cpu crc fixed float format lpc md5 memory metadata_iterators metadata_object stream_decoder stream_encoder stream_encoder_framing window; do
  obj="$work/obj/flac-$f.o"
  if [ ! -f "$obj" ] || [ tools/mac-config/config.h -nt "$obj" ]; then
    "${cc[@]}" -DHAVE_CONFIG_H -Itools/mac-config -I"$flac/include" -I"$flac/src/libFLAC/include" -c "$flac/src/libFLAC/$f.c" -o "$obj"
  fi
  objects+=("$obj")
done
if [ ! -f "$work/obj/miniaudio.o" ] || [ src/audio/ma.h -nt "$work/obj/miniaudio.o" ]; then
  "${cc[@]}" "${inc[@]}" -c src/audio/miniaudio.c -o "$work/obj/miniaudio.o"
fi
objects+=("$work/obj/miniaudio.o")
host=()
controller=()
newest=$(find src -name '*.hpp' -printf '%T@ %p\n' | sort -rn | head -1 | cut -d' ' -f2-)
for file in src/common.cpp src/host/*.cpp third_party/imgui/{imgui,imgui_draw,imgui_tables,imgui_widgets,backends/imgui_impl_sdl3,backends/imgui_impl_sdlrenderer3}.cpp src/audio/*.cpp src/control/*.cpp src/ui/*.cpp src/*.cpp; do
  [ -f "$file" ] || continue
  obj="$work/obj/${file//\//-}.o"
  if [ ! -f "$obj" ] || [ "$file" -nt "$obj" ] || [[ "$file" == src/* && "$newest" -nt "$obj" ]]; then
    echo "$arch $file"
    "${cpp[@]}" -c "$file" -o "$obj"
  fi
  case "$file" in
    src/common.cpp|src/host/client.cpp|src/host/ipc.cpp)
      if [[ " ${host[*]} " != *" $obj "* ]]; then host+=("$obj");objects+=("$obj");controller+=("$obj");fi;;
    src/host/*) host+=("$obj");;
    src/control/cli.cpp) controller+=("$obj");;
    src/control/mcp.cpp|src/control/catalog.cpp|src/control/protocol.cpp|src/control/wire.cpp)
      controller+=("$obj");objects+=("$obj");;
    src/main.cpp|src/ui/*|third_party/imgui/*) objects+=("$obj");;
    *) objects+=("$obj");controller+=("$obj");;
  esac
done
ln -sfn "$SDL_FRAMEWORK/Versions/A/SDL3" "$work/libSDL3.dylib"
flags=(-Wl,-headerpad,0x1000 "$work/libSDL3.dylib" -Wl,-rpath,@executable_path/../Frameworks)
"${cpp[@]}" "${host[@]}" "${flags[@]}" -o "$work/MasterLabHost"
if [ -f src/main.cpp ]; then
  "${cpp[@]}" "${controller[@]}" "${flags[@]}" "$work/libmp3lame.dylib" "$work/obj/miniaudio.o" "$work"/obj/flac-*.o -o "$work/MasterLabCtl"
  "${cpp[@]}" "${objects[@]}" "${flags[@]}" "$work/libmp3lame.dylib" -o "$work/MasterLab"
fi
