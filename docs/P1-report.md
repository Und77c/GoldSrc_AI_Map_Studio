# GAMS-P1 验收报告

2026-11-25 · Windows x64 · MSVC 19.44 / Windows SDK 10.0.26100 / Qt 6.8.1 / CMake 3.31.6 / GoogleTest 1.15.2

Release 干净构建通过。默认 CTest 的三个入口全部通过。另一次保存 XML 的运行包含 32 个核心与流水线测试及 1 个桌面工作流测试，均通过。原生 Windows 平台插件下，主窗口实际显示、进入事件循环并经 smoke-test 正常退出，退出码 0。CTest 的桌面测试使用 offscreen，另行运行的 desktop.xml 使用 Windows 平台插件。

| 验收项 | 实测结果 | 复核入口 |
| --- | --- | --- |
| 构建和启动 Qt 程序 | MSVC Release、桌面事件循环成功 | Start-GAMS.cmd、docs/qa/results/ctest.xml |
| 新建和打开项目 | 写入 project.gams，重新打开，二次创建拒绝覆盖 | Project.RoundtripNoClobberAndIsolation、desktop.xml |
| 探测配置的编译器 | 本机 Valve SDK 四程序返回真实版本与能力；缺失程序和失败探测均触发失败 | core.xml、sdk-room/manifest.json |
| 显示命令与日志 | 实际记录 program 和 argv、(stdout/stderr)通道与退出码；界面测试定位错误行 | desktop.xml、sdk-room/build.log |
| 模拟完整编译 | 四阶段成功；单阶段可用独立构建衔接；覆盖取消、超时、崩溃、非零退出和错误诊断 | core.xml、mock-pipeline/manifest.json |
| 读取 BSP v30 | 手工合成三角面、Valve SDK 编译的合成房间均通过 | tests/fixtures/synthetic.h、tests/fixtures/compiled/room.bsp |
| 分析 15 个 lump | 房间有 22 个顶点、16 个面、6 个节点、2 个叶、18 个 clipnode、3 个实体 | sdk-room/qa.json |
| 识别损坏 BSP | 截断、版本、偏移、溢出、非空重叠、结构长度、纹理/调色板、跨 lump 引用 | Bsp 测试组 |
| 输出 JSON 和 HTML | 两套真实文件回读，JSON 按 Draft 2020-12 Schema 独立验证，HTML 转义测试通过 | sdk-room/qa.html、mock-pipeline/qa.json |
| 原始输入完整 | 原始 MAP、WAD、RAD 的 SHA256 前后一致；并发人工改写合成输入时任务明确失败 | 两份 manifest 的 inputs 和 inputs_after |
| 隔离输出 | 每轮生成独立 UUID 目录，QA 和 Release 分开；种子被篡改时拒绝续编 | Project 与 CompilerBuild 测试组 |
| 自动化测试 | 32 + 1 个 GoogleTest、3 / 3 个 CTest 入口通过。两者覆盖有重合 | docs/qa/results/ 下的 XML |

## 真实 SDK 编译样例

输入全部来自本项目的 tests/fixtures/room。实际使用 qcsg v2.8、qbsp2 v2.2、vis v1.3 和 qrad v1.5。Valve 的 vis v1.3 在帮助中列出 -level，但实际拒绝它。已用无地图能力探测复现其行为，并以默认 VIS 模式完成编译。在本机 SDK 目录中选择了包含 qrad 默认 lights.rad 的 Hammer Editor/tools。

结果为 7,676 字节、1 个外部纹理槽、3,888 字节光照数据。BSP SHA256 为 `9fb9d795ce92f26a91153cd34602133b860e006bcb0b14385dd60a97958c88ea`。示例工程引用的 BSP 副本与最终验收构建逐字节哈希相同。QA 不推断实际 AllocBlock 使用量。

[真实构建清单](qa/results/sdk-room/manifest.json) · [真实 QA 报告](qa/results/sdk-room/qa.html) · [模拟构建日志](qa/results/mock-pipeline/build.log)

## 已知边界

- ZHLT、VHLT、SDHLT 已实施独立适配器，并测试横幅识别与能力限制。本次真实二进制整链验收覆盖 Valve SDK HLTools。其他三个工具族的具体版本仍需实机矩阵验证。
- BSP 检查范围为经典 v30 的结构和引用。PVS 解压、渲染一致性、引擎内运行和扩展 BSP 变体另列后续工作。
- 传统编译器可读取其安装目录里的默认资源。清单哈希覆盖显式配置的输入。运行工作目录隔离适用于用户信任的本机工具。
- 当前项目历史存于各工作区的 JSON 清单。Windows 分发安装包、Godot 预览、MAP 编辑及 AI 模型调用列于 [P2 清单](architecture/p2-backlog.md)。
