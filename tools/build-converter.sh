#!/usr/bin/env bash
# Builds the standalone, audio-only FFmpeg helper. No GPL/nonfree libraries.
# Native: ./tools/build-converter.sh native <build-dir>
# Cross:  LLVM_MINGW=/... ./tools/build-converter.sh win64 <build-dir>
#         ZIG=/.../zig ./tools/build-converter.sh mac-arm64|mac-x64 <build-dir>
set -euo pipefail
target=$1
src=$(cd "$(dirname "$0")/../third_party/packages"; pwd)
mkdir -p "$2"
root=$(cd "$2"; pwd)
cd "$root"
prefix="$root/prefix"
mkdir -p "$prefix" opus ogg vorbis ff
for pkg in libogg-1.3.6 libvorbis-1.3.7; do
  if [ ! -f "$pkg/configure" ]; then tar -xf "$src/$pkg.tar.xz"; fi
done
if [ ! -f "FFmpeg-n8.1.3/configure" ]; then tar -xf "$src/ffmpeg-8.1.3.tar.gz"; fi
if [ ! -f "opus-1.5.2/configure" ]; then tar -xf "$src/opus-1.5.2.tar.gz"; fi
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig"
export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig"
export CFLAGS="-O2 -ffunction-sections -fdata-sections"
extra=()
opusargs=()
suffix=''
case "$target" in
  win64)
    export PATH="$LLVM_MINGW/bin:$PATH"
    export CC=x86_64-w64-mingw32-clang AR=x86_64-w64-mingw32-ar RANLIB=x86_64-w64-mingw32-ranlib
    extra+=(--enable-cross-compile --target-os=mingw32 --arch=x86_64 --cross-prefix=x86_64-w64-mingw32- --cc="$CC" --extra-ldflags="-static -Wl,--gc-sections")
    opusargs+=(--host=x86_64-w64-mingw32)
    suffix=.exe
    ;;
  mac-arm64|mac-x64)
    if [ "$target" = mac-arm64 ]; then arch=aarch64; else arch=x86_64; fi
    printf '#!/usr/bin/env bash\nargv=()\nfor v in "$@"; do case "$v" in -Wl,-dynamic,-search_paths_first|-Wl,-dead_strip|-Wl,-single_module|-Wl,-all_load) ;; *) argv+=("$v");; esac; done\nexec "%s" cc -target %s-macos.12.0 -O2 "${argv[@]}"\n' "$ZIG" "$arch" >"$root/cc"
    printf '#!/bin/sh\nexec "%s" ar "$@"\n' "$ZIG" >"$root/ar"
    printf '#!/bin/sh\nexec "%s" ranlib "$@"\n' "$ZIG" >"$root/ranlib"
    chmod +x cc ar ranlib
    export CC="$root/cc" AR="$root/ar" RANLIB="$root/ranlib"
    extra+=(--enable-cross-compile --target-os=darwin --extra-ldflags="-Wl,-headerpad,0x1000" --arch="$arch" --cc="$CC" --ar="$AR" --ranlib="$RANLIB" --nm="$LLVM_MINGW/bin/llvm-nm" --disable-stripping --disable-asm --disable-audiotoolbox --disable-videotoolbox --disable-securetransport --disable-coreimage --disable-appkit --disable-avfoundation --disable-metal)
    opusargs+=(--host="$arch-apple-darwin" --disable-intrinsics --disable-asm)
    ;;
  native) ;;
  *) exit 2 ;;
esac
threads=${JOBS:-3}
if [ ! -f "$prefix/lib/libopus.a" ]; then
  cd "$root/opus"
  ../opus-1.5.2/configure --prefix="$prefix" --enable-static --disable-shared --disable-extra-programs --disable-doc --disable-dred --disable-osce "${opusargs[@]}"
  make -j"$threads" && make install
fi
hostargs=()
if [ "${#opusargs[@]}" -gt 0 ]; then hostargs+=("${opusargs[0]}");fi
if [ ! -f "$prefix/lib/libogg.a" ]; then
  cd "$root/ogg"
  ../libogg-1.3.6/configure --prefix="$prefix" --enable-static --disable-shared "${hostargs[@]}"
  make -j"$threads" && make install
fi
if [ ! -f "$prefix/lib/libvorbisenc.a" ]; then
  cd "$root/vorbis"
  ../libvorbis-1.3.7/configure --prefix="$prefix" --enable-static --disable-shared --disable-oggtest --with-ogg="$prefix" "${hostargs[@]}"
  make -j"$threads" -C include install
  make -j"$threads" -C lib && make -C lib install
  make install-pkgconfigDATA
fi
cd "$root/ff"
if [ ! -f ffbuild/config.mak ] || ! grep -q '^CONFIG_LIBVORBIS_ENCODER=yes' ffbuild/config.mak; then
  ../FFmpeg-n8.1.3/configure --prefix="$prefix" \
    --disable-everything --disable-autodetect --disable-network --disable-doc --disable-debug --disable-x86asm \
    --disable-ffprobe --disable-ffplay --disable-avdevice \
    --disable-shared --enable-static --enable-ffmpeg --enable-libopus --enable-libvorbis --pkg-config=pkg-config --pkg-config-flags=--static \
    --enable-protocol=file,pipe --enable-swresample --enable-avfilter \
    --enable-filter=abuffer,abuffersink,anull,aresample,aformat,atrim,asetpts,volume,pan,amix,apad,anullsrc,acopy,format,null,trim,setpts,buffer,buffersink \
    --enable-demuxer=mov,matroska,avi,asf,asf_o,mpegps,mpegts,flv,ogg,wav,w64,flac,mp3,mpc,mpc8,ape,wv,tta,aac,ac3,eac3,dts,dsf,iff,amr,aiff,au,caf,nut,rm,adts,loas,oma,alaw,mulaw,spdif,mxf,smacker,tak,aax,vc1,s16le,s24le,s32le,f32le \
    --enable-parser=aac,aac_latm,ac3,dca,flac,mpegaudio,opus,vorbis,mlp,amr,gsm,h264,hevc,vp8,vp9,av1,mpeg4video,mpegvideo \
    --enable-decoder=aac,aac_latm,ac3,eac3,alac,flac,mp1,mp2,mp3,mp3float,vorbis,libopus,opus,ape,wavpack,tta,tak,mpc7,mpc8,wmav1,wmav2,wmapro,wmalossless,wmavoice,dca,amrnb,amrwb,atrac3,atrac3p,truehd,mlp,adpcm_ima_wav,adpcm_ima_qt,adpcm_ms,dsd_lsbf,dsd_msbf,dsd_lsbf_planar,dsd_msbf_planar,pcm_s8,pcm_u8,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_s32be,pcm_f32le,pcm_f32be,pcm_f64le,pcm_f64be,pcm_alaw,pcm_mulaw,pcm_dvd,pcm_bluray \
    --enable-bsf=aac_adtstoasc,opus_metadata,vp9_superframe,extract_extradata \
    --enable-muxer=wav,w64,mp3,mov,mp4,ipod,adts,aiff,caf,ogg,opus,wv,ac3,flac,matroska \
    --enable-encoder=libvorbis,pcm_f32le,pcm_f32be,pcm_s16le,pcm_s24le,pcm_s24be,pcm_s16be,aac,alac,libopus,wavpack,flac,ac3 \
    "${extra[@]}"
fi
make -j"$threads" "ffmpeg$suffix"
cp "ffmpeg$suffix" "$root/ffmpeg$suffix"
