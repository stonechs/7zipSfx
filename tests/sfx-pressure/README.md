# SFX 7-Zip 压力测试

运行：

```powershell
pwsh -NoProfile -File .\tests\sfx-pressure\Run-SfxPressure.ps1
```

脚本用 clang-cl 构建无害 x86/x64 测试程序，用本机 7-Zip 生成 7z 归档，并把归档接到指定 SFX 后运行。每轮产物和 `results.csv` 写入忽略的 `build/sfx-pressure/<时间戳>/` 目录。可用参数覆盖 SFX、7z、clang-cl 路径和输出目录：

```powershell
pwsh -NoProfile -File .\tests\sfx-pressure\Run-SfxPressure.ps1 -Sfx .\dist\SfxSetup-x86-micro-lzma-bcj2-minimal-crinkler-o1-32m.exe
```

对带命令行参数转发的正式版验证引号内外路径、原始参数和 TEMP 清理：

```powershell
pwsh -NoProfile -File .\tests\sfx-pressure\Run-ArgumentForwarding.ps1
```

正向样例覆盖 x86/x64 PE、不同 LZMA 字典，以及约 83.5 KiB 到 16.1 MiB 的文件长度；大样例在 PE 尾部附加重复或伪随机数据，Windows 会忽略这些 overlay，测试程序会写 marker 并返回指定退出码。

正向样例同时覆盖 BCJ + LZMA 与 BCJ2 + LZMA。负向样例覆盖 LZMA2、Copy、BZip2、多文件、非 `.exe` 文件名、无效 7z 版本和无归档输入。当前 SFX 对不支持的 7z 方法、多文件和非 EXE 文件返回 68；无效版本返回 65；没有归档返回 81。脚本还确认这些路径没有启动测试程序或留下 TEMP 文件。每个 SFX 进程最多等待 60 秒，超时会终止进程树并记为失败。
