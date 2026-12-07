# 7zipSfx

本项目构建 Windows x86 自解压启动器（SFX）：把一个 7z 归档追加到 stub 后面，运行时解出归档中的程序到临时目录，启动并等待它结束，然后清理临时文件。

项目提供两种构建：面向体积的极简版，以及基于 7-Zip 原始 `SfxSetup` 的全功能版。日常成对构建命令：

```powershell
pwsh -NoProfile -File .\build\build-sfxsetup-paired.ps1
```

## 极简版支持范围

极简版专用于单文件 EXE 安装包，不是通用 7z 解压器：

- 归档必须是 7z，且只包含一个根目录下的 `.exe`。
- 仅支持 LZMA1；可选 x86 BCJ，或 BCJ2。BCJ2 支持 4 条打包流及 2-coder、4-coder 两种已实现拓扑。
- 不支持多文件归档、目录路径、加密归档、LZMA2 或其他压缩算法。
- Release 构建不校验归档 CRC，不支持 CRC bitmap；默认不向解出的程序转发命令行参数。Release 假定归档有效，损坏归档可能崩溃；需要检查时使用 DebugChecks 构建。
- 归档签名只在 stub 后 4 MiB 范围内查找；归档和解出文件上限为 1 GiB。
- 压缩软件可只指定 LZMA 和压缩级别，其余选项保持 7-Zip 默认。例如：

  ```text
  7z a -t7z -mx=9 -m0=LZMA package.7z app.exe
  copy /b .\dist\V1.2.1\SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe+package.7z Setup.exe
  ```

  已测样例中，7-Zip 的 `-mx=5` 自动生成 BCJ + LZMA，`-mx=9` 自动生成 BCJ2 + 3×LZMA。

## 构建产物大小

| 构建 | 当前文件 | 大小 |
|---|---|---:|
| 极简版 | `dist/V1.2.4/SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe` | **2,106 B** |
| 全功能版 | `dist/V1.2.4/SfxSetup-x86-full-original-oz-crinkler-32m.exe` | 13,999 B |

极简版大小包含 stub 末尾用于 LZMA 解码的 16 字节填充，不包含追加的 7z 归档；最终安装包大小为 stub 与归档大小之和。极简构建使用 GCC `-Oz`、Crinkler 3.1 `TINYIMPORT`、32 MiB hash。`TINYIMPORT` 会以较小的导入表示换取兼容性限制。V1.2.4 采用更紧凑的 x86 LZMA 属性拆分与对齐栈槽，极简版为 2,106 B；全功能版本次构建结果为 13,999 B。全功能版支持已验证的 2-coder 与 4-coder BCJ2 拓扑。

## 兼容性验证

归档兼容性已用 7-Zip 3.12（来自 3.13 安装包中的 7za）、9.22 beta、15.14 和 26.04 验证。针对不同 EXE 与 `-mx=5/9` 共测 32 个归档，归档器自检通过，stub 解压结果与原文件 SHA-256 一致；另有 8/8 个无害子程序端到端启动样例通过。精确的 7-Zip 3.00 尚未验证。详细结果见 [`docs/environment.md`](docs/environment.md) 和 [`docs/project_status.md`](docs/project_status.md)。

## 上游来源

- `src/Lzma922/`：7-Zip LZMA SDK 9.22 C 源码副本；SDK 源文件保留 Igor Pavlov 的公有领域声明。
- `src/SfxSetupMicro.c`：基于 7-Zip `SfxSetup.c` 的专用启动 stub，并包含 Crinkler 入口包装器。
- `src/sevenzip_single_minimal.c`：从 smolnes 的 `src/lzmacapi` 解码器实现改造而来，针对本项目的单文件 7z 布局做精简解析。
- `src/bcj86_decode.asm`：极简版专用 x86 BCJ 解码器，针对完整输出块、`ip=0` 和初始状态为 0 的调用方式优化；不替代 SDK 通用 `x86_Convert`。
- `src/Lzma922/Bcj2Decode.asm`：BCJ2 x86 汇编解码器，Release 由精简版与全功能版共用；DebugChecks 构建保留 SDK C 解码器以执行边界检查。
- `src/lzma_static_x86.asm`：源自 Ilya Kurdyukov 的 `micro-lzmadec` x86 静态解码器，按本项目接口修改；适用的 CC BY 3.0 声明见 [`src/NOTICE.md`](src/NOTICE.md)。

极简版的解析器按固定归档布局工作，只保证上述支持范围。要创建通用 7z 自解压安装包，请使用全功能版并按具体压缩方法验证。
