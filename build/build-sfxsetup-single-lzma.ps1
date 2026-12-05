param(
    [string]$Crinkler = 'D:\2026work\experiments\lower-workspace-128m\build\Win32\Release\Crinkler\Crinkler.exe',
    [string]$Msvc = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207",
    [string]$SdkVersion = '10.0.26100.0'
)
$ErrorActionPreference = 'Stop'
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10'
$root = Split-Path $PSScriptRoot
$source = Join-Path $root 'src\Lzma922'
$build = Join-Path $PSScriptRoot 'sfxsetup-single-lzma'
$baseline = Join-Path $PSScriptRoot 'sfxsetup-crinkler-o1-32m'
$output = Join-Path $root 'dist\SfxSetup-x86-crinkler-single-lzma-bcj.exe'
New-Item -ItemType Directory -Force $build | Out-Null
$flags = @('--target=i686-pc-windows-msvc', '/nologo', '/c', '/O1', '/GS-', '/Zl', '/Gy',
    "/imsvc$Msvc\include", "/imsvc$sdk\Include\$SdkVersion\ucrt",
    "/imsvc$sdk\Include\$SdkVersion\shared", "/imsvc$sdk\Include\$SdkVersion\um")
foreach ($unit in @('Util\SfxSetup\SfxSetupSingle', '7zDecLzmaBcj')) {
    $object = Join-Path $build ((Split-Path -Leaf $unit) + '.obj')
    & clang-cl @flags "/Fo$object" (Join-Path $source "$unit.c")
    if ($LASTEXITCODE) { throw "clang-cl failed for $unit" }
}
$entryObject = Join-Path $build 'SfxEntry.obj'
& clang-cl @flags '/DSFX_ENTRY_ONLY' "/Fo$entryObject" (Join-Path $root 'src\SfxSetupMicro.c')
if ($LASTEXITCODE) { throw 'clang-cl failed for SfxEntry' }
$objects = @(
    (Join-Path $build 'SfxSetupSingle.obj')
    (Join-Path $build '7zDecLzmaBcj.obj')
    foreach ($name in @('7zAlloc','7zBuf','7zBuf2','7zCrc','7zCrcOpt','7zFile','7zIn','7zStream','Bra86','CpuArch','LzmaDec')) {
        Join-Path $baseline "$name.obj"
    }
    $entryObject
)
& $Crinkler "/OUT:$output" /SUBSYSTEM:WINDOWS /ENTRY:SfxEntry /HASHSIZE:32 /COMPMODE:SLOW @objects "$Msvc\lib\x86\chkstk.obj" "$sdk\Lib\$SdkVersion\um\x86\kernel32.lib" "$sdk\Lib\$SdkVersion\um\x86\user32.lib" "$sdk\Lib\$SdkVersion\um\x86\shell32.lib" |
    Tee-Object -FilePath (Join-Path $build 'crinkler.log')
if ($LASTEXITCODE) { throw 'Crinkler failed' }
# Keep the arithmetic decoder's final lookahead zero when a 7z is appended.
$file = [IO.File]::Open($output, [IO.FileMode]::Append, [IO.FileAccess]::Write)
try { $file.Write([byte[]]::new(16), 0, 16) }
finally { $file.Dispose() }
Write-Output "SFX stub with zero padding: $((Get-Item $output).Length) bytes"
