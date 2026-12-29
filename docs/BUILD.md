# Building MasterLab 2.0

Development tools are used only during compilation and packaging. Run commands from the source root. The C++ dependencies, fonts, headers and codec sources are included in third_party, assets and tools. Use a fresh build directory per OS, toolchain and architecture. CMake 3.24+, a C++20 compiler and a generator such as Ninja are required. The builds here used Release mode. The verified Windows compiler is LLVM-MinGW UCRT. The Linux build targets glibc 2.35 and libstdc++ 12 or later.

## Source packages

The SDL 3.4.22 source archive is a modified distribution. Two upstream assistant instruction files were omitted. The remaining 2,181 entries, including the license and all source files, match the upstream release. Its original SHA-256 was `60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427`. Use the [distribution checksums](../third_party/packages/SHA256SUMS) for this checkout.

## Script and assistant control

On Windows x64, CMake also builds MasterLabIO.exe. Keep it alongside the app for ASIO support. It uses the cwASIO headers supplied under third_party/cwasio. Drivers are loaded only by the helper. The target test_io_driver builds an unrelated virtual loopback device under qa-audio. Never include the contents of qa-audio in a distribution. The test needs no system registration or physical sound card.

The regular build also produces MasterLabCtl. It must reside alongside MasterLab and MasterLabHost, including inside the macOS app's Contents/MacOS. The controller builds from C++ sources under src/control and links to the same audio engine. It needs no server or scripting runtime. Use MasterLabCtl describe for built-in JSON schemas. See assets/Control-EN.html or assets/Control-RU.html for the per-project connection, scripts, offline rendering and MCP configuration.

## Optional modules

The base app builds offline. For a build that includes conversion and neural separation, copy the matching ffmpeg executable and the modules directory from the supplied portable build into build/bin. Linux also needs its native shared objects. Alternatively build the converter using the included source archives and use tools/fetch-modules.sh to download the exact build-time dependencies for Demucs. The module script checks every input file by SHA-256. It needs Bash, curl, unzip, sha256sum and Node.js 20+ on the build machine. tools/prepare-model.mjs transforms the supplied ONNX graph before use and preserves its learned weights.

Use Linux or WSL with native Linux filesystem paths without spaces for building the converter. This needs GNU Make, tar, xz, pkg-config, a compiler and NASM for x86 native builds. Use a separate output directory per target. To avoid a long rebuild, the scripts reuse compiled objects. Use new empty output directories after changing configure flags or headers that are not tracked.

```bash
base="$HOME/ml-build"
mkdir -p "$base"
bash tools/build-converter.sh native "$base/ff-native"
export LLVM_MINGW=/absolute/path/to/llvm-mingw-ucrt-for-linux
bash tools/build-converter.sh win64 "$base/ff-win64"
export ZIG=/absolute/path/to/zig
bash tools/build-converter.sh mac-arm64 "$base/ff-mac-arm64"
bash tools/build-converter.sh mac-x64 "$base/ff-mac-x64"
bash tools/fetch-modules.sh win-x64 "$base/windows-modules" "$base/stems"
bash tools/fetch-modules.sh linux-x64 build/bin/modules "$base/stems"
bash tools/fetch-modules.sh osx-universal2 build/bin/modules "$base/stems"
```

The converter uses separate FFmpeg n8.1.3, Ogg 1.3.6, Vorbis 1.3.7 and Opus 1.5.2 sources. It accepts local files and pipes. LAME 3.100 is a separate shared library built by tools/Codecs.cmake or tools/mac-cross.sh. Replace it with a compatible dynamic library for local modification and debugging. See licenses/Third-party.txt.

## Windows x64 and the 32-bit plug-in host

Use 64-bit PowerShell, LLVM-MinGW UCRT with x86_64 and i686 targets, Ninja, CMake and NSIS 3 with MUI2. Copy the build helper from ff-win64/ffmpeg.exe to build/bin/ffmpeg.exe, and the contents of windows-modules to build/bin/modules. The packaging script accepts explicit -Converter and -Modules paths too.

```powershell
$toolchain = 'C:\Dev\llvm-mingw'
$env:PATH = (Join-Path $toolchain 'bin') + ';' + $env:PATH
.\tools\package-windows.ps1 -Toolchain $toolchain -Makensis 'C:\Dev\NSIS\makensis.exe'
cmake --build build --parallel 4
cmake --build build32 --parallel 4 --target MasterLabHost fixture2 fixture3
Copy-Item build32/bin/MasterLabHost32.exe build/bin/
ctest --test-dir build -C Release --output-on-failure
```

The x86 host uses -DML_BRIDGE_ONLY=ON. Only the x64 process runs the main application. Outputs are under out/windows. NSIS uses per-user installation. For automated package integrity testing, use /S /PORTABLE /D=<new absolute test directory> with /D last. This extracts the portable version without writing shortcuts or uninstall registration. Do not select an existing application or user directory as a test destination.

## Linux x86-64

Use GCC 11+ or Clang on a Linux distribution with development packages for X11, Xext, Xrandr, Xcursor, Xfixes, Xi, OpenGL, ALSA and PulseAudio. Check the SDL configure summary for X11 and audio drivers. ALSA Sequencer MIDI uses the system library dynamically. The packaged Linux app uses X11 and is usable under XWayland. CMake builds SDL statically.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
cp "$base/ff-native/ffmpeg" build/bin/
bash tools/fetch-modules.sh linux-x64 build/bin/modules "$base/stems"
ctest --test-dir build --output-on-failure
bash tools/package-linux.sh build/bin out/linux
```

Use a build host or sysroot no newer than the oldest supported distribution. Review the GLIBC versions printed by package-linux.sh before publishing. The script uses strip, readelf, ldd, tar and dpkg-deb. It creates a portable archive, a Debian package and an isolated staging copy for smoke tests.

## Universal macOS cross build

The distribution uses the tested cross-compilation path below. The binaries have not been run on a Mac. Use a Linux build host with Zig 0.15.2, LLVM tools, the official SDL 3.4.22 macOS universal framework, Node.js, zip, file and rcodesign 0.29.0. Use the same base directory as the converter and fetch-modules steps. SDL_FRAMEWORK must point to the framework containing Versions/A and Headers. Its library must use @rpath/SDL3.framework/Versions/A/SDL3.

```bash
export SDL_FRAMEWORK=/absolute/path/to/SDL3.xcframework/macos-arm64_x86_64/SDL3.framework
export CODESIGN=/absolute/path/to/rcodesign
export ZIG=/absolute/path/to/zig
bash tools/mac-cross.sh aarch64 "$base/app-aarch64"
bash tools/mac-cross.sh x86_64 "$base/app-x86_64"
bash tools/package-mac.sh "$base" out/macos
```

The package combines both studio applications, controllers and plug-in hosts, the FFmpeg helpers and LAME libraries as universal Mach-O binaries. It includes SDL3.framework and the universal ONNX Runtime. The ONNX library is opened only for model-based separation. The base deployment target is macOS 12. The included ONNX Runtime needs 13.4+. The app carries an ad hoc signature. Apple distribution requires separate signing, notarization and on-device testing. Before publishing, verify with codesign on macOS, launch from Finder, test microphone permission, both CPU architectures and native plug-ins.

## Tests and screenshots

The default build includes tests. Set -DML_TESTS=OFF for a production-only build. Run the application from its build directory with --selftest <directory> and an optional path to a synthetic video with a test tone. It uses dummy audio and a hidden window. --selftest-gpu requests hardware graphics. For Linux with no display use SDL_VIDEODRIVER=dummy and the software test. --snapshot <directory> 1536 940 0 17 writes a sequence of PNG files. Do not ship test plug-ins in the application folder. See TESTS.md for more checks.
