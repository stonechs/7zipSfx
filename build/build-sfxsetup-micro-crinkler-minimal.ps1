param(
    [string]$Crinkler = 'D:\2026work\experiments\lower-workspace-128m\build\Win32\Release\Crinkler\Crinkler.exe',
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0',
    [switch]$DebugChecks,
    [switch]$CrcBitmap,
    [switch]$Arguments
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$source = Join-Path $root 'src\lzmacapi'
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$sdkInclude = Join-Path $sdk "Include\$SdkVersion"
$sdkLib = Join-Path $sdk "Lib\$SdkVersion\um\x86"
$baseline = Join-Path $PSScriptRoot 'sfxsetup-crinkler-o1-32m'
$variant = if ($Arguments) { 'bcj-bcj2-arguments' } else { 'bcj-bcj2-noargs' }
$debugSuffix = if ($DebugChecks) { '-debugchecks' } else { '' }
$crcBitmapSuffix = if ($CrcBitmap) { '-crcbitmap' } else { '' }
$build = Join-Path $PSScriptRoot "sfxsetup-micro-crinkler-minimal-fixed-offset-$variant$debugSuffix$crcBitmapSuffix"
$output = Join-Path $root "dist\SfxSetup-x86-micro-lzma-$variant-minimal-fixed-offset-crinkler-o1-32m$debugSuffix$crcBitmapSuffix.exe"
New-Item -ItemType Directory -Force $build, (Split-Path $output) | Out-Null

$flags = @('--target=i686-pc-windows-msvc', '/nologo', '/c', '/O1', '/clang:-Oz',
    '/GS-', '/Zl', '/Gy', '/DSFX_NO_CRC', '/DSFX_BCJ2', "/I$root\src\Lzma922",
    "/imsvc$Msvc\include", "/imsvc$sdkInclude\ucrt",
    "/imsvc$sdkInclude\shared", "/imsvc$sdkInclude\um")
if ($DebugChecks) { $flags += '/DSFX_DEBUG' }
if ($CrcBitmap) { $flags += '/DSFX_CRC_BITMAP' }
if ($Arguments) { $flags += '/DSFX_ARGUMENTS' }
foreach ($unit in @('SfxSetupMicro', 'SRC\sevenzip_single_minimal')) {
    $object = Join-Path $build ((Split-Path -Leaf $unit) + '.obj')
    & clang-cl @flags "/Fo$object" (Join-Path $source "$unit.c") | Out-Host
    if ($LASTEXITCODE) { throw "clang-cl failed for $unit" }
}
& nasm -f win32 -O9 (Join-Path $source 'SRC\lzma_static_x86.asm') -o (Join-Path $build 'lzma_static_x86.obj')
if ($LASTEXITCODE) { throw 'NASM failed' }
& clang-cl @flags "/Fo$(Join-Path $build 'Bcj2.obj')" (Join-Path $root 'src\Lzma922\Bcj2.c') | Out-Host
if ($LASTEXITCODE) { throw 'clang-cl failed for Bcj2' }
& clang-cl @flags "/Fo$(Join-Path $build 'Bra86.obj')" (Join-Path $root 'src\Lzma922\Bra86.c') | Out-Host
if ($LASTEXITCODE) { throw 'clang-cl failed for Bra86' }

$objects = @(
    (Join-Path $build 'SfxSetupMicro.obj')
    (Join-Path $build 'sevenzip_single_minimal.obj')
    (Join-Path $build 'lzma_static_x86.obj')
    (Join-Path $build 'Bcj2.obj')
    (Join-Path $build 'Bra86.obj')
    (Join-Path $baseline 'SfxEntry.obj')
    (Join-Path $Msvc 'lib\x86\chkstk.obj')
)
foreach ($object in $objects) {
    if (-not (Test-Path -LiteralPath $object)) { throw "Missing build input: $object" }
}
& $Crinkler "/OUT:$output" /SUBSYSTEM:WINDOWS /ENTRY:SfxEntry /HASHSIZE:32 /COMPMODE:SLOW @objects `
    (Join-Path $sdkLib 'kernel32.lib') (Join-Path $sdkLib 'user32.lib') (Join-Path $sdkLib 'shell32.lib')
if ($LASTEXITCODE) { throw 'Crinkler failed' }
$file = [IO.File]::Open($output, [IO.FileMode]::Append, [IO.FileAccess]::Write)
try { $file.Write([byte[]]::new(16), 0, 16) }
finally { $file.Dispose() }
Get-Item -LiteralPath $output | Select-Object FullName, Length
