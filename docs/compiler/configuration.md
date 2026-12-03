# Compiler Studio 使用说明

在 Settings 选择工具族和包含四个可执行文件的目录。Detect compilers 显示每个阶段的版本横幅、绝对路径和通过探测的可选开关。设置保存在当前 Windows 用户的应用设置中。打开别人的 project.gams 不会切换本机编译器。

| 工具族 | 阶段程序 | 当前识别边界 |
| --- | --- | --- |
| ZHLT | hlcsg、hlbsp、hlvis、hlrad | 识别分阶段的 v… Final / Beta 横幅 |
| VHLT | hlcsg、hlbsp、hlvis、hlrad，或 _x64 变体 | 识别 VL 修订号 |
| SDHLT | sdHLCSG、sdHLBSP、sdHLVIS、sdHLRAD，优先 _x64 | 识别 sdHL 阶段名和数字版本 |
| HLTools | qcsg、qbsp2、vis、qrad | 本阶段具体指 Valve Half-Life SDK 的四程序布局 |
| GAMS synthetic compiler | gams_mock_csg / bsp / vis / rad | 仅测试用。选择本项目的 Release 构建目录 |

**参数验证。** 每个阶段先无参数读取横幅与帮助，再在独立临时目录中传入特意不存在的输入名，逐个检查受支持参数是否通过解析并到达预期输入打开错误。不认识的帮助、参数、诊断语言或厂商分支会报告无法验证。命令用 QProcess 的程序和 argv 分别传递。线程数 0 表示使用工具默认值。Full VIS 和 Extra RAD 要求显式通过探测的开关。设置 RAD 文件时还要验证 -lights。默认 VIS 会实际运行 VIS 阶段。

**已测本机目录。** `F:\Steam\steamapps\common\Half-Life SDK\Hammer Editor\tools` 包含该 qrad 需要的默认 lights.rad。SDK 的另一个 Map Tools 目录缺少这项依赖。vis v1.3 的帮助列出了 -level，实际执行会报 Unknown option。用该版本运行示例时保持 Full VIS 复选框未选中。传统 Valve 工具会截断带点的目录路径，故该适配器在探测和执行时要求工作目录路径不含点。

**整链。** 在 Project → New project 选择工程目录、MAP、worldspawn 引用的 WAD 和可选 RAD/BSP。可直接打开 tests/fixtures/room/project.gams。Compiler Studio 中选 CSG → BSP → VIS → RAD。工作区总是新建在项目目录的 build_qa 或 build_release 下，目录名是 UUID。原始 MAP 和 WAD 可在外部目录，项目描述保存相对可表示的路径。每个 WAD 以唯一的文件名匹配 worldspawn 引用并复制到工作区。在 MAP 副本中改写 WAD 路径。复制前后和任务结束时校验哈希。

**单阶段。** CSG 可以从 MAP 独立开始。BSP、VIS、RAD 选择 Seed build，或在 Build History 中打开上一次成功构建，由界面填写其目录。单跑 BSP 需要成功的 CSG；VIS 和 RAD 都可从成功的 BSP 开始。种子必须在本项目的构建目录中，输入记录和工具族须一致，复制的每一份中间文件均须通过清单哈希验证。单阶段任务仍使用新目录。工具若需要清单之外的特有文件，将返回真实的阶段错误。

**查看结果。** manifest.json 保存输入指纹、工作目录、版本、argv、阶段退出状态、输出指纹和结果。build.log 是带阶段和通道的文本日志，每个阶段另存 stdout / stderr 原始字节。qa.json 和 qa.html 可独立阅读。失败、取消和超时的目录也保留。Compiler Studio 双击编译诊断即可跳到 Console 对应行。

参考资料包括 [Valve SDK](https://github.com/ValveSoftware/halflife) 与 [SDHLT 官方说明](https://github.com/seedee/SDHLT)。

## 2026-11-30 编译诊断开发记录

用 SDHLT 1.2.0 x64 测试时，CSG 把非法固体警告写在百分比进度的同一行。原解析器漏报了这条警告。新增合成回归用例先复现漏报，再让解析器跳过行首连续的百分比进度标记，保留完整行和原始位置。回放实测日志后，诊断中同时出现了非法固体、两条缺纹理警告和一条缺纹理错误。回归用例也覆盖单纯的进度输出和正文中提到旧警告的情况。
