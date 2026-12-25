# 关联图、实体报告和三维标记专项验证 · 2026-12-22

## 看图核对

合成地图中，开关连接到中继器，再连接到两盏同名的灯。「关联总览」只排这四个实体。另有孤立实体、缺失目标、动态目标和 worldspawn，均不参与取景或框选。没有连线时会提示如何找回全部实体。直接从选中实体进入聚焦视图仍可检查未连接的对象。

![四个相连的实体](entity-visibility-linked-only.png)

[没有连线时的提示](entity-visibility-linked-empty.png) · [150% 关联图](../../build_qa/entity-visibility/final150/linked-only.png)

报告顶部左侧显示结果数和总数，右侧是当前结果分类。沿用原表的总数口径，包含 worldspawn，归入「其他」。示例里实际有两个点实体。BSP 右侧搜索 info_target 时，计数从 7/7 变为 3/7，清空搜索恢复 7/7。

![实体报告](entity-visibility-entity-report.png)

打开「实体名」时，靠近显示 targetname。向后移动 400 单位，超过 512 单位的名称消失，方块仍在。前方加不透明墙后，开关名称所得画面相同。

![靠近看名字](entity-visibility-near.png)
![远处只看方块](entity-visibility-far.png)

左侧为地图明确指定的 SPR，中间为按 FGD 继承的尺寸、偏移和颜色绘制的方块，右侧为无有效定义时的默认方块。

![地图指定的精灵和两种方块](entity-visibility-markers.png)

对照 bspguy 的[点实体渲染](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/editor/viewport/PointEntRenderer.cpp)和[报告计数](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/editor/gui/widgets/EntityReport.cpp)，采用 FGD 方块和缺省边界 ±8、RGB(220,0,220)，在报告上方给出匹配数量。沿用本项目的明暗、选择样式和传送目的地方向箭头。没有导入第三方源码。

## 实测

工作区基于 3c8c9b9，保留已有修改和未跟踪文件。Windows x64、MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2，Vulkan 设备为 NVIDIA GeForce RTX 5070。仅使用项目固定样例、内存构造的数据和临时合成文件。

- [100% 日志](../../build_qa/entity-visibility/final100/tests.log)和 [XML](../../build_qa/entity-visibility/final100/tests.xml) 共 31 项通过，13.016 秒。
- [150% 日志](../../build_qa/entity-visibility/final150/tests.log)和 [XML](../../build_qa/entity-visibility/final150/tests.xml) 相同 31 项通过，13.852 秒。目测[实体报告](../../build_qa/entity-visibility/final150/entity-report.png)和[近处名称](../../build_qa/entity-visibility/final150/near.png)。
- 关联图覆盖从世界实体进入、搜索、同名多接收方、空图、框选、隐藏项快捷键、聚焦分页、手动位置恢复及仓库删除确认。报告覆盖类名、属性、隐藏条件和草稿编辑。视口覆盖近远与墙体、FGD 颜色继承和非法颜色、非居中边界、Vulkan 像素与拾取、真实用途 SPR 的动画和遮挡、BSP 资源及标签、素材清单。
- 单独运行两项旧渲染器设置检查，2 项通过，4.661 秒。[日志](../../build_qa/entity-visibility/renderer/tests.log)和 [XML](../../build_qa/entity-visibility/renderer/tests.xml) 记录 MAP、F5 继续用 Vulkan。BSP 通过原生 Vulkan 帧检查。测试版根目录未发现 OpenGL 模块。
- 英、俄、日、韩 JSON 各核对 8 个新键，均唯一、非空，编号占位符一致。Qt 部署提示缺少 .deps/translations/catalogs.json，程序自有翻译来自内嵌 JSON。未逐语言检查布局。
- [测试版（已清理）](refine-1224.md#archive-entity-visibility) SHA256 为 `8AA9B70962D001B90FFCB9EBCC5BC0B195E02911387DFEDCED241473A997D2EB`。

### 过程记录

[配置](../../build_qa/entity-visibility/config.log)、[构建](../../build_qa/entity-visibility/build.log)、[重新配置](../../build_qa/entity-visibility/reconfigure.log)、[重新编译](../../build_qa/entity-visibility/rebuild.log)后，用[增量构建](../../build_qa/entity-visibility/check.log)做[首次检查](../../build_qa/entity-visibility/initial/tests.log)，26/28 通过。旧裁剪位置落在扩大后的方块内，改为检查前表面两侧各 1 单位。只有外部和缺失目标的组合在过滤时没有可复制卡片，补测隐藏状态不能复制、取消过滤后能复制和撤销。[重建](../../build_qa/entity-visibility/verify.log)后两次均通过 28 项，见 [100%](../../build_qa/entity-visibility/scale100/tests.log)、[150%](../../build_qa/entity-visibility/scale150/tests.log)。补充世界实体入口、BSP 筛选计数和显式 SPR 场景后，以[最终构建](../../build_qa/entity-visibility/final.log)和上面的 31 项结果为准。

## 复现

在 VS 2022 x64 开发者 PowerShell 中从项目根目录运行。使用新的 QA 目录。

```powershell
$b='build_qa/entity-visibility-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'

cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 10 --target gams gams_ui_tests -- -k 0
$filter='EditorLayoutTest.ReportFilters*:EditorLayoutTest.NearbyEntity*:EditorLayoutTest.EntityMarkers*:EditorLayoutTest.EnvSprite*:EditorLayoutTest.PurplePoint*:EditorLayoutTest.BundledFgdVisuals*:BspWorkspace.VulkanGameCompiler*:BspWorkspace.Vulkan*Labels*:Desktop.FgdAssetReport*:EntityGraphHighlight.*:EntityGraphLayout.Overview*:EntityGraphSelect.Overview*:EntityLibraryGraph.*:EntityGraphSaveLibrary.*:EditorLayoutTest.EntityGraphSearchPaging*:EditorLayoutTest.EntityGraphFollowsTimed*'
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$b/scale$scale/tests.xml"
}
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice'
```

## 范围与留存

没有性能估算。未用用户截图对应的真实地图，未启动游戏、HLDS，未跑全量回归或打包。MAP 名称按实体中心或固体中心和实体几何遮挡判断，未验证带透明孔洞纹理的逐像素遮挡、极密集场景性能或与 bspguy 逐像素一致。MAP 透视图同屏最多显示 64 个名称，空间不够时优先选中和较近的实体，F5 不显示这些编辑标签。

保留本轮测试版、运行依赖、测试程序、日志、XML 和上述截图。[清理清单](../../build_qa/entity-visibility/cleanup.csv)仅包含本轮 QA 目录内的编译中间文件、临时缓存、重复发布中间副本和未引用的抓图。

清理后复核该目录从 740,203,309 字节降至 114,253,704 字节，共移除 586 个文件、625,949,605 字节（约 597 MiB）。清单内无残留，报告的 27 个本地链接均可读取。
