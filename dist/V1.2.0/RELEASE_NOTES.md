# 7zipSfx V1.2.0

## 交付件

- `SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe` — 极简 x86 版，2,604 B。支持范围与 V1.1.0 相同，BCJ 使用针对当前 SFX 调用条件优化的 x86 汇编实现。
- `SfxSetup-x86-full-original-oz-crinkler-32m.exe` — 基于 7-Zip 原始 SfxSetup 的全功能 x86 版，13,817 B。

极简版相对 V1.1.0 从 2,741 B 减少 137 B；全功能版从 13,943 B 减少 126 B。全功能版的变化来自 Release 移除 BCJ2 输入边界检查，与 BCJ 汇编替换无关。

## 验证

- 7-Zip 3.12、9.22 beta、15.14 和 26.04 的归档兼容性矩阵沿用 V1.1.0 结果。
- 50,000 组随机/构造数据及相邻候选指令边界样例，与 SDK C BCJ 输出逐字节一致。
- 8 个正向压力样例全部通过，覆盖 BCJ、BCJ2、不同大小文件和 x64 子程序；退出码、启动标记、文件名及 TEMP 清理正确。
- 正式配对构建成功。全功能版保留 `wcscpy`、`wcscat`、`GetVersionExA` 弃用警告。

Release 假定归档有效，不保证对损坏归档给出固定拒绝码；负向归档应使用 DebugChecks 版验证。
