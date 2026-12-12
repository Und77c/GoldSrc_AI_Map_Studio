# 桌面视口回归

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
