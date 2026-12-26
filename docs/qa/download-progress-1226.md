# 主程序更新下载进度 · 2026-12-26

## 显示和估算方式

主程序下载时，在原百分比下方显示已写入大小、更新清单中的总大小、当前下载速度与预计剩余时间。每 250 毫秒采样一次，用最近约两秒内的字节增量除以实际经过时间。速度是近期平均值。剩余字节数除以速度后向上取整到秒，按分、秒显示，超过一小时增加小时位。没有速度样本时显示「—」。重试单独采样，收到结束信号后停止刷新。

## 环境与复现

基线 `cdc7f4c` 和已有工作区改动。Windows x64、MSVC 2022、Qt 6.8.1、CMake Ninja Release、GoogleTest。使用 127.0.0.1 的临时 HTTP 服务、测试程序生成的模拟数据、独立偏好目录和合成地图。未下载正式更新，未安装或发布软件。使用[构建脚本](../../build_qa/download-progress-1226/build.cmd)、[测试源列表](../../build_qa/download-progress-1226/focus.cmake)与[界面测试脚本](../../build_qa/download-progress-1226/test.ps1)。

项目根目录下执行以下 PowerShell 命令。

```powershell
$d='build_qa/download-progress-1226'
& "$d/build.cmd" gams gams_ui_tests
& "$d/test.ps1" verified 'EditorLayoutTest.AppDownloadShowsBytesSpeedAndTimeThroughStallAndRetry:EditorLayoutTest.VerifiedAppUpdateCanRetryDownloadAndCancelRestartOnDirtyMap:EditorLayoutTest.LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks'
& "$d/test.ps1" large 'EditorLayoutTest.AppDownloadShowsBytesSpeedAndTimeThroughStallAndRetry' 1.5
```

## 实测

[构建完成](../../build_qa/download-progress-1226/verified-build.log)，保留[测试版](../../build_qa/download-progress-1226/gams.exe)。[100% 缩放](../../build_qa/download-progress-1226/verified.log)通过 3/3 项。[150% 缩放](../../build_qa/download-progress-1226/large.log)重测进度用例 1/1 通过。

- 4,000,000 字节的合成包首次发送 1,000,000 字节。进度 25%，显示 1.00 MB / 4.00 MB。两张截图均可读。[100% 截图](../../build_qa/download-progress-1226/verified/download.png) · [150% 截图](../../build_qa/download-progress-1226/large/download.png)
- 停传后速度回落至 0 B/s，剩余时间显示「—」。恢复后显示 2.00 MB 和新的时间估算。中断下载后显示失败，重试从零开始。完整数据校验通过后切换为已校验提示，未被定时刷新覆盖。
- 现有合成用例验证错误摘要下可重试，校验通过后遇到未保存地图可取消重启。多语言文本键、参数及手册链接校验通过。

## 未验证

截图中的速度来自本机分段传输，不能用于预测实际下载速度。未连接 GitHub 下载正式发行包，未验证长时间公网波动下的估算误差。没有修改编译器下载流程。未运行全量回归、打包或发布。

## 清理

根据[本轮文件清单](../../build_qa/download-progress-1226/cleanup.csv)检查路径、重解析点和文件长度。已核实删除 421 个编译中间文件和缓存，按文件长度合计 506,373,479 字节，约 482.92 MiB。保留测试版、依赖、脚本、报告引用的日志及截图。
