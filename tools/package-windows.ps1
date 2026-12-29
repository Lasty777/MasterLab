# Windows release. Requires CMake, Ninja, LLVM-MinGW (UCRT) and NSIS 3.
[CmdletBinding()]
param(
    [string] $Toolchain = '',
    [string] $Makensis = '',
    [string] $Output = 'out/windows',
    [string] $Converter = 'build/bin/ffmpeg.exe',
    [string] $Modules = 'build/bin/modules',
    [switch] $SkipBuild,
    [switch] $NoZip
)
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$base = (Get-Location).Path
if (!$SkipBuild) {
    if (!$Toolchain) {
        $loc = Get-ChildItem -LiteralPath '.tools' -Directory -ErrorAction SilentlyContinue | Where-Object Name -Like 'llvm-mingw-*-ucrt-x86_64' | Select-Object -Last 1
        if ($loc) { $Toolchain = $loc.FullName }
    }
    if ($Toolchain) { $env:PATH = (Join-Path $Toolchain 'bin') + ';' + $env:PATH }
    $env:CC = 'clang.exe'
    $env:CXX = 'clang++.exe'
    $env:RC = 'windres.exe'
    cmake -S . -B build -G Ninja '-DCMAKE_BUILD_TYPE=Release'
    if ($LASTEXITCODE) { throw 'Windows configuration failed' }
    cmake --build build --parallel 4 --target MasterLab
    if ($LASTEXITCODE) { throw 'Windows build failed' }
    $env:CC = 'i686-w64-mingw32-clang.exe'
    $env:CXX = 'i686-w64-mingw32-clang++.exe'
    $env:RC = 'i686-w64-mingw32-windres.exe'
    cmake -S . -B build32 -G Ninja '-DML_BRIDGE_ONLY=ON' '-DCMAKE_BUILD_TYPE=Release'
    if ($LASTEXITCODE) { throw '32-bit configuration failed' }
    cmake --build build32 --parallel 4 --target MasterLabHost
    if ($LASTEXITCODE) { throw '32-bit build failed' }
}
if (!$Makensis) { $Makensis = (Get-Command makensis.exe -ErrorAction Stop).Source }
$release = (New-Item -ItemType Directory -Force -Path $Output).FullName
# Each package uses a clean staging tree. Never package tests, old files or downloaded models.
$stageRoot = Join-Path $base ('build\dist-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $stageRoot 'MasterLab'
$mod = (New-Item -ItemType Directory -Force -Path (Join-Path $stage 'modules')).FullName
foreach ($file in 'MasterLab.exe','MasterLabHost.exe','MasterLabIO.exe','MasterLabCtl.exe','libmp3lame.dll') {
    Copy-Item -LiteralPath (Join-Path 'build/bin' $file) -Destination $stage
}
Copy-Item -LiteralPath 'build32/bin/MasterLabHost32.exe' -Destination $stage
Copy-Item -LiteralPath $Converter -Destination (Join-Path $stage 'ffmpeg.exe')
Copy-Item -LiteralPath 'assets','licenses' -Destination $stage -Recurse
foreach ($name in 'htdemucs6-fft.onnx','onnxruntime.dll','onnxruntime_providers_shared.dll') {
    Copy-Item -LiteralPath (Join-Path $Modules $name) -Destination $mod
}
$hash = (Get-FileHash -LiteralPath (Join-Path $mod 'htdemucs6-fft.onnx') -Algorithm SHA256).Hash
if ($hash -ne '3a855dbbf46557a5adc22d6ccbc7132f789620827a3661cbe04f23369ecf64ce') { throw 'Unexpected release model' }
$entries = Get-ChildItem -LiteralPath $stage -File -Recurse | ForEach-Object {
    $relative = $_.FullName.Substring($stage.Length)
    if ($relative -match '[$"*?]') {throw 'Bad file name'}
    'Delete "$INSTDIR' + $relative + '"'
}
[IO.File]::WriteAllLines((Join-Path $release 'uninstall-files.nsh'),[string[]]$entries,[Text.UTF8Encoding]::new($true))
& $Makensis /INPUTCHARSET UTF8 /V3 "/DSTAGE=$stage" "/DRELEASE=$release" (Join-Path $base 'installer/Setup.nsi')
if ($LASTEXITCODE) { throw 'Failed to build installer' }
if (!$NoZip) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = Join-Path $release 'MasterLab-2.0.0-Windows-x64.zip'
    $temporary = Join-Path $stageRoot 'MasterLab.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory($stage,$temporary,[IO.Compression.CompressionLevel]::Optimal,$true)
    Move-Item -LiteralPath $temporary -Destination $archive -Force
}
$done = Join-Path $release 'MasterLab'
# Verify all move endpoints and reject directory links before changing an existing package.
$stageRoot = (Resolve-Path -LiteralPath $stageRoot).ProviderPath
$stage = (Resolve-Path -LiteralPath $stage).ProviderPath
$release = (Resolve-Path -LiteralPath $release).ProviderPath
$done = [IO.Path]::GetFullPath($done)
if ([IO.Path]::GetDirectoryName($stage) -ne $stageRoot -or [IO.Path]::GetDirectoryName($stageRoot) -ne (Join-Path $base 'build') -or
    [IO.Path]::GetDirectoryName($done) -ne $release) { throw 'Unexpected release paths' }
foreach ($dir in $stageRoot,$stage,$release,$done) {
    if ((Test-Path -LiteralPath $dir) -and ((Get-Item -LiteralPath $dir -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Package directories must be ordinary directories'
    }
}
if (Test-Path -LiteralPath $done) {
    if (!(Test-Path -LiteralPath (Join-Path $done 'MasterLab.exe'))) { throw 'Refusing to overwrite an unrelated directory' }
    $previous = Join-Path $stageRoot 'previous'
    Move-Item -LiteralPath $done -Destination $previous
}
Move-Item -LiteralPath $stage -Destination $release
Remove-Item -LiteralPath (Join-Path $release 'uninstall-files.nsh')
Write-Output "Release written to $release"
