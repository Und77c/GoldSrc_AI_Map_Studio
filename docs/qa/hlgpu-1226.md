# HLTools 1.27.0 开放中庭 CPU 与 Vulkan 光照对照

**这张图用 CPU 更快。** 在 Ryzen 5 5600X、RTX 5070 上，开启 `-gpu` 后，RAD 平均用时从 4 分 00.95 秒增至 19 分 57.08 秒，增加 15 分 56.13 秒，用时为 CPU 的 4.97 倍。用共同的前三阶段时间计算，整轮耗时增加 42.2%。

## 实测和汇总

2026-12-26，Windows x64，约 32 GiB 内存，12 个 CPU 线程。使用项目内 `build_release/Release/compiler-toolsets/hltools/hltools.exe`，版本 1.27.0，提交 20f45f8，SHA-256 为 `77ec7bc849c691c37bd181f6e2619b4adc509ed793cff1039b4fa666b1935cc9`。[显卡与驱动](../../build_qa/hlgpu-1226/device.csv)为 NVIDIA GeForce RTX 5070、576.88。

| 测量项 | CPU | GPU 开启 |
|---|---:|---:|
| 第一轮 RAD，先 GPU 后 CPU | [240.54 秒](../../build_qa/hlgpu-1226/scaledcpu.json) | [1,183.42 秒](../../build_qa/hlgpu-1226/scaledgpu.json) |
| 第二轮 RAD，先 CPU 后 GPU | [241.36 秒](../../build_qa/hlgpu-1226/repeatcpu.json) | [1,210.73 秒](../../build_qa/hlgpu-1226/repeatgpu.json) |
| RAD 两次均值 | 4 分 00.95 秒 | 19 分 57.08 秒 |
| 加上相同的 CSG、BSP 和完整 VIS | 37 分 45.99 秒 | 53 分 42.12 秒 |

**整图时间按实测分段相加。** [CSG](../../build_qa/hlgpu-1226/scaled-csg.json) 4.9552 秒、[BSP](../../build_qa/hlgpu-1226/scaled-bsp.json) 6.2952 秒、[完整 VIS](../../build_qa/hlgpu-1226/scaled-vis.json) 2,013.7928 秒，共 2,025.0432 秒，只运行一次。四次 RAD 分别从这份无光照的 [BSP 快照](../../build_qa/hlgpu-1226/scaled-snapshot.json)和配套文件的全新副本开始，依次串行运行。核对了 8 个输入文件的哈希。计时从进程启动前到退出，包含进程启动和文件读写，排除生成数据、复制文件、检查、F9 窗口与打包。未单独计时统一命令 `hltools compile`。

### 慢在哪里

首次运行时，[CPU 日志](../../build_qa/hlgpu-1226/scaledcpu/logs/level.rad.log)记录构建直接光照用了 151.74 秒。[GPU 日志](../../build_qa/hlgpu-1226/scaledgpu/logs/level.rad.log)记录在 RTX 5070 上采集光照用了 1,146.97 秒，处理了 9,353,839 个样本。CPU 同时准备反弹数据，日志显示 GPU 采集结束后额外等待 0 秒。两种模式都建立了约 16.09 亿条传递记录。第二轮 [CPU 日志](../../build_qa/hlgpu-1226/repeatcpu/logs/level.rad.log)和 [GPU 日志](../../build_qa/hlgpu-1226/repeatgpu/logs/level.rad.log)分别记录 152.59 秒和 1,176.27 秒。这些子步骤的边界不同，不能直接与其他并行步骤相加。判断总耗时用上表的进程时间。

每 5 秒通过 NVIDIA NVML 记录一次进程是否出现在显卡进程列表、整卡利用率和显存用量。两次 GPU 测试均由编译器日志确认使用 RTX 5070，[第一轮](../../build_qa/hlgpu-1226/scaledgpu-nvml.csv)和[第二轮](../../build_qa/hlgpu-1226/repeatgpu-nvml.csv)的整卡利用率中位数均为 100%。[第一轮 CPU](../../build_qa/hlgpu-1226/scaledcpu-nvml.csv)和[第二轮 CPU](../../build_qa/hlgpu-1226/repeatcpu-nvml.csv)采样中均未发现编译进程使用显卡。整卡利用率不代表每个计算单元的效率。

### 输出验证

每种模式两次生成的 BSP 均各自完全一致。四次输出均为有效 BSP v30 数据段布局，已检查边界、面和叶子的光照与可见性引用起点。CPU 与 GPU 之间只有光照数据段不同，几何和可见集相同。2,429,913 个光照字节中有 37 个不同（约 0.00152%），每个只相差 1 级。 [第一轮逐字节比较](../../build_qa/hlgpu-1226/comparison.json) · [第二轮逐字节比较](../../build_qa/hlgpu-1226/repeat.json)

## 原图为什么不能直接计时

[上轮 SDHLT 压测图](open-vis-1226.md)的 MAP 哈希已复核一致。原图缩放 1.25，使用 HLTools 通过 CSG、BSP 和完整 VIS 后，RAD 报光照贴图需要 78 页，超过 64 页上限。[CPU](../../build_qa/hlgpu-1226/cpu.log)和 [GPU](../../build_qa/hlgpu-1226/gpu.log)均退出，退出码 1，两次失败均不计入速度比较。保留[压缩复现样例](../../build_qa/hlgpu-1226/atlas-overflow.zip)和原始生成脚本。

本次只在合成 MAP 副本中把 23,268 个笔刷面的纹理缩放从 1.25 调至 1.6，再从头编译。未改变几何和灯光实体。[容量复查](../../build_qa/hlgpu-1226/scaled-info.log)为 54/64 页。测试图保留 3,878 个笔刷、721 个光源实体和 66 种纹理，最终生成 27,850 个面和 145,543 个光照分块。缩放影响光照采样密度，不能直接用上轮 SDHLT 的 1 小时 39 分 55 秒作 GPU 对照。

教程依据来自 `resources/tutorials/catalog.json` 和 `reading.json`。按 URL 和 SHA-256 校验了 [R_Speeds](https://twhl.info/wiki/page/Tutorial:_R_Speeds)（`fa7b94b85bec`）关于纹理缩放和切分的段落，以及 [Lightmap Guide](https://www.the303.org/tutorials/gold_lightmap.htm)（`00dcbac1a65f`）关于烘焙和发光纹理的段落。实测容量与 GPU 行为分别以本机 HLTools 的 BSP 检查和 RAD 日志为准。

## 本机复现

基线为 `cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f`，原有未暂存修改 88 项、未跟踪 32 项，暂存区为空。[初始状态](../../build_qa/hlgpu-1226/baseline.txt) · [原始改动统计](../../build_qa/hlgpu-1226/diff-before.txt)

[生成与前三阶段](../../build_qa/hlgpu-1226/prepare.py)读取[原图生成器](../../build_qa/open-vis-1226/run.py)。本机保留[原图对照](../../build_qa/hlgpu-1226/paired.py)、[修改测试副本](../../build_qa/hlgpu-1226/scaled.py)、[完整 VIS](../../build_qa/hlgpu-1226/visibility.py)、[第一轮](../../build_qa/hlgpu-1226/benchmark.py)、[比较](../../build_qa/hlgpu-1226/compare.py)和[反向复测](../../build_qa/hlgpu-1226/reverse.py)脚本。复测时将本轮脚本复制到新的 `build_qa` 下一级子目录，从该目录执行，避免覆盖已有日志。

```powershell
python -B prepare.py
python -B paired.py pair
python -B scaled.py 1.6
python -B visibility.py
python -B benchmark.py pair
python -B compare.py
python -B reverse.py pair
```

原图的第二条命令复现预期的两次超限失败。对调整后的同一输入，两组命令仅差 [RAD 帮助](../../build_qa/hlgpu-1226/rad-help.txt) 中的 `-gpu`，使用九点采样、16 次反弹和 32 位光照传递。按[本机 VIS 帮助](../../build_qa/hlgpu-1226/vis-help.txt)使用默认完整模式。

```text
hltools csg -threads 12 level.map
hltools bsp -threads 12 level
hltools bsp info level.bsp
hltools vis -threads 12 level
hltools rad -threads 12 -extra -bounce 16 -chop 32 -texchop 16 -compress 0 -softsky 1 -lights panel.rad level
hltools rad -threads 12 -extra -bounce 16 -chop 32 -texchop 16 -compress 0 -softsky 1 -lights panel.rad -gpu level
```

**未验证**　两次对照均为同一张合成开放中庭。没有测试其他地图、驱动、显卡、游戏内画面或其他版本。数据可定位到光照采集步骤，无法据此确定驱动或算法层面的具体原因。未修改主程序、默认设置或编译器，未运行回归、游戏或 HLDS。

## 清理核验

报告、编译器日志、输入哈希、显卡采样、结果对照、复现脚本和原图超限的压缩样例均已保留。对照[清单](../../build_qa/hlgpu-1226/manifest.json)核验文件哈希和路径后，删除本轮生成的 58 个 MAP、BSP、WAD 副本、灯板文件和编译中间文件。按文件系统分配量共释放 191,865,056 字节，约 183.0 MiB。
