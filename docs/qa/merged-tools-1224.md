# 三个工具窗口合并专项验证

2026-12-24，Windows x64、MSVC 2022、Qt 6.8.1、Ninja Release。基线为 7db42e62，保留开始时的 91 个已修改文件和 12 个未跟踪文件，暂存区为空。使用独立 [测试版（已清理）](refine-1224.md#archive-merged-tools-1224)、临时用户设置、合成 MAP/BSP、工程夹具和模拟编译器。

## 实测

- [离屏专项结果](../../build_qa/merged-tools-1224/focused.xml) 26/26，通过[日志](../../build_qa/merged-tools-1224/focused.log)核对用例。工具菜单直接或间接打开并复用的窗口从 11 个减少到 8 个。核对 F9 保存和取消、编译历史的输入与重跑、诊断双击、实体和资源、报告分页与导出、资源定位与放置撤销、切换目录保留索引。
- 从检查报告打开被检查的文件，逐项比较只读 BSP 面板与报告的 15 行、4 列数据。独立打开和合成资源检查均验证源文件不变。截图包括 [F9 专家模式](../../build_qa/merged-tools-1224/expert.png)、[编译历史](../../build_qa/merged-tools-1224/history.png)、[BSP 数据](../../build_qa/merged-tools-1224/report.png)和[资源索引](../../build_qa/merged-tools-1224/index.png)。
- [Windows 原生结果](../../build_qa/merged-tools-1224/verified.xml) 5/5。包含一项与离屏重复的报告跳转测试。旧设置选 OpenGL 时，地图、F5 和返回地图在 [日志](../../build_qa/merged-tools-1224/verified.log) 中均为 Vulkan，显卡为 NVIDIA GeForce RTX 5070。另测 BSP 实体右键查看。中文、英文、俄文、日文、韩文的界面布局检查通过。调整俄文输入区和日文 QA 标签后，[布局记录](../../build_qa/merged-tools-1224/verified-audit/layout.txt)中对应的滚动或宽度提示已消失。
- [启动检查](../../build_qa/merged-tools-1224/smoke.log)返回 0。测试目录没有旧 Godot 预览目录或 Qt OpenGL、ANGLE、软件 OpenGL 运行库。四份翻译 JSON 可解析。

## 复现

在仓库根目录使用[构建脚本](../../build_qa/merged-tools-1224/build.cmd)与[测试源范围](../../build_qa/merged-tools-1224/focus.cmake)。只构建 gams 和 gams_ui_tests 及依赖。完整过滤条件见[专项脚本](../../build_qa/merged-tools-1224/run.ps1)和[原生脚本](../../build_qa/merged-tools-1224/windows.ps1)。[初次构建日志](../../build_qa/merged-tools-1224/initial.log)和[最后构建日志](../../build_qa/merged-tools-1224/labels.log)均保留。

```powershell
$b = 'build_qa/merged-tools-1224'
& "$b/build.cmd"
powershell -NoProfile -ExecutionPolicy Bypass -File "$b/windows.ps1" -name verified
powershell -NoProfile -ExecutionPolicy Bypass -File "$b/run.ps1" -name focused
Start-Process -FilePath "$b/gams.exe" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 复测与边界

[首轮 16 项通过](../../build_qa/merged-tools-1224/first.log)。扩大报告测试后，[导出测试停在选文件对话框](../../build_qa/merged-tools-1224/combined.log)，已停止该测试进程。旧测试点击页面第一个按钮，新布局下该按钮打开 BSP。五处测试已按 exportQa 定位，重新运行全部通过。最小样例由 fixture::lightStyleFacesBsp() 生成。用 [隐藏窗口启动](../../build_qa/merged-tools-1224/native.ps1) 时，[首次原生检查](../../build_qa/merged-tools-1224/native.log)有一项未读取到首帧日志。用 Windows 平台直接运行原生测试，[调整标签前](../../build_qa/merged-tools-1224/windows.log)和调整后均通过，保留原断言。

未运行全量回归，未测试真实地图、外部编译器、游戏、HLDS 或 x86。无性能估算，未打包或发布。可选的旧预览实验保留在单独测试目标中，未执行。

## 清理

保留构建脚本、日志、截图、测试工具和可运行测试版。清理前逐项核对文件路径、重解析点、大小、修改时间和占用情况。

按[清单](../../build_qa/merged-tools-1224/cleanup.csv)移除 445 个本轮生成的编译中间文件、临时测试副本和构建缓存，合计 507,513,956 字节。F 盘可用空间实测增加 508,293,120 字节（484.7 MiB），[清理核验](../../build_qa/merged-tools-1224/cleanup-result.txt)显示清单剩余 0 项。清理后再次检查启动成功。
