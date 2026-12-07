<#
.SYNOPSIS
清除 PE 文件中的基址重定位与调试数据，并在安全时移除尾部节以缩短文件。

.DESCRIPTION
清空 Base Relocation 数据目录与 .reloc 节原始内容，并设置 RELOCS_STRIPPED。
清空 Debug 数据目录、调试记录、记录所指向的调试负载和 .debug 节内容。
可物理移除 .reloc/.debug* 节并更新文件偏移、节表、节数和 SizeOfImage；
默认写入输入文件旁的
<文件名>-stripped<扩展名>；原文件不会被原地修改。

.PARAMETER InputPath
要处理的 PE 文件。

.PARAMETER OutputPath
输出文件路径。省略时写到输入文件旁的 -stripped 文件。

.PARAMETER Force
允许覆盖已存在的输出文件。

.EXAMPLE
pwsh -File .\tools\strip-pe-reloc-debug.ps1 D:\tools\EasyDuplicate.exe

.EXAMPLE
pwsh -File .\tools\strip-pe-reloc-debug.ps1 app.exe app-clean.exe
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true, Position = 0)]
    [string]$InputPath,

    [Parameter(Position = 1)]
    [string]$OutputPath,

    [switch]$Force
)

$ErrorActionPreference = 'Stop'

function Read-U16([byte[]]$Buffer, [long]$Offset) {
    if ($Offset -lt 0 -or $Offset + 2 -gt $Buffer.LongLength) { throw 'PE 头字段越界。' }
    return [BitConverter]::ToUInt16($Buffer, [int]$Offset)
}

function Read-U32([byte[]]$Buffer, [long]$Offset) {
    if ($Offset -lt 0 -or $Offset + 4 -gt $Buffer.LongLength) { throw 'PE 头字段越界。' }
    return [BitConverter]::ToUInt32($Buffer, [int]$Offset)
}

function Write-U16([byte[]]$Buffer, [long]$Offset, [uint16]$Value) {
    if ($Offset -lt 0 -or $Offset + 2 -gt $Buffer.LongLength) { throw 'PE 头字段越界。' }
    [Array]::Copy([BitConverter]::GetBytes($Value), 0, $Buffer, [int]$Offset, 2)
}

function Write-U32([byte[]]$Buffer, [long]$Offset, [uint32]$Value) {
    if ($Offset -lt 0 -or $Offset + 4 -gt $Buffer.LongLength) { throw 'PE 头字段越界。' }
    [Array]::Copy([BitConverter]::GetBytes($Value), 0, $Buffer, [int]$Offset, 4)
}

function Align-Up([uint64]$Value, [uint32]$Alignment) {
    if ($Alignment -eq 0) { throw 'PE SectionAlignment 为 0。' }
    $remainder = $Value % [uint64]$Alignment
    if ($remainder -eq 0) { return $Value }
    return $Value + ([uint64]$Alignment - $remainder)
}

function Clear-U32Pair([byte[]]$Buffer, [long]$Offset) {
    if ($Offset -lt 0 -or $Offset + 8 -gt $Buffer.LongLength) { throw 'PE 数据目录越界。' }
    [Array]::Clear($Buffer, [int]$Offset, 8)
}

function Get-RvaFileOffset {
    param(
        [uint32]$Rva,
        [uint64]$Length,
        [object[]]$Sections,
        [uint32]$SizeOfHeaders,
        [long]$FileLength
    )

    $start = [uint64]$Rva
    $end = $start + $Length
    if ($end -lt $start) { throw 'RVA 范围溢出。' }

    if ($start -lt [uint64]$SizeOfHeaders -and $end -le [uint64]$SizeOfHeaders) {
        if ($end -gt [uint64]$FileLength) { throw 'RVA 指向文件范围之外。' }
        return [long]$start
    }

    foreach ($section in $Sections) {
        $sectionStart = [uint64]$section.VirtualAddress
        $sectionRawEnd = $sectionStart + [uint64]$section.SizeOfRawData
        if ($start -ge $sectionStart -and $end -le $sectionRawEnd) {
            $offset = [uint64]$section.PointerToRawData + ($start - $sectionStart)
            if ($offset + $Length -gt [uint64]$FileLength) { throw '节中的 RVA 指向文件范围之外。' }
            return [long]$offset
        }
    }

    throw ('RVA 0x{0:X8}（长度 0x{1:X}）没有对应的原始文件数据。' -f $Rva, $Length)
}

function Add-ClearRange {
    param(
        [System.Collections.Generic.List[object]]$Ranges,
        [long]$Start,
        [long]$Length,
        [string]$Reason,
        [long]$FileLength
    )

    if ($Length -le 0) { return }
    if ($Start -lt 0 -or $Start + $Length -gt $FileLength) {
        throw ("{0} 数据范围超出文件边界。" -f $Reason)
    }
    $Ranges.Add([pscustomobject]@{ Start = $Start; End = $Start + $Length; Reason = $Reason })
}

function Test-Overlap([long]$AStart, [long]$AEnd, [long]$BStart, [long]$BEnd) {
    return ($AStart -lt $BEnd -and $BStart -lt $AEnd)
}

$resolvedInput = (Resolve-Path -LiteralPath $InputPath).Path
if (-not (Test-Path -LiteralPath $resolvedInput -PathType Leaf)) { throw "输入文件不是普通文件：$resolvedInput" }

if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $inputItem = Get-Item -LiteralPath $resolvedInput
    $OutputPath = Join-Path $inputItem.DirectoryName ($inputItem.BaseName + '-stripped' + $inputItem.Extension)
}
$outputDirectory = [IO.Path]::GetFullPath((Split-Path -Parent $OutputPath))
$outputName = Split-Path -Leaf $OutputPath
if ([string]::IsNullOrWhiteSpace($outputName)) { throw '输出路径必须包含文件名。' }
[IO.Directory]::CreateDirectory($outputDirectory) | Out-Null
$resolvedOutput = [IO.Path]::GetFullPath((Join-Path $outputDirectory $outputName))
if ([string]::Equals($resolvedInput, $resolvedOutput, [StringComparison]::OrdinalIgnoreCase)) {
    throw '输入和输出路径相同；脚本不会原地修改输入文件。'
}
if ((Test-Path -LiteralPath $resolvedOutput) -and -not $Force) {
    throw "输出文件已存在。指定 -Force 才会覆盖：$resolvedOutput"
}

[byte[]]$bytes = [IO.File]::ReadAllBytes($resolvedInput)
if ($bytes.Length -lt 0x100) { throw '文件太小，不是有效的 PE 文件。' }
$inputFileLength = [long]$bytes.LongLength

$peOffset = [long](Read-U32 $bytes 0x3C)
if ($peOffset + 24 -gt $bytes.LongLength -or
    $bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45 -or
    $bytes[$peOffset + 2] -ne 0 -or $bytes[$peOffset + 3] -ne 0) {
    throw '找不到有效的 PE 签名。'
}

$coffOffset = $peOffset + 4
$sectionCount = Read-U16 $bytes ($coffOffset + 2)
$optionalSize = Read-U16 $bytes ($coffOffset + 16)
$characteristicsOffset = $coffOffset + 18
$optionalOffset = $coffOffset + 20
if ($sectionCount -eq 0 -or $sectionCount -gt 96) { throw "异常的 PE 节数量：$sectionCount" }
if ($optionalOffset + $optionalSize -gt $bytes.LongLength) { throw '可选头超出文件范围。' }

$magic = Read-U16 $bytes $optionalOffset
switch ($magic) {
    0x10B { $directoryCountOffset = $optionalOffset + 92; $directoryOffset = $optionalOffset + 96 }
    0x20B { $directoryCountOffset = $optionalOffset + 108; $directoryOffset = $optionalOffset + 112 }
    default { throw ('不支持的 PE Optional Header 类型：0x{0:X4}' -f $magic) }
}

$numberOfDirectories = Read-U32 $bytes $directoryCountOffset
$sizeOfHeaders = Read-U32 $bytes ($optionalOffset + 60)
$sectionTable = $optionalOffset + $optionalSize
if ($sectionTable + ([long]$sectionCount * 40) -gt $bytes.LongLength) { throw '节表超出文件范围。' }
if ($directoryOffset + ([long]$numberOfDirectories * 8) -gt ($optionalOffset + $optionalSize)) {
    throw '数据目录表超出可选头范围。'
}

$sections = [System.Collections.Generic.List[object]]::new()
for ($i = 0; $i -lt $sectionCount; $i++) {
    $offset = $sectionTable + ($i * 40)
    $nameBytes = $bytes[$offset..($offset + 7)]
    $name = [Text.Encoding]::ASCII.GetString($nameBytes).TrimEnd([char]0)
    $sections.Add([pscustomobject]@{
        HeaderOffset = $offset
        Name = $name
        VirtualSize = Read-U32 $bytes ($offset + 8)
        VirtualAddress = Read-U32 $bytes ($offset + 12)
        SizeOfRawData = Read-U32 $bytes ($offset + 16)
        PointerToRawData = Read-U32 $bytes ($offset + 20)
    })
}

$clearRanges = [System.Collections.Generic.List[object]]::new()
$directoryRanges = [System.Collections.Generic.List[object]]::new()
$directoryCount = [Math]::Min([uint32]16, $numberOfDirectories)
for ($i = 0; $i -lt $directoryCount; $i++) {
    $rva, $size = [BitConverter]::ToUInt32($bytes, [int]($directoryOffset + $i * 8)),
                  [BitConverter]::ToUInt32($bytes, [int]($directoryOffset + $i * 8 + 4))
    if ($rva -ne 0 -and $size -ne 0) {
        try {
            $fileOffset = Get-RvaFileOffset -Rva $rva -Length $size -Sections $sections.ToArray() `
                -SizeOfHeaders $sizeOfHeaders -FileLength $bytes.LongLength
            $directoryRanges.Add([pscustomobject]@{ Index = $i; Start = $fileOffset; End = $fileOffset + [long]$size })
        } catch {
            # Some directories (for example certificates) use file offsets, not RVAs.
            if ($i -ne 4) { throw }
        }
    }
}

# Base relocations: clear the complete .reloc section, including alignment bytes.
$relocDirectory = $null
if ($numberOfDirectories -gt 5) {
    $relocRva = Read-U32 $bytes ($directoryOffset + 5 * 8)
    $relocSize = Read-U32 $bytes ($directoryOffset + 5 * 8 + 4)
    if (($relocRva -eq 0) -xor ($relocSize -eq 0)) { throw 'Base Relocation 目录的 RVA/大小不一致。' }
    if ($relocRva -ne 0) {
        $relocOffset = Get-RvaFileOffset -Rva $relocRva -Length $relocSize -Sections $sections.ToArray() `
            -SizeOfHeaders $sizeOfHeaders -FileLength $bytes.LongLength
        $relocDirectory = [pscustomobject]@{ Start = $relocOffset; End = $relocOffset + [long]$relocSize }
        Add-ClearRange $clearRanges $relocOffset $relocSize 'Base Relocation 目录' $bytes.LongLength
    }
}
foreach ($section in $sections) {
    if ($section.Name -eq '.reloc' -and $section.SizeOfRawData -gt 0) {
        Add-ClearRange $clearRanges ([long]$section.PointerToRawData) ([long]$section.SizeOfRawData) '.reloc 节' $bytes.LongLength
    }
}

# Debug directory records and their referenced CodeView/other debug payloads.
$debugDirectory = $null
$debugPayloadRanges = [System.Collections.Generic.List[object]]::new()
if ($numberOfDirectories -gt 6) {
    $debugRva = Read-U32 $bytes ($directoryOffset + 6 * 8)
    $debugSize = Read-U32 $bytes ($directoryOffset + 6 * 8 + 4)
    if (($debugRva -eq 0) -xor ($debugSize -eq 0)) { throw 'Debug 目录的 RVA/大小不一致。' }
    if ($debugRva -ne 0) {
        if (($debugSize % 28) -ne 0) { throw 'Debug 目录大小不是 IMAGE_DEBUG_DIRECTORY 记录长度的整数倍。' }
        $debugOffset = Get-RvaFileOffset -Rva $debugRva -Length $debugSize -Sections $sections.ToArray() `
            -SizeOfHeaders $sizeOfHeaders -FileLength $bytes.LongLength
        $debugDirectory = [pscustomobject]@{ Start = $debugOffset; End = $debugOffset + [long]$debugSize }
        Add-ClearRange $clearRanges $debugOffset $debugSize 'Debug 目录记录' $bytes.LongLength

        for ($record = 0; $record -lt $debugSize; $record += 28) {
            $recordOffset = $debugOffset + $record
            $payloadSize = Read-U32 $bytes ($recordOffset + 16)
            $payloadRva = Read-U32 $bytes ($recordOffset + 20)
            $payloadPointer = Read-U32 $bytes ($recordOffset + 24)
            if ($payloadSize -eq 0) { continue }
            if ($payloadPointer -ne 0) {
                $payloadOffset = [long]$payloadPointer
                if ($payloadOffset + [long]$payloadSize -gt $bytes.LongLength) { throw 'Debug payload 的文件偏移超出文件边界。' }
            } elseif ($payloadRva -ne 0) {
                $payloadOffset = Get-RvaFileOffset -Rva $payloadRva -Length $payloadSize -Sections $sections.ToArray() `
                    -SizeOfHeaders $sizeOfHeaders -FileLength $bytes.LongLength
            } else {
                throw 'Debug 记录有数据长度，但没有有效的数据地址。'
            }
            $payloadRange = [pscustomobject]@{ Start = $payloadOffset; End = $payloadOffset + [long]$payloadSize }
            $debugPayloadRanges.Add($payloadRange)
            Add-ClearRange $clearRanges $payloadOffset $payloadSize 'Debug payload' $bytes.LongLength
        }
    }
}
foreach ($section in $sections) {
    if ($section.Name.StartsWith('.debug', [StringComparison]::OrdinalIgnoreCase) -and $section.SizeOfRawData -gt 0) {
        $debugSectionRange = [pscustomobject]@{
            Start = [long]$section.PointerToRawData
            End = [long]$section.PointerToRawData + [long]$section.SizeOfRawData
        }
        $debugPayloadRanges.Add($debugSectionRange)
        Add-ClearRange $clearRanges $debugSectionRange.Start $section.SizeOfRawData '.debug 节' $bytes.LongLength
    }
}

# Refuse to erase a debug payload that aliases another live PE data directory.
$protectedDirectories = $directoryRanges | Where-Object { $_.Index -notin @(4, 5, 6) }
foreach ($debugRange in $debugPayloadRanges) {
    foreach ($protected in $protectedDirectories) {
        if (Test-Overlap $debugRange.Start $debugRange.End $protected.Start $protected.End) {
            throw "Debug payload 与 PE 数据目录 $($protected.Index) 重叠；为避免破坏程序，未生成输出。"
        }
    }
}

# Prepare physical removal of all named relocation/debug sections. Their raw ranges
# are removed from the byte stream; all following file-offset pointers are remapped.
$removedSections = [System.Collections.Generic.List[object]]::new()
$removedSections.AddRange([object[]]@($sections | Where-Object {
    $_.Name -eq '.reloc' -or $_.Name.StartsWith('.debug', [StringComparison]::OrdinalIgnoreCase)
}))
$removedRanges = [System.Collections.Generic.List[object]]::new()
foreach ($section in $removedSections) {
    if ($section.SizeOfRawData -eq 0) { continue }
    $start = [long]$section.PointerToRawData
    $end = $start + [long]$section.SizeOfRawData
    if ($start -lt [long]$sizeOfHeaders -or $end -gt $inputFileLength) {
        throw "目标节 $($section.Name) 的原始数据范围无效；未生成输出。"
    }
    $removedRanges.Add([pscustomobject]@{ Start = $start; End = $end })
}
$sortedRemovedRanges = @($removedRanges | Sort-Object Start, End)
for ($i = 0; $i -lt $sortedRemovedRanges.Count; $i++) {
    $range = $sortedRemovedRanges[$i]
    if ($i -gt 0 -and $range.Start -lt $sortedRemovedRanges[$i - 1].End) {
        throw '待移除节的原始数据范围彼此重叠；未生成输出。'
    }
    foreach ($section in $sections) {
        if ($section.HeaderOffset -in @($removedSections | ForEach-Object HeaderOffset)) { continue }
        if ($section.SizeOfRawData -eq 0) { continue }
        $otherStart = [long]$section.PointerToRawData
        $otherEnd = $otherStart + [long]$section.SizeOfRawData
        if (Test-Overlap $range.Start $range.End $otherStart $otherEnd) {
            throw "目标节 $($removedSections | Where-Object { $_.PointerToRawData -eq $range.Start } | Select-Object -First 1 -ExpandProperty Name) 与其他节的原始数据重叠；未生成输出。"
        }
    }
    foreach ($directory in ($directoryRanges | Where-Object { $_.Index -notin @(4, 5, 6) })) {
        if (Test-Overlap $range.Start $range.End $directory.Start $directory.End) {
            throw "待移除节与 PE 数据目录 $($directory.Index) 重叠；为避免破坏程序，未生成输出。"
        }
    }
}
$remainingSections = @($sections | Where-Object { $_.HeaderOffset -notin @($removedSections | ForEach-Object HeaderOffset) })
$removedBytes = [long]0
foreach ($range in $sortedRemovedRanges) { $removedBytes += $range.End - $range.Start }
$newFileLength = $inputFileLength - $removedBytes
if ($removedSections.Count -gt 0 -and $remainingSections.Count -eq 0) {
    throw '移除目标节后 PE 将不含任何节；未生成输出。'
}

function Get-RemappedFileOffset([uint32]$Offset, [string]$Label) {
    if ($Offset -eq 0) { return [uint32]0 }
    $delta = [long]0
    foreach ($range in $sortedRemovedRanges) {
        if ([long]$Offset -ge $range.Start -and [long]$Offset -lt $range.End) {
            throw "$Label 指向待移除节的数据；未生成输出。"
        }
        if ([long]$Offset -ge $range.End) { $delta += $range.End - $range.Start }
    }
    $mapped = [long]$Offset - $delta
    if ($mapped -lt 0 -or $mapped -gt [uint32]::MaxValue) { throw "$Label 重映射后越界。" }
    return [uint32]$mapped
}

function Assert-RangeOutsideRemoved([uint32]$Offset, [uint64]$Length, [string]$Label) {
    if ($Offset -eq 0 -or $Length -eq 0) { return }
    $end = [uint64]$Offset + $Length
    foreach ($range in $sortedRemovedRanges) {
        if (Test-Overlap ([long]$Offset) ([long]$end) $range.Start $range.End) {
            throw "$Label 与待移除节重叠；未生成输出。"
        }
    }
}

# Validate and remap non-section file-offset tables before changing any offsets.
$symbolTableOffset = Read-U32 $bytes ($coffOffset + 8)
$symbolCount = Read-U32 $bytes ($coffOffset + 12)
if ($symbolTableOffset -ne 0) {
    $symbolTableSize = [uint64]$symbolCount * 18
    if ([uint64]$symbolTableOffset + $symbolTableSize -gt [uint64]$inputFileLength) { throw 'COFF 符号表超出文件范围。' }
    Assert-RangeOutsideRemoved $symbolTableOffset $symbolTableSize 'COFF 符号表'
}
$securityDirectoryOffset = $null
$securityFileOffset = [uint32]0
$securitySize = [uint32]0
if ($numberOfDirectories -gt 4) {
    $securityDirectoryOffset = $directoryOffset + 4 * 8
    $securityFileOffset = Read-U32 $bytes $securityDirectoryOffset
    $securitySize = Read-U32 $bytes ($securityDirectoryOffset + 4)
    if (($securityFileOffset -eq 0) -xor ($securitySize -eq 0)) { throw 'Security 目录的文件偏移/大小不一致。' }
    if ($securityFileOffset -ne 0) {
        if ([uint64]$securityFileOffset + [uint64]$securitySize -gt [uint64]$inputFileLength) { throw 'Security 证书表超出文件范围。' }
        Assert-RangeOutsideRemoved $securityFileOffset $securitySize 'Security 证书表'
    }
}
foreach ($section in $remainingSections) {
    foreach ($field in @(
        @{ Offset = 24; CountOffset = 32; EntrySize = 10; Label = 'COFF 重定位表' },
        @{ Offset = 28; CountOffset = 34; EntrySize = 6; Label = '行号表' }
    )) {
        $pointer = Read-U32 $bytes ($section.HeaderOffset + $field.Offset)
        $count = Read-U16 $bytes ($section.HeaderOffset + $field.CountOffset)
        if ($pointer -ne 0) {
            $tableSize = [uint64]$count * [uint64]$field.EntrySize
            if ([uint64]$pointer + $tableSize -gt [uint64]$inputFileLength) { throw "$($field.Label) 超出文件范围。" }
            Assert-RangeOutsideRemoved $pointer $tableSize $field.Label
        }
    }
}

# Merge intersecting clear ranges so each byte is cleared once. Bytes in physically
# removed sections are cleared in the source buffer but omitted from the output.
$sortedRanges = @($clearRanges | Sort-Object Start, End)
$mergedRanges = [System.Collections.Generic.List[object]]::new()
foreach ($range in $sortedRanges) {
    if ($mergedRanges.Count -eq 0 -or $range.Start -gt $mergedRanges[$mergedRanges.Count - 1].End) {
        $mergedRanges.Add([pscustomobject]@{ Start = $range.Start; End = $range.End })
    } else {
        $last = $mergedRanges[$mergedRanges.Count - 1]
        if ($range.End -gt $last.End) { $last.End = $range.End }
    }
}

$bytesCleared = [long]0
foreach ($range in $mergedRanges) {
    $length = [int]($range.End - $range.Start)
    [Array]::Clear($bytes, [int]$range.Start, $length)
    $bytesCleared += $length
}

if ($numberOfDirectories -gt 5) { Clear-U32Pair $bytes ($directoryOffset + 5 * 8) }
if ($numberOfDirectories -gt 6) { Clear-U32Pair $bytes ($directoryOffset + 6 * 8) }
$characteristics = Read-U16 $bytes $characteristicsOffset
Write-U16 $bytes $characteristicsOffset ([uint16]($characteristics -bor 0x0001)) # IMAGE_FILE_RELOCS_STRIPPED

if ($removedSections.Count -gt 0) {
    $retainedHeaders = @($remainingSections | Sort-Object HeaderOffset)

    if ($symbolTableOffset -ne 0) {
        Write-U32 $bytes ($coffOffset + 8) (Get-RemappedFileOffset $symbolTableOffset 'COFF 符号表')
    }
    if ($securityFileOffset -ne 0) {
        Write-U32 $bytes $securityDirectoryOffset (Get-RemappedFileOffset $securityFileOffset 'Security 证书表')
    }
    foreach ($section in $remainingSections) {
        foreach ($fieldOffset in @(20, 24, 28)) {
            $pointer = Read-U32 $bytes ($section.HeaderOffset + $fieldOffset)
            if ($pointer -ne 0) {
                Write-U32 $bytes ($section.HeaderOffset + $fieldOffset) (Get-RemappedFileOffset $pointer '节文件偏移')
            }
        }
    }

    for ($i = 0; $i -lt $retainedHeaders.Count; $i++) {
        $destination = $sectionTable + ($i * 40)
        [Array]::Copy($bytes, [int]$retainedHeaders[$i].HeaderOffset, $bytes, [int]$destination, 40)
    }
    $newSectionCount = [uint16]$retainedHeaders.Count
    Write-U16 $bytes ($coffOffset + 2) $newSectionCount
    for ($i = $retainedHeaders.Count; $i -lt $sectionCount; $i++) {
        [Array]::Clear($bytes, [int]($sectionTable + ($i * 40)), 40)
    }

    $sectionAlignment = Read-U32 $bytes ($optionalOffset + 32)
    $imageEnd = [uint64]$sizeOfHeaders
    foreach ($section in $retainedHeaders) {
        $virtualSize = [uint64]$section.VirtualSize
        if ($virtualSize -eq 0) { $virtualSize = [uint64]$section.SizeOfRawData }
        $sectionEnd = [uint64]$section.VirtualAddress + $virtualSize
        if ($sectionEnd -gt $imageEnd) { $imageEnd = $sectionEnd }
    }
    $newSizeOfImage = Align-Up $imageEnd $sectionAlignment
    if ($newSizeOfImage -gt [uint32]::MaxValue) { throw '更新后的 SizeOfImage 超出 PE 可表示范围。' }
    Write-U32 $bytes ($optionalOffset + 56) ([uint32]$newSizeOfImage)
    [byte[]]$compactedBytes = [byte[]]::new([int]$newFileLength)
    $sourceOffset = [long]0
    $destinationOffset = [long]0
    foreach ($range in $sortedRemovedRanges) {
        $copyLength = $range.Start - $sourceOffset
        if ($copyLength -gt 0) {
            [Array]::Copy($bytes, [int]$sourceOffset, $compactedBytes, [int]$destinationOffset, [int]$copyLength)
            $destinationOffset += $copyLength
        }
        $sourceOffset = $range.End
    }
    $tailLength = $inputFileLength - $sourceOffset
    if ($tailLength -gt 0) {
        [Array]::Copy($bytes, [int]$sourceOffset, $compactedBytes, [int]$destinationOffset, [int]$tailLength)
    }
    $bytes = $compactedBytes
}

$tempPath = Join-Path $outputDirectory ('.' + $outputName + '.' + [Guid]::NewGuid().ToString('N') + '.tmp')
try {
    [IO.File]::WriteAllBytes($tempPath, $bytes)
    if ((Get-Item -LiteralPath $tempPath).Length -ne $newFileLength) {
        throw '内部校验失败：输出文件长度与计算结果不符。'
    }
    if ($Force -and (Test-Path -LiteralPath $resolvedOutput)) {
        Move-Item -LiteralPath $tempPath -Destination $resolvedOutput -Force
    } else {
        Move-Item -LiteralPath $tempPath -Destination $resolvedOutput
    }
} finally {
    if (Test-Path -LiteralPath $tempPath) { Remove-Item -LiteralPath $tempPath -Force }
}

[pscustomobject]@{
    InputPath = $resolvedInput
    OutputPath = $resolvedOutput
    FileSizeBytes = $bytes.Length
    BytesCleared = $bytesCleared
    RelocationDirectoryCleared = ($numberOfDirectories -gt 5)
    DebugDirectoryCleared = ($numberOfDirectories -gt 6)
    RelocSectionCount = @($sections | Where-Object Name -eq '.reloc').Count
    DebugSectionCount = @($sections | Where-Object { $_.Name.StartsWith('.debug', [StringComparison]::OrdinalIgnoreCase) }).Count
    SectionsRemoved = $removedSections.Count
    BytesRemoved = ($inputFileLength - $newFileLength)
    LayoutPreserved = ($removedSections.Count -eq 0)
}
