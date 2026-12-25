# 自制天空盒浏览与编译复制专项验证

2026-12-24，基线 `7db42e6` 和工作区已有 65 个修改文件、11 篇未跟踪报告。Windows x64、MSVC 2022、Qt 6.8.1、CMake Ninja Release、GoogleTest。使用项目内合成房间、临时图片、临时 Mod 和模拟编译器。Qt 离屏，缩放 100%。

## 实测

[测试版（已清理）](refine-1224.md#archive-sky-custom-1224)通过[启动检查](../../build_qa/sky-custom-1224/smoke.log)。[界面和资源测试](../../build_qa/sky-custom-1224/verified-ui.log) 9/9，[编译与重放](../../build_qa/sky-custom-1224/pipeline.log) 2/2。

- [自制天空盒预览](../../build_qa/sky-custom-1224/sky-custom.png)中，目录含六张 mySky 图片和一张其他天空图片。输入单独一张的路径显示 1/6，不能使用。通过目录选择、文件选择和回车输入验证。只有地图属性确认后才保存来源，另一张地图没有该记录，MAP 内没有写入文件夹路径。
- 普通 F9 没有勾选启动游戏，关闭纹理嵌入。六张合成图片与快照、资源包、临时 Mod 的文件逐字节一致。Mod 下没有 maps 目录。同内容重复复制成功，同名不同内容保留原文件。冲突、取消和失败没有留下新增图片。无 Mod 目录时拒绝复制。中文资源目录正确解析到可运行 Mod。
- [原有目录](../../build_qa/sky-custom-1224/sky-browser.png)、[缺面](../../build_qa/sky-custom-1224/sky-missing.png)、[无匹配](../../build_qa/sky-custom-1224/sky-cross-empty.png)、[地图属性](../../build_qa/sky-custom-1224/sky-properties.png)及动态天空读取通过。图片缺失或损坏时不借用其他目录的同名天空。原文件删除后重新编译失败，使用之前的快照重放得到相同资源包文件清单，未请求向 Mod 复制。
- 编译期间修改选择接口后，[初次构建](../../build_qa/sky-custom-1224/build.log)遇到旧调用签名，更新调用方后[构建成功](../../build_qa/sky-custom-1224/compile.log)。[增加重放测试](../../build_qa/sky-custom-1224/extended.log)、[重编手册](../../build_qa/sky-custom-1224/final.log)及[最终构建](../../build_qa/sky-custom-1224/verified.log)均成功。

## 复现

[构建脚本](../../build_qa/sky-custom-1224/build.cmd)配合 [focus.cmake](../../build_qa/sky-custom-1224/focus.cmake) 限制测试编译范围，[界面脚本](../../build_qa/sky-custom-1224/run.ps1)含完整过滤条件。

```powershell
$b = 'build_qa/sky-custom-1224'
& "$b/build.cmd"
& "$b/run.ps1" -name verified-ui
$env:TEMP = "$pwd/$b/tmp"
$env:TMP = $env:TEMP
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:GAMS_RUN_MAP_VHLT = $null
$env:GAMS_KEEP_PACKAGE_FIXTURE = $null
& "$b/gams_tests.exe" '--gtest_filter=CompilerBuild.CustomSkyFreezesLooseFilesAndReplaysWithoutLocalPaths:CompilerBuild.PackagesCompleteSkyAndReplaysItFromTheArchive'
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 未验证

没有测试真实地图、真实游戏目录、外部编译器、游戏内画面、HLDS 或 x86。没有估算性能收益，未运行全量回归，未打包发布。四份应用翻译 JSON 可解析，Qt 部署提示缺少系统控件翻译目录，未逐项核对多语言显示。

## 清理

保留测试版、测试工具、日志、截图和复现脚本。按[文件清单](../../build_qa/sky-custom-1224/cleanup.csv)检查生成路径、重解析点、大小、修改时间及文件占用。

[清理结果](../../build_qa/sky-custom-1224/cleanup-result.txt)记录移除 422 个编译中间文件及缓存，共 500,412,781 字节。清单剩余 0，实测磁盘可用空间增加 501,170,176 字节（477.95 MiB）。
