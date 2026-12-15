# 编译器配置与检测

在「编译 → 编译器设置…」选主工具组、架构和程序目录。展开「高级工具组设置…」后，CSG、BSP、VIS 和 LIGHT（RAD）各自可以跟随主工具组，也可以单独指定工具组和目录。阶段的「执行文件」优先于目录查找。点「应用」或「确定」保存，再到「工具 → 编译工具检测」点「检测编译器」，逐项核对程序路径、版本和参数。

[编译功能速查](../manual/compiler.md#编译功能速查) · [普通模式与分段续编](../manual/compiler.md#普通模式与分段续编) · [SDHLT 和 HLTools 参数对照表](../manual/compiler.md#编译参数对照表)

| 工具族 | 阶段程序 | 当前识别边界 |
| --- | --- | --- |
| ZHLT | hlcsg、hlbsp、hlvis、hlrad | 识别分阶段的 v… Final / Beta 横幅 |
| VHLT | hlcsg、hlbsp、hlvis、hlrad，或 _x64 变体 | 识别 VL 修订号 |
| SDHLT | sdHLCSG、sdHLBSP、sdHLVIS、sdHLRAD，可按所选架构查找 | 识别 sdHL 阶段名和数字版本 |
| Valve SDK | qcsg、qbsp2、vis、qrad | 旧记录中的 HLTools 可能指这套四程序工具。按程序路径确认 |
| HLTools（统一命令行） | hltools | 同一个程序分别运行 csg、bsp、vis 和 rad 子命令 |
| 合成测试编译器 | gams_mock_csg、gams_mock_bsp、gams_mock_vis、gams_mock_rad | 只用于合成测试，选择包含这四个程序的目录 |

**参数验证**　分阶段程序通过无参数调用读取版本和帮助。统一命令行 HLTools 读取各阶段的 `--help`，再查询程序版本。GAMS 在临时目录传入不存在的输入名，用预期的输入打开错误判断候选参数是否通过解析。正式执行前还会核对实际参数组合。不认识的帮助、参数、诊断语言或厂商分支会报告无法验证。命令用 QProcess 的程序和 argv 分别传递。线程数 0 表示使用工具默认值。Full VIS 和 Extra RAD 要求显式通过探测的开关。设置 RAD 文件时还要验证 -lights。默认 VIS 会实际运行 VIS 阶段。

**以往的 Valve SDK 测试记录**　`F:\Steam\steamapps\common\Half-Life SDK\Hammer Editor\tools` 包含该 qrad 需要的默认 lights.rad。SDK 的另一个 Map Tools 目录缺少这项依赖。vis v1.3 的帮助列出了 -level，实际执行会报 Unknown option。用该版本运行示例时把 VIS 设为「正常」。传统 Valve 工具会截断带点的目录路径，故该适配器在探测和执行时要求工作目录路径不含点。

**完整编译**　在「文件 → 新建工程…」 选择工程目录、MAP、worldspawn 引用的 WAD 和可选 RAD/BSP。可直接打开 tests/fixtures/room/project.gams。在「工具 → 编译与检查 → 编译工作台」选 CSG → BSP → VIS → RAD。工作区总是新建在项目目录的 build_qa 或 build_release 下，目录名是 UUID。原始 MAP 和 WAD 可在外部目录，项目描述保存相对可表示的路径。每个 WAD 以唯一的文件名匹配 worldspawn 引用并复制到工作区。在 MAP 副本中改写 WAD 路径。复制前后和任务结束时校验哈希。

**单阶段**　在编译工作台选一个阶段。正常 CSG 可直接从 MAP 开始。单跑 BSP、VIS、RAD 时在「前置编译目录」选择本工程含 `manifest.json` 的成功构建。BSP 需要 CSG 的 `level.p0` 等中间文件，VIS 需要 `level.bsp` 和 `level.prt`，单跑 RAD 可从已验证的 BSP 继续。程序核对输入、前置工具、参数和文件哈希后，在新目录运行。

**查看结果**　`manifest.json` 保存输入指纹、工作目录、版本、argv、阶段退出状态、输出指纹和结果。build.log 是带阶段和通道的文本日志，每个阶段另存 stdout / stderr 原始字节。qa.json 和 qa.html 可独立阅读。失败、取消和超时的目录也保留。在编译工作台双击诊断可定位到「编译日志」对应行。

参考资料包括 [Valve SDK](https://github.com/ValveSoftware/halflife) 与 [SDHLT 官方说明](https://github.com/seedee/SDHLT)。

## 2026-11-30 编译诊断开发记录

用 SDHLT 1.2.0 x64 测试时，CSG 把非法固体警告写在百分比进度的同一行。原解析器漏报了这条警告。新增合成回归用例先复现漏报，再让解析器跳过行首连续的百分比进度标记，保留完整行和原始位置。回放实测日志后，诊断中同时出现了非法固体、两条缺纹理警告和一条缺纹理错误。回归用例也覆盖单纯的进度输出和正文中提到旧警告的情况。
