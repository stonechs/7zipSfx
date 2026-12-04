param(
    [string]$Sfx = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) 'dist\SfxSetup-x86-micro-lzma-bcj-bcj2-args-minimal-crinkler-o1-32m.exe'),
    [string]$SevenZip = 'C:\Program Files\7-Zip\7z.exe',
    [string]$ClangCl = 'clang-cl',
    [string]$Work = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) 'build\verify-args-forwarding')
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$sevenZip = $SevenZip
$clang = (Get-Command $ClangCl -ErrorAction Stop).Source
$work = $Work
$fixture = Join-Path $work 'args_child.c'
$child = Join-Path $work 'args-child.exe'
$argsText = '--title "hello from sfx" --empty "" --mode=fast'
New-Item -ItemType Directory -Force $work | Out-Null
@"
#include <windows.h>
int WINAPI WinMain(HINSTANCE a, HINSTANCE b, LPSTR c, int d)
{
    WCHAR name[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"SFX_ARGS_FILE", name, MAX_PATH);
    HANDLE f;
    LPCWSTR cmd;
    DWORD bytes, written = 0;
    if (!n || n >= MAX_PATH) return 51;
    f = CreateFileW(name, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 52;
    cmd = GetCommandLineW();
    bytes = lstrlenW(cmd) * sizeof(WCHAR);
    if (!WriteFile(f, cmd, bytes, &written, NULL) || written != bytes) {
        CloseHandle(f);
        return 53;
    }
    CloseHandle(f);
    return 29;
}
"@ | Set-Content -LiteralPath $fixture -Encoding ascii
& $clang --target=i686-pc-windows-msvc /nologo /O1 /GS- "/Fe:$child" $fixture /link /subsystem:windows | Out-Host
if ($LASTEXITCODE) { throw 'clang-cl failed compiling argument capture child' }
function New-SfxPackage([string]$Method, [string]$Dir, [string]$Name) {
    New-Item -ItemType Directory -Force $Dir | Out-Null
    Copy-Item -LiteralPath $child -Destination (Join-Path $Dir 'args-child.exe')
    Push-Location $Dir
    try {
        $arc = @('a','-t7z','-mhc=off','-mmt=off') + $Method.Split(' ') + @('payload.7z','args-child.exe')
        & $sevenZip @arc | Out-Host
        if ($LASTEXITCODE) { throw "7-Zip failed for $Method" }
    } finally { Pop-Location }
    $archive = [IO.File]::ReadAllBytes((Join-Path $Dir 'payload.7z'))
    $stub = [IO.File]::ReadAllBytes($sfx)
    $joined = [byte[]]::new($stub.Length + $archive.Length)
    [Array]::Copy($stub,0,$joined,0,$stub.Length)
    [Array]::Copy($archive,0,$joined,$stub.Length,$archive.Length)
    $package = Join-Path $Dir $Name
    [IO.File]::WriteAllBytes($package,$joined)
    return $package
}
function Run-Case([string]$Name, [string]$Package) {
    $dir = Split-Path $Package
    $temp = Join-Path $dir 'temp'
    $capture = Join-Path $dir 'captured-commandline.txt'
    New-Item -ItemType Directory -Force $temp | Out-Null
    $psi = [Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $Package
    $psi.Arguments = $argsText
    $psi.WorkingDirectory = $dir
    $psi.UseShellExecute = $false
    $psi.EnvironmentVariables['TEMP'] = $temp
    $psi.EnvironmentVariables['TMP'] = $temp
    $psi.EnvironmentVariables['SFX_ARGS_FILE'] = $capture
    $proc = [Diagnostics.Process]::new()
    $proc.StartInfo = $psi
    if (-not $proc.Start()) { throw "Failed to start $Name" }
    if (-not $proc.WaitForExit(30000)) { $proc.Kill($true); throw "$Name timed out" }
    if (-not (Test-Path -LiteralPath $capture)) { throw "$Name did not capture child command line; SFX exit=$($proc.ExitCode)" }
    $seen = [IO.File]::ReadAllText($capture,[Text.Encoding]::Unicode).TrimEnd()
    $residual = @(Get-ChildItem -LiteralPath $temp -Force)
    [pscustomobject]@{Case=$Name;ExitCode=$proc.ExitCode;ArgsPreserved=$seen.EndsWith($argsText,[StringComparison]::Ordinal);TempResidual=$residual.Count;CommandLine=$seen}
}
$spaceDir = Join-Path $work 'quoted SFX path'
$plainDir = Join-Path $root 'build\verifyargsplain'
$pkg2 = New-SfxPackage '-m0=BCJ2 -m1=LZMA:d=64k' $spaceDir 'quoted-package.exe'
$pkg1 = New-SfxPackage '-m0=BCJ -m1=LZMA:d=64k' $plainDir 'plain-package.exe'
$results = @((Run-Case 'BCJ2 with quoted SFX path' $pkg2),(Run-Case 'BCJ with unquoted SFX path' $pkg1))
$results | Format-List
if (($results | Where-Object { $_.ExitCode -ne 29 -or -not $_.ArgsPreserved -or $_.TempResidual -ne 0 }).Count) { throw 'Argument forwarding verification failed' }
