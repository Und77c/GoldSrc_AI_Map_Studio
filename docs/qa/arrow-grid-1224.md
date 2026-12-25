# 2026-12-24 · 2D 方向键贴网格专项

按键使用普通 ↑ ↓ ← →。目录沿用需求更正前的工作区名，交付版本没有为数字键添加移动绑定。

## 条件和复现

- 以 `7db42e6` 和[已有本地改动](../../build_qa/keypad-grid-1224/baseline.txt)为基线。[本轮差异](../../build_qa/keypad-grid-1224/changes.diff)记录四个已有文件的改动。[测试源码](../../tests/integration/brush_selection.cpp)仅构造合成数据。
- Windows x64、MSVC 2022、C++20、Qt 6 Widgets、GoogleTest、Release。用[构建脚本](../../build_qa/keypad-grid-1224/build.cmd)和[专项配置](../../build_qa/keypad-grid-1224/focus.cmake)缩小测试编译范围，[验证脚本](../../build_qa/keypad-grid-1224/check.ps1)限定六项用例。复测时为 Tag 换用新名称。
- 在项目根目录执行以下 PowerShell 命令。测试程序由脚本设置独立的临时路径和显示缩放。

```powershell
$b = 'build_qa/keypad-grid-1224'
& "$b/build.cmd"
& "$b/check.ps1" -Tag arrows100 -Scale 1
& "$b/check.ps1" -Tag arrows150 -Scale 1.5
Start-Process -FilePath "$b/gams.exe" -WindowStyle Hidden -ArgumentList '--smoke-test' -Wait -PassThru
```

## 实测

- 向测试目标单独链接本轮改动前的 map_editor.cpp 副本，复查[旧版拖动线框检查](../../build_qa/keypad-grid-1224/oldpixel/result.log)。默认三轴使画面出现额外颜色。仅在该像素测试内关闭移动轴，再按原断言比较。原固定步长测试明确关闭选区吸附。两项设置均未改变产品默认值。
- 用上述旧代码与最终测试做[方向键基线](../../build_qa/keypad-grid-1224/arrow-red/result.log)，三个贴线用例失败，其余三个通过。网格 16 时原来按 ↑ 把上边从 527 移到 543。
- 最终版在 [100%](../../build_qa/keypad-grid-1224/arrows100/result.log) 和 [150%](../../build_qa/keypad-grid-1224/arrows150/result.log) 各通过 6/6 项。双固体门的上边依次到 528、544。检查三个投影平面、正负坐标、8 和 16 两种网格、间距、非移动轴、属性、撤销和长按。空选区、3D 视图、数字键及 Shift+↑ 不触发固体贴线移动。[初始选区](../../build_qa/keypad-grid-1224/arrows100/before.png)和[上下各步完成后再向右对齐](../../build_qa/keypad-grid-1224/arrows100/aligned.png)可比对选区左下角从 (-1480, 495) 到 (-1472, 496)。
- 2,048 个合成固体同时选中，在首个后台移动提交前连续追加两次 →。右边缘从 19 开始，按三次后全部到 64，Y、Z 不变。此项验证移动结果，未测帧率或延迟。
- 保存旧 opengl 偏好后，两档均记录 Vulkan、NVIDIA GeForce RTX 5070 和直接呈现标志 1，见 [100% XML](../../build_qa/keypad-grid-1224/arrows100/result.xml) 和 [150% XML](../../build_qa/keypad-grid-1224/arrows150/result.xml)。[测试版](../../build_qa/keypad-grid-1224/gams.exe)的[启动检查](../../build_qa/keypad-grid-1224/smoke.log)退出码为 0。
- [最终编译日志](../../build_qa/keypad-grid-1224/arrows.log)包含已有的局部名称遮蔽警告及 Qt 部署时缺少 `.deps/translations/catalogs.json` 的提示。未验证 Qt 自带对话框的翻译。未用物理键盘、真实地图、游戏或服务器，未跑完整回归，未更换活动主程序或打包。

## 清理

按[逐文件清单](../../build_qa/keypad-grid-1224/cleanup.csv)核对路径、文件大小和占用情况，删除本轮 456 个中间文件、重复截图和缓存，合计 496,125,142 字节（473.14 MiB）。保留可运行测试版、专项测试程序和报告证据。[清理后启动检查](../../build_qa/keypad-grid-1224/post-clean.log)退出码为 0。Git 差异检查通过，活动版本仍为 `sweep-1224`。
