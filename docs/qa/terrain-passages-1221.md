# 对象库通道和河床专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-terrain-passages-1221) · [放置和拼接方法](../manual/objects.md#拼接通道和河床) · [GoogleTest 源码](../../tests/integration/shape_library.cpp)

## 实测

从「新建对象 → 对象库 → 地形」选择以下条目。放置时使用原始朝向和尺寸。窗口底部会提示长度或同款接长间距。

| 预设和窗口截图 | 固体数 | 对接方式 | 200% 缩放 |
| --- | ---: | --- | --- |
| [拱形隧道](../../build_qa/terrain-passages-1221/final/7.png) | 33 | 同款沿 Y 轴间隔 320 | [截图](../../build_qa/terrain-passages-1221/highdpi/7.png) |
| [洞穴通道](../../build_qa/terrain-passages-1221/final/8.png) | 126 | 同款沿 Y 轴间隔 384 | [截图](../../build_qa/terrain-passages-1221/highdpi/8.png) |
| [弯曲河床](../../build_qa/terrain-passages-1221/final/9.png) | 144 | 沿 X 轴长 768 | [截图](../../build_qa/terrain-passages-1221/highdpi/9.png) |
| [直河床](../../build_qa/terrain-passages-1221/final/10.png) | 48 | 沿 X 轴长 256 | [截图](../../build_qa/terrain-passages-1221/highdpi/10.png) |

- 4 个新片段的共 351 个固体逐一解析，校验凸体体积、整数网格、面数、Valve 220 格式和 GRID 贴图。所有 11 个内置条目都能放置、整份撤销。Qt 对话框逐个选中新增形态，确认选中行可见、长度提示、预览与返回片段一致。
- 拱形隧道和洞穴各自放两份首尾连接。沿中线每 8 单位检查站立空间、地面、顶盖和左右阻挡。使用编辑器的行走碰撞函数，每步 0.01 秒，不跳跃，正反两个方向通过同款接缝，脚下高度保持一致。
- 河床两岸高 96，槽底中心高 24。两种河床首尾各 7 个高度点一致。弯段内部一点由 24 压到 16，首尾不变。将弯段和直段的中心分别放在 X=0、512，检查放置后 X=384 处两边顶点，7 个坐标及高度逐个相同。两种河床均显示局部起伏工具，两种通道隐藏该工具。
- [渲染专项](../../build_qa/terrain-passages-1221/vulkan.log)在独立合成房间中写入旧版 opengl 偏好，MAP 3D、F5 和返回 3D 均显示 Vulkan，设备 NVIDIA GeForce RTX 5070。测试目录中[未找到 OpenGL 文件](../../build_qa/terrain-passages-1221/modules.log)。

## 制图依据和边界

在 resources/tutorials/catalog.json 查找曲面、凸固体和地形主题，以 reading.json 的 URL 和 SHA-256 核对本机缓存原文。以下记录哈希前缀。

- [TWHL · Why brushes can't be concave](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave)（71272c907001）讲解面相交与凹形无效的原因。[Curved Architecture Part 3](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)（080dee4c8c37）讲解圆弧和网格对齐。拱圈据此拆为一圈凸块，统一使用整数点。
- [TWHL · Terrain](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）与 [Alternative rocks and desert technique](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）介绍三角切分与共用顶点。洞穴岩壁、顶盖和河床据此使用相邻截面共用端点的三角柱。

以上是设计依据。表中尺寸、固体数与通行结果来自本轮合成样例。没有性能收益估算。没有试用真实地图、启动游戏或 HLDS、编译 BSP、运行回归或打包发布。未验证游戏内碰撞、整图密封、BSP 浏览和第三方贴图。通道敞口需接入场景，河床不含水实体。整片换造型可能改变河床端点。

## 构建与复现

从提交 `56a1d5b` 和[工作区现有差异](../../build_qa/terrain-passages-1221/baseline.txt)开始，70 个已修改文件，34 个未跟踪文件，暂存为空。使用 Windows x64、Qt 6.8.1、MSVC 2022、CMake Ninja Release 和 GoogleTest。

[配置](../../build_qa/terrain-passages-1221/config.log)后，[第一次构建](../../build_qa/terrain-passages-1221/build.log)期间新增了两个核心函数，旧静态库尚无对应实现，链接测试程序时报 LNK2019。[重建核心和界面](../../build_qa/terrain-passages-1221/sections-build.log)后[初测 5 项通过](../../build_qa/terrain-passages-1221/trial.log)。[初版河床截图](../../build_qa/terrain-passages-1221/trial/9.png)中近岸遮挡槽底且选中行未完整显示，调整俯角、列表高度和滚动位置，[重建](../../build_qa/terrain-passages-1221/preview-build.log)后[预览专项通过](../../build_qa/terrain-passages-1221/preview.log)，见[修改后截图](../../build_qa/terrain-passages-1221/preview/9.png)。

补充长度提示和实际放置后的接缝检查。[最终构建](../../build_qa/terrain-passages-1221/final-build.log)后，5 项对象库专项在[普通缩放 3 轮](../../build_qa/terrain-passages-1221/final.log)和[200% 缩放 1 轮](../../build_qa/terrain-passages-1221/highdpi.log)合计 20 次通过。下列命令从项目根目录执行。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$b='build_qa/terrain-passages-repeat'
New-Item -ItemType Directory "$b/tmp","$b/final","$b/highdpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$filter='--gtest_filter=ShapeLibrary.TerrainSections*:ShapeLibrary.EveryTerrainPreset*'
$env:QT_SCALE_FACTOR='1'
$env:GAMS_SECTION_SHOTS="$pwd/$b/final"
& "$b/gams_ui_tests.exe" $filter --gtest_repeat=3
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
$env:QT_SCALE_FACTOR='2'
$env:GAMS_SECTION_SHOTS="$pwd/$b/highdpi"
& "$b/gams_ui_tests.exe" $filter
```

## 清理核验

按[生成清单](../../build_qa/terrain-passages-1221/rebuildable.csv)核对真实路径、文件大小、修改时间和链接属性。先删除 445 个编译中间文件、测试程序和缓存，待编译服务自行退出后再清理 11 个分析器缓存文件。共 456 个文件，按删除前文件长度合计 580,397,871 字节（553.51 MiB），清单残留 0 项。保留各轮日志、截图和测试版依赖。清理前后 gams.exe 的 SHA-256 均为 `451592D242DBD7F6789F4178A7E029573A71FBE1D11D422946D08E143F8AB471`。已核对[最终状态](../../build_qa/terrain-passages-1221/final-status.txt)及 Git 差异。
