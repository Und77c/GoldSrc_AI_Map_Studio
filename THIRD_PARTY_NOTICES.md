# 第三方依赖记录

Windows x64 便携版附带独立的 [HLTools 1.27.0](https://github.com/speedrun-16/hltools/releases/tag/v1.27.0)。程序和上游随附文件原样分发。参阅[对应源码](https://github.com/speedrun-16/hltools/tree/v1.27.0) 和包内 `compiler-toolsets/hltools/` 的 GPL 第 2 版许可、README 及第三方声明。

| 组件 | 本机验证版本 | 用途与许可 |
| --- | --- | --- |
| Qt Base（Core、Gui、Widgets、Concurrent） | 6.8.1，MSVC 2022 x64 | 动态链接。官方 SBOM 对使用的库列出 LicenseRef-Qt-Commercial OR LGPL-3.0-only OR GPL-2.0-only OR GPL-3.0-only。Qt 内含组件另有许可 |
| GoogleTest | v1.15.2 | BSD-3-Clause，Copyright 2008 Google Inc.，仅测试目标使用 |
| CMake | 3.31.6-msvc6 | BSD-3-Clause，构建工具 |
| LLVM clang-format | 19.1.5 | Apache-2.0 WITH LLVM-exception，开发格式化工具 |
| Microsoft Visual C++ 和 Windows SDK | 19.44、SDK 10.0.26100 | 本机 Microsoft 开发工具，使用对应产品许可 |
| GoldSrc 编译器 | 用户提供 | 独立进程调用。未将这些编译器的源码或二进制纳入 GAMS 源码交付 |

Qt 和 GoogleTest 开发包位于本机忽略目录 .deps。Qt 包的 sbom/qtbase-6.8.1.spdx 和 GoogleTest 的 LICENSE 可随包查阅。GoogleTest v1.15.2 标签 zip 在本机的 SHA256 为 f179ec217f9b3b3f3c6e8b02d3e7eda997b49e4ce26d6b235c9053bec9c0bf9f。合成测试程序、房间 MAP、GRID 纹理和三角形 BSP 生成器由本项目编写。

参见 [Qt 许可说明](https://doc.qt.io/qt-6/licensing.html) 和 [GoogleTest LICENSE](https://github.com/google/googletest/blob/v1.15.2/LICENSE)。

## ZHLT 工具纹理和实体定义

Windows x64 便携包的 `compiler-toolsets/shared/zhlt.wad` 和 `zhlt.fgd` 来自 Vluzacn's ZHLT v34（2015-08-17）。原包说明保存在 `licenses/Vluzacn-ZHLT-v34/readme.txt`。

## Sledge.Formats

The map import helper uses Sledge.Formats.Map 1.2.8 and Sledge.Formats 1.3.3 by LogicAndTrick under the MIT License. The distribution includes [the license text](services/map_import/LICENSE-Sledge.txt). Project source is available at https://github.com/LogicAndTrick/sledge-formats.

## TWHL GoldSrc FGD Collection

随同 Counter-Strike 定义打包的 2 个 MDL 和 50 个 SPR 来自同一上游提交，保留了 `models/CS` 和 `sprites/CS` 的原文件与目录结构。

编辑器内置 13 个游戏各自的实体定义，来源固定在提交 `aea30eb56e0e7794cb87254c490d5e92c888b80e`。各 FGD 保留原文件和作者署名。随附的 Half Life 1 SDK LICENSE 同时嵌入程序并安装到 `licenses/GoldSrcFGDCollection/LICENSE`。[上游版本](https://github.com/twhl-community/GoldSrcFGDCollection/tree/aea30eb56e0e7794cb87254c490d5e92c888b80e) · [许可原文](resources/fgd/LICENSE)

## FGD 简体中文本地化

Counter-Strike 中文显示文字基于项目已收录的 TWHL Counter-Strike 0.8.0.0 定义。工具实体的中文显示文字分别基于 Vluzacn 的 v34 版和 SDHLT v1.3.1。FGD 保留原作者说明，中文修改仅用于显示。[VHLT 原始定义](https://github.com/twhl-community/VHLT-V34/blob/master/tools/zhlt.fgd) · [SDHLT 原始定义](https://github.com/seedee/SDHLT/blob/v1.3.1/tools/sdhlt.fgd) · [SDHLT 许可](resources/fgd-locales/SDHLT-LICENSE.md)

## Map2Curve

GAMS 的内置水平弯道采用 Gibshooter 的 Map2Curve 圆弧采样方式，按所选弧度范围适配到 GAMS 的笔刷和坐标系。参考版本为 e33eee73092352894e29ea0691ca281ed15a44d6 的 `circle::build_circlePi`。[上游源码](https://github.com/Gibshooter/Map2Curve/blob/e33eee73092352894e29ea0691ca281ed15a44d6/header/frames.cpp) · [作者说明](https://github.com/Gibshooter/Map2Curve/blob/e33eee73092352894e29ea0691ca281ed15a44d6/Readme.txt)
