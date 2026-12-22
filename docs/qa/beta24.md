# Beta版 24 发布验证

2026-12-22 · Windows x64 · MSVC 2022、Qt 6、CMake Ninja Release。基于 `56a1d5b` 和工作区改动，主程序序号 24，HLTools 序号 3。主程序使用 Vulkan，关闭视口对照和测试版详细记录。x86 进程运行于 64 位 Windows。

## 构建与测试

在项目根目录执行。下列脚本和同名测试输出保存在发布机的 `build_release/publish-beta24`，不随 ZIP 分发。GoogleTest 各组有重叠，不能相加作为独立用例数量。

| 命令或范围 | 结果 |
| --- | --- |
| `build-x64.cmd`、`build-x86.cmd` | x64、x86 均完成。修正 F5 状态后重新编译两端的 map_editor.cpp 并重新链接主程序和测试 |
| `python -B regression.py x64 core` | 346 通过，3 项需要 VHLT 跳过，4 项原有禁用 |
| `python -B regression.py x64` 和 `x86` | 首轮视口与界面各 48 通过 |
| `repeat.py x64 new-x64` 的工具、备份、地形、WAD 和线框专项 | 63 通过，1 项需要 VHLT 跳过 |
| `python -B extended.py x64` | 初次 431 通过、1 失败、1 缺少合成网格跳过，6 项原有禁用。失败和网格用例均已专项复测 |
| `repeat.py` 两种架构的 F5 复测 | x64 3 通过。x86 6 通过、1 仅 x64 的线框用例跳过、1 项测试工具位数不符，改用 x64 模拟工具后该项通过 |
| `repeat.py x64 final-vertex-3d`、`final-vertex-2d` | 24 和 1 项通过。包含按[合成网格步骤](vertex-1222.md)生成的 4,363 个固体，验证 2D、3D 顶点拖动和撤销 |
| `validate.ps1`、`python -B audit.py` | 各架构 18 项更新测试通过。核对签名、长度、摘要、版本、包内容、安装回滚与文件占用 |
| `python -B checked_tests.py x64 ui`、`x86 ui` | 用便携包运行库复测。x64 49 通过。x86 430 通过，2 项光追和 1 项仅 x64 的高密度场景跳过，6 项原有禁用。 |
| `python -B hl-smoke.py` | 使用随包 HLTools 在隔离目录编译合成 room.map。CSG、BSP、VIS、RAD 均返回 0。BSP 版本 30，7,888 字节，光照数据 4,350 字节，可见性数据 1 字节 |

**定位和复测**　`WalkHidesToolWallsWithoutChangingTheEditorOrCollision` 在退出 F5 后读到旧模式。视口曾分别缓存两种模式使用的设备，设备未变时没有再次报告编辑状态。改为同时比较最近一次模式和设备。双架构复测覆盖不缓存和缓存两条路径、工具墙显示及碰撞。x86 的 `HltoolsX64SelectionSurvivesRestartAndProbesAllStages` 首次复制了 32 位 mock，探测器按预期拒绝。用 `mixed-fixture.ps1` 在隔离测试目录提供 x64 mock 后，原断言通过，再恢复原有 x86 mock。未改动安装包。

## 便携包和升级

| 平台 | 字节 | 文件 | SHA-256 |
| --- | ---: | ---: | --- |
| x64 | 81,743,113 | 470 | `3e992a28cf0a5d8870a69581c9d807af7c83f8db80040c5331c16adcdb7542e7` |
| x86 | 101,553,689 | 645 | `5912593d56949080804f2dbeb9fa9c40b1cdf694113b165885209dc7a8aa339d` |

- x64 的 [HLTools 1.27.0](https://github.com/speedrun-16/hltools/releases/tag/v1.27.0) 上游包为 1,198,975 字节，SHA-256 为 `0516e69f7e68e113b1051cac5f19131d54d372f0d193f4e5aec7c3482c77b784`。核对程序、许可和说明与上游包一致。x86 未附带 HLTools。两包 SDHLT 与 Beta 23 逐文件相同。
- 以 Beta 23 已核验的便携依赖为基础，更新程序、MCP、手册、说明及 x64 工具。隔离 PATH 启动、合成 RMF 导入、MCP 初始化通过。兼容旧 OpenGL 设置的 Vulkan 测试通过，两包无 OpenGL、ANGLE 模块。
- 使用 Beta 23 标签中的安装脚本分别原地升级测试副本。新旧启动成功，升级后所有包内文件一致，额外合成 MAP 保持原样。签名清单 SHA-256 为 `8fdbae1c4c7753b2aa22b292f75ff4dcbb677bb370c5fa1a959c7d2088467c27`。
- 发布机上两个本地主程序入口均通过启动检查，已保留本轮替换文件的备份。发布后的公开回读与清理计数在发布机 `build_release/publish-beta24/delivery.md`。

## 范围

仅使用合成数据。没有改写真实地图、运行游戏或 HLDS。没有在原生 32 位 Windows 或用户实际大地图上复测，也没有测量本轮在真实地图上的帧率改善。测试版 F3 详细记录与正式包分开。未运行所有可选硬件组合和禁用用例。
