# 对象属性中的灯光调色板

2026-12-19，在 Windows x64 用 MSVC 2022、Qt 6.8.1 Widgets、CMake Ninja Release、GoogleTest 1.15.2 验证。起点为 `8d95164` 加工作区原有改动。仅使用合成房间和测试中创建的实体，独立构建目录为 `build_qa/light-palette`。未改动真实地图，未运行游戏或 HLDS，未打包。

## 实测

新增两个用例。在[原版属性窗口](../../build_qa/light-palette/before.log)上，两项都因找不到选色按钮失败，其余四项通过。修改后 [18 项界面回归](../../build_qa/light-palette/after.xml)全部通过。[日志](../../build_qa/light-palette/after.log)也确认旧 OpenGL 设置下 MAP 3D、F5 使用 Vulkan 和 NVIDIA GeForce RTX 5070。

- 在[点光源属性](../../build_qa/light-palette/screens/light-property.png)中，色块读取 `255 240 200 150` 的前三个数。选成 `18 90 220` 后提交得到 `18 90 220 150`，一次撤销恢复原 MAP 字节。取消调色板或取消对象属性均不提交。
- 手动输入后色块同步变化。选回同色保留原空格，改色保留 `1024.50` 的原始写法。单值 `0` 改为蓝色得到 `0 0 255 0`。三个数的 RGB 改色后仍为三个数。
- 环境光的 `_diffuse_light` 读取缺省颜色，未修改时不写入 MAP。覆盖[中文属性](../../build_qa/light-palette/screens/light-chinese-fgd.png)、[英文原始键名](../../build_qa/light-palette/screens/light-fgd-properties.png)、[特效颜色](../../build_qa/light-palette/screens/rendercolor-property.png)和[共用调色板](../../build_qa/light-palette/screens/rendercolor-palette.png)。[截图目录](../../build_qa/light-palette/screens/)还保留原点、声音、标志位和选中灯光的对照截图。
- 未逐个验证所有第三方 FGD、自定义灯光格式或外部编译后的光照效果。未进行性能测量。

## 复现

从项目根目录的 VS 2022 x64 开发 PowerShell 运行。保留[配置](../../build_qa/light-palette/config.log)、[首次构建](../../build_qa/light-palette/build.log)和[增量构建](../../build_qa/light-palette/updated-build.log)日志。已有测试程序可跳过配置和编译两行。

```powershell
$qa="$PWD/build_qa/light-palette"
$env:TEMP=$qa; $env:TMP=$qa
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"; $env:QT_QPA_PLATFORM="windows"
New-Item -ItemType Directory -Force -Path $qa | Out-Null
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams_ui_tests gams -j 6
$env:GAMS_LAYOUT_SCREENSHOTS="$qa/screens"
New-Item -ItemType Directory -Force -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
& "$qa/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.*Propert*:EditorLayoutTest.ChineseLight*:EditorLayoutTest.SparseLight*:EditorLayoutTest.SlidingDoorChoices*:EditorLayoutTest.ChineseFgd*:EditorLayoutTest.SelectedLight*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice"
```

## 清理和复核

根据[生成文件清单](../../build_qa/light-palette/cleanup.csv)，在核对路径、重解析点和占用状态后，用 Ninja 的规则预演及指定资源目标清理 C++ 构建产物，再移除本轮临时安装缓存和重复发布中间文件。共删除 392 个文件，按原文件长度合计 525,746,777 字节（501.39 MiB）。保留测试程序、运行依赖、构建配置、截图和日志。系统拒绝删除正在运行的 .NET 编译服务使用的 11 个缓存文件，暂留在 `build_qa/light-palette/VBCSCompiler`，约 2.14 MiB。

清理后首次在未添加开发库路径的环境运行测试程序未启动。通过 `dumpbin /dependents` 确认测试程序比主程序多依赖 Qt6Test.dll。将本机同版 6.8.1 的测试库复制到测试目录后，无需额外开发库路径，使用 `--gtest_filter=EditorLayoutTest.ObjectProperties*Palette*:EditorLayoutTest.ObjectPropertiesShowsFgdColorSwatch*` [复跑三项均通过](../../build_qa/light-palette/standalone.log)。该复测与前述 18 项重叠。
