# 旧入口清理、启动选择与共享功能专项记录

基线为 `7db42e62d401755d770c04081c6d0035a4218d2c`，暂存区为空，开始时有 142 个修改、39 个删除、16 个未跟踪文件。保留既有变更。Windows x64，MSVC 2022，Qt 6.8.1，GoogleTest，Ninja Release。独立目录 [build_qa/consolidate-1224](../../build_qa/consolidate-1224/build.cmd)。

## 第一轮

启动器不再比较五个目录的修改时间。通过指定目录名选择已验证测试版，缺省使用编辑器预设。用临时目录验证默认、指定、缺失和不合法选择。初版未处理缺少末尾换行的路径，修正后通过。见[脚本](../../tests/integration/launcher.py)、[首次记录](../../build_qa/consolidate-1224/launcher.log)和[复测](../../build_qa/consolidate-1224/launcher2.log)。

在原脚本搜索的五个输出目录中逐项核对 Godot 文件，60 份文件忽略换行后与 HEAD 对应文件完全一致。另有 5 个专用静态库及 2 个预览测试程序。文件路径和 SHA-256 见[残留清单](../../build_qa/consolidate-1224/legacy.csv)。对原目录中的程序执行 `dumpbin /dependents`，部分历史测试和对照程序仍使用 Qt OpenGL，保留其 DLL、历史程序和发布包。[依赖记录](../../build_qa/consolidate-1224/old-dependencies.log)

## WAD 复现

在修改实现前增强两个合成测试。先开 Shift+T 的 WAD 页，再切回地图纹理添加、取消或删除。旧版新增后实际 0 条，预期 1 条。删除 MY_TILE 后仍能匹配该项。[失败日志](../../build_qa/consolidate-1224/red.log)和[复现源码](../../tests/integration/editor_materials.cpp)。

第一次修正后，地图增删纹理包或移除最后一个包会重置详情页，清掉旧图、调色板和提示。能复用时共用缓存，淘汰后核对摘要。[首次修复验证](../../build_qa/consolidate-1224/wad.log)中 21 项通过。

进一步复现了手动重载的问题。将合成 terrain.wad 中的 GAMS_RELAY 从 128×96 替换为 32×16，点击 WAD 页的「重新加载」。旧实现地图模型和原图仍为 128×96，移走文件后列表还剩 2 行，见[失败记录](../../build_qa/consolidate-1224/manualred.log)。现在当前地图包走 Window::syncEditorWads(true)，模型和原图均为 32×16。移走后列表为 0 且地图不再持有该纹理，放回后再次点击恢复到 128×96。单独预览其他包时沿用独立重载和读取失败保护。

## 两轮变更的边界

1. 删除旧道路贴合、保形合并、图片导入捷径、无效预览开关、曲线写入和单实体删除包装等。保留雕刻内部拼合、普通合并和顶点对接。随已删除的接口撤下原有专用测试，保留现行操作的断言，补查无效选区。图片导入测试改走实际对话框。检查应用、服务、核心、测试和构建目标后，旧合并动作名只出现在验证入口不存在的断言中。
2. F2、选择本地编译器、更新时校验共用四阶段探测。保留逐阶段报告、手动指定工具和发布版本限制。合并地图助手重复按钮、检查输入与排序。保留暂停练习的继续按钮、详细报告和门链定位。浏览器、视口和编译共用天空盒查找规则。显式目录缺面时不从其他包补齐。
3. 过程中遇到暂停练习失效后隐藏按钮仍保留旧文字的问题，补清空并检查可见性。[中间测试](../../build_qa/consolidate-1224/second-ui.log)与[修正后结果](../../build_qa/consolidate-1224/shared.log)。修改拾取接口后，增量构建曾链接到旧测试对象。[链接日志](../../build_qa/consolidate-1224/final-build.log)记录该问题。已为本次构建显式补上头文件依赖，重编后[链接成功](../../build_qa/consolidate-1224/verified-build.log)。

## 最终专项验证

从仓库根目录执行。下列命令中 $b 为 build_qa/consolidate-1224，构建只选择[专项测试源](../../build_qa/consolidate-1224/focus.cmake)。测试使用合成地图、固定测试纹理、临时目录和模拟编译器。UI 脚本记录了精确筛选条件。没有将中间轮次重复计入最终通过数。

| 命令 | 实测结果 |
| --- | --- |
| `& "$b/build.cmd" gams_ui_tests gams_tests gams_update_tests gams` | x64 测试版生成，视口对照构建关闭 |
| `powershell -NoProfile -ExecutionPolicy Bypass -File "$b/run.ps1" -name verified` | [离屏界面专项](../../build_qa/consolidate-1224/run.ps1) [72/72 通过](../../build_qa/consolidate-1224/verified.log)，包括 WAD、工具入口、几何、实体、学习、编译及自制天空盒的合成发布 |
| `powershell -NoProfile -ExecutionPolicy Bypass -File "$b/units.ps1"` | [脚本](../../build_qa/consolidate-1224/units.ps1) [天空盒 3/3](../../build_qa/consolidate-1224/sky.log) 和[模拟工具包 4/4](../../build_qa/consolidate-1224/install.log) 通过 |
| `powershell -NoProfile -ExecutionPolicy Bypass -File "$b/windows.ps1" -name native` | [Windows 专项](../../build_qa/consolidate-1224/windows.ps1) [5/5 通过](../../build_qa/consolidate-1224/native.log)，含 MAP、F5、BSP 和[多语言窗口尺寸](../../build_qa/consolidate-1224/native-audit/layout.txt)。其中一项 BSP 测试也在离屏环境执行 |
| `python -B tests/integration/launcher.py` | [1/1 通过](../../build_qa/consolidate-1224/launcher-final.log)，覆盖多个目录选择分支 |
| `.\Start-GAMS.cmd --print-path` 与 `.\Start-GAMS.cmd --smoke-test` | 本机选择 consolidate-1224。直接启动及脚本烟测均返回 0，[路径和程序摘要](../../build_qa/consolidate-1224/smoke.log) |

实测旧 OpenGL 设置下 MAP 和 F5 的日志均为 Vulkan，显卡为 NVIDIA GeForce RTX 5070。新程序的[直接依赖](../../build_qa/consolidate-1224/depends.log)无 Qt OpenGL，测试目录未附带 Qt6OpenGL 或 Qt6OpenGLWidgets。历史程序的依赖保留。

未验证真实游戏、真实地图、外部编译器下载和安装、x86、全量回归和打包。未测量帧率或内存收益。WAD 验证覆盖列表、原图、渲染缓存和重新加载流程，未对真实游戏画面做像素比对。外部软件替换文件后需点重新加载，未添加文件监视服务。

## 自动清理

历史残留清理 67 个文件，逻辑大小 2,913,565 字节，F 盘可用空间实测增加 3,002,368 字节，[复查无残留](../../build_qa/consolidate-1224/legacy-result.txt)。本轮生成的可重建中间文件与临时缓存按[清单](../../build_qa/consolidate-1224/cleanup.csv)逐项核对。保留测试版、依赖、脚本、日志、截图和测量数据。

清理后复核 449 项均已删除，逻辑大小 553,076,770 字节，F 盘可用空间实测增加 553,897,984 字节。两轮合计增加约 531.1 MiB。见[本轮清理结果](../../build_qa/consolidate-1224/cleanup-result.txt)。两份清单均无剩余文件。清理后再次[直接启动和脚本启动](../../build_qa/consolidate-1224/after-cleanup.log)，返回值均为 0，程序摘要未变。最终工作区含既有改动，共 167 个修改、39 个删除、19 个未跟踪文件，暂存区为空。Git 差异空白检查通过。
