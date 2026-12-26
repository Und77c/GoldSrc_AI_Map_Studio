# 内置特殊纹理的用途说明 · 2026-12-25

原有用途说明仅匹配 `zhlt.wad`，共享工具包 `sdhlt.wad` 被跳过。现在浏览器底部在名称、尺寸、来源之后显示选中纹理的用途。按包文件名和纹理名完整匹配，忽略大小写。

## 条件与复现

基线为 `cdc7f4c` 和工作区原有改动。Windows x64、MSVC 2022、Qt 6 Widgets、CMake Ninja Release、GoogleTest。构建[测试版](../../build_qa/special-textures-1225/gams.exe)时使用[构建脚本](../../build_qa/special-textures-1225/build.cmd)和[测试文件列表](../../build_qa/special-textures-1225/focus.cmake)。第一轮独立配置缺少测试入口，发生[链接错误](../../build_qa/special-textures-1225/initial-link.log)。配置补入带 main 的 desktop.cpp 后[构建成功](../../build_qa/special-textures-1225/checked-build.log)。

在仓库根目录执行以下 PowerShell 命令。[测试脚本](../../build_qa/special-textures-1225/test.ps1)指定 Windows 平台、独立临时目录和截图路径。[清单核对脚本](../../build_qa/special-textures-1225/check.ps1)只读已有工具包的目录。

```powershell
$d='build_qa/special-textures-1225'
& "$d/build.cmd" gams gams_ui_tests
& "$d/check.ps1"
& "$d/test.ps1" verified 'EditorMaterials.ZhltHelp*:EditorMaterials.Sdhlt*:EditorMaterials.SelectedZhltHelp*:EditorMaterials.SortedPaletteSurvivesSourceOrderChangeAndPackFilter:EditorMaterials.WadDetailsFollowTheMapEvenWhenTheLastPackIsRemoved'
& "$d/test.ps1" large 'EditorMaterials.SdhltClick*' 1.5
```

## 实测结果

- [100% 缩放](../../build_qa/special-textures-1225/verified.log) 通过 6/6 项。[150% 缩放](../../build_qa/special-textures-1225/large.log) 重复点击用例通过 1/1 项。合成包的三个色块分别代表 HINT、SPLITFACE 和 STONE。单击 SPLITFACE 后底部说明完整，换到 HINT 显示 SKIP 用法，再换到 STONE 后清除说明。保留名称、尺寸及来源。[100% 截图](../../build_qa/special-textures-1225/verified/splitface.png) · [150% 截图](../../build_qa/special-textures-1225/large/splitface.png)
- 只读比对已有[共享 WAD](../../build_qa/shared-wad-1221/compiler-toolsets/shared/sdhlt.wad)的目录，27 个名称与说明完全匹配。英、日、韩、俄四份翻译表各有 27 条非空文案。[核对结果](../../build_qa/special-textures-1225/names.log)
- 特殊纹理用途参考 [HLTools 工具纹理说明](https://github.com/speedrun-16/hltools#tool-textures) 和[项目先前的合成编译记录](real-textures-1221.md)。六种水流方向按 [Valve 的玩家移动实现](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L1435-L1446)核对。

## 未验证

没有逐张在游戏中测试效果，没有运行真实地图、编译地图、测试各外语界面的排版或运行全量回归。没有打包和发布。

## 清理

按[清单](../../build_qa/special-textures-1225/cleanup.csv)检查绝对路径、文件长度和重解析点后，清理本次编译中间文件及缓存。复核 420 个文件均已删除，实测文件长度合计 490,261,831 字节，约 467.55 MiB。测试版、运行依赖、测试程序、报告引用的日志与截图保留。
