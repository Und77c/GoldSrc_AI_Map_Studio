# 历史文件清理与编辑入口整合 · 2026-12-24

## 基线和环境

工作区提交为 7db42e62d401755d770c04081c6d0035a4218d2c。开始时有 318 个修改、39 个删除、22 个未跟踪文件，暂存区为空。[原始状态](../../build_qa/sweep-1224/status.txt) 和 [变更统计](../../build_qa/sweep-1224/diffstat.txt) 已保留。Git 仅对本次命令指定工作目录为安全目录。

Windows x64，MSVC 2022，Qt 6 Widgets，CMake + Ninja，Release。只构建 [sweep-1224](../../build_qa/sweep-1224/gams.exe) 测试版。关闭视口对照、故障注入和 QA 跟踪。主程序 SHA-256 为 cdb730c8ac05692c7bac7ca6b91d7c62574e658ecbdbb3566385d6a60ab8fff0。

## 第一轮

[退役目录清单](../../build_qa/sweep-1224/removed.csv) 记录 1,836 个 DLL 和 1,980 个 Godot 文件。删除前逐个检查实际路径、链接、使用范围和 SHA-256。DLL 对照保留的 refine-1224，Godot 对照 Git 版本 7db42e6 并允许换行格式差异。二次检查还确认 guide-conflicts 根层旧版已清理，extreme1217 的 vPreviousDll 只有与 .deps 相同的旧备份。其他目录中的旧程序、对照构建、源码快照、发布资料、独有文件和工具依赖按用途保留。没有整体删除工作区。无法读取的历史目录未纳入清理。

去掉两个转发接口，四套翻译各去掉 13 条确认废弃的文案，修正历史文档中的 8 个旧预览器引用和 1 个失效的历史包链接。其他疑似未用的翻译可能来自动态字段，继续保留。

## 第二轮

- 编辑器固体操作和测试共用 BrushSelection。测距测试直接执行两次点选。F5 和线性碰撞对照共用 movePlayer，保留线性与分块两种输入。
- 地图助手和实体管理共用检查与修复流程。地图与工程索引在一个面板内切换，独立文件夹、BSP 和快照保持固定范围。
- [修复前的合成复现](../../build_qa/sweep-1224/before.log) 证明 F4 副本缺失自制天空盒路径。保存成功后按目标 MAP 记录当前天空盒的本地目录，涵盖另存为、F4 和审阅保存。测试检查副本路径、原地图路径、无关地图隔离和模拟编译的六张图片。未在另一台电脑测试路径迁移。
- 合成 WAD 在名称、长度、时间戳不变的情况下修改一个像素。手动刷新后图像改变，换包、删除、恢复、独立 WAD 和地图调色板联动通过。没有更改日常缓存复用规则。未验证文件系统自动监控或游戏内画面。
- [旧版对照](../../build_qa/sweep-1224/baseline.log) 和 [首次几何测试](../../build_qa/sweep-1224/geometry.log) 同样有两项失败。[空追加测试](../../build_qa/sweep-1224/append-before.log) 复现无内容时多写换行。现在先校验实体，再原样返回空追加结果。测距样例按当前标记半径放置近角，保留原始距离断言。
- 启动脚本校验选择文件和真正的可执行文件。修正前会接受同名文件夹。[修正前](../../build_qa/sweep-1224/launcher-before.log) 和 [修正后](../../build_qa/sweep-1224/launcher.log) 结果均保留。新构建直启通过后，将本地 active-editor.txt 从 refine-1224 改为 sweep-1224。[启动记录](../../build_qa/sweep-1224/smoke.log) 包含脚本实际路径与退出码。

## 专项命令和实测

在项目根目录执行 build_qa/sweep-1224/build.cmd gams gams_tests gams_ui_tests。[构建脚本](../../build_qa/sweep-1224/build.cmd) 和 [目标清单](../../build_qa/sweep-1224/focus.cmake) 可复用。保留 [最终构建日志](../../build_qa/sweep-1224/final-build.log)。使用合成 MAP、固定样例和模拟编译器。每份日志靠前位置以 Note: Google Test filter 标明完整过滤条件。

| 命令或测试组 | 实测通过 |
| --- | --- |
| [核心、适配器、资源和修复](../../build_qa/sweep-1224/unit-final.log) | 9/9 |
| [界面、天空盒、WAD、检查和索引](../../build_qa/sweep-1224/ui-final.log) | 20/20 |
| [变换、测距、碰撞和曲线](../../build_qa/sweep-1224/geometry-final.log) | 27/27 |
| [Windows 原生 Vulkan 与旧设置](../../build_qa/sweep-1224/vk-final.log) | 2/2，RTX 5070，MAP 与 F5 实测 Vulkan |
| python -B tests/integration/launcher.py | 1/1 |
| Start-GAMS.cmd --print-path 和 Start-GAMS.cmd --smoke-test | 均返回 0 |

复现测试可在 PowerShell 中运行以下命令。单元测试使用 gams_tests，界面、几何及原生验证使用 gams_ui_tests。

~~~powershell
$qa = 'build_qa/sweep-1224'
foreach ($name in 'unit-final','ui-final','geometry-final','vk-final') {
    $filter = (Select-String -Path "$qa/$name.log" -Pattern '^Note: Google Test filter = ' | Select-Object -First 1).Line -replace '^Note: Google Test filter = ', ''
    if (-not $filter) { throw "Missing test filter for $name" }
    $suite = if ($name -eq 'unit-final') { 'gams_tests' } else { 'gams_ui_tests' }
    $platform = if ($name -eq 'vk-final') { 'windows' } else { 'offscreen' }
    powershell -NoProfile -ExecutionPolicy Bypass -File "$qa/run.ps1" $filter "repeat-$name" $suite $platform
}
~~~

未运行全量回归、真实地图编译、游戏、HLDS、x86 验证或发布打包。未量化性能提升。

## 清理核验

[首批历史文件](../../build_qa/sweep-1224/removed.csv) 和 [补充清理及本轮中间文件](../../build_qa/sweep-1224/cleaned.csv) 均逐项记录路径、字节数、SHA-256 和类型。复查 4,286 个路径均已移除。按删除前文件长度实测，历史残留共 3,829 个文件、2,807,157,198 字节，约 2.61 GiB。本轮另移除 457 个编译和测试中间文件、593,027,619 字节，约 565.56 MiB。合计约 3.17 GiB，未测磁盘可用空间净变化。

保留测试版、模拟工具、运行依赖、日志、XML、截图和复现脚本。旧 OpenGL 模块中仍有 35 个被同目录的程序或库引用，未删除。旧预览器测试工具、独立构建、历史源码快照及非相同的 viewer.gd 继续保留。清理后再次执行启动脚本，路径仍为 sweep-1224，冒烟测试返回 0。测试版目录无 Qt6OpenGL 或 Qt6OpenGLWidgets DLL。
