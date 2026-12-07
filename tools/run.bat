@echo off
setlocal

if "%~1"=="" (
    echo 用法：将 EXE 拖到 run.bat 上，或运行 run.bat "输入.exe"
    pause
    exit /b 2
)

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0strip-pe-reloc-debug.ps1" -InputPath "%~1"
set "result=%errorlevel%"
pause
exit /b %result%
