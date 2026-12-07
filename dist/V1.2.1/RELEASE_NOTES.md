# 7zipSfx V1.2.1

## 交付件

- `SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe` — 极简 x86 版，2,532 B。
- `SfxSetup-x86-full-original-oz-crinkler-32m.exe` — 基于 7-Zip 原始 SfxSetup 的全功能 x86 版，13,999 B；支持 2-coder 与 4-coder BCJ2 解码布局。

两种构建的 Release BCJ2 解码器都使用 `src/Lzma922/Bcj2Decode.asm`。DebugChecks 构建继续使用带边界检查的 SDK C 实现。

## 验证

- 极简版正向压力样例 8/8 通过，覆盖 BCJ、BCJ2、不同大小的 EXE 和 x64 子程序。
- 全功能版 BCJ2 专项矩阵 5/5 通过，包括 2-coder BCJ2 样例，以及 7-Zip 3.12、9.22、15.14、26.04 默认 `-mx=9 -m0=LZMA` 生成的 BCJ2 + 3×LZMA 归档。
- DebugChecks C 解码器构建成功；未运行负向归档。
- 在具有相同 2-coder BCJ2 路由的全功能版 C 基线比较中，汇编版最终 EXE 小 26 B。精简版比 V1.2.0 小 72 B；全功能版比 V1.2.0 大 182 B，增加部分来自新增的 2-coder 路由。

Release 假定输入归档有效；损坏归档可能越界或崩溃。负向归档应使用 DebugChecks 版验证。
