# 纹理视图转动与大选区替换专项实测

2026-12-22，Windows x64，Ryzen 5 5600X，RTX 5070，Qt 6.8.1，MSVC 2022，Ninja Release，GAMS_QA_TRACE。工作区基于 `3c8c9b9` 和已有改动。保留[前版（已清理）](refine-1224.md#archive-gpu-paint-next-1222)，[本轮测试版（已清理）](refine-1224.md#archive-gpu-guide-1222)的 SHA-256 为 `E062F3FC61E5F0B82C13EB633002CAE719A5F318EF89006AE60CEB14744D9FEC`。

## 操作与结果

[35 项专项](../../build_qa/gpu-guide-1222/focused.log)、[19 组压力场景](../../build_qa/gpu-guide-1222/totals.csv)通过。1,110 次视口绘制事件包含 1,103 帧 Vulkan（827 帧直显）、7 次缓存或跳过，软件绘制、失败、记录错误和丢记录均为 0。超过 33.33 毫秒的绘制有 64 次，界面心跳延迟 36 次，两项可能重叠。60 次点选命中，42 轮材质操作的 126 次内容检查通过，核对草稿字节、场景纹理、匹配数量、撤销和重做，临时源文件保持不变。

对照使用[上轮数据](../../build_qa/gpu-paint-next-1222/steps.csv)，按场景名、操作和设置匹配。使用相同的 Valve 220 合成盒子、项目 workshop.wad、相机序列、1916 × 1040 窗口和 658 × 372 三维视口。开启静态固体和大地图缓存，取消限帧，设置隔离。操作时间从发起事件到处理完本次 Qt 更新，包含相关二维视口刷新。帧间隔按相邻绘制起点计算。P95 取向上取整的第 95 百分位。小样本 P95 接近最大值。见[逐项对照](../../build_qa/gpu-guide-1222/compare.csv)、[操作数据](../../build_qa/gpu-guide-1222/steps.csv)和[逐帧数据](../../build_qa/gpu-guide-1222/frames.csv)。

### 直显转动

同一 78,534 面场景，以下各 10 次，单位为毫秒。直显下表中转动操作的回读从每帧 1,958,208 字节降到 0，世界顶点上传仍为 0。每帧仍会上传标记候选，记录在模型上传这一栏，中位数 352,872 字节。

| 操作 | 前后中位数 | 前后 P95 | 连续帧间隔中位数 | 帧间隔 P95 |
|---|---|---|---|---|
| 纹理选面转动 | 17.54 → 3.84 | 18.63 → 5.64 | 17.69 → 3.91 | 19.15 → 5.90 |
| 纹理预览转动 | 17.64 → 3.42 | 22.85 → 6.32 | 17.85 → 3.79 | 22.76 → 6.27 |
| 平面选面转动 | 17.51 → 3.08 | 18.74 → 5.01 | 17.58 → 3.08 | 19.28 → 5.52 |
| 平面预览转动 | 18.10 → 4.19 | 22.59 → 6.76 | 18.12 → 4.42 | 22.56 → 6.73 |

同组纹理点选从 5.50 到 5.61 毫秒，P95 从 6.16 到 6.48 毫秒，未见加速。静止纹理预览 3 次的中位数从 7.40 到 7.49 毫秒。

新增连续测量按选面、预览各跑一轮。78,534 面直显各 120 帧，操作中位数 3.04、3.00 毫秒，P95 为 3.82、3.52 毫秒。60 万面直显各 24 帧，中位数 23.23、23.27 毫秒，P95 为 26.95、24.14 毫秒。这 288 帧均逐帧核对零回读和零世界顶点上传。78,534 面普通合成各 48 帧，操作中位数 3.65、3.48 毫秒，每帧回读 979,104 字节的颜色图。新增场景没有对应的前版数据。

### 60 万面替换

线框、全部选中、普通合成。每行是一个对齐的操作，单位为毫秒。调用替换对话框确认按钮后开始计时。

| 场景 | 上一版 | 本版 |
|---|---:|---:|
| 单轮正向替换 | 534.73 | 360.35 |
| 同轮撤销 | 651.88 | 372.56 |
| 同轮重做 | 695.29 | 344.89 |
| 另起一组正向替换 | 539.22 | 368.17 |
| 同组反向替换 | 705.27 | 381.59 |

另起一次正向替换为 383.13 毫秒，四次线框替换范围 360.35 至 383.13 毫秒。新增 60 万面纹理直显正反替换为 383.16 和 380.24 毫秒。78,534 面纹理替换 5 次的中位数从 112.05 降至 66.80 毫秒。混合材质只命中部分面的替换 3 次从 156.03 到 149.38 毫秒。

[单轮正向替换记录](../../build_qa/gpu-guide-1222/hugeReplace/result.log)中，匹配准备从 53.15 到 53.72 毫秒，写入回调从 121.57 到 71.83 毫秒，之后的同步刷新等从 192.73 到 154.81 毫秒。余下界面事件从 167.28 到 79.99 毫秒。仍有约 280 毫秒的同步工作。三个二维视图首次重绘分别由 52.07、49.26、11.45 毫秒降至 8.20、8.05、7.87 毫秒。[单独截图比较](../../build_qa/gpu-guide-1222/gridCheck/result.log)两轮替换前后俯视图像素一致，均记录到缓存复用。原始截图只在内存中比较。

## 实现边界

在“3D视图”下启用“大地图缓存”“原生分辨率”“Vulkan 直接呈现（测试）”，关闭节能和超采样。保留用户原有设置。完整有序大选区、静态几何且无特殊图层时，CPU 生成标记候选，GPU 对照每帧的真实深度处理遮挡和透明孔洞。密集小面只发送覆盖范围内的十字像素。标记候选总预算 64 MiB，按工作线程分片。极端重叠超过单片预算时仍回读深度以保留正确标记。局部选面、点实体、隐藏组、实时改 UV 及特殊光照等仍可能需要额外合成。世界网格上传和辅助缓冲上传分别统计。

改名、MAP 字节与撤销历史仍由 CPU 处理。对大批量改名按累计长度差分段修正偏移，同时计算摘要。合并前的独立重解析测试覆盖 66,018 个面、长度变动和固体间字段。另有不同纹理尺寸、透明孔洞、近远转动、撤销、选区、旧 OpenGL 设置等专项检查。未在真实地图、其他设备、x86 或不同 DPI 下验证，未目测直显窗口每帧，也未专门触发候选预算上限。未启动游戏，未跑全量回归、打包或发布。

## 复现与保留

在 VS 2022 x64 开发者 PowerShell 从项目根目录运行[复现脚本](../../build_qa/gpu-guide-1222/reproduce.ps1)可在独立目录重建压力程序。脚本已检查语法。本轮使用[独立目标](../../build_qa/gpu-guide-1222/pressure.cmake)、[测试源码](../../build_qa/gpu-guide-1222/pressure.cpp)、[参数表](../../build_qa/gpu-guide-1222/cases.txt)、[运行脚本](../../build_qa/gpu-guide-1222/run.ps1)及[统计脚本](../../build_qa/gpu-guide-1222/analysis.py)。各同名目录保留日志和 F3 JSONL。pilotMove、pilotMotion、pilotBulk、pilot2、bulk2 为迭代测量，不纳入正式计数。以下是使用的构建与专项命令以及两条场景示例。

```powershell
$b='build_qa/gpu-guide-1222'
cmake --build $b -j 8 --target gams_replace_pressure gams gams_ui_tests
& "$b/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanFaceSelection.Wire*:VulkanPreview.WireLinks*:VulkanPreview.StaticWireOcclusion*:VulkanPreview.AnimatedWire*:VulkanPreview.LargeIndexedWire*:SurfaceProperties.*:BrushSelection.MarqueeToTextureApplicationSelectsAndEditsEveryFace:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording:VulkanPreview.WireAndTexturedWorldSurviveSwitchesButNotEditsOrDiscard:VulkanPreview.LocalWireEditPatchesOnlyChangedVerticesAndRefitsCulling:BrushSelection.BulkMaterialPreviewSupportsUndoRedoAndMappingBeforeApply:VulkanLifetime.DiscardDocumentReleasesPendingAndRenderedTextures:VulkanLifetime.DiscardManyMaterialsKeepsOnlyFallbackAndAllowsNextScene:VulkanFaceSelection.Dense*:VulkanFaceSelection.Mask*:VulkanFaceSelection.Selected*:EditorLayoutTest.VulkanWorldWalkPreservesHudAndReturnsToFourViews:BrushSelection.GridMarqueeToggleMenuGroupDragRotateAndUngroup:BrushSelection.StationaryMarqueeReusesDirectionGuidesUntilSelectionChanges"
& "$b/run.ps1" hugeMotion 100000 6 24 1 "guide direct apply"
& "$b/run.ps1" hugeReplace 100000 4 10 1 "replace"
python -B "$b/analysis.py"
& "$b/gams.exe" --smoke-test
```

移除开发环境依赖路径后[独立启动检查](../../build_qa/gpu-guide-1222/smoke.log)通过，未发现 OpenGL 模块。保留应用依赖、日志、测试源码、测量表和[清理清单](../../build_qa/gpu-guide-1222/cleanup.csv)。

报告落盘后，核对清单并清理本轮生成的构建中间文件、专项程序和缓存 485 个，按文件长度合计 660,171,029 字节（629.59 MiB）。清单残留 0 个，清理前后启动退出码均为 0，测试版文件哈希一致。
