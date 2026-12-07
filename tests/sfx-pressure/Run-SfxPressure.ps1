param(
    [string]$Sfx = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) 'dist\SfxSetup-x86-micro-lzma-bcj-bcj2-args-minimal-crinkler-o1-32m.exe'),
    [string]$SevenZip = 'C:\Program Files\7-Zip\7z.exe',
    [string]$ClangCl = 'clang-cl',
    [string]$Work = (Join-Path (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent) 'build\sfx-pressure'),
    [switch]$PositiveOnly,
    [switch]$IgnoreChildExitCode
)
$ErrorActionPreference = 'Stop'

foreach ($path in @($Sfx, $SevenZip)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing input: $path" }
}
$clang = (Get-Command $ClangCl -ErrorAction Stop).Source
$scriptRoot = Split-Path $PSScriptRoot -Parent
$repo = Split-Path $scriptRoot -Parent
$fixture = Join-Path $scriptRoot 'fixtures\sfx_pressure_child.c'
$timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$runRoot = Join-Path $Work $timestamp
$sfxBytes = [IO.File]::ReadAllBytes((Resolve-Path $Sfx))
New-Item -ItemType Directory -Force $runRoot | Out-Null

function Build-Child([string]$Architecture, [int]$ExitCode, [string]$Output) {
    $target = if ($Architecture -eq 'x64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
    & $clang "--target=$target" /nologo /O1 /GS- "/DPRESSURE_EXIT_CODE=$ExitCode" "/Fe:$Output" $fixture /link /subsystem:windows | Out-Host
    if ($LASTEXITCODE) { throw "clang-cl failed for $Architecture child" }
}

function Add-Overlay([string]$Path, [int]$Length, [bool]$RandomData) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Append, [IO.FileAccess]::Write)
    try {
        if ($RandomData) {
            $buffer = [byte[]]::new(65536)
            $random = [Random]::new(77123)
            $remaining = $Length
            while ($remaining) {
                $count = [Math]::Min($remaining, $buffer.Length)
                $random.NextBytes($buffer)
                $stream.Write($buffer, 0, $count)
                $remaining -= $count
            }
        } else {
            $buffer = [byte[]]::new(65536)
            for ($i = 0; $i -lt $buffer.Length; ++$i) { $buffer[$i] = [byte](($i * 13 + 7) -band 255) }
            $remaining = $Length
            while ($remaining) {
                $count = [Math]::Min($remaining, $buffer.Length)
                $stream.Write($buffer, 0, $count)
                $remaining -= $count
            }
        }
    } finally { $stream.Dispose() }
}

function New-Archive([string]$Folder, [string]$ArchiveName, [string[]]$Files, [string[]]$MethodArgs) {
    Push-Location $Folder
    try {
        $sevenZipArgs = @('a', '-t7z', '-mhc=off', '-mmt=off') + $MethodArgs + @($ArchiveName) + $Files
        $log = & $SevenZip @sevenZipArgs 2>&1
        if ($LASTEXITCODE) { $log | Out-Host; throw "7-Zip failed creating $ArchiveName" }
    } finally { Pop-Location }
}

function Start-SfxWithTimeout([string]$Path) {
    $process = Start-Process -FilePath $Path -PassThru
    $timedOut = -not $process.WaitForExit(60000)
    if ($timedOut) {
        try { $process.Kill($true) } catch { $process.Kill() }
        $process.WaitForExit()
    }
    [pscustomobject]@{ ExitCode=$(if ($timedOut) { -1 } else { $process.ExitCode }); TimedOut=$timedOut }
}

$base = Join-Path $runRoot 'child-x86.exe'
Build-Child 'x86' 23 $base
$base64 = Join-Path $runRoot 'child-x64.exe'
Build-Child 'x64' 37 $base64
$long = Join-Path $runRoot 'repeat-256k.exe'
Copy-Item $base $long
Add-Overlay $long (256KB) $false
$random = Join-Path $runRoot 'random-1m.exe'
Copy-Item $base $random
Add-Overlay $random (1MB) $true
$largeRepeat = Join-Path $runRoot 'repeat-2m.exe'
Copy-Item $base $largeRepeat
Add-Overlay $largeRepeat (2MB) $false
$largeRandom = Join-Path $runRoot 'random-16m.exe'
Copy-Item $base $largeRandom
Add-Overlay $largeRandom (16MB) $true
$largeRepeat = Join-Path $runRoot 'repeat-16m.exe'
Copy-Item $base $largeRepeat
Add-Overlay $largeRepeat (16MB) $false
$x64File = Join-Path $runRoot 'x64-64k.exe'
Copy-Item $base64 $x64File
Add-Overlay $x64File (64KB) $false

$cases = @(
    @{ Name='tiny-x86-lzma64k'; File='child-x86.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=64k'); Exit=23; Marker=$true },
    @{ Name='x86-bcj-lzma'; File='child-x86.exe'; Method=@('-m0=BCJ','-m1=LZMA:d=64k'); Exit=23; Marker=$true },
    @{ Name='x86-repeat-256k'; File='repeat-256k.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=1m'); Exit=23; Marker=$true },
    @{ Name='x86-random-1m'; File='random-1m.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=4m'); Exit=23; Marker=$true },
    @{ Name='x86-repeat-2m'; File='repeat-2m.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=4m'); Exit=23; Marker=$true },
    @{ Name='x86-random-16m'; File='random-16m.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=8m'); Exit=23; Marker=$true },
    @{ Name='x86-repeat-16m'; File='repeat-16m.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=8m'); Exit=23; Marker=$true },
    @{ Name='x64-repeat-64k'; File='x64-64k.exe'; Method=@('-m0=BCJ2','-m1=LZMA:d=1m'); Exit=37; Marker=$true }
)
$results = [Collections.Generic.List[object]]::new()

function Run-Case([string]$Name, [string]$ArchivePath, [int]$ExpectedExit, [string]$ExpectedName, [bool]$ExpectMarker) {
    $caseDir = Join-Path $runRoot $Name
    $temp = Join-Path $caseDir 'temp'
    $marker = Join-Path $caseDir 'launched.txt'
    New-Item -ItemType Directory -Force $temp | Out-Null
    $package = Join-Path $caseDir 'package.exe'
    $archive = [IO.File]::ReadAllBytes($ArchivePath)
    $joined = [byte[]]::new($sfxBytes.Length + $archive.Length)
    [Array]::Copy($sfxBytes, 0, $joined, 0, $sfxBytes.Length)
    [Array]::Copy($archive, 0, $joined, $sfxBytes.Length, $archive.Length)
    [IO.File]::WriteAllBytes($package, $joined)

    $oldTemp, $oldTmp, $oldMarker = $env:TEMP, $env:TMP, $env:SFX_PRESSURE_MARKER
    try {
        $env:TEMP = $temp
        $env:TMP = $temp
        $env:SFX_PRESSURE_MARKER = $marker
        $process = Start-SfxWithTimeout $package
    } finally {
        $env:TEMP, $env:TMP, $env:SFX_PRESSURE_MARKER = $oldTemp, $oldTmp, $oldMarker
    }
    $residual = @(Get-ChildItem -LiteralPath $temp -Force)
    $markerExists = Test-Path -LiteralPath $marker
    $nameMatches = $false
    if ($markerExists) {
        $module = [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($marker))
        $nameMatches = [IO.Path]::GetFileName($module) -ieq $ExpectedName
    }
    $passed = (-not $process.TimedOut) -and
        ($IgnoreChildExitCode -or $process.ExitCode -eq $ExpectedExit) -and
        ($residual.Count -eq 0) -and ($markerExists -eq $ExpectMarker)
    if ($ExpectMarker) { $passed = $passed -and $nameMatches }
    $results.Add([pscustomobject]@{
        Name=$Name; ExpectedExit=$ExpectedExit; ActualExit=$process.ExitCode; TimedOut=$process.TimedOut
        FileBytes=if ($ExpectedName -and (Test-Path (Join-Path $runRoot $ExpectedName))) { (Get-Item (Join-Path $runRoot $ExpectedName)).Length } else { 0 }
        ArchiveBytes=(Get-Item -LiteralPath $ArchivePath).Length
        Marker=$markerExists; NameMatches=$nameMatches; TempResidual=$residual.Count; Passed=$passed
    })
}

foreach ($case in $cases) {
    $caseFolder = Join-Path $runRoot $case.Name
    New-Item -ItemType Directory -Force $caseFolder | Out-Null
    Copy-Item (Join-Path $runRoot $case.File) (Join-Path $caseFolder $case.File)
    $archivePath = Join-Path $caseFolder 'payload.7z'
    New-Archive $caseFolder 'payload.7z' @($case.File) $case.Method
    Run-Case $case.Name $archivePath $case.Exit $case.File $case.Marker
}

if (-not $PositiveOnly) {
function Make-NegativeArchive([string]$Name, [string[]]$Files, [string[]]$Method) {
    $folder = Join-Path $runRoot $Name
    New-Item -ItemType Directory -Force $folder | Out-Null
    foreach ($file in $Files) { Copy-Item (Join-Path $runRoot $file) (Join-Path $folder $file) }
    $archivePath = Join-Path $folder 'payload.7z'
    New-Archive $folder 'payload.7z' $Files $Method
    Run-Case $Name $archivePath 68 '' $false
}

Make-NegativeArchive 'reject-lzma2' @('child-x86.exe') @('-m0=LZMA2')
Make-NegativeArchive 'reject-copy' @('child-x86.exe') @('-m0=Copy')
Make-NegativeArchive 'reject-multiple-files' @('child-x86.exe','child-x64.exe') @('-m0=BCJ2','-m1=LZMA')
$txtFolder = Join-Path $runRoot 'reject-non-exe-name'
New-Item -ItemType Directory -Force $txtFolder | Out-Null
Push-Location $txtFolder
try {
    Copy-Item (Join-Path $runRoot 'child-x86.exe') payload.txt
    $log = & $SevenZip a -t7z -mhc=off -mmt=off -m0=BCJ2 -m1=LZMA payload.7z payload.txt 2>&1
    if ($LASTEXITCODE) { $log | Out-Host; throw '7-Zip failed creating non-EXE negative case' }
} finally { Pop-Location }
Run-Case 'reject-non-exe-name' (Join-Path $txtFolder 'payload.7z') 68 '' $false
Make-NegativeArchive 'reject-bzip2' @('child-x86.exe') @('-m0=BZip2')

$badDir = Join-Path $runRoot 'reject-truncated'
New-Item -ItemType Directory -Force $badDir | Out-Null
$badPackage = Join-Path $badDir 'package.exe'
$bad = [byte[]]::new($sfxBytes.Length + 32)
[Array]::Copy($sfxBytes, $bad, $sfxBytes.Length)
[Array]::Copy([byte[]]@(0x37,0x7A,0xBC,0xAF,0x27,0x1C), 0, $bad, $sfxBytes.Length, 6)
$bad[$sfxBytes.Length + 6] = 1
[IO.File]::WriteAllBytes($badPackage, $bad)
$temp = Join-Path $badDir 'temp'
New-Item -ItemType Directory -Force $temp | Out-Null
$oldTemp, $oldTmp = $env:TEMP, $env:TMP
try { $env:TEMP=$temp; $env:TMP=$temp; $process=Start-SfxWithTimeout $badPackage }
finally { $env:TEMP=$oldTemp; $env:TMP=$oldTmp }
$residual = @(Get-ChildItem -LiteralPath $temp -Force)
$results.Add([pscustomobject]@{Name='reject-invalid-version';ExpectedExit=65;ActualExit=$process.ExitCode;TimedOut=$process.TimedOut;FileBytes=0;ArchiveBytes=0;Marker=$false;NameMatches=$false;TempResidual=$residual.Count;Passed=(-not $process.TimedOut -and $process.ExitCode -eq 65 -and $residual.Count -eq 0)})

$noArchiveDir = Join-Path $runRoot 'reject-no-archive'
New-Item -ItemType Directory -Force $noArchiveDir | Out-Null
$noArchive = Join-Path $noArchiveDir 'package.exe'
[IO.File]::WriteAllBytes($noArchive, $sfxBytes)
$temp = Join-Path $noArchiveDir 'temp'
New-Item -ItemType Directory -Force $temp | Out-Null
$oldTemp, $oldTmp = $env:TEMP, $env:TMP
try { $env:TEMP=$temp; $env:TMP=$temp; $process=Start-SfxWithTimeout $noArchive }
finally { $env:TEMP=$oldTemp; $env:TMP=$oldTmp }
$residual = @(Get-ChildItem -LiteralPath $temp -Force)
$results.Add([pscustomobject]@{Name='reject-no-archive';ExpectedExit=81;ActualExit=$process.ExitCode;TimedOut=$process.TimedOut;FileBytes=0;ArchiveBytes=0;Marker=$false;NameMatches=$false;TempResidual=$residual.Count;Passed=(-not $process.TimedOut -and $process.ExitCode -eq 81 -and $residual.Count -eq 0)})
}

$csv = Join-Path $runRoot 'results.csv'
$results | Export-Csv -LiteralPath $csv -NoTypeInformation -Encoding utf8
$results | Format-Table Name, FileBytes, ArchiveBytes, ExpectedExit, ActualExit, TimedOut, Marker, NameMatches, TempResidual, Passed -AutoSize
Write-Output "Results: $csv"
if (($results | Where-Object { -not $_.Passed }).Count) { throw 'One or more SFX pressure cases failed.' }
