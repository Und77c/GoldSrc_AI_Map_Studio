# 特殊纹理透明名单

2026-12-19。基线为 `8d95164` 和当前工作区已有改动，开始时 58 个已修改文件、26 个未跟踪项，无暂存差异。本轮在 `build_qa/tool-alpha` 下用 MSVC 19.44、C++20、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest 1.15.2 构建 Windows x64 测试版。仅使用合成场景和项目测试样例。

## 范围

[透明名单](../../apps/desktop/editor_render.h)只包含 AAATRIGGER、BEVEL、CLIP、HINT、ORIGIN、SKIP。渲染时按面读取并统一转为大写，完整名称相同时才将不透明度减半。工具栏悬停提示共用名单。开关默认值和保存位置不变。隐藏、遮罩孔洞及实体透明度继续单独判断。

[普通绘制](../../apps/desktop/editor_render.cpp)和[Vulkan 缓存](../../apps/desktop/walk_gpu.cpp)使用相同规则。特殊透明面不进入只支持不透明面的追加和替换流程。MAP 编辑视图与 BSP 浏览共用渲染逻辑，F5 不使用此开关。

## 实测

- [原版运行新增断言](../../build_qa/tool-alpha/before.log)时，BEVEL、ORIGIN 仍是实色，NULL、NODRAW、SOLIDHINT、PLAYERCLIP、MONSTERCLIP、TRIGGER 被额外混合。原按钮没有列出名称。3 项定向测试中有 2 项失败。[改后复测](../../build_qa/tool-alpha/after.log)全部通过。
- [像素测试](../../tests/integration/walk_gpu.cpp)将前方固体朝向相机的一面设为红色，后墙为绿色。对 16 个名称分别检查开关、静态缓存关闭与开启、相同状态重复绘制、点选和分组隐藏。Vulkan 与测试参考图在采样位置均得到预期颜色。六种指定纹理开启时为 RGB (128, 127, 0)，关闭时为 (255, 0, 0)。旧分组中其余六个名称与 BEVELBRUSH、CLIPBEVEL、ORIGIN2、FRONT 均保持红色。按所属组隐藏后可看到绿色后墙。BEVEL、ORIGIN 未加入任何隐藏组。
- 另以 2,400 个合成固体构造静态场景，追加 BEVEL，换为 ORIGIN 再移动。每步连续两次绘制的整帧都与重新创建 Vulkan 渲染器所得画面一致。[命令栏测试](../../tests/integration/editor_layout.cpp)检查提示名单与开关。

[扩展回归](../../build_qa/tool-alpha/reg.log)首轮 154 项中通过 153 项，另有 1 项默认禁用，未计入。MAP、F5 和 BSP 相关测试均使用 Vulkan，显卡 NVIDIA GeForce RTX 5070。旧 OpenGL 设置未改变 MAP 和 F5 后端。

失败项 `WalkEntities.F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild` 在 [walk_entities.cpp](../../tests/integration/walk_entities.cpp) 第 3206 行等候 3.5 秒后，角色的 X 坐标仍为 −20.03125。使用上轮保留的 [旧版测试程序](../../build_qa/mixed-speed/gams_ui_tests.exe) 单独运行时[复现同一超时](../../build_qa/tool-alpha/retry-old.log)，[本轮单独重跑通过](../../build_qa/tool-alpha/retry-current.log)。记录为原版也出现过的间歇问题，未改动漫游和门逻辑。可使用 `--gtest_filter=WalkEntities.F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild` 复查。

[构建日志](../../build_qa/tool-alpha/build.log)和[测试版](../../build_qa/tool-alpha/gams.exe)保留在本地。未测真实地图、x86、发布包或帧率。未启动游戏或 HLDS，未打包。

## 清理

按[本轮清单](../../build_qa/tool-alpha/cleanup.csv)删除并复核 452 个编译中间文件、冗余构建日志和缓存，按文件长度合计 538,478,068 字节（513.53 MiB）。保留测试程序、依赖和各次测试记录。

## 复现

从项目根目录启动 MSVC 2022 x64 开发 PowerShell。选择新的独立构建目录。对照旧逻辑时，在包含测试用例的旧版工作区副本里运行同样的定向筛选。

```powershell
$qa="$PWD/build_qa/tool-alpha-repeat"
New-Item -ItemType Directory $qa -ErrorAction Stop
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
$env:QT_FORCE_STDERR_LOGGING="1"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" "-DGAMS_QSB=$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 8
& "$qa/gams_ui_tests.exe" "--gtest_filter=VulkanToolTransparency.OnlySix*:VulkanToolTransparency.AppendedBevel*:EditorLayoutTest.ClassicCommandBarChanges*" "--gtest_output=xml:$qa/after.xml" *> "$qa/after.log"
Get-Content "$qa/after.log" -Tail 8
& "$qa/gams_ui_tests.exe" "--gtest_filter=VulkanToolTransparency.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:VulkanPreview.Appending*:VulkanPreview.TransientBrush*:Hardware/BrushRendererTest.*:PointPicking.*:SoftwareOverlay.*:WalkEntities.*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.VulkanStartsAcross*:EditorLayoutTest.ClassicCommandBarChanges*:EditorLayoutTest.MapToolPictograms*:CommandBarGeometry.*:SurfaceProperties.SelectedFaceBlends*:BspWorkspace.VulkanInvisibleTrigger*:BspWorkspace.VulkanStaticSelection*:BspTransfer.VulkanTextureToggle*:BspTransfer.VulkanPreviewRenders*" "--gtest_output=xml:$qa/reg.xml" *> "$qa/reg.log"
Get-Content "$qa/reg.log" -Tail 8
```
