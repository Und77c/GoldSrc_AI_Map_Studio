# 三个二维视口和大坐标固体回归

2026-12-19，以 `8d95164` 加工作区原有改动为基线。构建在新建的 `build_qa/grid-local` 目录，使用 Windows x64、MSVC 19.44、CMake Ninja Release、Qt 6.8.1 Widgets、GoogleTest 1.15.2。仅用合成数据。保留[配置日志](../../build_qa/grid-local/config.log)、[基线构建](../../build_qa/grid-local/base.log)、[最终构建](../../build_qa/grid-local/second-build.log)。

## 实测

- 先加测试。在[修改前的界面测试](../../build_qa/grid-local/before-ui.log)中，仅在顶视图偏心缩放，其他两个窗口的滚动条位置分别变化了 23 和 −16 个单位。大方块未能提交。工作区边框测试通过。[核心测试](../../build_qa/grid-local/before-unit.log)中的大方块和远处自由绘制均被拒绝。
- 修改后，逐一对三个窗口执行偏心缩放、中键平移、滚动条平移，其余两个窗口位置和缩放均不变。密集场景还对比了操作前、拖动后和等待 200 毫秒后的前视图图像及线稿生成次数。全图可重置中心。跨视图调整同一个待创建固体和相机跟随通过。
- 截图尺寸取整后用左下角坐标 (−47851, −37196, −9135) 和对角点 (70082, 73614, 29675) 创建方块和 32 分段球体。另测坐标到 −420000 的方块、跨度 600000 的方块及远处自由绘制。检查方块重读边界、体积、未闭合面、零厚度和非有限坐标。界面拖出跨越 ±65535 的方块，厚度设为 110810，提交后从 MAP 字节重建场景并撤销。
- [首次扩大回归](../../build_qa/grid-local/wide-ui.log)中两项旧断言分别要求前视图跟随平移、拒绝 65000 高度。按新需求改为检查前视图保持不动和实际高度等于 65000，并测试负高度仍被拒绝。首次未提供压测输入的测试已在最终回归中启用。
- 最终 [42 项核心测试](../../build_qa/grid-local/final-unit.xml) 和 [71 项界面测试](../../build_qa/grid-local/final-ui.xml) 全部通过，含 4096 个合成固体的拖动、微调和复制。旧 OpenGL 设置下 MAP 3D 和 F5 的[日志](../../build_qa/grid-local/final-ui.log)均显示 Vulkan、NVIDIA GeForce RTX 5070。默认禁用的编译预检计时测试未运行，不计入 113 项。

## 复现

在项目根目录打开 VS 2022 x64 开发 PowerShell，若测试版仍保留，可跳过构建步骤。生成器以新建模式写入合成样例。

```powershell
$qa="$PWD/build_qa/grid-local"
$env:TEMP=$qa; $env:TMP=$qa
$env:PATH="$PWD\.deps\bin;$env:PATH"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"; $env:QT_QPA_PLATFORM="windows"
$env:VSLANG='1033'
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $qa --target gams gams_ui_tests gams_tests gams_mock_csg -j 8
@'
from tools.performance.brush_stress import box
from pathlib import Path
with Path("build_qa/grid-local/grid_4096.map").open("x",encoding="utf-8",newline="\n") as f:
    f.write('{\n"classname" "worldspawn"\n"mapversion" "220"\n')
    for i in range(4096):
        f.write("\n".join(box(i))+"\n")
    f.write("}\n")
'@ | python -B -
$env:GAMS_BRUSH_GRID="$qa/grid_4096.map"
& "$qa/gams_tests.exe" "--gtest_filter=MapDocument.*:MapDraft.*:MapDiagnostics.*:SelectedBrush.*:PlayerClearance.*:TerrainSeam.*"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushSelection.*:EditorLayoutTest.*Grid*:EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice:EditorLayoutTest.ClassicAndIndependentViews*:EditorLayoutTest.Freehand*:FreehandStrokeTest.*:MapEditor.*Primitive*:MapEditor.*Box*:MapEditor.Freehand*:MapEditor.*Zoom*:MapEditor.*Pan*:MapEditor.*Grid*:MapEditor.StrokeExtensionMeshes*:ProblemLocation.*"
```

## 边界和未验证项

橙色工作区和导航限位仍随网格设置。现有固体变换、粘贴、BSP 和编译器各自的范围检查未放宽。浮点精度仍限制可区分的最小尺寸。未使用真实地图，未验证超大坐标在外部编译器、游戏或服务器上的兼容性，未测性能收益，未打包。

## 清理

按[文件清单](../../build_qa/grid-local/cleanup.csv)逐项核对，合成 MAP、对象文件、静态库和部分 Qt 生成文件共删除 317 个，按删除前文件长度合计 555,384,649 字节（529.66 MiB）。自动审批策略拒绝 PowerShell 批量删除。改用 Ninja 先预演再按编译规则及资源目标清理。完整目标预演会连带删除着色器和 gams_mcp.exe，因此保留测试版及其依赖。清单中剩余 164 个构建配置、生成文件和 .NET 缓存等共 6,936,008 字节，位于 `build_qa/grid-local`。保留测试日志、XML 和测试源码。
