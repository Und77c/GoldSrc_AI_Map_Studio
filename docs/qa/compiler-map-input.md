# F9 编译输入复测

2026-12-19，基于 `8d95164` 和现有工作区。开始时暂存区为空，已有 28 个已跟踪文件改动和 12 个未跟踪文件，涉及实体百科、FGD、网格及相关文档等。本轮保留这些改动。Windows x64、MSVC 2022、Qt 6.8.1、C++20、Ninja、Release 配置的本地测试版。

## 实测范围

- 从调用 `build()` 前计时到返回，包含快照、文件校验、输入诊断、模拟 CSG 和构建记录。将固定房间的第一个固体重复 12,000 次，WAD 字段放在固体之后。草稿头部长度与磁盘不同，历史重编使用该轮草稿归档。每轮按磁盘、草稿、归档顺序各跑一次，共 10 轮。逐次核对快照原始字节及编译副本中的 WAD 路径，最后检查原图与草稿未变。
- 独立测试使用含 131,072 段固体文本的合成输入。每轮分别计时一次文件 SHA-256 和一次内存中的 WAD 定位。与 Qt 计算值和已知 WAD 名称核对。另测空文件、64 KiB 前后、整块及末尾多一个字节的情况。
- 下表单位为毫秒。中位数取第 5、6 个有序样本的均值。P95 用最近秩法，10 个样本下等于本组最大值。没有剔除首轮。

| 测量项 | 原中位数 | 原 P95 | 新中位数 | 新 P95 | 中位耗时减少 |
|---|---:|---:|---:|---:|---:|
| 磁盘 MAP | 739.6 | 767.9 | 368.4 | 380.3 | 50.2% |
| 未保存草稿 | 580.7 | 601.3 | 302.3 | 311.7 | 47.9% |
| 历史重编 | 703.3 | 715.7 | 367.1 | 381.0 | 47.8% |
| 单次文件 SHA-256 | 35.5 | 36.8 | 4.1 | 4.2 | 88.4% |
| 单次 WAD 定位 | 101.6 | 102.6 | 7.7 | 8.0 | 92.4% |

[基线](../../build_qa/compile-map/before.xml) → [仅复用文档](../../build_qa/compile-map/reuse.xml) → [分块校验及固体文本扫描](../../build_qa/compile-map/after.xml) → [最终版本](../../build_qa/compile-map/final.xml)。独立计时见[原始实现](../../build_qa/compile-map/microbase-input.xml)、[首次调整](../../build_qa/compile-map/after-input.xml)和[最终实现](../../build_qa/compile-map/final-input.xml)。

## 变更和边界

`freezeInputs` 原先在保存草稿时又解析整份 MAP。磁盘输入在收集资源后，`build` 会再从快照读取一次。旧归档在检查恢复的资源时也可能重复解析。本轮将原始文档和快照一起传给输入准备与检查，退出预检后释放引用。工作副本生成 MDL 后仍按新几何检查。每次校验重新读取文件。WAD 扫描跳过固体内部的普通文本，保留注释、引号、嵌套和截断检查。

仅用合成数据、仓库固定样例和模拟阶段工具。未改写或安装真实地图，未下载或替换 GoldSrc 工具，未运行游戏或 HLDS。没有测量真实 CSG、BSP、VIS、RAD 的计算时间或内存峰值，不推算真实地图的总耗时。未验 x86、非 Windows 或项目全量测试。未打包或发布。

## 回归和交付

[初次回归日志](../../build_qa/compile-map/regression.log)与桌面构建并行。141 项通过，5 项跳过，2 项失败。分块测试第二轮写入同名文件时失败，尚未进入该轮哈希比较。改用每个长度各自的文件并输出写入错误。另一个失败发生在资源打包测试中，模拟 CSG 退出码为 -1073741757。未确定当时的具体原因。桌面构建完成后，这两项[连续重跑 5 轮](../../build_qa/compile-map/repeat.log)均通过。

[配置日志](../../build_qa/compile-map/config.log) · [桌面构建](../../build_qa/compile-map/desktop-build.log) · [最终构建](../../build_qa/compile-map/final-build.log) · [本地测试版（已清理）](refine-1224.md#archive-compile-map)

最终[编译服务、MAP 和相关回归](../../build_qa/compile-map/verified.xml)通过 143 项，[桌面、历史重编和 MDL](../../build_qa/compile-map/ui.xml)通过 33 项，共 176 项通过、0 项失败。另有 5 项因未指定本地 SDHLT、VHLT 或所需压力图而跳过，涉及固体上限、灯光样式、纹理续编及混用工具。重复核验和单独运行的计时项不另计入通过数。

## 清理复核

先保留报告和测试数据，再按[文件清单](../../build_qa/compile-map/cleanup.csv)逐项检查路径、重解析点、长度和占用。清理 467 个本轮生成的目标文件、静态库、重复构建副本和缓存。按删除前文件长度和删除后路径不存在核算，共 556,459,699 字节（530.68 MiB）。`build_qa/compile-map/VBCSCompiler` 下 11 个 DLL 共 2,242,352 字节（2.14 MiB），核实仍由 .NET 编译服务加载，暂留。保留测试版、测试程序、依赖和证据。

清理后用 `gams_tests.exe --gtest_filter=MapInfo.FileHashMatches*:SnapshotBuild.DiskDraftAndReplay*:CompilerBuild.PreflightAndPackageReferencedGameFiles` [复测 3 项](../../build_qa/compile-map/post.xml)均通过，不重复计数。

## 复现

从项目根目录用 MSVC 2022 x64 开发者 PowerShell 和已有依赖，另选空目录保留本轮证据。基线使用优化前源码和同一份计时测试。计时结束后关闭环境开关，再执行功能回归。

```powershell
$qa="$PWD/build_qa/compile-map-rerun"
New-Item -ItemType Directory -Path $qa -ErrorAction Stop
$env:TEMP=$env:TMP=$qa
$env:PATH="$PWD/.deps/bin;$env:PATH"
cmake -S . -B $qa -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD/.deps" -DGAMS_GTEST_SOURCE="$PWD/.deps/googletest-1.15.2" -DGAMS_QSB="$PWD/build_qa/view-api-compare-1210/tools/bin/qsb.exe" -DGAMS_VULKAN_HEADERS="$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
$name="final"
cmake --build $qa --target gams gams_ui_tests gams_tests gams_mock_csg -j 8 *> "$qa/final-build.log"
& "$qa/gams_tests.exe" --gtest_also_run_disabled_tests "--gtest_filter=MapInfo.DISABLED_CompilerInputTiming:MapInfo.FileHashMatches*:MapInfo.WadScan*" "--gtest_output=xml:$qa/$name-input.xml" *> "$qa/$name-input.log"
$env:GAMS_SNAPSHOT_BENCH='1'
& "$qa/gams_tests.exe" "--gtest_filter=SnapshotBuild.DiskDraftAndReplay*" "--gtest_output=xml:$qa/$name.xml" *> "$qa/$name.log"
Remove-Item Env:GAMS_SNAPSHOT_BENCH
& "$qa/gams_tests.exe" "--gtest_filter=MapInfo.FileHashMatches*:CompilerBuild.PreflightAndPackageReferencedGameFiles" "--gtest_repeat=5" *> "$qa/repeat.log"
$name='verified'
& "$qa/gams_tests.exe" "--gtest_filter=Project.*:MapInfo.*:MapDocument.*:MapDraft.*:MapCopy.*:Adapter.*:CompilerBuild.*:MapDiagnostics.*:CompilerFixture.*:SnapshotBuild.*:Wad.*:SelectedBrush.*:PlayerClearance.*" "--gtest_output=xml:$qa/$name.xml" *> "$qa/$name.log"
$env:QT_PLUGIN_PATH="$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM="windows"
& "$qa/gams_ui_tests.exe" "--gtest_filter=SnapshotDesktop.*:BrushMdl.*:Desktop.DiskBuildResolvesDeclaredCompilerWadFromToolDirectory:Desktop.ProjectProbeBuildInspectHistoryAndDiagnosticNavigation:Desktop.HistoryRestoresActualStageInvocationsForF9AndWorkbench:Desktop.BreakCancelsActiveBuildFromConsole:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity" "--gtest_output=xml:$qa/ui.xml" *> "$qa/ui.log"
```
