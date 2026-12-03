# arte_drift 真实地图验收

GAMS-P1.5 · 2026-11-25T13:53:47.157Z · SDHLT 1.2.0 x64

**四阶段均返回 0，BSP v30 静态 QA 通过，保留警告。** 仅测试用户指定的一张 MAP。首轮和修正后的复测使用两个独立工作目录。

## 输入和依赖

| 输入文件 | 字节数 | 编译前后 SHA256 |
| --- | ---: | --- |
| arte_drift.map | 3,671,123 | 2ff24dadffcfd98cad2535e3b1dae2f03c9dae29d5ceda3da0f3fceaaaca3185 |
| arte_drift.wad | 11,101,824 | 15f84de34d605b74a5dfc6da20218c63fe4ec841879b6dd9dfec2aefd438d8ac |
| colors.wad | 454,860 | f33261f2d78a97ff41826e8d06a6d02a1b5ae781b607b3fc84c67830c5ba0389 |
| sdhlt.wad | 108,480 | 18b459ab2040299050be4aac6a2ef7431954d10b060e88315a0dbbe62109a582 |

源目录为 F:\GAMS_Testtest\src。从 26,312 行刷面提取的 85 种纹理均在指定的三个 WAD 中找到。原 MAP 的 Linux WAD 路径只在工作副本中改为本地文件名，保留原顺序。逐字节验证该字段以外的 MAP 内容一致。四个源文件的大小、最后修改时间和 SHA256 均复核一致。

## 四阶段结果

| 阶段 | 真实版本 | 参数 | 耗时（工具日志） |
| --- | --- | --- | --- |
| CSG | sdHLCSG v1.2.0 64-bit (Jul 11 2024) | `-threads 1 level` | 3.28 seconds elapsed |
| BSP | sdHLBSP v1.2.0 64-bit (Jul 11 2024) | `-threads 1 level` | 3.59 seconds elapsed |
| VIS | sdHLVIS v1.2.0 64-bit (Jul 11 2024) | `-threads 1 -full level` | 115.16 seconds elapsed [1m 55s] |
| RAD | sdHLRAD v1.2.0 64-bit (Jul 11 2024) | `-threads 1 -extra level` | 226.76 seconds elapsed [3m 46s] |

完整 VIS 已由运行日志确认。RAD 使用工具默认灯光配置，未提供自定义 RAD，也未传 -lights。

## BSP 和 QA

输出文件为 F:\GoldSrc_AI_Map_Studio\out\p15\real\arte_drift-1795613991651\build_qa\618a0bf1-233e-4022-883a-9260e2f84822\level.bsp。
BSP 共 3,651,060 字节，SHA256 为 5b8df3eae475de9af68717889d354a6fa3c7d67d1f4a63d002c360015163322b。独立读取的 15 个 lump 区间和 Inspector 结果一致。

实体 468 个，顶点 23,881 个，面 17,163 个，叶 7,949 个。Lighting 为 989,958 字节，Visibility 为 348,632 字节。
QA 共 12 条 WARNING、0 条 ERROR、0 条 FATAL。警告分类如下。

- compiler.output：10 条。
- bsp.entity_target：2 条。

编译器与静态检查的逐条说明和位置见 qa.html。运行时 AllocBlock 未测量。

实体字段直接引用 27 个 MDL、7 个 WAV、1 个 SPR，天空名为 black。这些引用不等于已验证资源完整，也不包含插件动态加载的文件。另有 3 类 remec_* 实体，游戏内行为未验证。编译日志列出的运行时 WAD 为 arte_drift.wad、colors.wad。

本轮没有启动 CS1.6 或 HLDS，也没有将地图安装到游戏目录。

## 首轮与复测

首轮四阶段全部返回 0，旧版 Inspector 在 Faces[9809] 将样式全为 255 的空采样区间判为 FATAL，首轮清单状态保留为 failed。全图共有 470 个带非负光照偏移的零样式面。修正后验证空区间的偏移仍位于 Lighting 边界内，带有效样式的面仍按完整 RGB 采样范围验证。

新开工作区使用相同的输入、程序和参数重复了四阶段构建，复测清单为 succeeded。两轮 BSP 哈希是否一致：是。核心和流水线回归 43 项通过，CTest 三个入口全部通过。首轮证据见 initial-diagnostic。
