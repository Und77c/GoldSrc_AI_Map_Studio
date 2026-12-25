# 实体关联图检查与模拟专项 · 2026-12-24

基线为 `7db42e6` 加工作区已有改动。[原状态](../../build_qa/graph-tools-1224/baseline.txt)和[关联图原差异](../../build_qa/graph-tools-1224/before.diff)保留。仅使用项目的合成房间、内存草稿、临时设置与临时仓库。Windows x64、MSVC 2022、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。

## 从哪里开始

在 MAP 或实体仓库打开关联图，点「检查与模拟」。四页工具共用右侧空间。点击当前实体更换起点。操作细节见[桌面说明](../../apps/desktop/README.md#检查与模拟)。

![检查全图，列出隐藏的缺失目标和动态名称](graph-tools-1224-check.png)

![分支回路在 0.5 秒停止，灯仍在 1 秒和 3 秒收到信号](graph-tools-1224-preview.png)

![追踪到指定实体的最短静态路径](graph-tools-1224-route.png)

![折叠两个成员，保留外部连线和小地图](graph-tools-1224-organize.png)

## 实测

[专项用例](../../tests/integration/entity_graph_create.cpp)覆盖筛选外问题、忽略与恢复、未知条件、重复定时输出、回路、播放暂停和跳转、路径与实体列表、动态和删除引用、2048 个事件上限、分组折叠和撤销重做、重开布局、仓库成员重映射、重叠连线只修改选中字段。另检查关联高亮、简化线命中、总览缩放与框选。两个缩放档使用同一份[测试版](../../build_qa/graph-tools-1224/gams.exe)，SHA256 为 `C9C31D964D4573CEC2F8905F7B285DD997E360C133969B8400B746BD1193A069`。

| Windows 缩放 | 结果 | 用时 | 证据 |
| --- | --- | --- | --- |
| 100% | 18/18 | 7.014 秒 | [日志](../../build_qa/graph-tools-1224/validated100.log) · [XML](../../build_qa/graph-tools-1224/validated100.xml) |
| 150% | 18/18 | 7.574 秒 | [日志](../../build_qa/graph-tools-1224/validated150.log) · [XML](../../build_qa/graph-tools-1224/validated150.xml) · [检查页](../../build_qa/graph-tools-1224/validated150/graph-check.png) |

[离屏首轮](../../build_qa/graph-tools-1224/check.log)和[原生首轮](../../build_qa/graph-tools-1224/native.log)各 5/5。离屏字体显示方框，改在原生窗口检查。发现重叠线遮挡时间标签，改为最后绘制并合并重复时间。[增加树形列表后的失败轮](../../build_qa/graph-tools-1224/final100.log)为 17/18。[当时构建](../../build_qa/graph-tools-1224/final100-build.log)只重编了测试，Ninja 的本地化头文件前缀与编译器输出不匹配。独立 [focus.cmake](../../build_qa/graph-tools-1224/focus.cmake) 给四个使用布局的编译单元补上显式依赖，[构建日志](../../build_qa/graph-tools-1224/validated100-build.log)确认重新编译并链接，随后得到上表结果。项目通用构建配置未修改。既有 editor_window.cpp 局部变量遮蔽警告仍在，Qt 部署工具提示缺少 translations/catalogs.json。应用内英、日、韩、俄 JSON 各 54 项新增键已查唯一、非空及占位符一致性。

## 复现

在项目根目录执行下列 PowerShell。使用[本次构建脚本](../../build_qa/graph-tools-1224/build.cmd)，另建独立目录以保留已有证据。

```powershell
$b='build_qa/graph-tools-repeat'
New-Item -ItemType Directory "$b/tmp"
Copy-Item build_qa/graph-tools-1224/focus.cmake $b
(Get-Content -Raw build_qa/graph-tools-1224/build.cmd).Replace('graph-tools-1224','graph-tools-repeat') | Set-Content -Encoding ascii "$b/build.cmd"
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
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityGraphTools.*:EntityGraphLayoutCore.*:EntityGraphHighlight.*:EntityGraphLayout.*:EntityGraphSaveCore.*:EntityGraphSelect.Overview*' "--gtest_output=xml:$b/$scale.xml"
}
```

## 范围与限制

记录时间为按配置推算的信号时间。没有计入实际游戏中的状态、脚本、物体移动和帧调度。密集回路及手动重叠仍可能挡线。未估算性能提升。未实测真实地图、游戏、HLDS、其他语言排版、极大图性能及仓库完整交互。未做全量回归、打包或发布。

## 清理

保留测试版、运行依赖、测试程序、日志、截图与复现配置。清理仅限此次创建的独立目录，按[清单](../../build_qa/graph-tools-1224/cleanup.csv)核对可重建的中间文件及重复抓图。
逐个核对路径、大小和占用后移除 468 个文件，按文件长度实测合计 471,846,687 字节（449.99 MiB）。清单残留 0 项，测试版摘要未变。
