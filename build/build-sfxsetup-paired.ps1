param(
    [string]$Gcc = 'D:\tools\winlibs-i686\toolchain\mingw32\bin\i686-w64-mingw32-gcc.exe',
    [string]$Crinkler = 'D:\2026work\7zipSfx\tools\Crinkler.exe',
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0',
    [string]$Version = 'V1.1.0',
    [switch]$DebugChecks
)
$ErrorActionPreference = 'Stop'
$minimalScript = Join-Path $PSScriptRoot 'build-sfxsetup-micro-gcc-tinyimport.ps1'
if ($DebugChecks) {
    & $minimalScript -Gcc $Gcc -Crinkler $Crinkler -Msvc $Msvc -SdkVersion $SdkVersion -Version $Version -DebugChecks
} else {
    & $minimalScript -Gcc $Gcc -Crinkler $Crinkler -Msvc $Msvc -SdkVersion $SdkVersion -Version $Version
}
& (Join-Path $PSScriptRoot 'build-sfxsetup-full-original.ps1') -Crinkler $Crinkler -Msvc $Msvc -SdkVersion $SdkVersion -Version $Version
