# arte_drift · 在 2D 网格中拖动 MDL

## 范围与复现条件

- 录屏 `QQ20261220-03333.mp4` 约 7 秒选中 23 号实体，约 15 秒为放置 `cycler_sprite`，约 30 秒全选 4363 个固体和 193 个点实体。时间仅用于定位操作。录屏不能直接给出各次拖动的耗时。
- 以 `8d95164a8c7c8f0520dab058332994400e5768eb` 和本轮起点的现有修改为基线，未暂存 72 项，未跟踪 37 项，无暂存。留存[状态](../../build_qa/mdl-drag/baseline.log)和[编辑器与测试的原有差异](../../build_qa/mdl-drag/baseline.diff)。
- 只读 `F:/Download/arte_drift/src/arte_drift.map` 与其上级目录的模型，指定 src 中的 WAD。23 号是 `models/arte/drift/drift.mdl`，网格姿势 4272 个三角形。[源文件 SHA-256](../../build_qa/mdl-drag/source.sha256) 包含 MAP 与这个 MDL。仅在 QA 的临时目录内构造测试地图。
- 原始数量为 175 个点实体。第二组在原实体之外以 6×3 网格再放 18 个相同模型，得到 193 个点实体。解析的模型三角形总数分别为 71750 和 148646。副本位置为合成布置，不能从录屏确定新增对象的实际位置和种类。
- Windows x64，MSVC 2022，C++20，Qt 6.8.1，Release，RTX 5070，Vulkan 1.2。独立偏好，静态墙面缓存关闭，直接呈现关闭，开启模型网格、十字光标、抗锯齿、拖动选区、模型与纹理动画，模型距离 2000。1920×1040 四视图，顶视 649×368，3D 671×368，渲染尺寸 1342×736，坐标 (-544,192,1348)，角度 (45,-10)，视野 90°。
- 每轮定位并居中 23 号实体，顶视按下，发送 16 次移动，松手后检查只增加一次修订、坐标改变、撤销后原始字节一致。混合全选在缩小视图后框选并断言对象数，等待提交完成。放置测试从相同点实体数据构造内存 MIME，检查增加 1 个模型且路径正确，撤销恢复原文。另用 Qt offscreen 隔离剪贴板验证复制、粘贴快捷操作，未读写系统剪贴板内容来做粘贴。
- 前后各 3 轮，每个移动指标 48 个样本，表中单位均为毫秒。一次移动包含鼠标事件派发和一次 Qt 事件处理。P95 取升序第 46 项。按下、进入粘贴、松开或确认各 3 次，样本较少，列中位数。F3 帧率、实际显示延迟与系统剪贴板耗时均不能由这些数字换算。

## 复测命令

在仓库根目录用 VS 2022 x64 开发者环境运行。测试框架隔离首选项。普通回归不需要真实地图。以下路径对应本机，指定外部地图的路线只适用于上述样例。

```powershell
cmake -S . -B build_qa/mdl-drag -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/mdl-drag --target gams_ui_tests gams -j 6
$qa="$PWD\build_qa\mdl-drag"
$env:TMP=$qa
$env:TEMP=$qa
$env:QT_FORCE_STDERR_LOGGING="1"
$env:QT_QPA_PLATFORM="windows"
$env:QT_PLUGIN_PATH="$PWD\.deps\plugins"
$env:PATH="$PWD\.deps\bin;$env:PATH"
& "$qa/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.ModelDragKeeps*:EditorLayoutTest.GridWirePose*"
$env:GAMS_LOAD_TRACE="1"
$env:GAMS_VIEW_TRACE="1"
$env:GAMS_MDL_GRID_ROUTE="F:/Download/arte_drift/src/arte_drift.map"
$env:GAMS_MDL_COPIES="18"
& "$qa/gams_ui_tests.exe" --gtest_also_run_disabled_tests --gtest_filter=EditorLayoutTest.DISABLED_MdlGridMotion
```

另以 `GAMS_MDL_COPIES=0` 验证原数量。18 个副本时，单独设置 `GAMS_MDL_PLACEMENT=1` 测 Windows 放置预览，单独切到 `QT_QPA_PLATFORM=offscreen` 测 Qt 内部剪贴板。测试进程之间不共享变量。

## 实测

| 场景 | 优化前移动中位数 / P95 | 优化后移动中位数 / P95 | 按下或进入放置 | 松手或放置完成 |
|---|---:|---:|---:|---:|
| 175 点，拖动一个 MDL | 82.53 / 89.05 | 2.30 / 2.88 | 34.24 → 17.05 | 212.60 → 139.00 |
| 193 点，拖动一个 MDL | 180.10 / 197.74 | 2.31 / 2.84 | 106.80 → 18.18 | 264.06 → 186.04 |
| 193 点，粘贴预览 | 97.01 / 103.16 | 2.13 / 3.33 | 99.43 → 78.45 | 270.64 → 190.90 |
| 4363 固体与 175 点全选 | 3.82 / 4.33 | 3.77 / 4.52 | — | 254.46 → 251.49 |
| 4363 固体与 193 点全选 | 3.84 / 4.40 | 3.78 / 4.38 | — | 370.70 → 345.66 |

上述五行均为 Windows Vulkan。按下数据指已选中模型后再次按住，未计首次查找。全选未单独计按下时间。全选的完成时间包括异步提交。单个模型的完成时间为事件派发及一轮事件处理，不包含之后的后台刷新。

### 本机原始日志

- 原数量拖动与全选，前 [1](../../build_qa/mdl-drag/singleOld.log)、[2](../../build_qa/mdl-drag/singleOld2.log)、[3](../../build_qa/mdl-drag/singleOld3.log)，后 [1](../../build_qa/mdl-drag/single.log)、[2](../../build_qa/mdl-drag/single2.log)、[3](../../build_qa/mdl-drag/single3.log)
- 新增 18 个模型后拖动与全选，前 [1](../../build_qa/mdl-drag/before.log)、[2](../../build_qa/mdl-drag/before2.log)、[3](../../build_qa/mdl-drag/before3.log)，后 [1](../../build_qa/mdl-drag/after.log)、[2](../../build_qa/mdl-drag/after2.log)、[3](../../build_qa/mdl-drag/after3.log)
- 新增 18 个模型后放置，前 [1](../../build_qa/mdl-drag/placeOld.log)、[2](../../build_qa/mdl-drag/placeOld2.log)、[3](../../build_qa/mdl-drag/placeOld3.log)，后 [1](../../build_qa/mdl-drag/place.log)、[2](../../build_qa/mdl-drag/place2.log)、[3](../../build_qa/mdl-drag/place3.log)
- Qt offscreen 剪贴板，前 [1](../../build_qa/mdl-drag/pasteOld.log)、[2](../../build_qa/mdl-drag/pasteOld2.log)、[3](../../build_qa/mdl-drag/pasteOld3.log)，后 [1](../../build_qa/mdl-drag/paste.log)、[2](../../build_qa/mdl-drag/paste2.log)、[3](../../build_qa/mdl-drag/paste3.log)

Qt offscreen 的单步移动中位数为 341.43 → 256.39 毫秒，没有 Vulkan，3D 软件绘制开销仍高，仅作剪贴板功能回归。Windows 放置对照用同一测试入口，基线从已有工作区差异恢复两份源文件到 QA 子目录，只为粘贴入口传入内存 MIME，并使用匹配的当前头文件。见[本机对照脚本](../../build_qa/mdl-drag/placement-baseline.py)和[构建记录](../../build_qa/mdl-drag/compareBuild.log)。

## 修复和验证

- 拖动一个点实体时，静止的网格和原模型可以沿用，目标框和十字线仍单独绘制。粘贴位置变更只请求更新网格。已选 MDL 在普通拖动时不重复建立相同选区。重叠切换、组合选择与正常的编辑提交仍走原路径。
- 在绘制大模型与点选模型前，跳过完全位于视区或鼠标容差框同一侧的三角形。跨边的线仍参与原有精确计算。刷新草稿后，只有实体编号、资源实例、矩阵、序列、皮肤、身体组和缩放全部一致才复用网格姿势。投影小图用姿势编号区分，沿用每视口 8 MiB 上限。
- [修复前的合成失败](../../build_qa/mdl-drag/red2.log)显示移动第二次导致完整网格绘制次数增加。修复后[两个针对性测试通过](../../build_qa/mdl-drag/target2.xml)，包括预览图变化、网格未重画、松手提交、撤销、取消放置及模型投影失效。
- 记录排查过程。最初用 offscreen 验证 Vulkan [失败](../../build_qa/mdl-drag/base1.log)，后续改为 Windows。初次[全选脚本](../../build_qa/mdl-drag/winFirst.log)从巨型模型内起框，未进入全选移动，后续缩小视图并核对两类对象数量。早期只看底图生成次数会漏掉直接绘制，因此补了完整网格绘制计数。上述尝试不计入对照。
- 改动 `GridMesh` 布局后[增量构建](../../build_qa/mdl-drag/poseBuild.log)只重编了 3 个源文件，[模型测试](../../build_qa/mdl-drag/target.log)出现 0xc0000005。从[首轮编译日志](../../build_qa/mdl-drag/initial.log)找出[62 个引用方](../../build_qa/mdl-drag/rebuilt.log)，在 QA 目录隔离旧对象文件并[重新编译](../../build_qa/mdl-drag/clientsBuild.log)。未再改源码，失败测试和后续路线均通过。现象与混用旧对象文件一致。未修改系统编译工具或全局设置。其他已有构建树更新该头文件后也应完整重建相关对象。
- 未验证录屏的逐像素一致性、每个视角、首次加载所有外部资源、持续手动缩放或多屏高 DPI。此次是 MAP 视口交互，未运行游戏、HLDS 或 BSP 的 HINT/VIS 视点测试。未编译或写回真实地图，未打包或发布。

## 回归和交付

[Windows 88 项通过](../../build_qa/mdl-drag/regression.xml)，含旧 OpenGL 设置仍走 Vulkan、模型离原点选取、四视图、拖动点实体、网格缩放与混合选择。[隔离剪贴板 3 项通过](../../build_qa/mdl-drag/clip.xml)。未运行完整测试套件。以下两条回归在独立进程中执行，除平台与压测副本路径外不设置上述计时变量。运行后保留[本机测试版（已清理）](refine-1224.md#archive-mdl-drag)。

```powershell
$env:QT_QPA_PLATFORM="windows"
Copy-Item -LiteralPath "build_qa/brush_stress/grid_36608.map" -Destination "$qa/grid_36608.map"
$env:GAMS_BRUSH_GRID="$qa/grid_36608.map"
& "$qa/gams_ui_tests.exe" "--gtest_filter=EditorLayoutTest.*Model*:EditorLayoutTest.*Mdl*:EditorLayoutTest.*Grid*:EditorLayoutTest.Preload*:EditorLayoutTest.Vulkan*:EditorLayoutTest.MainViewportIgnores*:EditorLayoutTest.DenseGrid*:EditorLayoutTest.SoundRange*:EditorLayoutTest.Teleport*:EditorLayoutTest.SelectedLight*:EditorLayoutTest.EntityFacing*:EditorLayoutTest.OverlappingGrid*:EditorLayoutTest.*FourViews*:MapEditor.DraggingPointEntities*:MapEditor.PerspectiveDragsVisible*:MapEditor.SelectedModel*:MapEditor.ShiftDrag*:MapEditor.SphereSegmentsAndSelection*:PointPicking.*:BrushSelection.*:VulkanFaceSelection.*:VulkanMixedOverlap.*:VulkanFiltering.*:VulkanToolTransparency.*:VulkanReadback.*:ViewPerformance.IncrementalEdits*:ViewPerformance.VulkanSelectionCoalesces*"
$env:QT_QPA_PLATFORM="offscreen"
& "$qa/gams_ui_tests.exe" "--gtest_filter=BrushClipboard.MenuAndShortcuts*:BrushStamp.GridCommands*:SelectionMenu.CutAndPaste*"
```

全选的移动时间差异很小，175 点组的 P95 略有增加。193 点时单模型松手仍需约 186 毫秒，全选提交约 346 毫秒，包含草稿更新和视图刷新。未验证从首次点中、系统合成直到屏幕实际呈现的完整延迟。

## 清理核验

按[本轮文件清单](../../build_qa/mdl-drag/cleanup.csv)移除 537 个临时文件，包括测试副本、对照程序和编译中间文件。以已删除文件长度合计 932060258 字节（888.88 MiB）。保留测试版、运行依赖、测试程序、日志和报告。清理后仅用测试版目录和 Windows 系统路径再次运行[两个模型回归](../../build_qa/mdl-drag/local.xml)，均通过。源地图和 MDL 的 SHA-256 与测试前一致，本机静态墙面缓存保持关闭。
