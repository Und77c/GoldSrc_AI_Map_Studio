# 实体关联图复制快捷键专项验证

2026-12-23 · 基线 `7db42e6`。Windows x64、MSVC 2022、CMake Ninja Release、Qt 6.8.1、GoogleTest 1.15.2。仅使用合成房间和内存草稿，临时设置独立于日常配置。

## 复现与修复

从地图打开关联图，在对话框刚出现时按 Ctrl 选中按钮、定时器和门，立即按 Ctrl+C、Ctrl+V。预期看到复制了 3 个实体的提示，随后弹出坐标框，确认后只增加一步历史。另一个用例在尚未复制时按 Ctrl+V，预期提示先复制实体。

在 [Board](../../apps/desktop/entity_graph.cpp) 收到按键前，Qt 会先匹配快捷键。窗口刚打开时，地图视口的 [copyBrush 和 pasteBrush](../../apps/desktop/map_editor.cpp) 仍可能匹配。开启 `qt.gui.shortcutmap.debug` 后，失败轮次记录了下列分派，三实体用例的草稿修订号停在 8，预期为 9。

```text
Ctrl+C → QAction copyBrush
Ctrl+V → QAction pasteBrush
```

画布在 `ShortcutOverride` 阶段接收自己处理的三个组合键。卡片的按键也可传递到画布。实际操作仍在原来的按键处理函数中执行，保留只读、拖动、自动重复和外部修改检查。未加等待时间。

[测试](../../tests/integration/entity_graph_create.cpp) 增加画布和卡片对 Ctrl+C、Ctrl+V、Ctrl+D 的响应检查，同时检查无修饰键、额外 Shift 和 Ctrl+Z。原有用例保留组内连线、坐标、撤销、重做及外部修改断言，另核对复制成功和空剪贴板的即时提示。

## 实测

每轮运行 `EntityGraphCopy.*` 的 4 项用例。表中分派次数只统计日志里实际发给 `copyBrush`、`pasteBrush` 和 `duplicateBrush` 的事件，不计快捷键注册。

| 条件 | 轮数 | 通过次数 / 执行次数 | 发给地图的次数 |
| --- | ---: | ---: | ---: |
| 修改前，Windows 100% | 5 | 10 / 20 | 5 |
| 修改后，Windows 100% | 20 | 80 / 80 | 0 |
| 修改后，Windows 150% | 10 | 40 / 40 | 0 |
| 修改前，离屏 100% | 3 | 3 / 12 | 9 |
| 修改后，离屏 100% | 20 | 80 / 80 | 0 |
| 修改后，离屏 150% | 10 | 40 / 40 | 0 |

修改后先按原轮数复测，再追加到表中的总轮数。Windows 修改前的 5 次误分派均为首次空剪贴板粘贴。离屏修改前每轮多出现一次复制和一次粘贴误分派。另单独运行复制快照、框选粘贴和搜索框编辑检查，3 项均通过。主程序 `--smoke-test` 返回 0。

## 复现命令

在 MSVC x64 开发环境使用已配置的项目 Qt、Vulkan 头文件、qsb 和 GoogleTest。此次用本地 `focus.cmake` 将测试目标的源文件限定为 `desktop.cpp` 和 `entity_graph_create.cpp`，不改变主程序构建。Windows 使用原生控件，离屏仅检查交互与数据。

```powershell
$b = 'build_qa/graph-copy-1223'
& "$b/build.cmd"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:QT_LOGGING_RULES = 'qt.gui.shortcutmap.debug=true'
foreach ($platform in 'windows','offscreen') {
    $env:QT_QPA_PLATFORM = $platform
    foreach ($scale in '1','1.5') {
        $env:QT_SCALE_FACTOR = $scale
        $rounds = if ($scale -eq '1') { 20 } else { 10 }
        & "$b/gams_ui_tests.exe" '--gtest_filter=EntityGraphCopy.*' "--gtest_repeat=$rounds"
    }
}
```

本机 `build_qa/graph-copy-1223` 保留 `results.json`、各轮日志、测试版及命令。GoogleTest 重复运行的 XML 仅反映末轮，总数按完整日志逐项统计。

## 未验证

Beta 25 发布时的日志没有快捷键分派详情，无法逐次确认当时每个失败的原因。此次已复现并修复快捷键冲突。未测 x86、真实地图、游戏或 HLDS，未运行全量回归，未估算性能变化。
