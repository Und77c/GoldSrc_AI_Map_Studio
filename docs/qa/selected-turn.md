# 框选固体实体后移动与转向

2026-12-20，Windows x64，MSVC 2022，Qt 6 Widgets，Ninja Release，GoogleTest，RTX 5070。基线为 `8d95164` 加[原工作区](../../build_qa/selected-turn/status.txt)，无暂存差异，79 个已修改文件、48 个未跟踪项，保留[差异统计](../../build_qa/selected-turn/diff.txt)。在独立的 [build_qa/selected-turn](../../build_qa/selected-turn/) 构建[测试版（已清理）](refine-1224.md#archive-selected-turn)。仅测合成数据。

## 实测

顶视框选 8,192 个各含一个固体的实体。窗口 1920 × 1040，3D 视口 671 × 368，阴影纹理模式。相机沿同一条曲线平移，同时改变偏航与俯仰。每组独立进程 3 轮，每轮预热 10 步、记录 90 步。下表为 270 步同步重绘耗时的中位数与最近秩 P95，单位为毫秒。计时从设置相机姿态到指定窗口重绘返回。未测显示器呈现间隔。

| 场景 | 中位数，前 → 后 | P95，前 → 后 |
| --- | ---: | ---: |
| 带方向的门，四视图联动，开启静态缓存 | 52.26 → 7.00 | 53.89 → 7.77 |
| 带方向的门，仅重绘 3D，开启静态缓存 | 14.47 → 4.34 | 15.61 → 5.63 |
| 普通墙，关闭静态缓存 | 8.46 → 6.54 | 10.24 → 8.28 |
| 普通墙混合透明实体和 CLIP，关闭静态缓存 | 9.15 → 7.17 | 10.73 → 8.67 |
| 普通墙，开启静态缓存，Qt 合成 | 1.66 → 1.61 | 1.98 → 1.88 |
| 普通墙，开启静态缓存和直出选项，连续重绘 | 0.70 → 0.39 | 0.93 → 0.50 |

四视图组用[中间版](../../build_qa/selected-turn/prior1-door-1-0.log)对照[最终版](../../build_qa/selected-turn/final1-door-1-0.log)，两者都已并行绘制 3D 箭头。每步还发送一次向前滚轮输入并强制重绘三个 2D 窗格，单独测量复用 2D 箭头的效果。实际交互由定时器合并部分重绘。三轮共 9 张 2D 终点图摘要均一致。直出连续组同样用中间版单独对照，关闭截图与点选，原生像素下每帧由读回 987,712 字节变为 0。其余组用原工作区对照，开启双倍超采样，Vulkan 输出 1342 × 736。静态缓存开启的普通墙变化很小。

### 画面与点选

另对五组 3D 路线每五步调用一次 `pickMapSurface`，再用 `QWidget::grab` 取图计算 SHA-256，均在该步计时外。前后各 270 次取图与中心像素命中编号全部一致，每组每版 54 次点选含 51 次命中。仅测空纹理表下的表面查询，未测鼠标到界面响应的总延迟。见[核对结果与原始日志索引脚本](../../build_qa/selected-turn/compare.py)和[汇总](../../build_qa/selected-turn/compare.log)。

| 点选场景 | 中位数，前 → 后，ms | P95，前 → 后，ms |
| --- | ---: | ---: |
| 门，开启静态缓存 | 5.56 → 5.84 | 6.59 → 6.92 |
| 普通墙，关闭静态缓存 | 5.28 → 5.68 | 6.78 → 6.94 |
| 混合墙，关闭静态缓存 | 5.46 → 5.84 | 6.70 → 7.10 |
| 普通墙，开启静态缓存，Qt 合成 | 5.71 → 5.64 | 6.95 → 6.81 |
| 普通墙，开启静态缓存和直出选项 | 5.53 → 5.63 | 6.45 → 6.80 |

部分点选样本变慢，未证实点选提速。直出组频繁截图时，重绘中位数 0.73 → 0.42 ms，但 P95 从 0.93 升到 6.67 ms。[逐步数据](../../build_qa/selected-turn/new1-wall-1-1.log)显示较慢的帧紧跟在抓图后。抓图会切回 Qt 合成，连续转向时没有这一步。抓图摘要只验证合成画面，未逐帧核验显示器上的直出像素。

## 实现和复现

- `MapViewport` 复用方向列表时核对文档、修订、显示过滤、场景、FGD 与选区。2D 箭头单独成层，保留在相机指示线上方，单窗最多 4,194,304 像素。3D 排除屏外箭头并分层并行绘制，最多八层，图像合计最多 32 MiB。预算是上限，未测进程峰值。
- [原先 128 个实体的直出测试失败](../../build_qa/selected-turn/red.log)，读回 507,360 字节。当前只在方向列表已核对为空且无其他编辑标记时允许多实体直出。加载有方向字段的 FGD 后恢复箭头。[新增测试通过](../../build_qa/selected-turn/focused.log)。
- `rasterizeMap` 在至少四个逻辑线程上可并行准备 2,048 个及以上选区成员、场景至少 2,048 个固体的流式绘制。遇到透明实体、工具面和超预算固体，撤回该固体已排队的面，在原顺序补画。保留动画帧、选中着色与透明顺序。

在项目根目录运行下列命令。[构建脚本](../../build_qa/selected-turn/build.cmd)使用本机依赖路径。合成图由 [scene.py](../../build_qa/selected-turn/scene.py) 调用项目内的方块和 WAD 生成函数生成。[bench.py](../../build_qa/selected-turn/bench.py) 设置测试环境并执行 `BrushSelection.DISABLED_FullMapFrameTiming`。原版日志前缀为 before、old2、old3，最终版为 new1、new2、new3。第二轮倒序运行场景。文件名末两位依次为静态缓存和直出选项。

```powershell
$qa = 'build_qa/selected-turn'
New-Item -ItemType Directory -Force "$qa/tmp"
& "$qa/build.cmd"
python -B "$qa/scene.py"
python -B "$qa/bench.py" repeat
& "$qa/linked.ps1" repeatLinked
& "$qa/regress.ps1"
```

保留[首次构建](../../build_qa/selected-turn/build.log)、[最终构建](../../build_qa/selected-turn/final-build.log)、[联动脚本](../../build_qa/selected-turn/linked.ps1)和[回归命令](../../build_qa/selected-turn/regress.ps1)。未验证真实地图、x86、不同 DPI、长期内存和完整项目测试。未运行游戏或 HLDS，未打包。

[回归日志](../../build_qa/selected-turn/regression.log)和 [GoogleTest XML](../../build_qa/selected-turn/regression.xml)记录 15 组共 124 项通过，9 项默认禁用未计入。覆盖选区切换、视图导航、跨块串并行像素一致性、透明面、点选、静态几何与纹理生命周期。旧 OpenGL 设置下 MAP 3D 和 F5 都报告 Vulkan。

## 清理复核

按[本轮清单](../../build_qa/selected-turn/manifest.csv)逐项核对路径和文件占用，移除[合成输入和编译中间文件](../../build_qa/selected-turn/cleanup.csv)及[临时分析器缓存](../../build_qa/selected-turn/analyzers.csv)。396 个文件均已确认不存在，按删除前文件长度合计 547,929,002 字节（522.55 MiB）。保留[测试程序哈希](../../build_qa/selected-turn/programs.txt)、运行依赖、日志和复现脚本。重新执行 `python -B build_qa/selected-turn/compare.py new1 new2 new3`，结果与保存的汇总一致。
