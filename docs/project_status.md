# 7-Zip SfxSetup 构建状态

## 2026-12-04 固定偏移解析与 Debug 校验开关

- 将固定布局实验整理到正式 `src/lzmacapi/SRC/sevenzip_single_minimal.c`：LZMA/BCJ/BCJ2 coder 属性按偏移读取，BCJ2 连接表按已知长度跳过；`SFX_DEBUG` 控制归档、分配和解码结果校验，默认 Release 不生成这些检查。
- `SfxSetupMicro.c` 直接用 Win32 API 打开 SFX、取长度、读取归档扫描区、写解压文件并关闭句柄；不再调用 `InFile_OpenW`、`File_Write`、`File_GetLength` 或 `File_Close`。Micro 构建脚本也不再链接 `7zFile.obj`。
- CRC bitmap 代码由 `SFX_CRC_BITMAP` 控制。普通 PE 构建可用 `-CrcBitmap` 开启；Crinkler 构建脚本有相同开关。两种构建脚本均支持 `-DebugChecks`，构建产物使用独立名称，不覆盖此前版本。
- 构建：`pwsh -NoProfile -File .\build\build-sfxsetup-micro-minimal.ps1 -Bcj2` 生成 6,656 B Release；加 `-DebugChecks` 生成 8,192 B Debug；再加 `-CrcBitmap` 可单独构建 bitmap 变体。无 `-Bcj2` 的 BCJ-only Release 为 5,120 B。
- 验证：Debug 压力集 15/15 通过；Release BCJ+BCJ2 的 8 个正向归档（64 KiB 至 16 MiB，含 x86/x64）全部解压启动并返回预期退出码；BCJ-only Release 的 BCJ 样例通过。参数转发测试的 BCJ2 带引号路径和 BCJ 无引号路径均通过，保留参数和子程序退出码 29，临时目录无残留。压力 CSV：`build/sfx-pressure-fixed-offset-final/20261204-135240/results.csv`。Crinkler 链接脚本已接入新源码和宏，但本次未运行 Crinkler 构建或运行测试。

## 2026-12-03 参数转发与 BCJ/BCJ2 正式版

- `CreateTempDir` 使用 `GetTempFileNameW` 生成独占临时名，删除空文件后创建同名目录，移除 PID/计时值格式化和重试循环。
- `RunExe` 从 `GetCommandLineW` 跳过 SFX 路径，并把其余命令行文本传给 `ShellExecuteExW.lpParameters`；一个引号状态扫描循环同时处理带引号和未加引号的 SFX 路径。
- 统一 7z 解析路径按 packed stream 数区分单流 BCJ + LZMA 和四流 BCJ2 + LZMA；移除旧的 BCJ2 专用重复解析器。
- 构建命令：`pwsh -NoProfile -File .\build\build-sfxsetup-micro-crinkler-minimal.ps1`。工具链为 clang-cl 23.1.5 `-O1 -Oz`、Crinkler 3.1 `/COMPMODE:SLOW /HASHSIZE:32`。x86 输出 `dist/SfxSetup-x86-micro-lzma-bcj-bcj2-args-minimal-crinkler-o1-32m.exe`，4,392 B（含 16 B 尾部填充）；链接代码 6,355 B、数据 138 B。
- 验证：压力集 15/15 通过，包含 BCJ + LZMA、BCJ2 大小样例、x64 目标以及负向归档；自定义参数测试确认带空格路径和无空格路径均完整转发含空格、空参数的命令行，子程序退出码 29 原样返回，TEMP 无残留。最新压力结果 CSV：`build/sfx-pressure/20261203-214503/results.csv`。
- 可复跑：`pwsh -NoProfile -File .\tests\sfx-pressure\Run-SfxPressure.ps1` 与 `pwsh -NoProfile -File .\tests\sfx-pressure\Run-ArgumentForwarding.ps1`。

## 2026-12-03 单文件 BCJ2 专用精简版

- 按当前 7-Zip 输出收窄为单文件 BCJ2 路径：仅接收已验证的两种 BCJ2 coder 布局；读取 `FilesInfo/Name`，只接受安全 basename 且扩展名为 `.exe`，解压后沿用归档文件名启动。删除命令行参数转发。
- `pwsh -File .\build\build-sfxsetup-micro-crinkler-minimal.ps1` 使用 clang-cl `-O1 -Oz`、Crinkler O1/32 MiB 生成 x86 stub：3,833 B（含 16 B 解码尾部填充），相较原 BCJ2 stub 4,401 B 减少 568 B（12.9%）。未压缩链接代码 5,339 B。
- 验证：显式 BCJ2 单文件安全样例启动为 `OriginalName.exe`，子进程延迟退出码 37 原样返回，隔离 TEMP 清空；此前目标 EasyDuplicate BCJ2 包按同一解析器解压出 1,209,856 B，SHA-256 与 `D:\tools\EasyDuplicate.exe` 一致，未启动安装程序。
- 人工串联出的另一种 4-coder 链接布局返回“不支持”；这是有意的窄格式限制，不代表所有名为 BCJ2 的 7z 归档均兼容。目标 EasyDuplicate 归档布局已单独通过哈希验证。

## 2026-12-03 7-Zip SFX 压力测试集

- 新增 `tests/sfx-pressure/Run-SfxPressure.ps1` 和无害测试 EXE 源码。自动生成 x86/x64、83.5 KiB 至 16.1 MiB 的 PE 样例，尾部含重复或伪随机 overlay；用 7-Zip BCJ2/LZMA 归档、拼接 SFX、无前台交互运行，并核对启动 marker、原文件名、退出码和 TEMP 清理。
- 负向覆盖 LZMA2、Copy、BCJ+LZMA、BZip2、多文件、非 EXE 文件名、无效 7z 版本和无归档；确认不支持的包返回 65/68/81 对应码，子程序未运行且 TEMP 无残留。
- 每个 SFX 进程设 60 秒超时。2026-12-03 最终版运行 15/15 通过，含 16 MiB 随机和重复数据；结果 CSV 在 `build/sfx-pressure/20261203-170827/results.csv`。
- 命令：`pwsh -NoProfile -File .\tests\sfx-pressure\Run-SfxPressure.ps1`。结果和临时测试包写入忽略目录 `build/sfx-pressure/<时间戳>/`。

## 2026-12-03 PE 重定位/调试数据清零脚本

- 新增 `tools/strip-pe-reloc-debug.ps1`。清空 Base Relocation 和 Debug 数据目录、`.reloc`/`.debug*` 节原始内容及 Debug 目录引用的负载；保留 PE 节表、节偏移和文件长度，不原地修改输入文件。
- 用法：`pwsh -File .\tools\strip-pe-reloc-debug.ps1 input.exe [output.exe]`；省略输出路径时生成 `input-stripped.exe`，覆盖既有文件需显式指定 `-Force`。
- 验证：对 `D:\tools\EasyDuplicate.exe` 输出等长副本，节数、各节 VA、RawSize 和 RawData 指针未变；重定位/调试目录清零，`.reloc` 的 69,120 B 全零；挂起创建进程成功。合成 CodeView Debug 记录测试中，目录项、28 B 记录及 16 B payload 均清零。坏输入和无 `-Force` 覆盖均拒绝，原件不变。
- 仅确认 PE 加载器可创建挂起进程，没有运行 EasyDuplicate 的程序逻辑。当前目录不是 Git 仓库，未创建提交。

## 2026-12-03 Micro LZMA BCJ2 四流版

- 运行 `pwsh -File .\build\build-sfxsetup-micro-minimal.ps1 -Bcj2`，生成 8,192 B 的普通 x86 PE，产物 `dist/SfxSetup-x86-micro-lzma-bcj2-minimal.exe`。选项生成独立产物，默认构建仍使用单流路径。
- 支持单文件、普通头、单 Folder。除原有的单流 LZMA1 和 BCJ + LZMA1 外，支持 7-Zip 自动 BCJ2（主流及 CALL、JMP 流用 LZMA1，控制流直存），以及显式 `-m0=BCJ2 -m1=LZMA`（只压主流）。任意自定义 coder 拓扑仍拒绝。
- 四条 packed stream 的大小分别受归档数据边界约束，合并前检查主流与两个地址流长度之和和地址对齐。沿用极简版策略，CRC 字段只跳过。
- 普通头的纯 LZMA、BCJ + LZMA、自动和显式 BCJ2 的无副作用 EXE 全部运行退出 0。LZMA2 和自定义多层 LZMA 拓扑退出 68，隔离 TEMP 无残留。
- 2026-12-03 对 Crinkler O1 / Hash 32 MiB 版做端到端 smoke test：单文件 BCJ2 + LZMA 归档中放入带 `asInvoker` manifest 的自制测试 EXE；stub 启动子进程后仍存活，等待其延迟 3 秒后退出，并将退出码 37 原样返回。子进程收到带空格参数及其他参数，stub 删除临时 EXE 并清空隔离 TEMP 目录。未运行 EasyDuplicate。
- `4test/EasyDuplicate-bcj2-fixed.exe` 保留原有 422,966 B 的 BCJ2 归档，使用新 stub 后为 431,158 B，`7z t` 通过。同一 EXE 的实际 BCJ 归档为 427,061 B，配 6,144 B 单流 stub 共 433,205 B，四流组合少 2,047 B。
- 使用同一组解码对象只解压 EasyDuplicate，得到 1,278,976 B，SHA-256 与 `D:\tools\EasyDuplicate.exe` 一致，未启动该安装程序。

## 2026-12-03 Micro LZMA 普通 PE 极简版

- 构建命令为 `pwsh -File .\build\build-sfxsetup-micro-minimal.ps1`，使用 clang-cl `-Oz`、NASM 和 lld-link。产物 `dist/SfxSetup-x86-micro-lzma-bcj-minimal.exe` 为 6,144 B，上一普通 PE 版为 9,728 B。map 在 `build/sfxsetup-micro-minimal`。
- 回到 lzmacapi 式固定布局解析。保留 1–9 字节变长整数和边界检查、单文件 LZMA1、可选 x86 BCJ。CRC 字段只跳过，省掉 CRC、CPU 探测和压缩归档头支持。按常规用 `-mhc=off` 打包，直接把归档拼到 PE 后。输出文件名固定为 `setup.exe`。
- `.text` 有效内容 4,083 B，含合并进来的 611 B 汇编解码器。解析器 C 对象保留 1,574 B 代码，上一普通 PE 版解析器为 3,039 B。
- Windows 回归中，纯 LZMA1、BCJ + LZMA1、9 字节长度编码、仅归档头 CRC 不符的样本均正常解包运行。多文件、压缩归档头、LZMA2、截断归档、超出 x86 长度范围和截断整数均被拒绝。验证使用已知只返回 0 的测试 EXE，隔离 TEMP 无残留。

## 2026-12-03 Micro LZMA 版

- 从 smolnes `27df238` 导入 `src/lzmacapi/SRC` 源码和第三方署名。适配单文件 7z 容器，使用 Micro LZMA1 x86 汇编和 SDK 的 x86 BCJ，无需链接 `7zIn`、`7zDec` 和 SDK `LzmaDec`。
- 运行 `pwsh -File .\build\build-sfxsetup-micro-lzma.ps1` 构建。工具链为 clang-cl 23.1.5、NASM 和 Crinkler 3.1 实验版（x86，32 MiB hash，1 GiB 工作区）。产物为 `dist/SfxSetup-x86-crinkler-micro-lzma-bcj.exe`，包括 16 B 零填充共 4,705 B。上一精简版为 11,570 B，本版少 6,865 B（59.3%）。未压缩链接代码为 6,915 B。
- 仍按 stub、标准 7z 的顺序拼接。支持单个根目录 .exe、单个 packed stream 和 LZMA1，可选 x86 BCJ。支持普通归档头和 LZMA1 压缩归档头。普通头的打包命令与上一节相同。
- Windows 运行验证通过：普通头纯 LZMA、普通头 BCJ + LZMA、LZMA1 压缩头配 BCJ + LZMA 数据。多文件、LZMA2 和 BCJ2 被拒绝。截断归档退出 66，归档头 CRC 错误退出 67。测试包运行已知只返回 0 的 EXE。

## 2026-12-03 单文件 LZMA 版

- 原版和精简版可并存。精简版使用 `SfxSetupSingle.c` 和 `7zDecLzmaBcj.c`，其他模块复用既有 32 MiB hash 版 x86 对象。
- 构建命令为 `pwsh -File .\build\build-sfxsetup-single-lzma.ps1`。使用 clang-cl 23.1.5、Crinkler 3.1 实验版、`/HASHSIZE:32 /COMPMODE:SLOW`。脚本需要原有 `build/sfxsetup-crinkler-o1-32m` 对象。产物在 `dist/SfxSetup-x86-crinkler-single-lzma-bcj.exe`。
- 归档只允许一个根目录 .exe。支持 LZMA 和可选的 x86 BCJ。解到独占临时目录里的 `setup.exe`，转发命令行参数，等待后删除该文件并尝试移除目录。程序返回子进程退出码。
- 纯 LZMA 打包示例为 `7z a -t7z -mhc=off -mf=off -m0=LZMA one.7z app.exe`。BCJ + LZMA 用 `-m0=BCJ -m1=LZMA`。先生成归档，再按裸 stub、归档的顺序拼成最终 EXE。
- 1 GiB 工作区布局，x86 ImageBase `0x00400000`。Crinkler 输出 11,554 B，构建脚本补 16 字节零用于隔开解码尾部与附加归档。可直接拼包的 stub 为 11,570 B，比 14,520 B 的基准少 2,950 B（20.3%）。链接后的未压缩代码从 25,819 B 降到 20,395 B。详细数字见 `build/sfxsetup-single-lzma/crinkler.log`。
- Windows 调试进程回归用一个已知只返回 0 的 EXE 测试。纯 LZMA 和 BCJ + LZMA 均退出 0。多文件退出 3，LZMA2、BCJ2 和 Copy 均退出 68（64 + SDK 的 4，即不支持的方法）。隔离 TEMP 下无残留子目录。
