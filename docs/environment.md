# 环境与归档器版本

核验日期：2026-12-05。版本验证均在 x86 Windows 下进行；旧版二进制及其测试产物放在被 Git 忽略的 `build/7zip-version-matrix/`，不写入系统安装目录。

## SFX 构建工具

- Crinkler 3.1：`tools/Crinkler.exe`，2026-12-05 调用 `build-sfxsetup-paired.ps1` 实测成功；正式配对构建脚本均默认使用该项目内路径。
- GCC i686：`D:\tools\winlibs-i686\toolchain\mingw32\bin\i686-w64-mingw32-gcc.exe`，`-Oz`、TinyImport、Crinkler 32 MiB hash。
- Clang-cl：随 Visual Studio 2022 Build Tools 安装，用于全功能版 x86 构建。

| 自报版本 | 测试程序 | 官方来源 | 下载包 SHA-256 |
|---|---|---|---|
| 3.12 | `build/7zip-version-matrix/3.13/7za.exe` | [SourceForge 7z313.exe](https://sourceforge.net/projects/sevenzip/files/7-Zip/3.13/7z313.exe/download)；安装包目录标为 3.13，但其中控制台 7za 自报 3.12 | `7z313.exe`: `AB89957FB284DB9110297F20BDF6689852A6A18E0513A684326EEC05B23228AD` |
| 9.22 beta | `build/7zip-version-matrix/9.22/7za.exe` | [SourceForge 7z922_extra.7z](https://sourceforge.net/projects/sevenzip/files/7-Zip/9.22/7z922_extra.7z/download) | `7z922_extra.7z`: `59AE20475C1DA70F6C2A891F83A04F09D0331D655B37A515D5138479D1FC82F6` |
| 15.14 | `build/7zip-version-matrix/15.14/7za.exe` | [SourceForge 7z1514-extra.7z](https://sourceforge.net/projects/sevenzip/files/7-Zip/15.14/7z1514-extra.7z/download) | `7z1514-extra.7z`: `4FB7B51E93CABBEDE23281EAE0D024A63F485DC339C85E20C305F328A76E90C0` |
| 26.04 | `C:\Program Files\7-Zip\7z.exe` | 本机已安装的 x64 版本 | — |

归档命令只指定 `-t7z`、`-m0=LZMA` 与压缩级别 `-mx=5` 或 `-mx=9`，头压缩等其他选项保持各版本默认。

验证范围：4 个归档器版本 × `4test` 中 4 个 EXE × 2 个压缩级别，共 32 个归档；均通过对应版本的 `7z t`，当前 SFX 解码器解出的内容 SHA-256 与源文件一致。另用无害测试程序端到端验证 4 个版本 × 2 个级别，共 8/8 成功启动，子程序退出码 23，TEMP 无残留。真实 `4test` 程序只解压和校验，没有启动。

CSV：`build/7zip-version-matrix/4test-compatibility.csv`、`build/7zip-version-matrix/sfx-runtime-matrix.csv`。本次没有找到或测试精确的 3.00 二进制；3.12 是可取得的早期 3.x 控制台版本。
