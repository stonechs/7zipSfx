param(
    [string]$Crinkler = 'D:\2026work\experiments\lower-workspace-128m\build\Win32\Release\Crinkler\Crinkler.exe',
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$sdkInclude = Join-Path $sdk "Include\$SdkVersion"
$sdkLib = Join-Path $sdk "Lib\$SdkVersion\um\x86"
$build = Join-Path $PSScriptRoot 'sfxsetup-full-original-oz'
$output = Join-Path $root 'dist\SfxSetup-x86-full-original-oz-crinkler-32m.exe'
New-Item -ItemType Directory -Force $build, (Split-Path $output) | Out-Null

$flags = @('--target=i686-pc-windows-msvc', '/nologo', '/c', '/O1', '/clang:-Oz',
    '/GS-', '/Zl', '/Gy', "/I$root\src\Lzma922",
    "/imsvc$Msvc\include", "/imsvc$sdkInclude\ucrt",
    "/imsvc$sdkInclude\shared", "/imsvc$sdkInclude\um")
$units = @(
    'SfxSetup', '7zAlloc', '7zBuf', '7zBuf2', '7zCrc', '7zCrcOpt',
    '7zFile', '7zDec', '7zIn', '7zStream', 'Bcj2', 'Bra', 'Bra86',
    'CpuArch', 'Lzma2Dec', 'LzmaDec'
)
foreach ($unit in $units) {
    $source = if ($unit -eq 'SfxSetup') {
        Join-Path $root 'src\Lzma922\Util\SfxSetup\SfxSetup.c'
    } else {
        Join-Path $root "src\Lzma922\$unit.c"
    }
    $object = Join-Path $build "$unit.obj"
    & clang-cl @flags "/Fo$object" $source | Out-Host
    if ($LASTEXITCODE) { throw "clang-cl failed for $unit" }
}
$entryObject = Join-Path $build 'SfxEntry.obj'
& clang-cl @flags '/DSFX_ENTRY_ONLY' "/Fo$entryObject" (Join-Path $root 'src\SfxSetupMicro.c') | Out-Host
if ($LASTEXITCODE) { throw 'clang-cl failed for SfxEntry' }
$objects = @($units | ForEach-Object { Join-Path $build "$_.obj" }) + @(
    $entryObject,
    (Join-Path $Msvc 'lib\x86\chkstk.obj')
)
foreach ($object in $objects) {
    if (-not (Test-Path -LiteralPath $object)) { throw "Missing build input: $object" }
}
& $Crinkler "/OUT:$output" /SUBSYSTEM:WINDOWS /ENTRY:SfxEntry /HASHSIZE:32 /COMPMODE:SLOW @objects `
    (Join-Path $sdkLib 'kernel32.lib') (Join-Path $sdkLib 'user32.lib') (Join-Path $sdkLib 'shell32.lib')
if ($LASTEXITCODE) { throw 'Crinkler failed' }
Get-Item -LiteralPath $output | Select-Object FullName, Length
