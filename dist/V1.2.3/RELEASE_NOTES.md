# 7zipSfx V1.2.3

## 交付件

- `SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe` — 极简 x86 版，2,108 B，比 V1.2.2 减少 38 B。
- `SfxSetup-x86-full-original-oz-crinkler-32m.exe` — 基于 7-Zip 原始 SfxSetup 的全功能 x86 版，13,999 B。

## 本版变化

- 极简入口直接移除五个冗余局部变量初始化；解析器会初始化输出参数，`WriteFile` 会填入写入长度。
- Release 定义 `SFX_NO_CHILD_EXIT_CODE`，省去子进程退出码获取和显式关闭两个子进程句柄。仍等待子进程完成、删除解压文件并移除临时目录；SFX 自身返回 0。DebugChecks 不定义该宏，保留退出码传递。
- Crinkler 使用 TinyImport、32 MiB hash 和默认 100 次 hash tries。

## 验证

- 精简 Release 正向压力样例 8/8 通过；确认启动 marker、原文件名和 TEMP 清理正确，SFX 返回 0。
- DebugChecks 正反向压力样例 15/15 通过；负例拒绝码正确，子程序退出码仍会传递。
- 全功能版正向压力样例 8/8 解压启动并清理 TEMP；按上游行为返回自身退出码 0。
- Release 假定输入归档有效，要求 7z 数据紧接 stub 的固定偏移；解析器仅支持声明的单文件 LZMA/BCJ/BCJ2 布局。

## 压力测试结果

- 精简 Release：`build/sfx-pressure/20261207-063237/results.csv`
- DebugChecks：`build/sfx-pressure/20261207-063300/results.csv`
- 全功能版：`build/sfx-pressure/20261207-063323/results.csv`
