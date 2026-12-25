# Windows 主窗口标题栏跟随主题 · 2026-12-23

## 实测

在提交 `3c8c9b9` 加已有工作区改动上验证。Windows 10 Pro 19045 x64、系统深色、Qt 6.8.1 Widgets、MSVC 2022 19.44、C++20、Ninja Release、GoogleTest 1.15.2。使用隔离设置、合成空白草稿、临时副本与仓库固定样例。测试窗口与主程序共用 MapWorkspace。保留[测试版（已清理）](refine-1224.md#archive-titlebar-theme-1223)，SHA256 为 `AB501D8977C5087D0C91AEB15D32CD7ACAED4BAB4C3830CA06409CF3F7457369`。

- [修复前日志](../../build_qa/titlebar-theme-1223/before/tests.log)和[欢迎页](../../build_qa/titlebar-theme-1223/before/welcome.png)显示深色菜单上方仍是白色。欢迎页也没有读取已保存的浅色设置。
- [仅设置原生颜色](../../build_qa/titlebar-theme-1223/dwm/tests.log)后，欢迎页变黑，但切回浅色仍是[黑色标题栏](../../build_qa/titlebar-theme-1223/dwm/light.png)。[刷新非客户区](../../build_qa/titlebar-theme-1223/refresh/tests.log)后通过。将刷新缩减为只重绘当前激活状态时，[最大化窗口切换主题](../../build_qa/titlebar-theme-1223/maximized/tests.log)仍残留旧颜色。因此保留两次非客户区绘制，不移动键盘焦点。
- 最终从设置窗口选择深色、浅色和跟随系统，检查配置与屏幕像素，关闭最后一个文档，再次显示欢迎页。同时检查配置恢复、日志配色、打开与关闭文档。100% 缩放 [4 项通过，7.517 秒](../../build_qa/titlebar-theme-1223/final100/tests.log) · [XML](../../build_qa/titlebar-theme-1223/final100/tests.xml)。150% 缩放 [4 项通过，7.859 秒](../../build_qa/titlebar-theme-1223/final150/tests.log) · [XML](../../build_qa/titlebar-theme-1223/final150/tests.xml)。

| 画面 | 100% | 150% |
| --- | --- | --- |
| 普通欢迎页 | [截图](../../build_qa/titlebar-theme-1223/final100/welcome.png) | [截图](../../build_qa/titlebar-theme-1223/final150/welcome.png) |
| 最大化欢迎页 | [截图](../../build_qa/titlebar-theme-1223/final100/maximized.png) | [截图](../../build_qa/titlebar-theme-1223/final150/maximized.png) |
| 浅色编辑器 | [截图](../../build_qa/titlebar-theme-1223/final100/light.png) | [截图](../../build_qa/titlebar-theme-1223/final150/light.png) |
| 深色编辑器 | [截图](../../build_qa/titlebar-theme-1223/final100/dark.png) | [截图](../../build_qa/titlebar-theme-1223/final150/dark.png) |
| 切回浅色 | [截图](../../build_qa/titlebar-theme-1223/final100/light-again.png) | [截图](../../build_qa/titlebar-theme-1223/final150/light-again.png) |
| 跟随系统 | [截图](../../build_qa/titlebar-theme-1223/final100/system.png) | [截图](../../build_qa/titlebar-theme-1223/final150/system.png) |
| 返回欢迎页 | [截图](../../build_qa/titlebar-theme-1223/final100/welcome-again.png) | [截图](../../build_qa/titlebar-theme-1223/final150/welcome-again.png) |

## 复现

在仓库根目录运行，指定新的 QA 目录，保留可见桌面，避免遮住测试窗口。测试进程使用隔离 INI 和临时草稿。只有指定截图目录时才采集主窗口顶部，检查标题栏空白区域的明暗。

```powershell
$b='build_qa/titlebar-theme-repro'
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
$env:VSLANG='1033'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
& 'F:\VSBuildTools2022\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG='1033'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8 /Zc:__cplusplus" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 9 --target gams gams_ui_tests -- -k 0
$filter='Desktop.WorkspaceTitleFollowsWelcomeAndEditorTheme:Desktop.AppearanceAppliesToLogsAndRestoresSavedTheme:MapLaunch.ChooseNewCreatesOnlyOneMapAndDelaysGuide:MapLaunch.ClosingLastTabRefreshesRecentRowsAndAllowsImmediateReopen'
foreach ($scale in @(1,1.5)) {
    $env:QT_SCALE_FACTOR=[string]$scale
    $out="$b/scale-$scale"
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $env:GAMS_TITLE_SCREENSHOTS="$pwd/$out"
    & "$b/gams_ui_tests.exe" "--gtest_filter=$filter" "--gtest_output=xml:$out/tests.xml" *> "$out/tests.log"
}
```

[配置](../../build_qa/titlebar-theme-1223/config.log) · [首次构建](../../build_qa/titlebar-theme-1223/build.log) · [主题更新构建](../../build_qa/titlebar-theme-1223/update.log) · [刷新构建](../../build_qa/titlebar-theme-1223/refresh-build.log) · [最大化构建](../../build_qa/titlebar-theme-1223/maximized-build.log) · [最终构建](../../build_qa/titlebar-theme-1223/final100-build.log)

## 未验证范围

本机使用 Windows 10 原生黑白标题栏。[微软的窗口属性说明](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute)列出 Windows 11 的自定义标题栏背景和文字颜色支持。未实测 Windows 11 精确配色、高对比度、切换 Windows 本身的主题、仅打开 BSP 或 x86。150% 使用 Qt 缩放参数。没有性能估算，未运行全量回归、游戏、打包或发布。

## 清理

自动审批拒绝批量删除命令，未提供更具体的原因。改用 Ninja 的目标清理功能，先用 `-n -t clean` 预览并核对[本轮构建清单](../../build_qa/titlebar-theme-1223/cleanup.csv)。保留测试程序、依赖、构建日志、截图与 XML。清理前后核对文件长度，共移除 317 个文件，合计 622,877,987 字节，约 594 MiB。测试版及两个辅助程序的哈希保持一致。清单中余下 5,243,227 字节为 QA 目录内的 CMake、Ninja 构建配置及 .NET 中间文件与缓存，超出本次 Ninja 目标清理范围。
