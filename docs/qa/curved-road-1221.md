# 弯道和常用对象专项验证 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-curved-road-1221) · [对象库](../../build_qa/curved-road-1221/final/slope.png) · [右侧面板](../../build_qa/curved-road-1221/final/quick.png) · [通道](../../build_qa/curved-road-1221/final/tunnel.png) · [两倍缩放](../../build_qa/curved-road-1221/highdpi/quick.png)

## 验证范围

基线 56a1d5b，原有 73 项未暂存改动、39 项未跟踪文件，无暂存差异。开工前检查状态和差异，保留[原始状态与统计](../../build_qa/curved-road-1221/baseline.txt)。仅使用临时对象库、合成 MAP 和项目测试样例。Windows x64、VS 2022、MSVC 19.44、Qt 6 Widgets、C++20、Ninja Release、GoogleTest。只在 build_qa 内构建测试版。

## 实测

- [第一轮放置和撤销](../../build_qa/curved-road-1221/trial.log) 3 项通过。[新增专项](../../build_qa/curved-road-1221/first.log) 3 项通过。[初版截图](../../build_qa/curved-road-1221/first/editor.png) 显示 1100 × 760 窗口下右侧出现横向滚动条。缩减控件最小宽度，把放置按钮移到立体预览下方后，[复测截图](../../build_qa/curved-road-1221/final/editor.png) 可见输入框箭头，横向滚动条已消失。下方控件可上下滚动访问。
- [最终 100%](../../build_qa/curved-road-1221/final.log) 的 8 项测试重复 3 轮全部通过，[200%](../../build_qa/curved-road-1221/highdpi.log) 的 8 项全部通过。覆盖全部 15 个地形预设放置和撤销，勾选和取消、重读常用列表、清空默认项、同名不同分类隔离，隧道偏移、河床改长、通道造型、局部抬高和恢复、保存及放置副本。
- 左右转 90°、半径 256、12 段，分别验证 −18°、0°、18°。从 MAP 读回 96 个顶面三角形和 65 个不同平面位置，顶点为整格且接缝同高。按中心线弦长复算的角度误差均在 0.1° 以内。越界参数被拒绝。快速连续修改后，右转 90°、宽 144、上坡 18° 预览与生成器输出逐字节一致。一次单击顶视网格后，对照所有三角形顶点，除整体平移外各坐标差在 0.001 单位以内。一次撤销恢复原始字节。
- [渲染器专项](../../build_qa/curved-road-1221/vulkan.log) 1 项通过。保存旧 OpenGL 设置后，3D、F5 和切换地图后的 3D 实际均为 Vulkan，显卡为 NVIDIA GeForce RTX 5070。[测试目录检查](../../build_qa/curved-road-1221/modules.log) 未发现名称含 OpenGL 的文件。
- 四份翻译 JSON 均解析成功。构建时 Qt 探测提示缺少 WrapVulkanHeaders，项目使用显式指定的本地 Vulkan 头文件。[配置](../../build_qa/curved-road-1221/config.log)、[重新配置](../../build_qa/curved-road-1221/reconfigure.log)、[完整构建](../../build_qa/curved-road-1221/panel-build.log)和[最终增量构建](../../build_qa/curved-road-1221/preview-build.log)成功。保留既有代码的编译警告。

## 教程依据和项目证据

按 resources/tutorials/catalog.json 检索主题，通过 reading.json 的 URL 和 SHA-256 核对本机原文，阅读有关网格、转角与共用顶点的段落。以下列哈希前缀。[TWHL 曲面建筑 1](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_1)（7b18f56076d7）和[曲面建筑 3](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)（080dee4c8c37）介绍曲线的分段和对齐。[地形](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）和[岩石地形](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）说明三角面升降和共用顶点的处理。项目使用共享断面、整数格和凸体校验，参数范围和上述数值来自本项目生成器与合成测试。

## 估算与未验证

其他尺寸的实际坡度会受整数取整影响，未穷举全部参数组合。常用项持久化以同一临时目录重新创建库实例验证，未人工重启完整应用。未在真实地图、游戏、HLDS 或 BSP 编译流程验证通行和性能，未跑全量回归，未打包或发布。

## 复现命令

从项目根目录在新的独立目录复现，原测试目录保留可运行程序。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$b='build_qa/curved-road-repeat'
New-Item -ItemType Directory "$b/tmp","$b/final","$b/highdpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'
$env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=ShapeLibrary.Curved*:ShapeLibrary.Favorite*:ShapeLibrary.EveryTerrainPreset*:ShapeLibrary.TerrainSectionsDialog*:ShapeLibrary.PanelSaves*:ShapeLibrary.PassageEditor*:ShapeLibrary.LocalRoadDialog*'
$env:QT_SCALE_FACTOR='1'
$env:GAMS_SECTION_SHOTS="$pwd/$b/final"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=3
$env:QT_SCALE_FACTOR='2'
$env:GAMS_SECTION_SHOTS="$pwd/$b/highdpi"
& "$b/gams_ui_tests.exe" $filter
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
```

## 清理核验

保留[本轮可重建文件清单](../../build_qa/curved-road-1221/rebuildable.csv)和[最终工作区状态](../../build_qa/curved-road-1221/final-status.txt)。测试版 SHA-256 为 `C33F896163BE0A976F80164B42CC9F66F32A97D5153557F011B9E32C0155775B`。

逐项核对路径、链接属性、文件长度和修改时间后移除 446 个本轮生成的编译中间文件、专项测试程序与缓存，按删除前文件长度合计 581,541,103 字节（554.60 MiB）。清单残留 0 项，测试版哈希未变。报告所引本地文件均可读。检查 Git 状态和差异，diff --check 通过，无暂存改动。
