# 桌面视口回归

## 不规则固体雕刻

新雕刻会在写入草稿前检查小块、短边和小面，不需要打开下面两个 F9 选项。状态栏会提示保留下来的风险碎块，包括体积低于默认阈值 8 立方单位的块。遇到提示可用 Ctrl+Z 还原整次雕刻，调整刀具位置或分段后再试。打开旧 MAP 或按 F9 不会重新切割。

刀具定义点转成单精度能保持原值时，连续切割或跨多个固体产生小面时会按面积、深度和法向比较切割顺序。首次跨块切割只有能减少总块数时才采用这组排序。若再次切到完整标记的未分组世界固体，还会尝试合并相邻碎块。要求公共分割面完全吻合、外轮廓仍为凸体、共面材质及贴图参数一致。无法证明时保留各块。原有极薄残片清理规则见下文。

如果仍有小块或短边，雕刻会在部分切口上尝试调整产生问题的那一刀。比如两条圆槽交叉时，先切掉一侧，可能让另一侧只剩一个小尖角。交换顺序可以把尖角留在较大的块上。这个步骤只换内部分块，允许块数不变。它沿用原平面，抵消内部接缝后比较外边界，同时检查体积和碎块风险。边界对不上、需要删除薄片或无法验证时，保留原方案和相应提示。

短边也可能来自相邻的两刀。雕刻会对符合条件的切口再试最多 24 种交换顺序。连续雕刻时，如果本次切到的两块之间仍有小尖角，还会检查它们能否安全地换一条内部分界线。可以延长已有切面，或在整数坐标的直通切口中让分界面绕开口的棱转动。若小尖角的三个外侧面都能沿用邻块的原面及贴图，还可直接去掉内部隔面。每次都要重新检查体积、外形和剩余风险。未切到的邻块、手工改过的块、分组块和实体笔刷不参与这一步。

在斜坡上挖球形凹槽时，切口边上也可能留下很小的尖角。如果隔面和切口面共用两个原始定义点，雕刻可以固定这条斜棱，只转动内部隔面，把相邻两块分得更均匀。第一次雕刻时只在同一个原固体内尝试。连续雕刻时，圆锥和岩石刀具也可以尝试这一步。常规处理每个方向最多尝试 10 个角度，要求新分块闭合、总体积和外边界一致，不增加短边，且两块都不再触发小块提示。没有通过检查的方案会被舍弃。此步骤不依赖 F9 的接缝修复或碰撞外壳选项。

连续用岩石刀具雕刻时，第二刀可能让第一刀留下的分界面变得多余。此时会检查本次切到、带完整雕刻标记的未分组世界固体。若相邻两块能拼成一个凸块，就尝试去掉公共隔面，沿用两侧的原始外面和贴图。若不能合并，部分短边还可以通过转动内部隔面或延长已有侧面来消除。每一步都要验证体积和外边界。算法不会为了通过这一步而抹平岩石棱角或填上凹槽。复杂切口仍可能触发编译器警告。

即使边很长，顶点离另一个面的延长平面太近，编译时仍可能报“边缺少相对面”。岩石连续雕刻会检查这个距离。必要时交换相邻两刀，或重新安排内部隔面。切出至多 4 块时，也会尝试交换不相邻的两刀。同一原块内的隔面可以再试 3 个角度。对于交叉切口或薄片，如果间距改善且小块提示不增加，局部允许多出最多两条短边。所有重新分块的候选仍须通过外边界和体积核验。编译器日志清零后，源图小笔刷和成品面几何提示仍会单独显示。

部分岩石切口会留下两个相邻的窄面。若另一个切面几乎碰到顶点，编译器逐面裁剪时可能丢边。此时可按笔刷在各面法线方向上的跨度，从宽到窄排列完整的 MAP 面记录，坐标、材质和贴图参数一起保留。对同一块内的薄斜面，还可以尝试移动内部分界，要求两边都不再有短边、小面或小笔刷风险。这两项处理随雕刻执行，无需勾选“修复雕刻接缝”或“兼容碰撞外壳”。

`BrushCarve.RockBevelsPreserveSolidAndAvoidFragileSplits` 检查五面笔刷的裁剪顺序、薄斜面的最小面积、剩余体积、雕刻标记和撤销。

`BrushCarve.RockCutsKeepVerticesClearOfUnrelatedPlanes` 检查连续切割后的顶点间距和撤销。`BrushCarve.CompiledCloseRockPlanesHaveNoWarnings` 使用本地 SDHLT 检查默认设置下的 CSG 和 BSP 日志。

`BrushCarve.FractionalRockCutsRejoinShortSeamsWithoutFillingTheRecess` 连续使用四把含小数坐标的岩石刀具，检查分块数、含短边的块数、雕刻标记、凹槽内外覆盖以及撤销和重做。

`BrushCarve.ObliqueRidgeKeepsTheSphericalRecessOnTheRamp` 检查两种球形切口的最小块体积、切口覆盖和撤销。`BrushCarve.RidgeCheckRejectsGapsAndOverlapsAtTheSamePivot` 检查共用同一条棱时，缝隙和重叠能否被识别。

回归测试 `BrushCarve.BoundaryCheckDistinguishesEqualVolumeFromEqualShape` 检查体积相同却缺了一半的错误结果能否被拒绝。`BrushCarve.CrossingFractionalGroovesKeepThePlanesAndAvoidSmallCaps` 和 `BrushCarve.RepartitionThinWallAcrossPreviousCutWithoutFillingEitherOpening` 检查切口覆盖和撤销。`BrushCarve.RemovingTetrahedralCapKeepsTheFractionalRockOutline` 检查小块和雕刻标记，`BrushCarve.SphereAcrossFourTilesAvoidsShortSeams` 检查跨块短边。等形分块仍可能产生编译警告，详见[开发日志](../../docs/architecture/development.md)的双编译器复测。

回归测试 `BrushCarve.CrossingRoundGroovesAvoidSmallFragmentsWithoutFillingTheCut` 检查体积、切口内外覆盖和撤销，`BrushCarve.SecondCutRejoinsAlignedFragmentsButKeepsEditedSeams` 检查合并、标记、风险数和手工改动保护。源图预检通过也可能在编译时出现接缝、碰撞或空间内容冲突。请检查编译日志和成品。

F9 的「修复雕刻接缝（实验性）」默认关闭，随编译方案和构建历史保存。只更新实体或关闭 BSP 阶段时不可用。用本机 SDHLT 或 HLTools 完整编译，在日志中查看闭合边数或跳过原因。旧 MAP 若仍有有效的雕刻标记，可直接尝试。单独启用时只改本次 BSP 的显示表面，草稿不变。允许水体、天空、碰撞工具和隐藏面共存。带有效标记的固体实体按类和名称匹配模型。请给同类实体设置不同的名称。成功后对照原图检查贴图、光照和切口。详见 [编译模块](../../services/compiler/README.md)。

「兼容碰撞外壳（CSG smallest）」独立控制 CSG 的 `-cliptype smallest`，默认关闭。开关只在 SDHLT 或 HLTools 的正常 CSG 阶段生效。原有 `-cliptype`、`-hullfile` 或 `-noclip` 参数由专家模式控制。启用兼容模式会改变全图碰撞，编译后请复查狭窄区域。命令与编译方案、历史记录共用一份参数。

同时开启这两项并完整编译时，若 BSP 报告空间内容冲突、存在默认阈值下的雕刻小笔刷，或校正共享顶点后仍有面偏差，GAMS 会在临时目录中尝试提高精度，再把尺寸还原。源地图体积不变，复编通过的小笔刷在构建报告中保留为信息。需要有效的雕刻标记和标准碰撞外壳。成功后可在构建目录查看 `BSP.precision.log` 和原始 `BSP.stdout.log`。如果没有安全的结果，原冲突仍会报告。仅校正小笔刷或面偏差时，复编保留首轮的站立、大型和蹲伏碰撞外壳。若首轮报告 BSP 空间冲突，仍采用复编生成的碰撞，请复查墙角、斜坡、水面和通道。

用 `CompileOptions.CompatibleCarveHullPreservesExpertArgumentsAndProfile`、`CompileOptions.CarveSeamRepairIsOptInAndRequiresBsp`、`BrushCarve.CompiledSeams*` 检查开关、保存和实际编译。

「雕刻」和 Ctrl+Shift+C 共用 `BrushReshape::carve`。邻面法线相差不超过 0.01 的浅折角，先尝试移动一个端点使两面共面，必要时同时移动共享边两端。法向调整不超过 1/8 单位，双端修正沿斜向的移动小于 1/4 单位。修正仅作用于刀具副本，复核原边界、原顶点到新边的距离和闭合性。复杂交界优先用实际接触墙体的刀具面切割，按接触面积和相对深度比较候选方案。仅对新切面上退化的 Valve 220 贴图轴重新投影。

两面定义点落在实际面外时，补用裁剪后的共同边和两侧最远点构造平面。跨多个固体时还允许原顶点投影到新面的内部，仍要求新顶点留在原凸体内，原顶点到新边界的距离不超过 1/4 单位。在六面固体单面挖槽时，短边小于 1 单位会触发反序比较。两种顺序都存在薄片风险时，还可按目标中心到切面的距离和三个轴的正反方向比较，最多多试 7 种顺序。所有候选都要通过闭合检查。已有雕刻校验标记的碎块跳过这一轮额外排序。

世界固体或实体固体切成多块时，输出附带 `// GAMS-CARVED` 和 SHA-256 校验值。再次雕刻时，只有校验通过且刀具超过 6 个面才允许清理。手工原墙、已修改的墙块、实体固体和轴对齐薄片不自动清理。候选残片必须小于 32 立方单位，且厚度小于 0.04 单位，或厚度小于 0.25 单位并在忽略面积不足 0.1 平方单位的面后无法闭合。这个近似处理会改变极小范围的切口。状态栏提示清理数量与风险数量，Ctrl+Z 可整体还原。保留碎块中厚度小于 0.31 单位且最小面面积小于 0.4 平方单位的会触发预警。阈值是经验值。已有 MAP 在打开和 F9 编译时不会自动重新雕刻。

运行 `gams_ui_tests --gtest_filter=BrushCarve.*`。常规测试覆盖 Classic、Valve 220、斜切、纹理、撤销及重新解析。设置 `GAMS_VIS_TEST_SDHLT` 为已安装的 SDHLT x64 工具目录、`GAMS_EDITOR_QA_ROOT` 为项目下的 QA 目录后，另测合成房间的实际 CSG、BSP 结果，核对交叠岩石不越界、墙角三角面、原缺口和 16 段球体挖斜坡后相邻地板的覆盖点与投影面积。另按旧版掉面的具体坐标，核对拼接地板、四次岩石、混合切割、球体和横纵两种岩石凹槽。局部覆盖通过仍需另查其他位置。

「地图 → 出生点与传送检测」在后台读取当前草稿，包括未保存的实体和隐藏的固体。问题行置顶，双击定位实体，也可选择「定位阻挡固体」查看首个相交固体。若文档或版本已变，放弃旧定位。F5 漫游期间禁用此入口。

合成回归 `EditorLayoutTest.PlayerClearanceChecksUnsavedSpawnsAndLocatesTeleportObstacles` 覆盖筛选、两种定位、草稿版本和源文件不变。

## 对象测距

「地图 → 测量距离」和视图右键菜单共用 `measureDistance`，快捷键为 `Ctrl+Shift+D`。点击边角时在约 5 个屏幕像素内先吸附角点，再投影到边线。透视图按深度换算线段参数。可指定同一固体的两个端点。各视图显示同一条三维测量线，XYZ 取线段两端坐标差的绝对值。

点击内部或使用已有选区时，轴对齐盒按区间求最近点，凸固体斜面使用 GJK。只锁定一端时测到另一对象的最近外沿。点实体优先用 FGD 的 size，缺省时用已加载模型变换后的轴对齐包围盒，再回退到编辑器点标记方块。二维虚线显示所用边界。测试见 `ObjectDistance.*` 和 `MapEditor.MeasureDistancePicksTwoObjectsWithoutMovingOrEditingThem`。

## 天空盒浏览

预览用等大正方形组成十字展开图，横排是 L、B、R、F，U 和 D 在 R 的上下。顶面预览逆时针转 90°，底面顺时针转 90°，与视口的采样方向对应。原文件和 3D 视口不变。悬停查看文件名，缺失或损坏时文件名常显。「重置」清空筛选并恢复打开浏览器时的选择。

「地图属性 → skyname → 天空盒浏览…」按当前资源搜索路径列出天空名。可输入部分名称筛选，选中后在后台检查六面并显示文件名、方向和目录。快速切换时忽略旧结果。修复缺图后点「刷新列表」。浏览器在确认前再次检查六面，只向属性表填入名称，地图属性确认后才写入草稿。取消和撤销见 `EditorLayoutTest.SkyBrowserChecksFacesBeforeStagingWorldName`。

## 精灵与模型文件预览

`loadVisualPreview` 根据 IDSP 或 IDST 文件头调用相应读取器，选择框和精灵浏览器共用。选择框在后台读取，切换文件后只展示最新选择。后缀不符时标注真实类型，SPR 帧后多出数据时显示字节数。模型预览期间停用精灵动画和调色板控件，重新打开精灵后恢复。读取失败及索引哈希过期不会替换独立浏览器上一次成功的预览。

参见[操作说明](../../docs/manual/materials.md#精灵文件的预览提示)和[切换回归](../../tests/integration/asset_browser.cpp)。

## 声音浏览器

在[实体属性](../../docs/manual/objects.md#在实体属性中试听和选用声音)中，`ambient_generic.message` 和 FGD 的 `sound` 字段支持「声音浏览器」按钮及行末下拉菜单。多声音字段按所选行填入。选择器独立于工具窗口，能在资源目录间切换并预载现有 WAV。另存循环副本后自动选中新文件。点「使用此声音」只更新属性表，保留已有的流式标记 `*`，外层确认沿用原有撤销记录。测试见 `EditorLayoutTest.SoundBrowserStagesOnlyTheChosenSoundProperty`。

从「工具 → 资源与预览 → 声音浏览器」或资源管理器的 WAV 条目打开。可筛选同目录文件、查看波形、定位和试听。点击「从头循环」或「取当前位置」选择起点，另存新文件时写入首个 Cue。参见[操作说明](../../docs/manual/materials.md#让环境音循环播放)。

Windows 使用系统 XAudio2 播放内存中的 PCM，音量只作用于当前声音。声源负责循环，界面计时器只更新位置。切换文件、停止或隐藏窗口会释放声源。无输出设备时仍可读写 Cue。测试见 [SoundBrowser](../../tests/integration/sound_browser.cpp)。

## 界面翻译与 F1 手册

在 F2 的「常规 → 外观」切换语言。界面从 `resources/i18n` 读取词典，F1 使用 `docs/manual` 对应语言的八章手册。添加界面文字时同步更新 en、ru、ja、ko，保留参数占位符、换行、制表符和文件筛选格式。F9 参数说明由参数表动态传给 `uiText`，参数名和实际命令行保持原样。

编号组在菜单、提示和管理窗口中使用本地化名称。MAP 中仍按原有的「组 1」至「组 4」识别，管理表通过 `Qt::UserRole` 保留原名。其他自定义名称沿用用户输入。

在项目根目录运行 `build_qa/editor/Release/gams_ui_tests.exe --gtest_filter=EditorLayoutTest.Language*:EditorLayers.NumberedGroupLabels*` 可检查词典重复项、源码和参数表漏翻、英俄编译参数面板、语言切换、手册链接及编号组回读。源码检查针对直接字符串和已知动态入口，增加新的动态文案来源时要补充对应测试。

## F5 漫游面板

按 F5 进入预览，按 Tab 暂停并打开面板。面板打开时释放鼠标，关闭后从当前时刻继续模拟。Esc 关闭面板，回到漫游后再按 Esc 退出。主视口与漫游共用 Vulkan。

| 按键 | 操作 |
| --- | --- |
| Tab | 选择地图里的出生点或填写玩家中心坐标、水平角、俯仰角，设置或恢复默认出生点。面板也能存点、读点和设置飞行速度 |
| R | 回到本次预览的出生点 |
| 1–5、K、L | 选择存点位，保存或读取位置、视角及移动模式。保存会覆盖本位的旧记录 |
| V | 切换行走和自由观看。飞行可穿墙，默认 WASD 移动、空格上升、Ctrl 下降、Shift 减速 |

已绑定的移动按键优先。飞行时暂停门、触发器和灯光模拟，禁用使用键。切回行走及读取行走存点时按当前场景检查碰撞。读点清除速度和跳跃统计，保持门和机关的当前进度。自定义出生点和存点随当前文档保存在内存，跨 F5 保留，不修改 MAP、撤销记录或用户设置。

回归使用 `gams_ui_tests.exe --gtest_filter=EditorLayoutTest.Walk*:EditorWalkControls.*:WalkEntities.*`。设置 `GAMS_LAYOUT_SCREENSHOTS` 为已有的输出目录时，面板测试会保存 `walk-menu.png`。

## 大场景与纹理浏览

主视口与 F5 均使用 Vulkan。F5 在 CPU 上按空间范围筛掉不可能遮光的笔刷，点光源查到遮挡即可停止。日光和反射仍取最近的面，同距离时按原文档顺序判断。硬件光追分批提交更多采样，同尺寸的光照贴图直接更新像素。

单个实体含至少 512 个笔刷时可分段并行建网格，合并后保留原编号和遗漏计数。正交视图用四条边绘制轴对齐盒子的外框。模型目录的规范路径仅在当前刷新或预载中复用，下一轮重新检查文件和目录。

纹理库按配置顺序合并读取结果。每组至多 4 包、合计至多 64 MiB，超出分组大小的单包独立读取。图库按名称忽略大小写排序和筛选，复用同一字体下的名称宽度。绘制暂停 35 ms 后尝试预读后续 32 项涉及的 WAD，单次最多 64 MiB。预读只在摘要匹配且目录仍有效时写入原有的 256 MiB 快照缓存。快速连续滚动仍可能同步读包。

合成场景、只读纹理测试及限制见[浏览性能记录](../../docs/qa/browse-performance-2026-12-12.md)。

## 大批量纹理

游戏配置页批量添加 WAD 时只选中最后一个新增包，全部重复时保留当前选择。Vulkan 在新一帧开始时检查上一帧的颜色纹理和光照贴图。缓存超过 128 MiB 时，先释放上一帧没有绘制的贴图，仍然超限时继续释放至预算以内。几何缓存保存了贴图编号，淘汰后会重建。改变过滤方式时仍清空缓存。

此预算只约束跨帧保留的贴图数据。单帧需要更多纹理时仍可上传，持续超限会产生部分重复上传。`WalkGpu::textureStats()` 可核对实际上传次数。[合成回归和只读 WAD 压测](../../docs/qa/wad-performance-2026-12-12.md)

## 编号组显示

[Ctrl+1 操作动图](../../docs/media/overview/ctrl-1.gif) 使用 `EditorLayers.NumberedGroupsRecallMixedRegionsAppendAndRestoreVisibility` 的双房间合成样例。将 `GAMS_LAYOUT_SCREENSHOTS` 指向已创建的空目录后运行该用例，可获取顶视图和透视图的各步截图。`selected`、`stored`、`focus1` 和 `exit1` 分别对应框选完成、加入组 1、只显示组 1 和恢复原视图。

## 运行环境与测试

Windows 下 CTest 为 `desktop_start` 和 `desktop_workflow` 使用 Qt 的 `windows` 平台插件。请在支持 Vulkan 的桌面会话中运行。主构建保持 `GAMS_VIEWPORT_LAB=OFF`。

Vulkan 后端由纹理表持有对象，待上传列表只保存稳定地址。首帧前释放时，用队尾元素补位并更新下标，再销毁纹理。已提交的纹理不会再次入队。`BrushBackend::textureStats()` 返回后端存活纹理数、待提交数和累计入批次数，不能据此推算驱动显存。

- `VulkanLifetime.*` 检查释放、交替换色、复绘和上传次数。
- `WalkEntities.FullStepAcrossThinWallsMatchesNearestIndividualContact` 比较双向高速运动和逐个盒体的解析接触位置。
- `EditorLayoutTest.FixedCameraViewportBenchmark` 从 `GAMS_SYNTHETIC_VIEW_BENCHMARK` 读取合成 MAP 路径。可用 `GAMS_VIEW_BENCHMARK_IMAGE` 指定截图。计时包含 720 次重绘和 100 次同步鼠标点选，点选不含其后的重绘。

## Vulkan 按需读回

GPU 每帧照常做深度测试。`editor_render.cpp` 在提交绘制后判断 CPU 是否还要叠加玻璃、连线、可见标记等内容。没有这些工作时，传给 `WalkGpu::resolve` 的深度列表为空，Vulkan 跳过深度读回。需要点选但没有 GPU 模型绘制时，先将实体编号图清零，后续由 CPU 标记写入可见编号。

只取颜色时，背景在绘制前清好，返回的 `QImage` 接管 BGRA8 数据，最后一个共享副本释放时回收。调用方应使用返回的图像，不能跨帧缓存像素地址。`WalkGpu::lastReadbackBytes()` 记录本帧 QRhi 返回的数据总字节数，不代表显存占用。

`VulkanReadback.*` 检查读回切换、遮挡、编号清零、缩放和旧帧寿命。计时用例默认关闭，复测方法见[本轮 Vulkan 实测](../../docs/qa/vulkan-readback-2026-12-12.md)。

## 界面翻译与手册

在 F2 切换语言后，用 F1 对照[使用手册](../../docs/manual/getting-started.md)。草稿复核表用「已删除」描述结果，按钮用「删除」执行操作。底图菜单的侧视 XZ、前视 YZ 应与视口标题一致。贴图面板中的两种 NULL 操作分别作用于点击面和同一固体的其他面。

修改文字时同步检查 `resources/i18n` 里的占位符、快捷键和文件筛选器。运行 `EditorLayoutTest.Language*` 和 `EditorLayers.*` 检查词典、手册及底图菜单。

### 三语排版回归

用 `gams_ui_tests --gtest_filter=LocalizedLayout.*` 打开合成房间，逐页测量中英俄界面的按钮、表头、控件交叠和设置页滚动范围。也检查 F1 手册的章节切换、F9 两种模式以及在 F2 从中文切换到俄文的结果。默认使用隔离的测试设置。

在 Windows 上分别设置 `QT_SCALE_FACTOR` 为 `1`、`1.25` 和 `1.5`。如需复查截图，将 `GAMS_LAYOUT_AUDIT` 指向已创建的空目录并设置 `GAMS_LAYOUT_CAPTURE=1`。窗口或选项卡状态的记录可重复，不能把记录行数当作独立窗口数量。极窄屏幕上的工具页允许滚动，优先保留完整按钮文字。
