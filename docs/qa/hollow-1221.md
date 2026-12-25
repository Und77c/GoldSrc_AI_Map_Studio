# 整片山体掏空专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-hollow-1221) · [操作说明](../../apps/desktop/README.md#把整座山掏空) · [测试源码](../../tests/integration/brush_reshape.cpp) · [普通缩放](../../build_qa/hollow-1221/dialog.png) · [200% 缩放](../../build_qa/hollow-1221/dialog2.png)

## 实测问题

基线为 main 56a1d5b 加[已有改动](../../build_qa/hollow-1221/baseline.txt)，83 个已修改文件、65 个未跟踪文件、无暂存。只用内存合成 MAP。原来的 MapEditor::hollowBrush 仅接收 selectedSolid()，多选会禁用按钮。[修复前的界面测试](../../build_qa/hollow-1221/before.log)显示单击没有整片选项，整组选中时按钮不可用。

[初查用例](../../build_qa/hollow-1221/survey.txt)及[记录](../../build_qa/hollow-1221/survey.log)使用旧单块入口。内置山体尺寸 384 × 256 × 160，8 段、种子 17、整数点，共 64 块。墙厚 16 时逐块向内掏空有 37 块失败。该日志早期中文错误文本有编码损坏，按形状、段数、种子、方向（0 向内）和计数读取。相同检查中单块巨石样例向内和向外均成功。

## 修正与结果

- 由完整相接的竖直面识别同实体、同组、同种标记的地形。单击一块或完整选中后，预览明确显示块数。单击可切回单块。整片只向内掏空。预览使用与提交相同的 MAP 片段，拒绝过厚或已过期的操作。
- [最初的直边实现](../../build_qa/hollow-1221/terrain.log)不能处理凹形手绘山脊。改为按有限边线计算顶点到外缘的距离，再沿地形三角形插值，[弯曲样例通过](../../build_qa/hollow-1221/bends.log)。[快捷键测试](../../build_qa/hollow-1221/offset.log)因事件队列提前执行了定时回调而中断。只停止本轮测试进程，改为聚焦后再注册回调，[复测通过](../../build_qa/hollow-1221/shortcut.log)。
- [先切地板和斜顶](../../build_qa/hollow-1221/geometry.log)时山体样例产生 5 块体积不足 8 立方单位的墙块。[先切外圈](../../build_qa/hollow-1221/sides.log)后同样例小块警告为 0。最终对上述山体和同尺寸岩壁各测整数点与非整数点，均生成 175 块。重新解析，逐块检查封闭体积和 checkBrushInput，全部无报告项。每种点位模式分别测山体 164、岩壁 158 个分块侧面中心，均未被墙占用。共用面的两侧分别计数。另检查外侧、斜顶、地板和内腔采样点，附近另一座山和底部方块的原始字节，过厚拒绝、取消、重做和一次撤销。
- 偏远坐标测试用 (-4096, 2048, 128) 到 (-3072, 2560, 512)，12 段、种子 0 / 17 / 37，整数及非整数点共 6 例，各识别 96 块。[最终构建](../../build_qa/hollow-1221/final-build.log)后 [100% 一轮](../../build_qa/hollow-1221/final.log)和 [200% 两轮](../../build_qa/hollow-1221/repeat.log)均通过 7 项，共 21 次。另做[旧 OpenGL 偏好专项](../../build_qa/hollow-1221/vulkan.log)，RTX 5070 上 3D、F5、返回 3D 均使用 Vulkan，构建目录[未发现 OpenGL 文件](../../build_qa/hollow-1221/modules.log)。

## 参考与未验证项

按本机 catalog.json 检索凸固体，按 reading.json 的 URL 和 SHA-256 核对原文。TWHL [凹形固体限制](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave)（71272c907001）介绍平面相交的限制，[地形](https://twhl.info/wiki/page/Tutorial:_Terrain)（72af26662b02）与[岩石地形](https://twhl.info/wiki/page/Vlatitude:_Alternative_rocks_and_desert_technique)（9f534135c581）介绍三角分块和共用顶点。整片识别、厚度处理与数据来自本轮代码和测试。

斜顶厚度沿竖直方向计算，凹形底面的侧墙位置为插值估算。山脚过薄处保留实心，局部可能不连通或不够站人。未验证任意手工组合、缺失标记、倾斜底面、大于 2048 块或所有参数组合。未操作用户地图、编译 BSP、启动游戏或 HLDS，未验证山体实际行走、整图密封、BSP 浏览和性能收益。未运行全量回归、打包或发布。

## 复测

项目根目录，Windows x64、VS 2022 MSVC 19.44、Qt 6、GoogleTest 1.15.2、Release。首次[配置](../../build_qa/hollow-1221/config.log)与[构建](../../build_qa/hollow-1221/build.log)后按改动增量构建。复测请使用新 QA 目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$b='build_qa/hollow-repeat'
New-Item -ItemType Directory "$b/tmp"
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"
$env:UseSharedCompilation='false'
$env:Path="$pwd/.deps/bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests
$env:GAMS_HOLLOW_SHOT="$pwd/$b/dialog.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.Hollow*'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
$env:QT_SCALE_FACTOR='2'
$env:GAMS_HOLLOW_SHOT="$pwd/$b/dialog2.png"
& "$b/gams_ui_tests.exe" '--gtest_filter=BrushReshape.Hollow*' --gtest_repeat=2
```

## 清理

本轮[重建文件清单](../../build_qa/hollow-1221/rebuildable.csv)按项目下独立 QA 目录、路径、链接属性、大小和修改时间核对。保留测试版、运行依赖、报告、日志、截图和复现用例。

按清单删除编译中间文件、测试程序、缓存和中断时留下的空白合成草稿等 457 个文件。按删除前长度合计释放 592,919,486 字节（565.45 MiB），清单残留 0。清理前后 gams.exe SHA-256 均为 900F983563AC26EA04EAE2ADF1A83D588BC8E19E1474066492EA1785599E38B1。[最终状态](../../build_qa/hollow-1221/final-status.txt)相较基线增加本报告，未暂存，git diff --check 通过。
