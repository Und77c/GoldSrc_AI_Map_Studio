# 3D 三轴移动和选中门路径 · 2026-12-24

[测试版](../../build_qa/move-axes-1224/gams.exe) · [使用说明](../../apps/desktop/README.md#用-3d-移动轴调整位置) · [新增专项测试](../../tests/integration/door_preview.cpp)

## 实测

- 在合成 MAP 中选中一扇含两块门板的门。[选中时](../../build_qa/move-axes-1224/final100/selected.png)四视图显示该门的路径，另一扇门无路径。[取消选择](../../build_qa/move-axes-1224/final100/cleared.png)后路径和三轴消失。拖 X 时两块门板位移相同，邻门保持原位。Ctrl+Z 恢复原地图字节。单选、多选、切换选区和属性窗口中的临时留边均有断言。
- 在[世界固体](../../build_qa/move-axes-1224/final100/axes-0.png)、[固体实体](../../build_qa/move-axes-1224/final100/axes-1.png)和[点光源](../../build_qa/move-axes-1224/final100/axes-2.png)上查找实际绘出的彩色箭头。分别拖动 X、Y、Z，加入垂直方向的鼠标偏移，核对仅目标坐标改变。只点不拖不提交，按 Esc 取消，松开时产生一次修改，单次撤销恢复。点实体未移动的两项坐标保留原字符串。合成场景使用缺失纹理的紫黑方格。
- [移动轴](../../build_qa/move-axes-1224/final100/move.png)在按 R 时让位给[旋转环](../../build_qa/move-axes-1224/final100/rotate.png)，按 Esc 恢复。原有旋转提交、撤销、模型与精灵移动和缩放检查通过。[3D 选项](../../build_qa/move-axes-1224/final100/option.png)默认打开，关闭和重新开启后检查设置存储值和视图。英语、日语、韩语、俄语 JSON 文件均可解析，含新设置的译文。
- 初轮在修改源文件期间构建，[旧目标文件的测试结果](../../build_qa/move-axes-1224/first/result.log)显示未选中门仍有路径、世界固体无轴。[重新编译两个实现文件](../../build_qa/move-axes-1224/build2.log)后通过。随后调整选项位置和手柄绘制顺序，补测复合门。[最终程序构建](../../build_qa/move-axes-1224/build3.log)及[最终测试构建](../../build_qa/move-axes-1224/build4.log)均成功。
- Windows x64、MSVC 2022、Release、Qt 6 Widgets。100% 缩放下 [27 项通过](../../build_qa/move-axes-1224/final100/result.log)，150% 缩放下复测门预览和新移动轴 [21 项通过](../../build_qa/move-axes-1224/final150/result.log)。旧 OpenGL 设置下仍为 Vulkan，设备为 NVIDIA GeForce RTX 5070，见 [100%](../../build_qa/move-axes-1224/final100/result.xml) 和 [150%](../../build_qa/move-axes-1224/final150/result.xml) 记录。[启动检查](../../build_qa/move-axes-1224/smoke.log)退出码 0。

## 复现与限制

工作区以 `7db42e6` 上的本地改动为起点，保留[初始状态](../../build_qa/move-axes-1224/baseline.txt)和[差异统计](../../build_qa/move-axes-1224/diff-stat.txt)。本机复现时可把[构建脚本](../../build_qa/move-axes-1224/build.cmd)、[专项配置](../../build_qa/move-axes-1224/focus.cmake)与[测试脚本](../../build_qa/move-axes-1224/check.ps1)复制到项目内新的 build_qa 子目录，修改 build.cmd 中的目录名。从仓库根目录执行，目录变量改为新位置。

```powershell
$b = 'build_qa/move-axes-1224'
[void][IO.Directory]::CreateDirectory("$pwd/$b/tmp")
& "$b/build.cmd"
& "$b/check.ps1" -Tag final100
& "$b/check.ps1" -Tag final150 -Scale 1.5 -Filter 'MoveAxes.*:DoorPreview.*'
& "$b/gams.exe" --smoke-test
```

Qt 部署工具报告缺少 `.deps/translations/catalogs.json`，应用自带中文和新增设置实测正常。设备记录显示选中时使用 Vulkan 合成显示，直接呈现分支已接入手柄绘制，本轮未独立验证其呈现效果。多个纯点实体的框选不显示共用移动轴。未使用真实地图或启动游戏，未做性能压测、全量回归、打包或发布，默认启动版本未更改。

## 清理

按[本轮清单](../../build_qa/move-axes-1224/cleanup.csv)核对路径和占用情况。移除了 469 个编译中间文件、临时副本、重复截图、空错误日志和缓存，合计 506,931,346 字节（483.45 MiB）。保留测试版和必要运行依赖、脚本、截图、测量记录及日志。[清理后启动复查](../../build_qa/move-axes-1224/post-clean.log)退出码 0。
