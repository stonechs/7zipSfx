# 7zipSfx V1.2.4

## 交付件

- `SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe` — 极简 x86 版，2,106 B，比 V1.2.3 小 2 B。
- `SfxSetup-x86-full-original-oz-crinkler-32m.exe` — 基于 7-Zip 原始 SfxSetup 的全功能 x86 版，13,999 B。

## 本版变化

- 精简版 x86 LZMA 汇编改用 `AAM 9` / `AAM 5` 拆分 `lc/lp/pb`，指令长度由 32 B 降至 18 B。
- 使用字节属性槽及已消费参数槽保存边界值；保留 dword 状态 4 字节对齐，局部栈深从 56 B 降至 40 B。
- `.lzma` COFF 节由 720 B 降至 706 B。16 MiB BCJ2+LZMA 解码基准中位数约慢 0.9%；全功能版未改动。

## 构建配置

- 极简版：GCC `-Oz`、Crinkler TinyImport、32 MiB hash。
- 全功能版：Clang-cl `-O1 -Oz`、Crinkler 普通导入、32 MiB hash。

## 验证

- 精简版与全功能版正向压力样例均通过 8/8；确认 marker、输出文件名和 TEMP 清理。
- 精简版 Release 假定归档有效；本次未运行负向归档。
- CSV：`build/sfx-pressure-v124-micro/20261207-081404/results.csv`、`build/sfx-pressure-v124-full/20261207-081430/results.csv`。
