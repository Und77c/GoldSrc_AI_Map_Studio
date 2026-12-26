# 复杂结构、贴图与光照编译压力测试

2026-12-26，Windows x64，Ryzen 5 5600X，6 核 12 线程，约 32 GiB 内存。使用项目本机 SDHLT 1.2.0 x64。基线为 `cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f`，未暂存修改 88 项，未跟踪文件 30 项，暂存区为空。[初始状态](../../build_qa/vis-rad-1226/baseline.txt)和[差异统计](../../build_qa/vis-rad-1226/diff-before.txt)均已保存。

## 实测结果

**最慢的一轮用了 4 分 47.22 秒，未复现一两小时。** 这张 144 间的组合图有 3,102 个笔刷、19,472 个面、576 个灯光实体。结构阶段共 7.04 秒，完整 VIS 用了 180.87 秒，RAD 用了 99.32 秒。后两项合计占 97.5%。完整 VIS 要处理 12,314 个连接口。RAD 记录了 1,744 个直接光源、123,646 个光照分块和 51,729,702 条光照传递记录。按编译器内部计时，BuildFacelights、BuildVisLeafs、MakeScales 三步分别为 34.41、20.46、39.90 秒。

对照[上一轮的 256 间结构图](structure-time-1226.md)，当时 3,238 个笔刷，普通 VIS 和 RAD 的中位数分别为 42.43 秒和 26.74 秒。两轮的布局、灯光和参数不同，不能用两个总时长拆分各因素的影响。

### 分项与组合

每项单独从 MAP 重建一次，单位为秒。总时间是四个进程的实测墙钟时间之和，含进程启动和文件读写。小数按列独立四舍五入。点击场景可查对应日志。表中连接口指 VIS 的 numportals，光照分块数取 RAD 的 base patches，直接光源数包含发光面产生的光源。

| 场景 | 笔刷 | 面 | 连接口 | 光照分块 | 直接光源 | CSG | BSP | VIS | RAD | 合计 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| [基准，2 种 128² 纹理](../../build_qa/vis-rad-1226/base.log) | 790 | 5520 | 2202 | 18488 | 64 | 0.21 | 0.87 | 0.22 | 2.90 | 4.20 |
| [65 种 128² 纹理](../../build_qa/vis-rad-1226/tex.log) | 790 | 5520 | 2165 | 18488 | 64 | 0.22 | 0.89 | 0.22 | 2.96 | 4.28 |
| [65 种 256² 纹理](../../build_qa/vis-rad-1226/large.log) | 790 | 5520 | 2157 | 18488 | 64 | 0.21 | 0.86 | 0.22 | 3.25 | 4.54 |
| [65 种 256²，灯板发光](../../build_qa/vis-rad-1226/emit.log) | 790 | 5520 | 2155 | 18680 | 576 | 0.21 | 0.87 | 0.22 | 4.16 | 5.46 |
| [每间 4 盏彩色点光源](../../build_qa/vis-rad-1226/quad.log) | 790 | 5520 | 2204 | 18488 | 256 | 0.21 | 0.87 | 0.22 | 3.33 | 4.63 |
| [每间 3 盏点光源和 1 盏聚光灯](../../build_qa/vis-rad-1226/spot.log) | 790 | 5520 | 2201 | 18488 | 256 | 0.21 | 0.92 | 0.24 | 3.20 | 4.56 |
| [增加台阶、平台与支柱](../../build_qa/vis-rad-1226/stairs.log) | 1366 | 8404 | 4975 | 22476 | 64 | 0.34 | 1.79 | 7.49 | 3.56 | 13.17 |
| [门洞排成直线](../../build_qa/vis-rad-1226/align.log) | 790 | 5512 | 2301 | 18592 | 64 | 0.20 | 0.81 | 0.85 | 3.52 | 5.39 |
| [纹理缩放 0.5](../../build_qa/vis-rad-1226/dense.log) | 790 | 9472 | 2199 | 54400 | 64 | 0.21 | 1.10 | 0.25 | 19.24 | 20.81 |
| [完整 VIS](../../build_qa/vis-rad-1226/full.log) | 790 | 5520 | 2206 | 18488 | 64 | 0.21 | 0.88 | 0.34 | 3.05 | 4.47 |
| [额外光照采样](../../build_qa/vis-rad-1226/extra.log) | 790 | 5520 | 2198 | 18488 | 64 | 0.21 | 0.88 | 0.22 | 5.29 | 6.59 |
| [光照分块边长 32](../../build_qa/vis-rad-1226/fine.log) | 790 | 5520 | 2201 | 46568 | 64 | 0.22 | 0.88 | 0.23 | 12.17 | 13.49 |
| [关闭反弹](../../build_qa/vis-rad-1226/zero.log) | 790 | 5520 | 2188 | 18488 | 64 | 0.21 | 0.88 | 0.22 | 1.17 | 2.48 |
| [反弹 16 次](../../build_qa/vis-rad-1226/b16.log) | 790 | 5520 | 2200 | 18488 | 64 | 0.21 | 0.88 | 0.22 | 3.15 | 4.46 |
| [组合图，普通编译](../../build_qa/vis-rad-1226/mix.log) | 1366 | 8404 | 5041 | 22668 | 768 | 0.35 | 1.71 | 9.51 | 5.08 | 16.65 |
| [组合图，完整 VIS 和额外采样](../../build_qa/vis-rad-1226/quality.log) | 1366 | 8404 | 5076 | 22668 | 768 | 0.35 | 1.73 | 6.62 | 14.08 | 22.78 |
| [组合图，快速 VIS](../../build_qa/vis-rad-1226/mixfast.log) | 1366 | 8404 | 5039 | 22668 | 768 | 0.35 | 1.71 | 0.21 | 11.41 | 13.69 |
| [144 间组合图，完整 VIS、额外采样和分块 32](../../build_qa/vis-rad-1226/heavy.log) | 3102 | 19472 | 12314 | 123646 | 1744 | 0.77 | 6.27 | 180.87 | 99.32 | 287.22 |

- **结构**　64 间房错位开门的基准图有 2,202 个连接口。仅拉直门洞，平均可见叶子数从 163 升至 217，VIS 从 0.22 秒增至 0.85 秒。每间加 6 级台阶、平台和两根支柱后，连接口升至 4,975 个，VIS 达到基准的约 34 倍。这个倍数只适用于本次场景。
- **贴图**　增加纹理数量和分辨率时，BSP 内的纹理数据从 45,156 增至 5,710,644 字节，光照分块仍是 18,488 个。把基准图的贴图缩放从 1 改成 0.5 后，光照分块增至 54,400 个，RAD 耗时达到基准的 6.6 倍。编译器的 AllocBlock 估计值也从 18/64 升至 57/64。
- **灯光**　对同一份 65 种 256² 纹理的 MAP 开启灯板发光后，直接光源从 64 增至 576，RAD 从 3.25 秒升至 4.16 秒。只把普通表面的光照分块边长从 64 降至 32，基准图的 RAD 就从 2.90 秒升至 12.17 秒。反弹从 8 增至 16 次的影响较小。使用 `-extra` 时工具实际启用了九点采样和 12 次反弹，不能把差异全部归于采样。
- **测量限制**　每项为一次观测。各轮重新划分 BSP 时，连接口数量有轻微波动。零点几秒的差异可能混有程序启动、磁盘缓存和系统调度开销。

### 固定 BSP 后复查 VIS 对 RAD 的影响

把 64 间组合图的 [CSG 和 BSP](../../build_qa/vis-rad-1226/seed.log) 只做一遍，在三个新目录内逐文件校验相同的 BSP、PRT 和配套文件，分别执行普通、快速、完整 VIS。RAD 均用同一灯板文件和默认 8 次反弹。[输入哈希和秒数](../../build_qa/vis-rad-1226/pairs.jsonl)可复核。下表不计前两阶段。

| VIS | 连接口 | 平均可见叶子数 | VIS 秒 | RAD 秒 | 两步合计秒 |
|---|---:|---:|---:|---:|---:|
| [普通](../../build_qa/vis-rad-1226/pairnorm.log) | 5053 | 218 | 9.72 | 5.17 | 14.89 |
| [快速](../../build_qa/vis-rad-1226/pairfast.log) | 5053 | 1772 | 0.22 | 11.19 | 11.42 |
| [完整](../../build_qa/vis-rad-1226/pairfull.log) | 5053 | 217 | 8.73 | 5.02 | 13.74 |

在这份相同的输入上，快速 VIS 把平均可见叶子数从 218 增至 1,772，随后 RAD 从 5.17 秒升至 11.19 秒。两步合计仅节省 3.47 秒。完整 VIS 在此例比普通 VIS 快约 1 秒。各模式只测一遍，不能据此保证快慢顺序。

## 测试条件与复现

- 基准场景为 8 × 8 个 384 × 384 × 192 单位的房间，每间有 4 根柱、2 个箱体、1 根带灯板的梁和 1 盏点光源。普通表面、灯板各用一种合成纹理，初始灯板不发光。组合图使用 64 种普通纹理和 1 种灯板纹理，均为 256 × 256，每间有 3 盏不同颜色的点光源、1 盏向下的聚光灯、发光灯板、台阶、平台与支柱。大图扩至 12 × 12。贴图缩放 0.5 仅用于单项测试。
- [计时脚本](../../build_qa/vis-rad-1226/bench.py)和[固定输入复查脚本](../../build_qa/vis-rad-1226/paired.py)由 Python 3.13 运行，使用 `perf_counter` 计时，逐项串行执行。所有工具位于 `build_release/Release/compiler-toolsets/sdhlt/tools`，工作目录位于本项目独立的 `build_qa/vis-rad-1226`。不改动编译器。各阶段都用 `-threads 12`，工具设置自动附加 `-low`。CSG 加 `-nowadtextures`，灯板用 `-lights panel.rad`，内容为 `PANEL 180 215 255 1800`。完整、快速 VIS 分别加 `-full` 和 `-fast`。光照参数按组使用 `-chop 32`、`-extra` 或 `-bounce 0/16`。见 [VIS 帮助](../../build_qa/vis-rad-1226/vis-help.txt)、[RAD 帮助](../../build_qa/vis-rad-1226/rad-help.txt)及[原始测量](../../build_qa/vis-rad-1226/results.jsonl)。
- 以下为项目根目录下的执行顺序。离线复现时先把两个脚本复制到新的 `build_qa` 子目录并更改路径，保留原日志。脚本会自动构造 MAP、WAD 和 RAD 输入。

```powershell
python -B build_qa/vis-rad-1226/bench.py base:8:base tex:8:many large:8:many+big emit:8:many+big+emit quad:8:quad spot:8:quad+spot stairs:8:stairs align:8:align dense:8:dense full:8:full extra:8:extra fine:8:fine zero:8:nobounce b16:8:more
python -B build_qa/vis-rad-1226/bench.py mix:8:many+big+quad+spot+emit+stairs quality:8:many+big+quad+spot+emit+stairs+full+extra mixfast:8:many+big+quad+spot+emit+stairs+fast
python -B build_qa/vis-rad-1226/bench.py heavy:12:many+big+quad+spot+emit+stairs+full+extra+fine
python -B build_qa/vis-rad-1226/paired.py
```

### 教程依据

从 `resources/tutorials/catalog.json` 筛选主题，按 `reading.json` 的 URL 和 SHA-256 校验本机原文。下面列出对应哈希前缀。教程用于选择对照条件，计时和各项计数来自本次编译器运行。

- [The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting)（`31a7f36116f0`）和 [Lightmap Guide](https://www.the303.org/tutorials/gold_lightmap.htm)（`00dcbac1a65f`）说明如何通过 RAD 文件定义发光面，以及仅调整光照时复用既有结构的条件。
- [R_speeds and lag reduction](https://www.slackiller.com/tommy14/rspeeds.html)（`03643864ffb5`）说明长走廊与遮挡关系，用于设置门洞位置对照。[Compiling Introduced](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced)（`fe489086c360`）说明分阶段记录 VIS 和 RAD 的依据。

## 验证范围

**实测**　18 次从头编译和 3 次固定输入复查均成功。所有最终 BSP 均为 v30。已检查 15 个数据段边界、可见性和光照数据非空、面与叶子的引用起点。逐组核对了实体灯数、嵌入纹理数、发光配置、反弹次数及日志阶段结束标志。编译日志未发现错误、警告或泄漏报告。AllocBlock 是编译器估算，未在游戏内测量。

**未验证**　未读取或改写用户真实地图，未测试旧机器、旧工具参数、F9 界面、资源打包或游戏内表现。未启动游戏或 HLDS，未跑回归。没有旧图的日志或原始输入，无法判定当年一到两小时耗在哪个阶段，也不按房间数推算所需时间。

## 清理核验

先保留本报告、原始日志、脚本和测量数据，随后按[文件清单](../../build_qa/vis-rad-1226/manifest.json)复核路径、文件哈希和分配大小。已删除本轮合成 MAP、BSP、WAD 副本、RAD 输入、中间文件和重复日志，共 185 个文件及 22 个空目录。复查清单内各路径均已移除。按文件系统报告的分配量合计释放 187,363,896 字节，约 178.7 MiB。
