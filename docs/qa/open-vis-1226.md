# 开放中庭与多层回廊的长时间编译压测

**复现成功。** 2026-12-26 在本机用同一份合成 MAP 串行完成四阶段编译。总耗时 **1 小时 39 分 54.81 秒**，其中 VIS 与 RAD 合计 1 小时 39 分 46.02 秒，占 99.85%。上一轮最重场景共 4 分 47.22 秒，本轮用时为其 20.9 倍。

## 实测

| 阶段 | 进程用时 | 主要工作 |
|---|---:|---|
| CSG | 1.13 秒 | 合并几何、嵌入纹理 |
| BSP | 7.66 秒 | 建立空间划分和碰撞树 |
| VIS | 47 分 58.38 秒 | 计算可见性，完整模式 |
| RAD | 51 分 47.64 秒 | 计算直接光照和 16 次反弹 |
| 四阶段合计 | **1 小时 39 分 54.81 秒** | 5,994.8127 秒 |

[逐阶段命令、输入哈希和时间](../../build_qa/open-vis-1226/plaza.json) · [编译器原始日志](../../build_qa/open-vis-1226/plaza.log) · [约每 20 秒一次的阶段及系统内存采样](../../build_qa/open-vis-1226/plaza.csv) · [RAD 进程内存读数](../../build_qa/open-vis-1226/rad-peak.json)

### 时间花在了哪里

- VIS 处理了 3,582 个门户区域、13,120 个连接口，编译器报告平均可见叶子数为 2,936。[上轮 144 间图](vis-rad-1226.md)为 284 个，完整 VIS 用时 180.87 秒。本轮平均可见叶子数约为上轮的 10.3 倍，VIS 用时约为 15.9 倍。
- RAD 生成 207,781 个光照分块，报告 6,505 个直接光源和 16,386 个快速直接光源。这些是内部计数，地图中放置了 721 个灯光实体。表面光照计算（BuildFacelights）用了 1,895.59 秒，计算光照分块的可见关系（BuildVisLeafs）用了 460.33 秒，生成传递数据（MakeScales）用了 559.20 秒。共生成 3,309,771,749 条传递记录，16 次 GatherLight 合计 178.83 秒。子步骤为编译器内部计时。
- RAD 在 18:06:48 读取的进程峰值工作集为 18,376,462,336 字节（17.11 GiB）。这是截至该时刻已达到的峰值。内存保护未触发。
- 本轮同时改变了面积、遮挡、细部、光源和参数，无法把耗时增长归给其中单一因素。仅本轮计时就足以说明这台机器可以遇到小时级编译。

## 场景与验证

- 内部尺寸 7,168 × 7,168 × 896，平面面积为上轮 4,608 × 4,608 的 2.42 倍。三层回廊分布在四周，每层每侧 13 段，向中心敞开。另设 24 座双层平台、阶梯、灯带、立柱和栏杆。外壳由世界笔刷封闭。共 1,638 个世界笔刷和 2,240 个细节笔刷，合计 3,878 个。包含 66 种合成纹理、点光源、聚光灯、天空环境光和发光面，贴图缩放为 1.25。
- [视线和 BSP 检查结果](../../build_qa/open-vis-1226/plaza-check.json)使用 BSP 渲染树分别在离地 96、352、608 单位处取东西和南北方向、偏移 ±96 的双向线段。每条从 −3,216 到 +3,216 或反向，全长 6,432。24 条线段均穿过空叶子，目标均在起点的潜在可见集内。已验证 BSP v30 的 15 个数据段边界、面和叶子引用起点、纹理数及光照数据，解压全部 8,135 个非零编号叶子的可见性数据。最终 BSP 含 28,816 个面，其中 28,572 个面的光照偏移量有效。文件大小 15,516,664 字节。
- 编译器的平均可见数按照门户区域统计。最终 BSP 包含细节几何的进一步划分，解压后每个叶子平均有约 7,160 个可见叶子。两种统计口径分别列出。
- **容量估算与警告**　日志中世界叶子数为 8,135/8,192。编译器的光照贴图分配估算（AllocBlock）为 79/64，超过参考值。另有一条警告提示不建议使用小于 16 的 texchop，实际传入的参数和日志中的有效值均为 16。
- **未验证**　这是单次合成压力测试。没有运行游戏或 HLDS，不能据此确认地图可在游戏中正常载入、游玩或发布。未测试用户旧图、编辑器预检、打包和回归。没有推算其他地图或其他硬件的耗时。

## 复现方法

基线 `cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f`。原有 88 项未暂存修改、31 项未跟踪文件，暂存区为空。[初始状态](../../build_qa/open-vis-1226/baseline.txt) · [原始差异统计](../../build_qa/open-vis-1226/diff-before.txt)

Windows x64，AMD Ryzen 5 5600X，6 核 12 线程，约 32 GiB 内存。使用本机已有 `build_release/Release/compiler-toolsets/sdhlt/tools` 内 SDHLT 1.2.0 x64。各阶段用 12 线程，工具设置追加 `-low`。Python 3.13 使用 `perf_counter` 记录每个进程启动到退出，包含文件读写，不计合成数据生成和检查。无阶段时间上限。RAD 每约 20 秒检查系统内存，若可用物理内存低于 1,400 MiB 或剩余提交额度低于 1,800 MiB 则停止。

本机保留[场景生成与计时脚本](../../build_qa/open-vis-1226/run.py)和[视线检查脚本](../../build_qa/open-vis-1226/sight.py)。在项目根目录执行下列命令。复测时将两个脚本放入新的 `build_qa` 一级子目录，替换路径，以保留原始日志。

```powershell
python -B build_qa/open-vis-1226/run.py plaza
python -B build_qa/open-vis-1226/sight.py plaza save
```

本机 [VIS 帮助](../../build_qa/vis-rad-1226/vis-help.txt)和 [RAD 帮助](../../build_qa/vis-rad-1226/rad-help.txt)未定义一键最高档。使用完整 VIS、九点采样、16 次反弹、普通分块 32、发光分块 16、32 位光照传递和柔和天空光，未限制可见距离。参数是本次选取的高质量组合，反弹次数和分块大小没有统一最高值。各阶段在独立测试目录运行，灯板文件为 `PANEL 180 215 255 1800`。

```text
sdHLCSG_x64.exe -threads 12 -nowadtextures level
sdHLBSP_x64.exe -threads 12 level
sdHLVIS_x64.exe -threads 12 -full -estimate level
sdHLRAD_x64.exe -threads 12 -extra -bounce 16 -chop 32 -texchop 16 -compress 0 -softsky 1 -lights panel.rad -estimate level
```

### 教程依据

在 `resources/tutorials/catalog.json` 筛选专题，按 `reading.json` 的 URL 和 SHA-256 校验本机原文。下列为原文哈希前缀。

- [R_speeds and lag reduction](https://www.slackiller.com/tommy14/rspeeds.html)（`03643864ffb5`）建议避免长距离通视。本次为放大压力，特意让对面回廊相互可见，并测量实际视线和可见集。
- [The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting)（`31a7f36116f0`）和 [Lightmap Guide](https://www.the303.org/tutorials/gold_lightmap.htm)（`00dcbac1a65f`）说明天空环境光、发光纹理和高采样反弹的用法。[How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks)（`523027b12e67`）说明外壳封闭要求。上述资料用于选择测试条件，实测结果来自本机编译器。

## 清理核验

保存报告、合成场景脚本、计时、编译日志、内存记录和 BSP 校验结果后，按[文件清单](../../build_qa/open-vis-1226/manifest.json)核对路径和 SHA-256，删除可重建的 MAP、BSP、VIS 后的备份、WAD 副本、RAD 输入、重复日志和中间文件。共移除 10 个文件和 1 个空目录，按文件系统报告的分配量合计释放 38,379,560 字节，约 36.6 MiB。
