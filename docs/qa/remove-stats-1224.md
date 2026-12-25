# 移除操作统计专项验证

2026-12-24，基于 `7db42e6` 和已有的 40 个修改文件、10 篇未跟踪报告。Windows x64、MSVC 2022、CMake Ninja Release、Qt 6.8.1、GoogleTest。测试只使用合成地图、模拟编译工具和临时设置。

## 复现

在项目根目录执行。测试目标由 [focus.cmake](../../build_qa/remove-stats-1224/focus.cmake) 限定到相关测试源文件，[run.ps1](../../build_qa/remove-stats-1224/run.ps1) 包含五个用例的完整过滤条件，使用 Qt 离屏平台和 100% 缩放。

```powershell
$b = 'build_qa/remove-stats-1224'
& "$b/build.cmd"
& "$b/run.ps1"
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 实测

[测试版（已清理）](refine-1224.md#archive-remove-stats-1224) [构建成功](../../build_qa/remove-stats-1224/build.log)，手册和四份翻译资源在编辑完成后[重新编入程序](../../build_qa/remove-stats-1224/resources.log)。[独立启动检查](../../build_qa/remove-stats-1224/smoke.log)返回 0。应用源码已无统计菜单、弹窗和读写计数的路径。四份翻译 JSON 解析成功。

- 临时设置预存点实体次数 7。放置一个点实体后实体数增加 1，撤销后恢复，重新打开窗口后旧值仍为 7。
- 裁切后合成草稿从两个固体变为三个，撤销恢复原始内容，没有新建裁切计数。
- 保存、另存为及合成快照检查通过，没有新建导出计数。
- 新手演示完成全部 11 步，练习图独立，统计设置组为空。
- [离屏日志](../../build_qa/remove-stats-1224/tests.log)和 [XML](../../build_qa/remove-stats-1224/tests.xml) 显示 4/5 通过。中、英、俄、日、韩五种语言的菜单均未发现统计入口。布局用例另有一处失败，韩语工具页的「加入地图纹理包」按钮宽度为 103，测试要求至少 138。保持原断言，在 [Windows 原生界面重跑该用例](../../build_qa/remove-stats-1224/windows.log)，1/1 通过。本次未更改该按钮，未对旧版做同环境对照。

原生复测使用相同的测试版、临时目录和 Qt 路径，执行以下命令。

```powershell
$env:TEMP = "$pwd/$b/tmp"
$env:TMP = $env:TEMP
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_SCALE_FACTOR = '1'
Start-Process -FilePath "$b/gams_ui_tests.exe" -ArgumentList '--gtest_filter=LocalizedLayout.DesktopDialogsAndToolPages' -WindowStyle Hidden -Wait -PassThru
```

## 范围

Qt 部署提示缺少系统控件翻译目录，未逐项检查系统按钮译文。未验证真实地图、x86、游戏或 HLDS，未运行全量回归，未打包。未估算性能变化。

## 清理

按[本次生成文件清单](../../build_qa/remove-stats-1224/cleanup.csv)核对绝对路径、链接、文件大小、时间和占用情况。保留测试版、依赖、构建脚本和日志。

[清理结果](../../build_qa/remove-stats-1224/cleanup-result.txt)显示删除可重建文件 419 个，共 487,424,619 字节，清单剩余 0。实测磁盘可用空间增加 488,177,664 字节（465.56 MiB）。编译服务仍在运行，暂留 `build_qa/remove-stats-1224/tmp/VBCSCompiler` 中 11 个分析器文件（2,242,352 字节）。清理后再次启动测试版返回 0。
