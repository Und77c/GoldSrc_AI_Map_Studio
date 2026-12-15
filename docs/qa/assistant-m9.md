# M9 第一张地图

## 跟着做

1. 在右侧「AI 助手」输入「教我做第一张地图」，点「选课 → 新开本课练习图」。新窗口里只有空白世界和练习 WAD。原草稿保留。若用自己的草稿，请先开始课程，再做空心房间。
2. 按 Shift+B 选择方块，在顶视图画 256 × 256 的矩形，绘制厚度设为 160。按 Enter 确认后，单选该方块，按 Ctrl+H 向内掏空 16 并生成墙体。
3. 按 Shift+T 选择不同的纹理。按 Shift+A，在三维视图右键单击新墙面。
4. 按 Shift+E 选择出生点类，放到室内。再放一盏 light。若高度不对，可选中实体，按 Alt+Enter 把 origin 改成助手根据房间计算的参考坐标。若房间中间还有障碍物，需要自己另选空处。
5. 单选室内的灯，按 Alt+Enter 检查 _light。例如 `255 240 200 150` 表示红、绿、蓝和亮度。
6. 按 F9 查看配置，自行决定是否编译。若有报错，按 Alt+F3 查看日志。助手不会启动编译器或游戏。

进度条统计已满足的项目。✓ 表示已核对，→ 指向最早需要补上的一步，· 表示其余待办。输入「查看进度」或「下一步怎么做」。结束跟练后还可以在同一窗口输入「继续第一张地图」。重开地图后需要重新开始。快捷键以当前设置为准。

## 进度从哪里来

| 项目 | 当前草稿提供的证据 | 限制 |
| --- | --- | --- |
| 房间 | 本课或房间课提交的最近一个空心普通长方体，六块墙体位置和面坐标仍匹配，室内尺寸可容纳站立玩家 | 删除、移位、重排墙体会退回。无法认定整图密封 |
| 贴图 | 这六块墙体中至少一个面的纹理名有变化，忽略大小写 | 不核实图片是否已装入，也不要求特定朝向 |
| 出生点 | 室内至少有一个坐标唯一的 info_player_start 或 info_player_deathmatch，通过已有的玩家站立空间检查 | 只检查可解析的静态障碍，未验证地面支撑、游戏规则和队伍配置 |
| 放灯 | 一个坐标有效且严格位于室内的 light | 不检查室内其他固体遮挡 |
| 亮度 | 同一盏室内灯的 _light 只有一项，四个数有效，颜色非全黑且强度为正 | 不预测实际光照。室外灯的亮度不能用于室内灯 |
| 编译 | 同一文档、版本和内容的完整草稿在本次会话中成功编译，报告无警告与错误 | 旧记录和派生输入不能完成本步，编译成功不能证明地图可玩 |

课程仅保留当前窗口里的房间证据和最近一次核对结果。选区、工具变化复用同一版本的结果。撤销、重做及修改草稿后重新检查。编译状态可单独更新。助手只读这些信息，不保存地图、不调用 AI。M9 起取消 x64 解压体积上限，打包时继续核对架构、完整性和体积。

## 教程依据

根据 [主题目录](../../resources/tutorials/catalog.json) 匹配内容，用 [阅读索引](../../resources/tutorials/reading.json) 的 URL 和 SHA-256 校验离线原文。下表列出哈希前 12 位。[复现方法](../../services/tutorials/README.md)。课程顺序参考教程，实际判断取自上表的编辑器数据。

| 本机阅读的文章 | 摘要前缀 | 教学依据 |
| --- | --- | --- |
| [TWHL · In the Beginning Part 1](https://twhl.info/wiki/page/Tutorial:_In_the_Beginning_Part_1) | 1502b8e9aeff | 先做房间，再考虑玩家、灯和编译 |
| [TWHL · How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) | 523027b12e67 | 把实体放进封闭区域，另查泄漏证据 |
| [TWHL · In the Beginning Part 4](https://twhl.info/wiki/page/Tutorial:_In_the_Beginning_Part_4) | 8e949b79bc9a | 分别解释灯的颜色和强度 |

## 2026-12-14 实测

在 Windows x64 上用 MSVC 2022、Qt 6 Widgets、C++20、Ninja Release 分别构建 x64 和 x86。两个架构各通过 32 项相关单元测试和 113 项界面集成测试。原有禁用用例 VulkanReadback.DISABLED_FixedRoomTiming 未运行。x64 另通过 2 项专项测试。五种语言的课程入口和原有 180 条中文问法回归通过。

[五个新增用例](../../tests/integration/first_map.cpp)通过实际编辑器选课、新建独立练习、选中方块和提交向内及向外掏空。贴图与点实体通过合成草稿接口写入，编译结果由模拟报告提供。另有旧课程的三维右键贴图回归。补测发现删墙后进度回退但缺少原因，增加撤销或重建提示后复测通过。未打开真实地图，未调用模型、启动游戏或 HLDS。独立 32 位系统、真实编译烘焙、真人学习效果及全项目回归均未验证。

### 发布包

| 架构 | ZIP 字节 | 解压字节 | 文件数 | 启动自检 |
| --- | ---: | ---: | ---: | --- |
| x64 | 79,849,203 | 186,761,610 | 456 | 通过 |
| x86 | 99,732,485 | 228,983,181 | 631 | 通过 |

复用本地 beta.18 原包依赖，分别核对 27 份 x64 和 18 份 x86 编译工具文件，逐字节一致。ZIP 校验、解压字节、架构和隔离路径启动自检均通过。x64 比 M8 多 30,063 字节。以上为文件长度总和，不包含文件系统分配开销。仅本地试用，未对外发布。

### Vulkan 专项实测

按 [M6 合成场景](assistant-m6.md) 在 NVIDIA GeForce RTX 5070 上交替关闭和开启按钮跟练，各 3 轮。截图和选区一致。每组的时间单位为毫秒。

| 指标 | 每组样本 | 关闭中位数 | 开启中位数 | 关闭 P95 | 开启 P95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 帧间隔 | 3000 | 0.3149 | 0.3155 | 0.4957 | 0.4971 |
| 点选事件 | 300 | 0.4700 | 0.4545 | 0.7547 | 0.7188 |
| 点选含重绘 | 300 | 9.6448 | 10.3184 | 10.9380 | 11.5762 |

点选含重绘中位数增加 0.67 毫秒（6.98%），P95 增加 0.64 毫秒（5.83%）。方块、绑定、按钮三课分别切换工具 100 次，提示重绘 P95 为 11.97、16.42、9.41 毫秒。这些是既有课程的回归测量，未单独测量新课在大型地图上的耗时。

### 复测

进入相应架构的 Qt 与 MSVC 开发环境，使用已配置的独立构建目录。关闭 GAMS_LOCAL_TUTOR_MODEL 与 GAMS_VIEWPORT_LAB。以下为 x64 专项命令。完整筛选条件见[开发记录](../architecture/development.md)。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m9-x64').Path
cmake --build $b --target gams gams_ui_tests gams_tests -j 5
$env:GAMS_ASSISTANT_QA = $b
$env:GAMS_GUIDE_CAPTURE = $b
& "$b/gams_ui_tests.exe" '--gtest_filter=FirstMapLessons.*:FirstMapExercise.*:WorkshopLessons.*:LessonFocus.*'
if (!(Test-Path -LiteralPath "$b/grid.map")) {
    python tests/fixtures/viewport_grid.py "$b/grid.map"
}
$env:GAMS_SYNTHETIC_VIEW_BENCHMARK = "$b/grid.map"
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantAcceptance.CardPaintAndMemory:AssistantAcceptance.VulkanComparison'
python -X utf8 tests/fixtures/assistant_metrics.py $b
```
