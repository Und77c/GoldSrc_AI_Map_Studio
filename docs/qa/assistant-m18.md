# M18 连续教学与自主复习

## 试用

1. 在右侧助手开始「第一张地图」，可从「选课」新开练习草稿。完成房间和贴图，放置一个出生点。如果连续两次调整同一个出生点的位置后仍在房间外，先按提示把它移回可站立的位置。
2. 选「快捷提问 → 练习总结」。当前步骤应是放灯，曾经卡住的主题中仍有出生点。旧坐标不作为现在的错误显示。即使选了「简短提示」，也可以主动查看完整进度。
3. 点击「开始自测」，选择「判断为对」或「判断为错」。也可以直接输入「对」或「错」。答完看解释，错题可马上重做。重复答题按主题只算一次。答题不会把练习进度从 3/6 推到 4/6。
4. 输入「推荐下一课」。当前任务未完成时会说明要先做什么。完成后如有下一课，助手显示与箭头一致的建议，仍由你决定是否前进。

## 证据与边界

| 内容 | 判断依据 |
| --- | --- |
| 本次练过 | 本次右侧跟练进入过的课程，按首次出现顺序去重。进入过不代表通过 |
| 曾经卡住 | 沿用 [M17](assistant-m17.md) 的重复操作和跨版本改值条件。只记录主题，取消预览、重复刷新、普通提问或一次失误不会标记为薄弱点 |
| 当前进度 | 当前草稿和课程步骤。前面阶段失效时优先给出 [M16](assistant-m16.md) 的复查提示。按钮课静态连接即使达到 4/4，也要在 F5 中观察并由用户反馈门已移动 |
| 自测 | 固定十道判断题，覆盖方块、绑定、按钮连接、门运动、房间、贴图、出生点、灯位置、亮度、编译。优先答错题，再看近期卡点、当前主题和其他接触过的主题。全部答对后可以主动重做当前题 |
| 推荐 | 使用现有课程顺序、任务清单和阶段条件。没有可用下一课时建议完成当前步骤或复习。不会自己选课、选对象、编辑、编译或代填反馈 |

[复习记录](../../services/guidance/review.h)只在当前窗口内存中保存有限的主题编号和答题结果，不保存地图路径、旧坐标、原始对话或截图。[右侧助手](../../apps/desktop/assistant_review.cpp)在用户主动请求时组织内容。暂停、漫游、改图、切换课程或改问其他问题会关闭当前题目。暂停后恢复可继续复习。清空对话保留本次练习记录，结束或换图后重置。提醒规则和固定题目都不能评估真实学习能力。

## 合成实测

在同一台 Windows x64 主机上，x64、x86 各通过 43 项相关单元测试和 172 项界面测试，另跑 80 项重点测试。重点用例已包含在界面回归中。原有 `VulkanReadback.DISABLED_FixedRoomTiming` 保持禁用。`red.xml` 记录 M17 实现的先测结果，三项新用例失败，一项已有用例通过。最终结果见 `unit.xml`、`focused.xml` 和 `ui.xml`。

- [复习队列](../../tests/unit/guidance.cpp)覆盖重复观察、错题优先、按主题去重、改答、窗口隔离与重置。
- [第一张地图](../../tests/integration/first_map.cpp)核对历史卡点、无关刷新、恢复后进度、改图后旧题失效、跨阶段建议、撤销触发复查、暂停和结束。核对答题与总结前后的草稿字节、版本和选区。
- [任务与语言](../../tests/integration/assistant_goals.cpp)核对全部十题的判定与累计结果，以及五种界面的总结、推荐、出题与作答，验证漫游、换图、门已连但未确认移动等边界。[贴图](../../tests/integration/workshop_lessons.cpp)实测重复右键、历史主题及文字作答。[门课](../../tests/integration/door_lesson.cpp)核对反复取消与重复创建失败的区别。
- 每架构回归 488 条已有问法及 72 组双轮对话。中文扩展说法采用完整命令匹配，样本结果不能代表自由对话能力。

## 教程与草稿证据

按[制图主题](../../resources/tutorials/catalog.json)筛选，用[阅读索引](../../resources/tutorials/reading.json)的 URL 与 SHA-256 校验本机缓存并阅读相关段落。下表为哈希前 12 位。教程用于安排操作和解释，核对清单只使用本窗口的实际草稿、选择、操作与 F9 记录。

| 教程 | 哈希前缀 | 用途 |
| --- | --- | --- |
| [TWHL · How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) | 523027b12e67 | 实体原点和封闭空间 |
| [TWHL · Doors](https://twhl.info/wiki/page/Tutorial:_Doors) | edbb935e4d43 | 绑定滑动门及用按钮的 target 指向门名 |
| [Hammer · Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) | 721d6ed8db0a | 区分点实体与固体实体 |
| [TWHL · The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) | 31a7f36116f0 | 区分颜色和强度 |
| [THE303 · Creating Basic Textures](https://www.the303.org/tutorials/gold_texture_p1.htm) | e2eb0603796b | 纹理名与 WAD 资源核对 |
| [ZHLT · Common mapping problems](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) | fdf335155987 | 编译问题与诊断 |

### Vulkan 对照实测

本轮在同一台 RTX 5070 上使用 M17 与 M18 的 x64 Release 测试程序。两版均为 Vulkan，使用相同的合成网格、480 × 270 视口和点选序列。每版三组，每组关闭和开启按钮跟练交替各三轮。每轮预热后采集 1,000 次重绘和 100 次点选。36 轮的截图哈希、选区顺序及草稿一致，未剪除异常值。单位为毫秒，增幅为同版本开启相对关闭的变化。

| 版本 | 指标 | 每种状态样本 | 关闭中位数 | 开启中位数 | 增幅 | 关闭 P95 | 开启 P95 | 增幅 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| M17 | 帧间隔 | 9,000 | 0.315 | 0.3151 | +0.03% | 0.4968 | 0.4955 | -0.26% |
| M17 | 点选事件 | 900 | 0.52645 | 0.51055 | -3.02% | 0.7344 | 0.7213 | -1.78% |
| M17 | 点选含重绘 | 900 | 9.5471 | 9.7953 | +2.60% | 10.7517 | 11.1057 | +3.29% |
| M18 | 帧间隔 | 9,000 | 0.3142 | 0.3146 | +0.13% | 0.4949 | 0.4943 | -0.12% |
| M18 | 点选事件 | 900 | 0.4948 | 0.4618 | -6.67% | 0.7277 | 0.7193 | -1.15% |
| M18 | 点选含重绘 | 900 | 9.45595 | 9.7767 | +3.39% | 10.6201 | 11.1637 | +5.12% |

本轮复测 M17 和 M18，开启跟练后点选含重绘的中位数增幅分别为 +2.60% 和 +3.39%，P95 增幅分别为 +3.29% 和 +5.12%。M18 点选含重绘的 P95 增加 0.5436 毫秒，略超 5% 建议值。两版点选事件的中位数增幅分别为 -3.02% 和 -6.67%。M18 三组点选含重绘的中位数增幅依次为 +3.97%、+1.94%、+3.20%，P95 增幅依次为 +9.20%、+2.23%、+2.61%。分组有波动，不能保证每次达标。各轮含重绘的样本统计到一次视口重绘与 Qt 事件处理为止，未包括可能延后的助手绘制。测量的是整套按钮跟练开关，无法单独归因给某项代码变动。点选含重绘覆盖事件处理和界面重绘。另测方块、绑定、按钮三课各 100 次工具切换，提示重绘 P95 分别为 11.38、13.56、9.84 毫秒。

### 本机交付

`build_release/assistant-m18` 包含两套便携包、解压目录及 `GAMS-M18-QA.zip`。完整解压后打开对应目录的 `gams.exe`。不设 200 MB 上限，解压大小按实际文件长度求和。

| 便携包 | ZIP 字节 | 解压字节 | 文件数 | 保留的工具文件 | 隔离启动退出码 |
| --- | ---: | ---: | ---: | ---: | ---: |
| GAMS-M18-x64.zip | 79,946,964 | 186,976,501 | 456 | 27 | 0 |
| GAMS-M18-x86.zip | 99,830,448 | 229,203,704 | 631 | 18 | 0 |

校验本机 beta.18 模板包 SHA-256、主程序与 MCP 的 PE 架构、ZIP 完整性、文件数和解压大小。编译工具逐文件与模板比对。移除子进程的 Qt 和 GAMS 环境变量，PATH 仅保留系统目录，执行 `gams.exe --smoke-test`。包摘要见[开发记录](../architecture/development.md)。

## 复测

在项目根目录用 PowerShell 7。沿用本机 MSVC 2022、Qt 6 Widgets、CMake、Ninja Release 和 GoogleTest。QA 包中 x64 目录的脚本同时支持两套架构。构建选项 `GAMS_LOCAL_TUTOR_MODEL` 和 `GAMS_VIEWPORT_LAB` 均为 OFF。

```powershell
$qa = 'build_qa/assistant-m18-x64'
& "$qa/build.cmd" x64 amd64 4
& "$qa/build.cmd" x86 amd64_x86 4
python tests/fixtures/viewport_grid.py "$qa/grid.map"
pwsh -NoProfile -File "$qa/before.ps1"
foreach ($arch in 'x64','x86') {
    foreach ($suite in 'unit','focused','ui') {
        pwsh -NoProfile -File "$qa/run.ps1" $arch $suite
    }
}
pwsh -NoProfile -File "$qa/run.ps1" x64 perf
pwsh -NoProfile -File "$qa/repeat.ps1"
python -X utf8 "$qa/compare.py"
```

两种架构的 `pack.py` 只向不存在的 ZIP 和解压目录交付。重新打包时请为新结果另选输出目录。复测数据包括 GoogleTest XML、中文问法和判定记录、截图、Vulkan 原始计时和统计脚本。`m18-review.png` 展示出生点修正后的练习总结。`before.ps1` 读取现有 M17 测试程序，输出写在 M18 下。`repeat.ps1` 补跑两组 M18 对照。首次复现需在构建目录放入脚本，创建 x86 输出目录并生成 `grid.map`。如输出目录已存在，请保留旧数据并选择新的输出路径。

**未验证**　仅使用合成草稿、内置练习资源和模拟 F9 报告。未实际运行 GoldSrc 编译器、游戏或 HLDS，未读写真实地图。没有测试原生 32 位 Windows、其他 GPU、真人学习效果、大型地图体验或全项目回归。中文问法与追问通过数只代表固定样本。没有使用估算替代实测。没有内置大模型或调用 AI。
