# 三维实体名称遮挡专项验证 · 2026-12-25

基线为 Beta 26 的 `cdc7f4c`。Windows x64，MSVC 2022、Qt 6、Ninja Release。独立目录为 `build_qa/captions-1225`。仅使用合成数据和仓库测试样例。

## 实测

相机在原点朝正 X 方向，传送点在 (160, 0, 0)，名称为 `room2_toslide_fail`。在 X 为 64 至 80 之间加 HINT 固体。未加载真实 WAD，紫黑格代表测试占位纹理。截图测试关闭直接呈现以便读取 Vulkan 画面。

| 场景 | 修复前 | 修复后 |
| --- | --- | --- |
| 选中点，无墙 | [文字穿过 Z 轴](../../build_qa/captions-1225/before/axes.png) | [黄色名称移到手柄下方](../../build_qa/captions-1225/final/axes.png) |
| 选中点，隔着不透明 HINT | [名称消失](../../build_qa/captions-1225/before/hint.png) | [名称保留](../../build_qa/captions-1225/final/hint.png) |
| 透明 HINT | 遮挡检测仍判为实心 | [选中](../../build_qa/captions-1225/final/transparent.png)和[取消选中](../../build_qa/captions-1225/final/unselected.png)均可读 |

在 100% 缩放、无墙时，仅切换「实体名」，比较中心左右各 8、上方 5 至 67 个逻辑像素范围内的像素差异。修复前有 133 个像素变化，修复后为 0。测试同时要求能看到蓝色轴和名称产生的画面变化。取消选择后关闭透明，开关名字得到的画面相同。150% 下也核对了[手柄](../../build_qa/captions-1225/final150/axes.png)和[未选中名称](../../build_qa/captions-1225/final150/unselected.png)。

最初把新增用例放入 editor_layout.cpp 遇到 MSVC C1128，拆成独立测试文件后构建通过。修复前两项新用例失败，原有近处名称测试通过，见[基线日志](../../build_qa/captions-1225/before.log)。

最终 [100% 日志](../../build_qa/captions-1225/final.log) 为 10/10，[150% 日志](../../build_qa/captions-1225/final150.log) 为 4/4。覆盖重叠名称分行、远处选择、视野后方、透明工具面与其后的实心墙、HINTWALL 精确区分、静态与动画透明度、普通名称距离与开关、移动轴与缩放手柄、翻译。旧 OpenGL 设置下 MAP 和 F5 仍报告 Vulkan，设备为 NVIDIA GeForce RTX 5070。[测试版启动](../../build_qa/captions-1225/smoke.log)退出码为 0。

## 复现

在项目根目录运行。保留了 [构建脚本](../../build_qa/captions-1225/build.cmd)、[专项源文件列表](../../build_qa/captions-1225/focus.cmake)和[测试脚本](../../build_qa/captions-1225/test.ps1)。修复前运行的是当时的两项新增测试和原有近处名称测试。

```powershell
$d='build_qa/captions-1225'
& "$d/build.cmd" gams_ui_tests gams
$names='EntityCaptions.*:EditorLayoutTest.NearbyEntityNamesRespectDistanceWallsAndToolbar'
$all='EntityCaptions.*:EditorLayoutTest.NearbyEntityNamesRespectDistanceWallsAndToolbar:MoveAxes.OnlyOnSelectionRespects3DOptionAndYieldsToRotation:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.LanguageCatalogsCoverDesktopStringsAndCompilerHelp:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks:MapEditor.ScaleHandleOptionDefaultsOffAndIsIndependentOfMoveAxes:MapEditor.UniformScaleHandlePreviewsBothAssetsAndWritesOneScaleOnRelease'
powershell -NoProfile -ExecutionPolicy Bypass -File "$d/test.ps1" final $all 1
powershell -NoProfile -ExecutionPolicy Bypass -File "$d/test.ps1" final150 $names 1.5
Start-Process -FilePath "$d/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 范围与留存

按清单清理编译中间文件、临时缓存和重复截图。编译器释放占用后复查，442 个文件均已移除，按文件长度合计 508,425,612 字节（484.87 MiB）。

没有打开录像中的实际地图，没有测直接呈现模式的逐像素结果、极窄视口、性能、x86 或全量回归。没有性能估算。视野外、被手动隐藏或没有排字空间的名称仍可能不显示，最多显示 64 个。保留测试版、截图、日志、XML 与[清理清单](../../build_qa/captions-1225/cleanup.csv)，没有替换 Beta 26 主程序或发布。
