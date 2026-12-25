# 2026-12-24 · 2D 方向键移动全部选中对象

## 复现与修复

在 [7db42e6 加本地改动](../../build_qa/entity-arrows-1224/baseline.txt) 上，用 Qt 测试事件在顶视图点选出生点，再对两个点实体做 Ctrl 多选。两种情况下窗口焦点都在顶视图，但按 → 未产生编辑。[修复前两项均失败](../../build_qa/entity-arrows-1224/before/result.log)。

单点受默认关闭的顶点微调选项限制，多点选区没有单一实体编号。改为选择工具直接处理点、固体和两者的组合。按键只发给有焦点的 2D 视图。纯点选区在写入前逐一检查目标坐标，用一次编辑更新全部原点，保留其他轴的数字。混选复用原有整体平移。[本轮差异](../../build_qa/entity-arrows-1224/changes.diff)和[专项测试源码](../../tests/integration/brush_selection.cpp)可查。

## 验证命令

Windows x64、C++20、Qt 6 Widgets、MSVC 2022、CMake Ninja Release、GoogleTest。仅生成合成数据。项目根目录下用[构建脚本](../../build_qa/entity-arrows-1224/build.cmd)、[目标配置](../../build_qa/entity-arrows-1224/focus.cmake)和[过滤脚本](../../build_qa/entity-arrows-1224/check.ps1)复现。重复测试时改用新的 Tag。

```powershell
$b = 'build_qa/entity-arrows-1224'
& "$b/build.cmd"
& "$b/check.ps1" -Tag final100 -Scale 1
& "$b/check.ps1" -Tag final150 -Scale 1.5
Start-Process -FilePath "$b/gams.exe" -WindowStyle Hidden -ArgumentList '--smoke-test' -Wait -PassThru
```

## 实测与范围

- [100% 缩放](../../build_qa/entity-arrows-1224/final100/result.log)与 [150% 缩放](../../build_qa/entity-arrows-1224/final150/result.log)各通过 11/11。点选出生点后在三个 2D 平面移动，关闭顶点选项仍生效。X 从 -13 贴到 0，Z 原文 17.125000 保留。点击双固体门后向上移动，选中部分上边从 527 贴到 528。
- 灯光和 info_target 单独多选或加选世界固体，按两次 →，X 从 (-61, 61) 到 (-58, 64) 再到 (-42, 80)，撤销两次恢复原始字节。另检查关闭吸附、越界拒绝、空选区、3D 视图、数字键、顶点微调、混选拖动和 2,048 个固体连按。
- [100% XML](../../build_qa/entity-arrows-1224/final100/result.xml)和 [150% XML](../../build_qa/entity-arrows-1224/final150/result.xml)均确认旧 OpenGL 偏好下使用 Vulkan，NVIDIA GeForce RTX 5070，直接呈现标志 1。[测试版](../../build_qa/entity-arrows-1224/gams.exe)的[启动检查](../../build_qa/entity-arrows-1224/smoke.log)退出码 0。
- 四份语言 JSON 可解析且含新选项。[编译日志](../../build_qa/entity-arrows-1224/build.log)保留既有的局部变量遮蔽及 Qt 部署缺少 .deps/translations/catalogs.json 的提示。未逐语言检查界面。未接入物理键盘、真实地图、游戏或服务器，未测帧率，未做完整回归、打包或替换主程序。

## 清理

按[清单](../../build_qa/entity-arrows-1224/cleanup.csv)核对路径、大小及使用状态后，删除本轮 451 个编译中间文件、临时副本和缓存，共 478,321,387 字节（456.16 MiB）。[清理后启动检查](../../build_qa/entity-arrows-1224/post-clean.log)退出码 0。Git 差异检查通过，活动版本仍为 sweep-1224。
