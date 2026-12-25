# 从 BSP 关联图保存实体组合 · 2026-12-23

## 操作

1. 在 BSP 浏览里点一个实体，打开「实体关联图」。可以用当前卡片，也可以 Ctrl+单击或框选多张卡片。
2. 点「保存到实体仓库…」，或按 Ctrl+Shift+S。卡片右键菜单也有保存入口。
3. 选择「保存整条关联链」，核对清单与预览，输入名称和可选的说明。确认后到 MAP 的「实体仓库 → 我的组合」取用。

![BSP 关联图保存入口](bsp-kit.png)

![选择整条链并预览成员](bsp-kit-chain.png)

## 范围和数据

仅保存选区时保留组外目标原名。加入直接关联会查找相邻的上下游。整条链会沿两个方向继续查找，遇到重复目标和循环时按 BSP 行号去重，保留原始键值与每一次延时输出。相同范围只列一次。已经全部选中时直接保存即可。

无需打开 MAP，保存不读写系统剪贴板。按 BSP 原始顺序保存，组合附带可用的卡片布局、焦点和用途说明。成员校验失败时，当前范围无法保存，提示中标出问题实体。切换到其他范围时重新校验。仓库不覆盖已有同名条目。

## 环境与复现

工作区基线 `3c8c9b9`，保留既有修改。Windows x64、MSVC 2022、Qt 6.8.1 Widgets、GoogleTest 1.15.2、C++20、Ninja Release。使用合成 BSP、空白 MAP、隔离设置和临时仓库。测试源码见 [BSP 集成测试](../../tests/integration/bsp_transfer.cpp)。

在 VS 2022 x64 开发环境使用新建的独立 QA 目录。设置 `GAMS_LAYOUT_SCREENSHOTS` 为各组的独立截图目录。第一组在 Windows 原生窗口分别设 `QT_SCALE_FACTOR=1` 和 `1.5`，第二组在 `QT_QPA_PLATFORM=offscreen`、缩放 1 下使用隔离剪贴板。

```powershell
$b = 'build_qa/bsp-kit'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 6 --target gams gams_ui_tests
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.VulkanBspGraph*:BspTransfer.MissingDoorFace*:BspTransfer.SplitTrigger*:BspTransfer.DamagedFiles*:BspTransfer.ClosedDoor*:EntityGraphSave.*:EntityGraphSaveCore.*:EntityGraphSaveLibrary.*:EntityLibraryGraph.SavedController*:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
& "$b/gams_ui_tests.exe" '--gtest_filter=BspWorkspace.BspGraph*:BspTransfer.OpenSearchCopy*:BspWorkspace.CopyFiveFace*:BspWorkspace.CopyZeroFace*'
```

## 构建过程

[配置](../../build_qa/bsp-kit/config.log)后，在构建期间更改了 BSP 窗口的构造参数，导致[首次链接](../../build_qa/bsp-kit/build.log)失败。一次[增量构建](../../build_qa/bsp-kit/integrate.log)混用了不同时间编译的窗口定义。[首轮原生测试](../../build_qa/bsp-kit/initial/tests.log)出现访问异常并中止，[隔离剪贴板测试](../../build_qa/bsp-kit/copy1/tests.log)也出现异常。依据编译包含记录，按最终头文件重新编译涉及该窗口的全部 56 个编译单元，见[重编记录](../../build_qa/bsp-kit/aligned.log)。

重编后[原生窗口](../../build_qa/bsp-kit/review/tests.log) 12 项和[隔离剪贴板](../../build_qa/bsp-kit/copy2/tests.log) 5 项全部通过。补充卡片右键保存成功、剪贴板内容不变的断言并更新各语言手册后[最终构建](../../build_qa/bsp-kit/verified.log)。[测试版（已清理）](refine-1224.md#archive-bsp-kit) SHA256 为 `1B1F3AD068D2E461F516B4AEEF91226BC928250A33147839D246917569B12A12`。

## 最终实测

| 条件 | 结果 | 记录 |
| --- | --- | --- |
| Windows 原生窗口，100% | 12/12，3.627 秒 | [日志](../../build_qa/bsp-kit/final100/tests.log)和 [XML](../../build_qa/bsp-kit/final100/tests.xml) |
| Windows 原生窗口，150% | 12/12，4.050 秒 | [日志](../../build_qa/bsp-kit/scale150/tests.log)和 [XML](../../build_qa/bsp-kit/scale150/tests.xml) |
| 隔离剪贴板，100% | 5/5，0.564 秒 | [日志](../../build_qa/bsp-kit/clipboard/tests.log)和 [XML](../../build_qa/bsp-kit/clipboard/tests.xml) |

两档缩放重复验证相同 12 项，共 17 项不同的专项测试。原生窗口检查保存预览实际使用 Vulkan，见 [150% 截图](../../build_qa/bsp-kit/scale150/bsp-chain.png)。隔离剪贴板测试不检查渲染，Qt offscreen 报不支持 Vulkan 属预期提示。

- 无 MAP 窗口时从 BSP 选中 1 个触发器，加入直接目标为 2 个，保存全链为 4 个实体、1 个固体。读回组合后在空白 MAP 放置，验证内部引用前缀、定时器重复输出、循环引用、固体数、说明、卡片位置、撤销与 BSP 字节一致。
- Ctrl 多选后用 Ctrl+Shift+S 保存 2 个实体，同名被拒绝，另存成功。无效固体使整链保存按钮禁用，缩小范围可恢复。取消不落盘，右键保存合法单卡成功，剪贴板不变。
- 同组还检查了 MAP 关联图保存、旧组合重新放置、布局恢复、过期草稿保护、BSP 复制粘贴和手册语言资源。

## 估算和未验证

估算包围框只用于定位，不作为入库固体。BSP 还原不能保证原始 MAP 的固体切分和所有表面纹理。没有估算性能提升。未用真实地图、真实用户仓库、游戏或 HLDS 测试。未运行全量回归，未打包或发布。

## 清理

保留本次测试版和所需依赖、报告、日志、XML、实测截图及[清理清单](../../build_qa/bsp-kit/cleanup.csv)。

核对目录、文件大小、重解析点与占用状态后，移除本轮编译中间文件、缓存、临时合成样例和重复截图 507 个。按文件长度实测，独立目录由 730,316,829 字节降至 105,710,889 字节，共减少 624,605,940 字节（595.67 MiB）。复核测试版校验值未变，报告链接均可读取。
