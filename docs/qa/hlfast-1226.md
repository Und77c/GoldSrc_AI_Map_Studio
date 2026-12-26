# HLTools 快速预览计时

2026-12-26，Windows x64，Ryzen 5 5600X，12 线程，项目自带 HLTools 1.27.0。基线 `cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f`，原有 88 项未暂存修改、33 项未跟踪文件，暂存区为空。[状态](../../build_qa/hlfast-1226/baseline.txt)和[原有差异统计](../../build_qa/hlfast-1226/diff-before.txt)已保存。

## 实测

使用[上次开放中庭的 1.6 缩放副本](hlgpu-1226.md)，重新生成合成输入。与上轮 CPU 组逐一核实 MAP、两份 WAD、panel.rad 和编译器 SHA-256 一致。计时包括进程启动至退出，不含生成场景、F9 预检、检查或打包。每种方式各一次。

| 运行方式 | 时间 |
|---|---:|
| [统一命令](../../build_qa/hlfast-1226/quick.json) | 15.2889 秒 |
| [分阶段命令](../../build_qa/hlfast-1226/split.json) | 15.2951 秒 |

分阶段 CSG 5.0306 秒、BSP 6.2418 秒、VIS 1.1013 秒、RAD 2.9214 秒。两个流程均成功，输出 BSP v30、27,850 个面、66 种纹理，检查了数据段边界、叶子与面的引用起点。两个 BSP 的 15 个数据段中仅实体段字节不同。两次的可见性和光照段分别相同。未验证游戏画面、帧率、F9 界面或其他地图，未运行回归。

上轮高质量 CPU 分段合计 37 分 46 秒，其中完整 VIS 约 33 分 34 秒。这里同时降低可见性和光照精度，采用快速参数的默认光照分块。按[HLTools 项目说明](https://github.com/speedrun-16/hltools#quick-start)，统一命令的 `-fast` 同时作用于 VIS 和 RAD。[统一日志](../../build_qa/hlfast-1226/quick/logs/level.log)和[分段 VIS](../../build_qa/hlfast-1226/split/logs/level.vis.log)显示平均可见叶子数从上轮 2,924 升至 3,307。[分段 RAD](../../build_qa/hlfast-1226/split/logs/level.rad.log)中额外采样关闭，光源按快速模式统计。项目说明写明快速模式关闭反弹，日志参数表仍列出默认 8 次，未见分轮反弹记录，本轮不将实际反弹数作为实测值。

## 复现

将本轮[统一脚本](../../build_qa/hlfast-1226/fast.py)和[分段脚本](../../build_qa/hlfast-1226/split.py)复制到新的 `build_qa` 一级子目录，保留上轮生成器和计时工具。从新目录依次执行 `python -B fast.py` 和 `python -B split.py`。对应命令如下。

```text
hltools compile -threads 12 -fast -lights panel.rad level.map

hltools csg -threads 12 -nullifytrigger level.map
hltools bsp -threads 12 level
hltools vis -threads 12 -fast level
hltools rad -threads 12 -fast -lights panel.rad level
```

## 清理

保留报告、脚本、日志及测量数据后，按[清单](../../build_qa/hlfast-1226/manifest.json)核对路径和哈希，再移除本轮生成的 14 个测试输入副本和编译文件。按文件系统分配量合计释放 50,610,224 字节，约 48.3 MiB，复查临时文件均已移除。
