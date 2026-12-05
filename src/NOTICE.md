# 第三方代码声明

## Micro LZMA decoder for x86 (static)

- 原作者：Ilya Kurdyukov
- 原始版权：Copyright (c) 2022, Ilya Kurdyukov
- 原始源码：[micro-lzmadec/static.x86.asm](https://github.com/ilyakurdyukov/micro-lzmadec/blob/main/static.x86.asm)
- 许可：[Creative Commons Attribution 3.0 (CC BY 3.0)](https://creativecommons.org/licenses/by/3.0/)
- 本项目中的派生文件：`lzma_static_x86.asm`

本项目保留了原文件中的版权、许可和免责声明。本项目对原始解码器进行了适配和修改，包括汇编调用接口、按输出长度停止、概率表与解码状态初始化，以及与 fast 7z C 入口的集成。当前文件不是未经修改的上游 480 字节版本。

该署名和 CC BY 3.0 许可说明适用于上述派生汇编代码及其原始部分；它不单独规定本项目其他文件的许可。

本代码从 `smolnes/src/lzmacapi` 导入，现直接存放在本项目 `src/` 根目录。7zipSfx 版在汇编入口追加了输入终点和输出起点参数，增加输入读取、匹配距离和输出长度检查。C 端改为解析单文件 7z 字段，校验 CRC，并调用 LZMA1 和可选的 x86 BCJ。
