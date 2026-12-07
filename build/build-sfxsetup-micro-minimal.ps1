param(
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0',
    [switch]$Bcj2,
    [switch]$DebugChecks,
    [switch]$CrcBitmap
)
$ErrorActionPreference = 'Stop'
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$root = Split-Path $PSScriptRoot
$source = Join-Path $root 'src'
$variant = if ($Bcj2) { 'bcj2' } else { 'bcj' }
$buildSuffix = if ($Bcj2) { '-bcj2' } else { '' }
$debugSuffix = if ($DebugChecks) { '-debugchecks' } else { '' }
$crcBitmapSuffix = if ($CrcBitmap) { '-crcbitmap' } else { '' }
$build = Join-Path $PSScriptRoot "sfxsetup-micro-minimal-fixed-offset$buildSuffix$debugSuffix$crcBitmapSuffix"
$output = Join-Path $root "dist\SfxSetup-x86-micro-lzma-$variant-minimal-fixed-offset$debugSuffix$crcBitmapSuffix.exe"
$map = Join-Path $build "SfxSetup-x86-micro-lzma-$variant-minimal.map"
New-Item -ItemType Directory -Force $build | Out-Null
$flags = @('--target=i686-pc-windows-msvc', '/nologo', '/c', '/O1', '/clang:-Oz', '/GS-', '/Zl', '/Gy',
    '/DSFX_NO_CRC', "/I$root\src\Lzma922",
    "/imsvc$Msvc\include", "/imsvc$sdk\Include\$SdkVersion\ucrt",
    "/imsvc$sdk\Include\$SdkVersion\shared", "/imsvc$sdk\Include\$SdkVersion\um")
if ($Bcj2) {
    $flags += '/DSFX_BCJ2'
}
if ($DebugChecks) {
    $flags += '/DSFX_DEBUG'
}
if ($CrcBitmap) {
    $flags += '/DSFX_CRC_BITMAP'
}
$objects = foreach ($unit in @('SfxSetupMicro', 'sevenzip_single_minimal')) {
    $object = Join-Path $build ((Split-Path -Leaf $unit) + '.obj')
    & clang-cl @flags "/Fo$object" (Join-Path $source "$unit.c") | Out-Host
    if ($LASTEXITCODE) { throw "clang-cl failed for $unit" }
    $object
}
$decoder = Join-Path $build 'lzma_static_x86.obj'
& nasm -f win32 -O9 (Join-Path $source 'lzma_static_x86.asm') -o $decoder
if ($LASTEXITCODE) { throw 'NASM failed' }
$objects += $decoder
$bcjDecoder = Join-Path $build 'bcj86_decode.obj'
& nasm -f win32 -O9 (Join-Path $source 'bcj86_decode.asm') -o $bcjDecoder
if ($LASTEXITCODE) { throw 'NASM failed for BCJ decoder' }
$objects += $bcjDecoder
$bcj2Decoder = Join-Path $build 'Bcj2.obj'
if ($Bcj2) {
    if ($DebugChecks) {
        & clang-cl @flags "/Fo$bcj2Decoder" (Join-Path $root 'src\Lzma922\Bcj2.c') | Out-Host
        if ($LASTEXITCODE) { throw 'clang-cl failed for Bcj2 debug decoder' }
    } else {
        & nasm -f win32 -O9 (Join-Path $root 'src\Lzma922\Bcj2Decode.asm') -o $bcj2Decoder
        if ($LASTEXITCODE) { throw 'NASM failed for BCJ2 decoder' }
    }
    $objects += $bcj2Decoder
}
$win = Join-Path $sdk "Lib\$SdkVersion\um\x86"
& lld-link /machine:x86 /subsystem:windows /entry:SfxEntry /nodefaultlib /fixed /safeseh:no /opt:ref /opt:icf /merge:.lzma=.text "/out:$output" "/map:$map" @objects "$win\kernel32.lib" "$win\shell32.lib" "$PSScriptRoot\sfxsetup-x86-clang-min\msvcrt_msvc.lib"
if ($LASTEXITCODE) { throw 'lld-link failed' }
Get-Item -LiteralPath $output | Select-Object FullName, Length
