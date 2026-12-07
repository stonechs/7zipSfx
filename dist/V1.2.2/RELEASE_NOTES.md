# 7zipSfx V1.2.2

## 交付件

- `SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe` — 极简 x86 版，2,146 B。相对 V1.2.1 的 2,532 B 减少 386 B。
- `SfxSetup-x86-full-original-oz-crinkler-32m.exe` — 基于 7-Zip 原始 SfxSetup 的全功能 x86 版，13,999 B。

## 本版变化

- 极简版使用固定 overlay 偏移和针对单文件 LZMA、BCJ、BCJ2 默认布局的 Release 解析器；Release 构建不包含 CRC 与输入校验路径。
- 入口直接执行精简流程，以 `CreateProcessW` 解压并启动原文件名，等待子进程、返回其退出码并清理临时文件；精简版不再导入 Shell32。
- 没有启用只节省 1 B 的编译/链接措施；Crinkler 仍为 32 MiB hash、默认 100 次 hash tries。
- `GetTempFileNameW` 后缀长度并非固定，现按实际字符串末尾拼接输出文件名，避免短后缀时路径被 NUL 截断。

## 验证

- 极简 Release 正向压力样例 8/8 通过，覆盖 BCJ、BCJ2、不同大小及 x86/x64 子程序；退出码、归档文件名、启动 marker 和 TEMP 清理均符合预期。
- DebugChecks 压力样例 15/15 通过；负向归档返回预期拒绝码。
- 全功能版正向压力样例 8/8 解压启动并清理 TEMP。该上游构建返回自身退出码 0，不传递子进程退出码。
- Release 假定输入归档有效，且要求 7z 数据紧接在本版 stub 的固定偏移处。极简解析器只支持其声明的单文件 LZMA/BCJ/BCJ2 布局；其他构建和归档应使用全功能版。

## 压力测试结果

- 极简 Release：`build/sfx-pressure/20261207-053722/results.csv`
- DebugChecks：`build/sfx-pressure/20261207-053748/results.csv`
- 全功能版：`build/sfx-pressure/20261207-053821/results.csv`
