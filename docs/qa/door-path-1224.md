# MAP 门开合路径专项 · 2026-12-24

[四视图点击截图](door-path-1224-door.png) · [测试版](../../build_qa/door-path-1224/gams.exe) · [操作说明](../../apps/desktop/README.md#在-map-里看门怎么开)

原有提交 `7db42e6` 加未提交工作区。[基线](../../build_qa/door-path-1224/baseline.txt)有 376 个未暂存变动和 35 个未跟踪文件，无暂存变动。[改动前差异](../../build_qa/door-path-1224/before.diff)仅涉及本轮要修改的已有文件。保留原有启动选择。使用 Windows x64、MSVC 2022、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。仅合成数据和隔离设置。

## 实测

![在 3D 点选平移门，三个二维视图同步显示](door-path-1224-door.png)

下图是同一组门的独立预览图层，未绘制地图底图。左边向左平移，中间选中的门向右平移，右边为双向旋转门。

![3D 投影](door-path-1224-near-3d.png)
![2D 投影](door-path-1224-near-2d.png)

| Qt 缩放 | 通过 | 用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 9/9 | 926 ms | [日志](../../build_qa/door-path-1224/final100.log) · [XML](../../build_qa/door-path-1224/final100.xml) |
| 150% | 9/9 | 945 ms | [日志](../../build_qa/door-path-1224/final150.log) · [XML](../../build_qa/door-path-1224/final150.xml) · [截图](../../build_qa/door-path-1224/final150/door.png) |

- [7 项预览测试](../../tests/integration/door_preview.cpp)覆盖多门、复合门、初始打开、留边、零行程、升降、ORIGIN、双向与单向反转、隐藏、相机背后、远裁剪和小比例尺。多门场景近处显示 3 扇门共 4 个方向，3D 拉到 2000 单位或 2D 缩至 0.05 后为 0。另跑 2 项相关的 [F5 门逻辑测试](../../tests/integration/walk_entities.cpp)。
- 点击测试在真实 Qt 窗口点中合成门，读取四格截图橙色像素。3D 镜头从 240 移至 1300 单位后，3D 橙色像素归零，顶视图仍显示，隐藏实体后顶视图也归零。草稿修订号不变，无撤销记录。旧设置 `opengl` 下两轮都报告 Vulkan · NVIDIA GeForce RTX 5070。点击前直接呈现，选中后使用 Vulkan 帧和 Qt 叠加。截图通过 QWidget 获取，未单独读取直接呈现的交换链像素。
- [首次预览](../../build_qa/door-path-1224/click.log) 7/7。[新增斜向用例](../../build_qa/door-path-1224/direction.log) 5/6，315° 门的箭头水平增量为 −103.19 像素。深度裁剪交换端点，现按运动方向恢复，复测为正。开发期间曾遇到未完成类型、空实现链接和样例坐标类型错误，均已解决。[最终构建](../../build_qa/door-path-1224/verified-build.log)与[启动检查](../../build_qa/door-path-1224/smoke.log)通过。测试版 SHA256 为 `CE9C6B4AD3429664035C7E5B748AA2E1A70CBE99225A087E8EBF8404AB0C0A0B`。

## 复现

在项目根目录用 PowerShell 执行。使用[构建脚本](../../build_qa/door-path-1224/build.cmd)和[专项源文件配置](../../build_qa/door-path-1224/focus.cmake)。改用新目录以保留证据。

```powershell
$b='build_qa/door-path-repeat'
New-Item -ItemType Directory "$b/tmp"
Copy-Item build_qa/door-path-1224/focus.cmake $b
(Get-Content -Raw build_qa/door-path-1224/build.cmd).Replace('door-path-1224','door-path-repeat') | Set-Content -Encoding ascii "$b/build.cmd"
& "$b/build.cmd"
$env:QT_PLUGIN_PATH="$pwd/.deps/plugins"
$env:PATH="$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM='windows'
$env:TEMP="$pwd/$b/tmp"
$env:TMP=$env:TEMP
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd/$b/$scale"
    New-Item -ItemType Directory "$b/$scale"
    & "$b/gams_ui_tests.exe" '--gtest_filter=DoorPreview.*:WalkEntities.RotatingPanelsUseOriginBrushForMeshTexturesAndCollision:WalkEntities.ManagerSchedulesSlidingAndRotatingDoorsFromOneActivation' "--gtest_output=xml:$b/$scale.xml"
}
Start-Process -FilePath "$pwd/$b/gams.exe" -WindowStyle Hidden -Wait -ArgumentList '--smoke-test'
```

## 限制和清理

实测了预览的显示与剔除。没有估算或实测帧率与显存收益。透视图的线框可以穿墙显示。预览沿用 F5 对门的几何推算，不模拟脚本、触发或受阻。未使用真实地图、游戏、HLDS，未执行全量回归、打包或发布。

保留本轮测试版及运行依赖、测试程序、构建脚本、日志和截图。按[清单](../../build_qa/door-path-1224/cleanup.csv)在本轮新建的独立目录内核对并清理编译中间文件、临时缓存与重复截图。
逐项核对路径、大小和占用后，移除 457 个文件，按文件长度合计 475433944 字节（453.41 MiB）。清单残留 0 项。
