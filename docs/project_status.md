# 7-Zip SfxSetup 构建状态

## 2026-12-06 `tools/run.bat` 启动方式

- 修正批处理为从自身所在目录调用 `strip-pe-reloc-debug.ps1`，并将拖入或传入的 EXE 路径作为带引号的 `-InputPath` 参数，支持路径含空格及从其他工作目录启动。
- 未提供输入时显示用法；处理完成后暂停显示结果，并返回 PowerShell 的退出码。
- 为 `strip-pe-reloc-debug.ps1` 增加 UTF-8 BOM，避免 Windows PowerShell 5.1 按系统 ANSI 编码误读中文字符串并产生解析错误。Windows PowerShell 实际处理 `notepad.exe` 成功：重定位目录被清零，输入/输出均为 201,216 B。
- 脚本会生成同目录的 `*-stripped.exe`，既有输出不会自动覆盖。清零相关目录后，物理移除 `.reloc` / `.debug*` 节并更新节表、节数与 `SizeOfImage`；压紧后续数据并重映射剩余节、COFF 表和 Security 证书表的文件偏移，overlay 数据随尾部内容保留。目标节与其他有效数据目录或原始节数据重叠时拒绝生成。
- Windows PowerShell 处理 `notepad.exe` 的验证通过：节数从 7 降到 6，Base Relocation / Debug 目录均为 0，`SizeOfImage` 为 225,280，文件由 201,216 B 缩短到 200,192 B（减少 1,024 B）。另将合成样例 `.reloc` 放在 `.rsrc` 之前并追加 overlay：移除后文件缩短 1,024 B，`.rsrc` 偏移回移正确，overlay 标记完整。项目内 Crinkler 压缩 EXE 的节数为 0，脚本会拒绝此类输入。

## Crinkler 版本标记核实（2026-12-04）

- 官方仓库手册当前标记为 Crinkler 3.0b（2026-07-30）。本机 `lower-workspace-128m` 实验工作树基于官方提交 `f74d964b`，其未提交修改将命令行版本字符串和输出格式标记改为 3.1，以区分 1 GiB 工作区格式；这只是本地实验构建，不代表官方发布了 Crinkler 3.1。
- 因此，本状态页和构建记录中写的“Crinkler 3.1”均指该带本地修改的实验版。原始完整功能构建 `dist/SfxSetup-x86-crinkler-o1-32m.exe` 的日志明确记录为官方 Crinkler 3.0b。

## 2026-12-04 原始完整功能版 Clang -Oz 构建

- 使用 clang-cl 23.1.5、目标 `i686-pc-windows-msvc` 和 `-Oz` 重编原始 SfxSetup 及完整对象集；链接时使用本地 1 GiB 工作区 Crinkler 实验版（基于官方 3.0b）、普通导入、`/COMPMODE:SLOW /HASHSIZE:32`。未启用 TINYHEADER/TINYIMPORT。
- 产物 `dist/SfxSetup-x86-full-original-oz-crinkler-32m.exe` 为 13,932 B；Crinkler 报告未压缩代码 24,587 B、数据 610 B、压缩后主体 13,523 B。PE 静态检查确认 x86。编译时 `CpuArch.c` 对旧 API `GetVersionExW` 有一条弃用警告，构建成功。
- 为隔离链接器差异，将先前完整 O1 对象用同一实验版 Crinkler、相同 hash/compression 参数重链，得到 14,520 B。`-Oz` 构建少 588 B（约 4.1%）。本次未运行归档解压/启动测试。
- 构建对象和日志位于 `build/sfxsetup-full-oz/`；O1 对照产物为 `dist/SfxSetup-x86-full-original-o1-crinkler-32m-gap1g-ab.exe`。

## 2026-12-04 原始完整功能版 MSVC 与 Clang 体积对比

- 使用 MSVC `cl.exe` 19.44.35230.0 `/O1` 重编同一组完整功能 C 源码，以本地 1 GiB 工作区 Crinkler 实验版、普通导入、`/COMPMODE:SLOW /HASHSIZE:32` 链接。MSVC 对象需要显式加入 `msvcrt.lib` 解析 `__aullshr`、`__allshl`。
- MSVC 产物 `dist/SfxSetup-x86-full-original-msvc-o1-crinkler-32m-msvcrt.exe` 为 13,177 B，静态检查为 x86；比 Clang `-Oz` 的 13,932 B 小 755 B（5.4%），比同链接器重链的 Clang O1 对照 14,520 B 小 1,343 B（9.3%）。
- 这是完整编译与运行库链接方案的 A/B，不是只隔离编译前端的实验；MSVC 版显式链接了 `msvcrt.lib`。本次只构建和检查 PE 头，未做运行测试。
- 对象及链接日志位于 `build/sfxsetup-full-msvc-o1/`。

## 2026-12-04 精简固定偏移版 MSVC 与 Clang 体积对比

- 用 MSVC `cl.exe` 19.44.35230.0 `/O1` 重编 `SfxSetupMicro.c`、`sevenzip_single_minimal.c`、`Bcj2.c`、`Bra86.c` 和 `SfxEntry.c`；复用同一份 LZMA x86 汇编。保留 `SFX_NO_CRC`、`SFX_BCJ2`，使用本地 1 GiB 工作区 Crinkler 实验版、普通导入、`/COMPMODE:SLOW /HASHSIZE:32`，末尾追加 16 B 零填充。
- MSVC 产物 `dist/SfxSetup-x86-micro-lzma-bcj-bcj2-args-minimal-fixed-offset-msvc-o1-32m.exe` 为 3,251 B；Clang `-O1 -Oz` 版为 3,354 B，MSVC 版少 103 B（3.07%）。PE 静态检查确认 x86，16 B 尾填充全零。
- 本次只比较构建体积和静态 PE 头，没有运行归档解压测试。对象与 Crinkler 日志位于 `build/sfxsetup-micro-msvc-o1/`。

## 2026-12-04 精简版 MinGW GCC 对象 `.text` 对比

- 使用 WinLibs MinGW-w64 i686 GCC 16.2.0，目标 `i686-w64-mingw32`；分别以 `-Os` 和 `-Oz`、`-fno-stack-protector -ffunction-sections` 编译五个精简版 C 单元。GCC 对象经 `objdump` 确认为 `pe-i386` COFF。
- 汇总每个对象所有 `.text*` 代码节：GCC `-Os` 3,636 B、GCC `-Oz` 3,540 B、MSVC `/O1` 3,599 B、Clang `-Oz` 3,539 B。GCC `-Oz` 与 Clang `-Oz` 基本相同（多 1 B），比 MSVC 少 59 B；相对 GCC `-Os` 少 96 B。
- 仅做对象级节大小比较，没有 Crinkler 链接或运行测试。各编译器对象和 GCC `-Os`/`-Oz` 分别位于 `build/sfxsetup-micro-{clang-oz-all,msvc-o1,gcc-os,gcc-oz}/`。

## 2026-12-04 GCC -Oz 精简版 Crinkler 链接

- 将 GCC 16.2.0 `i686-w64-mingw32` 生成的五个 PE/COFF 对象与相同 NASM LZMA 对象交给本地 1 GiB 工作区 Crinkler 实验版，使用 `/COMPMODE:SLOW /HASHSIZE:32`、普通导入；链接未使用 TINYHEADER/TINYIMPORT，也未加入 libgcc 或额外 CRT 库。
- Crinkler 输出 3,115 B，追加 16 B 零填充后的 SFX stub 为 3,131 B；比 Clang `-O1 -Oz` 的 3,354 B 小 223 B（6.65%），比 MSVC `/O1` 的 3,251 B 小 120 B（3.69%）。PE 静态检查为 x86，16 B 尾部为零。GCC 对象 `.text*` 总量是 3,540 B，Clang 对象为 3,539 B；Crinkler 最终体积差异来自对象整体布局和压缩结果，不是 `.text` 总量下降。
- 本次只做链接和静态 PE 检查，没有运行归档解压测试。日志在 `build/sfxsetup-micro-gcc-oz/crinkler-gcc-oz-32m.log`。

## 2026-12-04 固定偏移正式版 Crinkler 构建

- 使用 `pwsh -NoProfile -File .\build\build-sfxsetup-micro-crinkler-minimal.ps1` 构建 x86 BCJ/BCJ2 参数转发版；Crinkler 3.1，`/COMPMODE:SLOW`、`/HASHSIZE:32`（32 MiB），clang-cl `-O1 -Oz`。
- 产物 `dist/SfxSetup-x86-micro-lzma-bcj-bcj2-args-minimal-fixed-offset-crinkler-o1-32m.exe` 为 3,354 B，其中 Crinkler 输出 3,338 B，脚本追加 16 B 零填充供后续拼接归档。Crinkler 报告未压缩代码 4,451 B、数据 90 B，压缩后主体 2,973 B（其余包含 PE/启动元数据）。
- 静态检查确认文件为 x86 MZ/PE，16 B 尾填充全零；本次未启动该产物做解压运行测试。

## 2026-12-04 Crinkler 体积选项 A/B

- 对同一批当前 BCJ/BCJ2 参数转发 `.obj` 使用 Crinkler 3.1 重链；表中 EXE 大小含脚本式 16 B 尾填充。基线 `/COMPMODE:SLOW /HASHSIZE:32` 为 3,354 B。
- 普通压缩选项：`VERYSLOW/32M` 仍 3,354 B；`/HASHTRIES:500` 为 3,353 B；hash 64/128/256 MiB 分别为 3,337/3,331/3,327 B，收益递减且运行时内存要求增加。
- 变体：`/TINYHEADER` 3,296 B；`/TINYIMPORT` 3,252 B；`TINYIMPORT+128M` 3,223 B；`TINYIMPORT+256M` 3,218 B；`TINYHEADER+TINYIMPORT` 3,189 B。
- Crinkler 手册警告 TINYHEADER 解压复杂度为 O(n²)，大于约 1 KiB 时可能很慢；TINYIMPORT 会导入相关 DLL 的全部函数、未来系统 DLL 增加导出时可能哈希冲突，并建议同时提供普通导入构建。本轮只测链接尺寸，未运行这些变体。
- 产物和各次 Crinkler 日志位于 `build/crinkler-ab-options/`。

## 2026-12-04 Crinkler TINYHEADER 启动耗时 A/B

- 用同一份 64 KiB、BCJ2+LZMA 压缩的正向测试归档，分别附加到普通 Crinkler 版和 `/TINYHEADER` 版；计时范围为隐藏启动 SFX 到父进程退出，包含归档解压、子程序启动/等待和临时文件清理。两版都返回预期退出码 23、创建启动标记且没有遗留临时文件。
- 普通版 7 次：中位数 268.45 ms，范围 263.18–325.02 ms。TINYHEADER 版 1 次：41,617.3 ms，约为普通版中位数的 155 倍。TINYHEADER 只测一次，数值为单样本；本机端到端结果与 Crinkler 手册所述大于约 1 KiB 时 O(n²) 解压明显变慢相符。
- 测试包装文件位于 `build/crinkler-ab-options/speed-bench/`；该结果是端到端启动耗时，不单独代表解压器耗时。

## 2026-12-04 MSVC 与 LLD 链接器 A/B

- 使用同一批 x86 `.obj`、相同库及关键链接选项分别链接；MSVC `link.exe` 14.44.35230.0 输出 7,168 B，LLVM `lld-link` 输出 6,656 B，MSVC 版大 512 B。
- 两者 `.text` 原始大小同为 0x1200；MSVC `.rdata` 虚拟大小为 0x438，LLD 为 0x2FE。314 B 差异由 28 B Debug Directory 记录、24 B `.rdata$voltmd` volatile metadata、252 B `.rdata$zzzdbg` 链接器 section/debug 元数据，以及 MSVC `.idata` 比 LLD 多 10 B 组成。MSVC 的 `.rdata` 因此跨过 0x400，原始节大小从 0x400 增至 0x600，造成 512 B 文件差异。MSVC `.text` 虚拟大小另多 6 B，但没有改变其原始节大小。
- 以 `/EMITVOLATILEMETADATA:NO` 再链接后，`.rdata$voltmd` 消失，`.rdata$zzzdbg` 缩小 24 B，`.rdata` 虚拟大小减少 48 B 至 0x408；文件仍为 7,168 B，因为原始节仍需按 0x200 对齐到 0x600。
- 依据现成案例尝试 `/EMITPOGOPHASEINFO`：本机 link.exe 14.44.35230.0 接受该未列入 `link.exe /?` 的选项，Debug Directory 和 `.rdata$zzzdbg` 消失，MSVC 版降至 6,656 B，`.rdata` 虚拟大小为 0x320、原始大小为 0x400。再加 `/EMITVOLATILEMETADATA:NO` 后虚拟大小为 0x308，但文件仍是 6,656 B。单独 `/DEBUG:NONE` 不会去掉 POGO 记录。
- 仅做链接和 PE 节表静态比较，未运行两个产物。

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

## 2026-12-04 GCC -Oz 关闭展开表、栈探测和基址重定位实验

- 新建隔离对象目录 `build/sfxsetup-micro-gcc-oz-nounwind-noprobe/`，C 源以 GCC 16.2.0 `-Oz -fno-unwind-tables -fno-asynchronous-unwind-tables -fno-stack-protector -fno-stack-clash-protection -mno-stack-arg-probe` 编译；保留原有 `SFX_NO_CRC`、`SFX_BCJ2` 和函数节选项。
- 四个重编 C 对象的 `.eh_frame` 消失，未发现 `__chkstk` / `alloca_probe` 引用。基线也没有栈探测 helper；关闭探测选项没有对应代码可省。Crinkler 基线和新产物均无 Base Relocation Directory，`DllCharacteristics=0`，因此基址重定位已不存在，无额外链接选项可省。
- Crinkler `Uncompressed Code` 从 4,323 B 降至 3,955 B，`Data` 保持 50 B；加 16 B 尾填充后的 EXE 从 3,131 B 降至 3,030 B，减少 101 B。产物 `dist/SfxSetup-x86-micro-lzma-bcj-bcj2-args-minimal-fixed-offset-gcc-oz-nounwind-all-noprobe-32m.exe`。已做对象节、导入符号及 PE 目录静态检查，未运行解压/启动测试。
- COFF 对象内部的链接重定位记录仍然保留，Crinkler 需要它们在链接时修正符号地址；这与最终 PE 的基址重定位表不同。

## 2026-12-04 GCC -Oz Crinkler TINYIMPORT 对照

- 基于关闭展开表/栈探测的 GCC 对象，以相同 `/COMPMODE:SLOW /HASHSIZE:32` 参数重链，仅增加 `/TINYIMPORT`；Crinkler 日志确认 `Tiny import: YES`。
- 普通导入版 Crinkler 输出 3,014 B；TINYIMPORT 版输出 2,900 B。均加 16 B 拼接填充后，分别为 3,030 B 和 2,916 B，TINYIMPORT 再减少 114 B（3.76%）。未覆盖普通导入产物。
- 回归测试 8/8 正向用例通过，覆盖 BCJ/BCJ2、x86/x64、16 MiB overlay、子程序退出码及 TEMP 清理。负向归档不要求固定错误码；release 可快速失败或崩溃。无归档退出 81，多文件快速非零退出，坏版本崩溃。
- LZMA2、Copy、非 EXE 文件名和 BZip2 负向包在 TINYIMPORT 版 60 秒内未结束，并各留下一个 `7z*.tmp`；普通导入版对照中 LZMA2 同样超时，Copy/BZip2 快速退出，非 EXE 文件名退出 0。当前无遗留 SFX/子程序进程。该行为与普通导入版有差异，记录为未解决限制。
- 测试记录：`build/verify-tinyimport-pressure-20261204-absolute/20261204-192713/results.csv` 和 `build/verify-tinyimport-negative-baseline-20261204/results.csv`。TINYIMPORT 使用导出名哈希解析导入，仍有导出变化或哈希冲突的兼容性风险。

## 2026-12-04 Micro 7z 解析器定向精简

- 固定 1 GiB SFX 文件上限，将 StartHeader 的 `NextHeaderOffset/NextHeaderSize` 改为 32 位读取；Release 去掉 `packed[]`、`sizes[]`、`prop[]` 的清零初始化。调试边界检查仍验证 StartHeader 高 32 位为零。
- 文件名解析改为返回映射中的 UTF-16LE 名称切片，调用方保持映射有效直到复制到临时 EXE 路径，再解除映射。移除了解析器栈上 `MAX_PATH` 文件名缓冲区和复制。
- 在 `lzma_static_x86.asm` 增加完整 1–9 字节 7z UINT64 reader（返回 `EDX:EAX` 并推进游标），机器码 62 B；C 解析器调用该函数。32 位 SFX 的可寻址偏移/长度仍受 1 GiB 文件上限约束。
- Clang-cl `-O1 -Oz`、x86、Crinkler `/COMPMODE:SLOW /HASHSIZE:32`、普通导入链接产物为 `dist/SfxSetup-x86-micro-lzma-bcj-bcj2-minimal-fixed-offset-parseopt-crinkler-32m.exe`，3,295 B（含 16 B 拼接填充）；与同配置 3,354 B 基线相比减少 59 B。Parser C 对象 `.text` 从 1,252 B 降至 1,056 B；加上 62 B reader 后净减 134 B。
- 验证：汇编 UINT64 单测覆盖 1–9 字节、零值、各长度最大值、混合位模式和游标推进；Release 与 `SFX_DEBUG` 构建均通过把真实归档 PackPos 改写为 9 字节编码的集成测试，解出子程序退出码 29、marker 正常、TEMP 无残留。压力测试 8/8 正向通过，覆盖 BCJ/BCJ2、x86/x64 和 16 MiB overlay；参数转发两种路径均通过。
- 限制：旧压力脚本的负向样例继续暴露 Release 对不支持/损坏归档的非确定失败行为（部分样例留下临时文件或无法按脚本期望的错误码结束）；这与本构建关闭 Release 检查一致，负向用例不记作通过。未对其作新的行为保证。
- 尺寸口径复核：上面的 3,295 B 是 Clang-cl + 普通导入，不能与 V0.0.2 的 GCC + TINYIMPORT 2,916 B 直接比较。用同一 GCC `-Oz` / Crinkler `/TINYIMPORT /HASHSIZE:32` 配置重编当前源码后，产物 `dist/SfxSetup-x86-micro-parser-optimization-gcc-oz-tinyimport-32m-withshell.exe` 为 2,858 B（Crinkler 2,842 B + 16 B 拼接填充），比 V0.0.2 小 58 B；BCJ/BCJ2 参数转发和 9 字节 varint 归档集成均通过。
- 将上述同一批 GCC 对象的 hash 从 32 MiB 改为 128 MiB，Crinkler 输出从 2,842 B 降至 2,829 B；含 16 B 拼接填充的 EXE 从 2,858 B 降至 2,845 B，额外减少 13 B。该 128 MiB 产物只完成链接和尺寸核对，尚未运行测试。

## 2026-12-04 Coder2、直接 LZMA 调用与签名匹配精简

- `ExtractOverlay` 将 7z 签名前 4 字节作为小端 `uint32_t` 比较，末尾 2 字节单独比较；生成的 stub 自身不含完整 6 字节签名序列，避免扫描命中自身。
- `var32` 检查包装移除，固定格式字段直接调用 9 字节 UINT64 汇编读取器，再截为本构建使用的 `size_t`。发布版不再做 varint 输入长度或 32 位可表示范围检查。
- BCJ2 路径限定为 2 个 coder（BCJ2 + 1 个 LZMA），仍接收 4 条 packed stream。移除 4-coder 情况的 CALL/JUMP 二次 LZMA 解码和 scratch 分配。
- 删除 `lzma_decode` C 包装。调用端直接向汇编传 6 个参数：输入地址/长度、输出地址/长度、LZMA 属性和概率表；汇编入口自行计算 `lc/lp/pb`、输入末地址和输出首地址。避免了“C 包装器再调用 9 参数汇编”的双层传参。
- GCC 16.2 `-Oz`、x86、Crinkler 3.1 `/TINYIMPORT /COMPMODE:SLOW /HASHSIZE:32` 正式重建为 `dist/SfxSetup-x86-coder2-direct-lzma32m.exe`，2,667 B（Crinkler 输出 2,651 B + 16 B 拼接填充）。与同配置 2,858 B 基线相比减少 191 B（6.7%）。
- noinline Crinkler 符号表：`ExtractOverlay` 136→116 B；`bcj2_decode_streams` 320→116 B；`sevenzip_extract_exe` 612→488 B；`RunExe` 124 B、`WinMain@16` 612 B，均无变化。`lzma_static_x86_run` 汇编符号净增 47 B（611→658 B）；其中输入末地址计算原本就在 C 包装层完成，旧版也有末端比较，这 9 B 是把计算移入汇编后的符号内增量，不是整个程序新增的功能成本。当前符号表在 `build/sfx-coder2-direct-lzma32m-noinline/crinkler-labels.log`。
- `RunExe` 的 124 B 包含初始化 60 B 的 `SHELLEXECUTEINFO`、设置启动选项/路径/参数、启动、等待、读退出码和关闭句柄；`GetSfxParameters` 另占 92 B。`WinMain` 的 612 B 用于打开并映射自身、扫描/解析 overlay、创建临时目录及目标文件、写出解压程序、启动子程序和统一清理。noinline 对象的 `WinMain` 栈分配为 556 B（另保存寄存器）；这只占少量栈帧设置指令，不等于代码字节。
- 验证：7z UINT64 1–9 字节单测通过；绝对 `-Work` 路径下参数转发的 BCJ2 与 BCJ 两例均退出 29、参数一致、TEMP 清空；8 个正向压力归档全部通过（LZMA、BCJ、BCJ2、x86/x64、最大 16 MiB overlay，退出码/marker/文件名/清理均符合预期）。未运行负向归档。
- 参数转发测试若把 `-Work` 设为相对路径，会把相对值写入子进程 `TEMP`，导致临时目录 API 失败并返回 4；改成绝对路径后通过。验证 CSV 和正向 runner 位于 `build/coder2-agent-absolute/positive-only/`。

## 2026-12-04 参数宏默认关闭

- 用 `SFX_ARGUMENTS` 包住 `GetSfxParameters` 及 `lpParameters` 赋值；默认构建不编译命令行参数扫描，也不转发参数。Crinkler 构建脚本的 `-Arguments` 开关才会定义该宏，输出名区分 `noargs` 与 `arguments`。
- `ExtractOverlay` 保留定长 `memcpy` 读取 4 字节前缀和 2 字节尾部，代码可读性更好；GCC/Crinkler 下它与强转读取版本生成的参数启用产物大小和 SHA-256 完全相同，未发现强转读取的体积收益。
- 同一 GCC 16.2 `-Oz`、Crinkler 3.1 TINYIMPORT、32 MiB hash 配置下，默认无参数版 `dist/SfxSetup-x86-coder2-noargs-direct-lzma32m.exe` 为 2,612 B；启用 `SFX_ARGUMENTS` 的 `dist/SfxSetup-x86-coder2-args-direct-lzma32m.exe` 为 2,667 B，参数支持增加 55 B。
- 验证：无参数版收到启动参数后不把参数传给子程序；启用宏版的 BCJ2/BCJ 参数转发均通过。无参数版的 8 个 LZMA/BCJ/BCJ2 正向压力归档、UINT64 1–9 字节单测通过；退出码、marker、文件名和 TEMP 清理均正确。未运行负向归档。结果 CSV：`build/args-macro-agent/positive-only/results.csv`。

## 2026-12-04 LZMA SDK C 源码纳入 `src/Lzma922`

- 将 `lzma922/C` 的完整 C SDK 子树（92 个源码、头文件、SFX 工程文件和资源文件）原样复制到 `src/Lzma922`，另加来源说明。92 个原文件逐一比较 SHA-256，内容无差异。`lzma922/C` 原目录保留。
- 四个构建脚本改用 `src/Lzma922`；BCJ2 极简构建从新目录编译 `Bcj2.c`，极简构建从新目录编译 `Bra86.c`，不再依赖旧目录或缓存对象中的这两个滤镜实现。
- GCC 16.2 和 Clang-cl 分别通过新目录头文件/源码的 x86 编译；使用新目录编译 Bcj2、Bra86 后 Crinkler TINYIMPORT 32 MiB 产物为 2,613 B。与之前使用缓存滤镜对象的 2,612 B 相差 1 B。8 个正向压力归档全部通过，退出码、marker、归档文件名和 TEMP 清理均正确；结果 CSV：`build/src-lzma922-runtime-test/results.csv`，未运行负向归档。

## 2026-12-05 自动 LZMA 配置下的 BCJ2 四 coder 验证

- 按用户约束仅设置算法 `LZMA` 和压缩级别，其余 7-Zip 选项保留默认（包括头压缩）；命令为 `7z a -t7z -mx=5 -m0=LZMA` 和 `7z a -t7z -mx=9 -m0=LZMA`。
- 对 `4test` 下六个真实 EXE 分别生成单文件归档。中等档均为 `BCJ + LZMA`；最高档由 7-Zip 自动选择 `BCJ2 + 3×LZMA`，不是手工指定 coder 拓扑。
- 12 个归档均通过 `7z t` 和当前解码器提取；解压结果 SHA-256 与原 EXE 一致。最高档四 coder 样例全部通过。
- 提取 harness 只校验解压字节，没有启动这些真实程序。归档、提取结果及 CSV：`build/sfx-4test-auto-lzma/`；明细：`build/sfx-4test-auto-lzma/results.csv`。
- 四 coder 支持尺寸对比使用相同 GCC `-Oz` / Crinkler TinyImport 32 MiB 构建参数：两 coder 版 2,593 B，自动四 coder 版 2,740 B，增量 147 B。实现提交为 `e46390b`。

## 2026-12-05 跨版本 7-Zip 自动归档兼容性

- 使用 7-Zip 3.x（3.13 安装包中的 7za 自报 3.12）、9.22 beta、15.14 和 26.04，命令只指定 `-t7z -m0=LZMA -mx=5/9`，其余归档选项保持默认。
- 四个版本的 mx=5 均输出 `BCJ + LZMA`；mx=9 均自动输出 `BCJ2 + 3×LZMA`。4 个真实 EXE × 4 个版本 × 2 个级别共 32 个归档，均通过归档器自检，stub 解压结果 SHA-256 与原文件一致。
- 无害子程序端到端测试覆盖 4 个版本 × 2 个级别，8/8 成功启动，返回退出码 23，TEMP 无残留。真实 `4test` EXE 未启动。
- 结果表：`build/7zip-version-matrix/4test-compatibility.csv`、`build/7zip-version-matrix/sfx-runtime-matrix.csv`。版本来源和工具链路径见 `docs/environment.md`。精确的 3.00 二进制未取得，本次最早实测为自报 3.12。

## 2026-12-05 精简版与全功能版成对构建

- 新增统一入口 `pwsh -NoProfile -File .\build\build-sfxsetup-paired.ps1`，一次构建精简版和完整 7-Zip SfxSetup。精简版沿用 GCC `-Oz` + Crinkler 3.1 TinyImport/32 MiB；全功能版由 Clang-cl `-O1 -Oz` 编译原始 SfxSetup 与完整解码器对象集，再由 Crinkler 普通导入/32 MiB 链接。
- 全功能版本的入口 shim 最初从 `src/SfxEntry.c` 编译；后并入 `src/SfxSetupMicro.c`，全功能版用 `SFX_ENTRY_ONLY` 宏单独编译该入口，复用同一份源码。
- 本次实建结果：精简版 `dist/SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe`，2,740 B；全功能版 `dist/SfxSetup-x86-full-original-oz-crinkler-32m.exe`，13,943 B。构建成功；本次只验证编译和链接产物生成，未运行功能回归。

## 2026-12-05 项目源码归并到 `src/` 根目录

- 将原 `src/lzmacapi/` 中的 `SfxSetupMicro.c`、7z 单文件解析器头文件和实现、x86 LZMA 汇编及第三方声明移动到 `src/` 根目录；入口函数随后并入 `src/SfxSetupMicro.c`，删除独立的 `SfxEntry.c`。
- 更新相关 Clang、GCC、Crinkler 构建脚本和 UINT64 汇编测试脚本，改为直接从 `src/` 读取文件；更新 SDK 说明中的当前源码位置。

## 2026-12-05 移除旧 fast-parser 构建路径

- `build-sfxsetup-paired.ps1` 的正式配对构建不使用 fast parser；旧实验脚本 `build-sfxsetup-micro-lzma.ps1` 已删除，且其独立 `sevenzip_single_fast.c` 与当前 stub 接口不匹配、没有其他调用方，因此一并删除。当前发布构建继续使用 `sevenzip_single_minimal.c`。

## 2026-12-05 合并 SfxEntry 入口包装器

- 将 `SfxEntry` 放入 `src/SfxSetupMicro.c`，并增加 `SFX_ENTRY_ONLY` 编译模式，让原始全功能版只从该文件编译入口包装器；删除独立的 `src/SfxEntry.c`。
- 精简版脚本直接使用 `SfxSetupMicro.obj` 中的 `SfxEntry`，不再链接旧目录缓存的 `SfxEntry.obj`。单 LZMA 和全功能构建脚本也改为从同一源码生成入口对象。
- 配对构建成功：精简版 2,741 B，全功能版 13,943 B。相对上次精简版增加 1 B；全功能版大小不变。本次回归运行 UINT64 汇编单测并通过，使用新构建的精简版执行 8 个既有正向归档用例，8/8 通过，覆盖 BCJ、不同大小 overlay、x86/x64 子程序、退出码与临时文件清理。全功能版保留来自 `wcscpy`、`wcscat`、`GetVersionExA` 的弃用警告，编译和链接成功。

## 2026-12-05 移除重复的 LZMA SDK 源码树

- 删除旧路径 `lzma922/C` 下的 92 个跟踪文件；项目使用的 SDK 副本保留在 `src/Lzma922`，构建脚本已经从该目录编译。
- `.gitignore` 忽略项目根目录的 `/upstream/`，用于本地保留上游源码副本。
- 删除前的当前工作树状态已完成精简版/全功能版成对构建、UINT64 汇编单测和 8 个正向归档回归；精简版/全功能版分别为 2,741 B / 13,943 B。

## 2026-12-05 按版本整理交付目录

- `dist/V1.1.0/` 保存当前 Release 的精简版与全功能版 EXE、发布说明和 SHA-256 清单；原 `dist/V0.0.1/` 历史快照保留。
- 配对构建默认输出到 `dist/V1.1.0/`，可通过 `-Version` 指定目标版本；调试检查版输出在 `build/`，避免混入交付目录。
- 删除 `dist/` 根目录中 47 个非正式版本旧 EXE。正式产物从版本子目录引用。
- 将五个构建脚本的 Crinkler 默认路径改为 `tools/Crinkler.exe`。用 Crinkler 3.1 重跑配对构建成功；极简版 2,741 B、全功能版 13,943 B，两者 SHA-256 与此前交付件相同。

## 2026-12-06 BCJ2 边界检查 Debug 隔离实验

- 将 BCJ2 控制流输入边界、CALL/JUMP 流剩余长度、输出缓冲区和最终输出长度检查限定在 `SFX_DEBUG`；Release 假定输入是有效 7z 归档，损坏数据可能越界或崩溃。
- GCC `-Oz`、Crinkler TinyImport/32 MiB 相同配置下，`Bcj2_Decode` 的 `.text` 从 676 B 降到 536 B；Crinkler 未压缩代码从 3,616 B 降至 3,472 B。
- 加 16 B 拼接填充后，精简版从 2,741 B 降至 2,672 B，少 69 B（约 2.5%）。DebugChecks 版编译成功，EXE 为 3,382 B。
- 正向回归 8/8 通过：7 个 BCJ2+LZMA 包和 1 个 BCJ+LZMA 包，退出码、标记、文件名和 TEMP 清理正确。现有样例没有区分 BCJ2 两 coder/四 coder 拓扑，因此本次没有单独确认四 coder 路径；未运行负向归档。实验产物在 `build/bcj2-bounds-release-test.exe`，正式 `dist/V1.1.0` 未改动。

## 2026-12-06 V1.2.0 正式归档

- 将专用 BCJ 汇编实现 `src/bcj86_decode.asm` 接入正式极简版，并更新 GCC、Clang/Crinkler、Clang/LLD 构建脚本；全功能版继续使用 7-Zip SDK 的通用 C BCJ。
- GCC `-Oz` + Crinkler 3.1 TinyImport/32 MiB 配置下，极简版为 2,604 B，较 V1.1.0 减少 137 B。全功能版为 13,817 B；其减少 126 B 来自将 BCJ2 边界检查限定为 DebugChecks，而不是 BCJ 汇编变更。
- 配对构建成功；DebugChecks、Clang/Crinkler 和 Clang/LLD 极简构建均成功。正式极简版 8 个正向压力样例 8/8 通过，覆盖 BCJ、BCJ2、不同大小 EXE 和 x64 子程序；未运行负向样例。SHA-256 清单验证通过。
- 交付件、发布说明与校验和保存在 `dist/V1.2.0/`；本地 Git 版本标签为 `V1.2.0`。

## 2026-12-06 V1.2.1 BCJ2 汇编正式合入

- Release 精简版和全功能版共用 `src/Lzma922/Bcj2Decode.asm`；DebugChecks 构建仍使用 SDK C 解码器以保留边界检查。
- 全功能版增加 2-coder BCJ2 的流布局识别和解码路由，同时保留 4-coder BCJ2 路由。正式配对构建命令：`pwsh -NoProfile -File .\build\build-sfxsetup-paired.ps1 -Version V1.2.1`。
- 配对产物：`dist/V1.2.1/SfxSetup-x86-micro-lzma-bcj-bcj2-gcc-oz-tinyimport-32m.exe`（2,532 B）和 `dist/V1.2.1/SfxSetup-x86-full-original-oz-crinkler-32m.exe`（13,999 B）。同等 2-coder 路由的 C 全功能版为 14,025 B，汇编版少 26 B。精简版相对 V1.2.0 少 72 B；全功能版比 V1.2.0 大 182 B，其中包含新增路由。
- 精简版正向压力样例 8/8 通过。全功能版专项矩阵 5/5 通过，覆盖 2-coder BCJ2 和 7-Zip 3.12、9.22、15.14、26.04 默认最高压缩档产生的 4-coder BCJ2 归档。DebugChecks 构建成功；未运行负向归档。
- 结果 CSV：`build/formal-bcj2-asm-tests/final-pressure/micro/20261206-192837/results.csv`、`build/formal-bcj2-asm-tests/final-full-matrix-absolute/results.csv`。V1.2.1 发布说明与 SHA-256 清单在 `dist/V1.2.1/`。
- 本地正式版本归档；未创建标签或推送远程。

## 2026-12-06 V1.2.1 GitHub 发布

- 将 `main` 和 annotated tag `V1.2.1` 推送到 `origin`；GitHub Release：<https://github.com/stonechs/7zipSfx/releases/tag/V1.2.1>。
- Release 附件包含精简版与全功能版 EXE、`SHA256SUMS.txt`。GitHub 返回的两个 EXE SHA-256 与本地清单一致；发布后本地 `main` 与 `origin/main` 同步。

## 2026-12-07 V1.2.2 固定布局精简构建

- 极简 Release 合入固定 overlay 偏移、面向单文件 LZMA/BCJ/BCJ2 默认布局的专用解析器、直接 `SfxEntry`/`CreateProcessW` 启动流程，并从 Release 解码路径移除 CRC/输入校验。未启用只减少 1 B 的编译/链接选项；Crinkler 仍为 32 MiB hash、默认 100 次 hash tries。
- 修正 `GetTempFileNameW` 后缀长度假设，扫描实际终止符后追加解压文件名。此前在短十六进制后缀下，路径会被 NUL 截断，2 MiB 压力样例未能创建解压文件。
- 构建命令：`pwsh -NoProfile -File .\build\build-sfxsetup-paired.ps1 -Version V1.2.2`。产物为 `dist/V1.2.2/` 下的极简版 2,146 B、全功能版 13,999 B；极简版比 V1.2.1 小 386 B。DebugChecks 版为 3,149 B。
- 独立回归：极简 Release 正向 8/8、DebugChecks 正反向 15/15、全功能版正向 8/8（按其上游语义不检查子进程退出码）通过。结果 CSV 及交付校验和见 `dist/V1.2.2/RELEASE_NOTES.md` 与 `SHA256SUMS.txt`。
- 当前仅创建本地 V1.2.2 交付目录；没有创建版本标签，也未推送远程。

## 2026-12-07 V1.2.3 入口收尾与冗余初始化裁剪

- 精简 Release 直接删除 `exe_name`、`buffer`、`size`、`exe_name_size`、`written` 的冗余初始化，不使用单独的初始化宏。DebugChecks 也使用此源码；压力测试确认解析器/API 会写入这些输出值。
- 精简 Release 定义 `SFX_NO_CHILD_EXIT_CODE`，不获取子进程退出码或显式关闭其线程/进程句柄；仍等待子进程结束并清理临时文件和目录。SFX 返回 0。DebugChecks 保留完整退出码与句柄关闭行为。
- 配对构建：`pwsh -NoProfile -File .\build\build-sfxsetup-paired.ps1 -Version V1.2.3`。精简版 2,108 B，比 V1.2.2 少 38 B；全功能版 13,999 B。
- 独立验证：Release 正向 8/8、DebugChecks 正反向 15/15、全功能版正向 8/8 通过。结果 CSV 与校验和在 `dist/V1.2.3/`。
- 本次仅完成本地版本目录和源码；未打版本标签、未推送远程。

## 2026-12-07 V1.2.4 LZMA 属性拆分与栈槽收紧

- 精简版 x86 解码器利用已验证的 `prop < 225` 输入范围，用 `AAM 9`/`AAM 5` 拆分 `lc/lp/pb`，属性计算机器码由 32 B 降至 18 B。
- 将 `lc/lp/pb` 存为字节槽，复用已消费的 `packed_size` 与 `prop` 参数槽存输入末地址、输出起点；保留一个字节填充，让 Range/Code 和其余 dword 状态仍按 4 字节对齐。局部栈深从 56 B 降至 40 B。
- GCC `-Oz` + Crinkler TinyImport/32 MiB 构建：精简版 **2,106 B**，比 V1.2.3 少 2 B；全功能版 **13,999 B**，大小不变。
- 正向压力测试：精简版 8/8、全功能版 8/8；另用 16 MiB BCJ2+LZMA 数据做 5 组交错计时，每组 30 次完整解码，候选中位数约慢 0.9%。
- 测试 CSV：`build/sfx-pressure-v124-micro/20261207-081404/results.csv`、`build/sfx-pressure-v124-full/20261207-081430/results.csv`。交付件和 SHA-256 清单位于 `dist/V1.2.4/`；本地提交：`d810a57`；未推送远程。
