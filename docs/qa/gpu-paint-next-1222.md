# 大选区纹理与 Vulkan 专项实测

2026-12-22，基于 `3c8c9b9` 和已有工作区修改。Windows x64、Ryzen 5 5600X、RTX 5070、MSVC 2022、Qt 6.8.1、Ninja Release、GAMS_QA_TRACE。保留[上一测试版（已清理）](refine-1224.md#archive-paint-gpu-1222)，单独生成[本轮测试版（已清理）](refine-1224.md#archive-gpu-paint-next-1222)。测试版 SHA-256 为 `1FAFB7D30BB64DE1CF2BEC6A260214BC26BD1B830E8123802A81EBE4458221DC`。

## 数据范围

使用[前轮](gpu-actions-1222.md)相同的[合成场景与操作程序](../../build_qa/gpu-paint-next-1222/pressure.cpp)，独立设置目录。Valve 220 盒子、项目 workshop.wad、1916 × 1040 主窗口、658 × 372 三维视口、大地图缓存、取消限帧。通过 Qt 窗口、鼠标事件、面板和相机接口执行。操作耗时从事件发起到 Qt 处理完本次更新，包括关联视口，不包含显示器延迟。名称一次填入。P95 取排序后第 95 百分位，小样本中接近最大值。GPU 历史计时可能滞后。

实测 [32 项 GoogleTest](../../build_qa/gpu-paint-next-1222/focused.log)和 [23 组压力场景](../../build_qa/gpu-paint-next-1222/totals.csv)全部通过。2,713 次绘制事件中有 2,653 帧为 Vulkan，含 878 帧直显，60 次缓存复用或跳过。软件绘制、绘制失败、错误和丢记录均为 0。超过 33.33 毫秒的绘制 84 次，界面心跳延迟 25 次，两者可能重叠。393 次点选命中预期对象，43 轮材质提交、撤销、重做共 129 次内容核对通过，检查草稿字节、场景、命中及保留面，临时源文件未写回。总数包含新增 5 组，不能直接和上轮 18 组比较。

## 相同场景前后对照

表中时间单位为毫秒。前 18 组按同名场景和操作对齐，见[逐项对照](../../build_qa/gpu-paint-next-1222/compare.csv)、[旧数据](../../build_qa/gpu-actions-1222/steps.csv)、[新数据](../../build_qa/gpu-paint-next-1222/steps.csv)。

| 场景与操作 | 次数 | 原中位数 | 新中位数 | 原 P95 | 新 P95 |
|---|---:|---:|---:|---:|---:|
| 78,534 面纹理预览 | 3 | 115.89 | 7.40 | 117.58 | 8.99 |
| 纹理应用 | 3 | 192.35 | 90.12 | 193.43 | 90.36 |
| 平面预览 | 3 | 50.86 | 7.43 | 53.14 | 12.40 |
| 线框预览 | 3 | 17.53 | 9.38 | 18.89 | 10.97 |
| 纹理视图替换选区 | 5 | 321.39 | 112.05 | 326.88 | 113.98 |
| 线框视图替换选区 | 5 | 151.19 | 115.71 | 152.43 | 116.38 |
| 混合材质整图替换，命中 58,896 面 | 3 | 329.91 | 156.03 | 333.14 | 165.84 |
| 直显线框选面转动 | 24 | 4.95 | 4.67 | 6.35 | 5.97 |
| 直显线框预览转动 | 24 | 5.03 | 4.68 | 5.94 | 5.92 |
| 普通纹理点选 | 24 | 6.01 | 6.24 | 6.52 | 6.94 |

直显线框预览转动的连续帧间隔中位数从 5.09 到 4.72 毫秒，P95 从 6.00 到 5.90 毫秒。普通线框选面转动从 5.07 到 5.09 毫秒，P95 从 6.23 到 6.26 毫秒。普通点选和普通线框转动未见收益。

## GPU 传输与限制

- [逐帧记录](../../build_qa/gpu-paint-next-1222/frames.csv)显示普通纹理和平面预览、应用的世界顶点上传从每帧 14,136,120 字节降至 0，回读从 1,958,208 降至 979,104 字节。混合材质换图仍需重建静态网格，替换时世界上传中位数升到 28,272,240 字节。零世界上传不等于零材质上传。
- 启用“3D视图”里的“大地图缓存”“原生分辨率”“Vulkan 直接呈现（测试）”，关闭节能和 2×2 超采样。保留原有设置默认值。直显线框选面和预览转动 48 帧全部零回读，原为每帧 979,104 字节。新路径仍向显卡上传 979,104 字节的透明标记层。新增直显纹理和平面静止预览与应用共 12 帧均为零回读、零世界上传。
- 纹理和平面视图首次选面、转动或遮挡变化要重新校验深度。直显设置下转动预览各 10 帧，纹理中位数 17.64 毫秒、P95 22.85 毫秒，平面 18.10 和 22.59 毫秒。每帧零世界上传，回读 1,958,208 字节。逐面调 UV、点实体、隐藏组和特殊材质等不保证命中整图缓存。独立测试对照了静止画面的颜色、遮罩、不同贴图尺寸及取消恢复，未人工核对直显窗口每一帧。

## 60 万面

同条件[线框替换](../../build_qa/gpu-paint-next-1222/hugeReplace/result.log)从 761.50 到 534.73 毫秒，各一次。准备从 119.56 到 53.15 毫秒，写入回调从 133.61 到 121.57 毫秒，后续刷新等从 327.57 到 192.73 毫秒。同步部分合计 367.45 毫秒，处理剩余事件另用 167.28 毫秒。[重复运行](../../build_qa/gpu-paint-next-1222/hugeRepeat/result.log)同向替换 539.22 毫秒，反向替换 705.27 毫秒。首组撤销和重做 651.88、695.29 毫秒，旧值 666.68、658.36 毫秒。另一次[线框直接预览及应用](../../build_qa/gpu-paint-next-1222/extreme/result.log)从 105.83、653.98 到 43.11、560.53 毫秒。地图字节写入、撤销和界面刷新仍占用 CPU，极大选区仍可感知等待。

## 复现与交付

使用 VS 2022 x64 开发者 PowerShell。见[配置和重建脚本](../../build_qa/gpu-paint-next-1222/reproduce.ps1)、[独立目标](../../build_qa/gpu-paint-next-1222/pressure.cmake)、[运行脚本](../../build_qa/gpu-paint-next-1222/run.ps1)、[场景参数](../../build_qa/gpu-paint-next-1222/cases.txt)和[统计脚本](../../build_qa/gpu-paint-next-1222/analysis.py)。每个场景目录保留 result.log 和 F3 JSONL。pilotT、pilotW、pilotB 是提交缓存优化前的试跑，未计入正式结果。以下命令为本轮构建及其中一组操作，清理后可用 reproduce.ps1 在新目录重建压力程序。重建脚本已检查语法。

```powershell
$b='build_qa/gpu-paint-next-1222'
cmake --build $b -j 8 --target gams_replace_pressure gams gams_ui_tests
& "$b/gams_ui_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=VulkanFaceSelection.Wire*:VulkanPreview.WireLinks*:VulkanPreview.StaticWireOcclusion*:VulkanPreview.AnimatedWire*:VulkanPreview.LargeIndexedWire*:SurfaceProperties.*:BrushSelection.MarqueeToTextureApplicationSelectsAndEditsEveryFace:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.WireWithTargetLinksKeepsVulkanAndF3Recording:VulkanPreview.WireAndTexturedWorldSurviveSwitchesButNotEditsOrDiscard:VulkanPreview.LocalWireEditPatchesOnlyChangedVerticesAndRefitsCulling:BrushSelection.BulkMaterialPreviewSupportsUndoRedoAndMappingBeforeApply:VulkanLifetime.DiscardDocumentReleasesPendingAndRenderedTextures:VulkanLifetime.DiscardManyMaterialsKeepsOnlyFallbackAndAllowsNextScene:VulkanFaceSelection.Dense*:VulkanFaceSelection.Mask*:VulkanFaceSelection.Selected*:EditorLayoutTest.VulkanWorldWalkPreservesHudAndReturnsToFourViews"
& "$b/run.ps1" hugeReplace 100000 4 10 1 "replace"
python -B "$b/analysis.py"
& "$b/gams.exe" --smoke-test
```

[独立启动检查](../../build_qa/gpu-paint-next-1222/smoke.log)移除开发依赖路径，测试目录未发现 OpenGL 模块。旧渲染选项专项通过。未测真实地图、长时间运行、其他显卡、x86 或 BSP，没有启动游戏、运行全量回归、打包或发布。保留本轮应用、必要依赖、脚本、日志、测量和[清理清单](../../build_qa/gpu-paint-next-1222/cleanup.csv)。

报告和测量落盘后，按清单删除本轮构建中间文件、临时缓存和专项程序共 484 个，按文件实际长度统计 658,138,799 字节（627.65 MiB），清单残留 0 个。清理前后独立启动退出码均为 0。
