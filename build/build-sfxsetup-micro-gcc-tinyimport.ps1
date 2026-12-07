param(
    [string]$Gcc = 'D:\tools\winlibs-i686\toolchain\mingw32\bin\i686-w64-mingw32-gcc.exe',
    [string]$Crinkler = 'D:\2026work\7zipSfx\tools\Crinkler.exe',
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0',
    [string]$Version = 'V1.2.1',
    [switch]$DebugChecks
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$source = Join-Path $root 'src'
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$sdkLib = Join-Path $sdk "Lib\$SdkVersion\um\x86"
$debugSuffix = if ($DebugChecks) { '-debugchecks' } else { '' }
$build = Join-Path $PSScriptRoot "sfxsetup-micro-gcc-oz-tinyimport$debugSuffix"
$outputDir = if ($DebugChecks) { $build } else { Join-Path $root "dist\$Version" }
$output = Join-Path $outputDir "SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m$debugSuffix.exe"
New-Item -ItemType Directory -Force $build, (Split-Path $output) | Out-Null

$flags = @('-Oz', '-fno-stack-protector', '-ffunction-sections',
    '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
    '-fno-stack-clash-protection', '-mno-stack-arg-probe',
    '-DSFX_NO_CRC', '-DSFX_BCJ2', "-I$root\src\Lzma922", '-c')
if ($DebugChecks) { $flags += '-DSFX_DEBUG' }
foreach ($unit in @(
    @{ Name='SfxSetupMicro'; Path=(Join-Path $source 'SfxSetupMicro.c') },
    @{ Name='sevenzip_single_minimal'; Path=(Join-Path $source 'sevenzip_single_minimal.c') }
)) {
    $object = Join-Path $build ($unit.Name + '.obj')
    & $Gcc @flags $unit.Path '-o' $object
    if ($LASTEXITCODE) { throw "GCC failed for $($unit.Name)" }
}

$bcj2Decoder = Join-Path $build 'Bcj2.obj'
if ($DebugChecks) {
    & $Gcc @flags (Join-Path $root 'src\Lzma922\Bcj2.c') '-o' $bcj2Decoder
    if ($LASTEXITCODE) { throw 'GCC failed for Bcj2 debug decoder' }
} else {
    & nasm -f win32 -O9 (Join-Path $root 'src\Lzma922\Bcj2Decode.asm') -o $bcj2Decoder
    if ($LASTEXITCODE) { throw 'NASM failed for BCJ2 decoder' }
}

$decoder = Join-Path $build 'lzma_static_x86.obj'
& nasm -f win32 -O9 (Join-Path $source 'lzma_static_x86.asm') -o $decoder
if ($LASTEXITCODE) { throw 'NASM failed' }
$bcjDecoder = Join-Path $build 'bcj86_decode.obj'
& nasm -f win32 -O9 (Join-Path $source 'bcj86_decode.asm') -o $bcjDecoder
if ($LASTEXITCODE) { throw 'NASM failed for BCJ decoder' }

$objects = @(
    (Join-Path $build 'SfxSetupMicro.obj')
    (Join-Path $build 'sevenzip_single_minimal.obj')
    $decoder
    $bcj2Decoder
    $bcjDecoder
    (Join-Path $Msvc 'lib\x86\chkstk.obj')
)
foreach ($object in $objects) {
    if (-not (Test-Path -LiteralPath $object)) { throw "Missing build input: $object" }
}

& $Crinkler "/OUT:$output" /SUBSYSTEM:WINDOWS /ENTRY:SfxEntry /HASHSIZE:32 /COMPMODE:SLOW /TINYIMPORT @objects `
    (Join-Path $sdkLib 'kernel32.lib') (Join-Path $sdkLib 'user32.lib') (Join-Path $sdkLib 'shell32.lib')
if ($LASTEXITCODE) { throw 'Crinkler failed' }
$file = [IO.File]::Open($output, [IO.FileMode]::Append, [IO.FileAccess]::Write)
try { $file.Write([byte[]]::new(16), 0, 16) }
finally { $file.Dispose() }
Get-Item -LiteralPath $output | Select-Object FullName, Length
