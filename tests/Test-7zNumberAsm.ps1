$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build\test-7z-number-asm'
$source = Join-Path $root 'src\lzmacapi\SRC\lzma_static_x86.asm'
$test = Join-Path $PSScriptRoot 'test_7z_number_asm.c'
$object = Join-Path $build 'lzma_static_x86.obj'
$exe = Join-Path $build 'test_7z_number_asm.exe'
New-Item -ItemType Directory -Force $build | Out-Null

& nasm -f win32 -O9 $source -o $object
if ($LASTEXITCODE) { throw 'NASM failed.' }
& clang-cl --target=i686-pc-windows-msvc /nologo /clang:-Oz /TC $test $object "/Fe:$exe" /link /subsystem:console
if ($LASTEXITCODE) { throw 'clang-cl failed.' }
& $exe
if ($LASTEXITCODE) { throw '7z UINT64 reader test failed.' }
