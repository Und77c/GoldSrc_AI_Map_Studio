# Beta版 23 发布验证

2026-12-20，在 `8d95164` 和工作区原有改动上移除测试版内置实体图标。用户确认此前功能通过验收，并指定发布 Beta 23。Windows x64、MSVC 2022、Qt 6、CMake Ninja Release、GoogleTest。x86 在 WoW64 上执行。只使用合成地图和固定样例。未验证原生 32 位系统、真实地图、游戏或 HLDS，没有测量游戏帧率。

## 文件

| Windows 便携包 | 字节数 | SHA-256 |
|---|---:|---|
| [x64](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.23/GAMS-0.1.0-beta.23-win-x64.zip) | 81,245,897 | `1a1ac09e98eef32dab77ca6e6b84c93c8fbb0d6132d55d3e07970b57c2150774` |
| [x86](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.23/GAMS-0.1.0-beta.23-win-x86.zip) | 101,104,153 | `dad04975306679f63b04310c9f42fe48f1206881a15975c7f743f3aec8475739` |

## 本地实测

- 用 GitHub 元数据核对 Beta 22 的两个旧 ZIP，以及 HLTools 和 SDHLT 的官方附件、长度和摘要。新包沿用旧包的编译工具。x64 的 27 个和 x86 的 18 个编译工具文件逐字节一致。两个包都没有 OpenGL 或 ANGLE 模块，没有旧图标设置字符串。
- 两种架构的 45 项视口回归均通过。旧图标开关为真时，无 FGD 外观的灯仍为原方块。同一位置的有效 SPR、缺失 SPR、灯和中继只加载有效 SPR。验证了动画、遮挡、点选、目标箭头、二维名称缩放、WASD 和 F5。旧 OpenGL 设置下仍为 Vulkan，显卡为 RTX 5070。
- x64 核心与编译测试通过 328 项。缺少 VHLT 跳过 3 项，原已禁用 4 项。未下载编译器。
- x64 扩展界面测试首次通过 389 项。密集框选拖动用例在松开鼠标时未见待处理编辑。当时还在运行 x86 界面回归。随后用相同参数单独运行 3 次均通过，没改断言。无法确认首次失败原因。
- 在便携副本中，x64 复测 46 项全部通过。x86 扩展测试 387 项通过，跳过两个硬件光追用例和一个仅支持 64 位的密集场景用例。两种架构的密集框选拖动均通过。扩展测试另有 6 项原已禁用。
- 两种架构都在隔离 PATH 下验证了启动、合成 RMF 导入和 MCP 初始化。x64 另测 HTTP、共享运行库以及 JMF、RMF 和 VMF 导入结果一致性。
- 按[更新说明](../../services/updates/README.md)签发序号 23 的清单，验证签名、完整性和架构选择。两边各通过 15 项更新测试，包含文件占用回退。用 Beta 22 的原始安装脚本升级隔离副本，升级前后均可启动。x64 的 470 个文件和 x86 的 645 个文件逐项匹配新包，额外的合成地图保持原样。

## 复测与日志

本机工作区为 `build_release/publish-beta23`。在项目根目录运行该目录中的 `build-x64.cmd` 和 `build-x86.cmd`。初次 x64 构建因缺少 BSP 查询声明失败，恢复声明后构建通过。x86 初次调用着色器工具时找不到匹配的 Qt，调整主机工具路径后构建通过。保留首次及重建日志。

1. 使用 `python -B regression.py x64 core` 和 `python -B regression.py <架构>` 运行合成回归。运行 `python -B extended.py x64` 和 `python -B repeat.py x64 retry BrushSelection.DenseMixedMarqueeDragsFromSolidAndPoint` 复测。保留 `core.xml`、`regression-*.xml`、`extended-x64.xml`、`retry-x64-*.xml` 和两种架构的截图。
2. 运行 `validate.ps1` 组装并检查便携包、签名、升级和回退。运行 `python -B audit.py` 比对原包、源码、手册和程序内容。保留 `preflight.log`、`pack-*.log`、`audit.log`、`verify-local.log`、`checked-update-*.xml`、`upgrade-*.log` 和 `install-*.log`。
3. 使用 `python -B checked_tests.py <架构> ui` 从便携副本运行界面回归。保留 `checked-ui-*.xml` 与同名日志。各轮测试有重叠，不累加统计。
