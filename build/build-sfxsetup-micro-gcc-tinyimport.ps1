param(
    [string]$Gcc = 'D:\tools\winlibs-i686\toolchain\mingw32\bin\i686-w64-mingw32-gcc.exe',
    [string]$Crinkler = 'D:\2026work\experiments\lower-workspace-128m\build\Win32\Release\Crinkler\Crinkler.exe',
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0',
    [switch]$DebugChecks
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$source = Join-Path $root 'src\lzmacapi'
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$sdkLib = Join-Path $sdk "Lib\$SdkVersion\um\x86"
$baseline = Join-Path $PSScriptRoot 'sfxsetup-crinkler-o1-32m'
$debugSuffix = if ($DebugChecks) { '-debugchecks' } else { '' }
$build = Join-Path $PSScriptRoot "sfxsetup-micro-gcc-oz-tinyimport$debugSuffix"
$output = Join-Path $root "dist\SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m$debugSuffix.exe"
New-Item -ItemType Directory -Force $build, (Split-Path $output) | Out-Null

$flags = @('-Oz', '-fno-stack-protector', '-ffunction-sections',
    '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
    '-fno-stack-clash-protection', '-mno-stack-arg-probe',
    '-DSFX_NO_CRC', '-DSFX_BCJ2', "-I$root\src\Lzma922", '-c')
if ($DebugChecks) { $flags += '-DSFX_DEBUG' }
foreach ($unit in @(
    @{ Name='SfxSetupMicro'; Path=(Join-Path $source 'SfxSetupMicro.c') },
    @{ Name='sevenzip_single_minimal'; Path=(Join-Path $source 'SRC\sevenzip_single_minimal.c') },
    @{ Name='Bcj2'; Path=(Join-Path $root 'src\Lzma922\Bcj2.c') },
    @{ Name='Bra86'; Path=(Join-Path $root 'src\Lzma922\Bra86.c') }
)) {
    $object = Join-Path $build ($unit.Name + '.obj')
    & $Gcc @flags $unit.Path '-o' $object
    if ($LASTEXITCODE) { throw "GCC failed for $($unit.Name)" }
}

$decoder = Join-Path $build 'lzma_static_x86.obj'
& nasm -f win32 -O9 (Join-Path $source 'SRC\lzma_static_x86.asm') -o $decoder
if ($LASTEXITCODE) { throw 'NASM failed' }

$objects = @(
    (Join-Path $build 'SfxSetupMicro.obj')
    (Join-Path $build 'sevenzip_single_minimal.obj')
    $decoder
    (Join-Path $build 'Bcj2.obj')
    (Join-Path $build 'Bra86.obj')
    (Join-Path $baseline 'SfxEntry.obj')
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
