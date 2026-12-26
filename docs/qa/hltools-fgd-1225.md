# HLTools 双语 FGD 专项验证 · 2026-12-25

基线为 Beta 26 的 `cdc7f4c` 和现有未提交的三维实体名称改动。使用 Windows x64、MSVC 2022、Qt 6、CMake Ninja Release 和 GoogleTest。独立目录为 `build_qa/hltools-fgd-1225`。仅使用内置 FGD、临时定义和合成房间。编译器来自本地 Beta 26 x64 验证目录，版本为 HLTools 1.27.0（20f45f8）。没有下载或替换编译器。

## 使用

主工具组选 HLTools 并应用。Counter-Strike 游戏配置选「简体中文 FGD」即可看到中文。可用 `info_portal.target` 指向 `info_leaf.targetname`，源端扩展层数 `neighbor` 默认 0。模型投影用 `zhlt_lightflags` 的 2 或 10。柔和阴影可在点光源和聚光灯设置 `_radius`。编译参数按阶段命名，例如 `rad_bounce`。

## 实测

- [初始用例](../../build_qa/hltools-fgd-1225/before.log)四项失败。旧实现选了 ZHLT，专用 FGD、入口目标和纹理表缺失。[补测](../../build_qa/hltools-fgd-1225/clear.log)复现 BSP 中文标签缺失、清空已有数值后仍保留键。首次属性测试未打开对话框，后改为加载合成工程并直接调用所选实体的属性入口。
- [最终测试](../../build_qa/hltools-fgd-1225/final.log) 9/9 通过，另有 [XML](../../build_qa/hltools-fgd-1225/final.xml) 和[测试版启动记录](../../build_qa/hltools-fgd-1225/smoke.log)。核对英文和中文的类、字段、选项值、默认值、位标志及继承，检查工具切换、用户定义优先、MAP 与 BSP 语言、纹理表预检、输入 0 和清空已填参数的区别。
- 对照[上游说明](https://raw.githubusercontent.com/speedrun-16/hltools/v1.27.0/README.md)和本机 [CSG](../../build_qa/hltools-fgd-1225/csg-help.log)、[BSP](../../build_qa/hltools-fgd-1225/bsp-help.log)、[VIS](../../build_qa/hltools-fgd-1225/vis-help.log)、[RAD](../../build_qa/hltools-fgd-1225/rad-help.log) 帮助。18 个可放置实体，编译参数共 107 个，分别为 CSG 16、BSP 14、VIS 4、RAD 73。逐个在参数后附加故意写错的 `rad_invalid_probe`，107 次均在该后续键处被拒绝，表明前面的键通过名称解析。[逐键记录](../../build_qa/hltools-fgd-1225/probed.log)。反例 `csg_onlyents` 本身被拒，`vis_maxdistance` 在 VIS 报未实现，两者均排除。
- [合成房间](../../tests/fixtures/room/room.map)添加七个纹理表、可见性入口和目标及四阶段参数，使用现有 GRID 纹理。[完整编译](../../build_qa/hltools-fgd-1225/combined.log)成功。日志显示精确碰撞扩展、快速 VIS、增强采样、3 次反弹、光源半径 24、12 次阴影采样和环境光遮蔽。[命令行覆盖](../../build_qa/hltools-fgd-1225/override.log)中 `-bounce 2` 把反弹次数改为 2。[显式空串](../../build_qa/hltools-fgd-1225/empty.log)会把反弹次数设为 0。[正反例汇总](../../build_qa/hltools-fgd-1225/compile.log)。

## 复现命令

从项目根目录运行。保留了[构建脚本](../../build_qa/hltools-fgd-1225/build.cmd)、[测试源列表](../../build_qa/hltools-fgd-1225/focus.cmake)、[测试脚本](../../build_qa/hltools-fgd-1225/test.ps1)、[合成编译脚本](../../build_qa/hltools-fgd-1225/compile.py)和[逐键检查脚本](../../build_qa/hltools-fgd-1225/probe.py)。

```powershell
$d='build_qa/hltools-fgd-1225'
$t='build_release/publish-beta26/verified-final/GAMS-0.1.0-beta.26-win-x64/compiler-toolsets'
New-Item -ItemType Directory -Force "$d/tmp" | Out-Null
& "$d/build.cmd" gams_ui_tests gams
$filter='Desktop.HLTools*:Desktop.CompilerResourcesSelectOnlyTheMatchingPair:Desktop.ChineseCompilerCaptionsFollowInstalledFieldsAndValues:Desktop.CompilerResourcesFollowApplyActivationAndRestart:Desktop.ChineseFgdEditionAppliesCancelsAndSurvivesRestart'
powershell -NoProfile -ExecutionPolicy Bypass -File "$d/test.ps1" final $filter
Start-Process -FilePath "$d/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
python "$d/compile.py" $t
python "$d/probe.py" $t
```

## 未验证

没有逐一验证 107 项的所有取值和组合，没有测每种实体的游戏内效果、真实地图、其他编译器版本、x86 或全量回归。未估算性能。旧图使用的 ZHLT 参数保留原文，HLTools 可能拒绝这些旧键。未改主程序，未打包或发布。

## 清理

保留测试版、运行依赖、脚本和日志。按[清单](../../build_qa/hltools-fgd-1225/cleanup.csv)核对路径、链接和大小后移除编译中间文件、临时缓存、合成地图及编译副本。复查 466 项均已移除，按文件长度合计 469,082,375 字节（447.35 MiB）。
