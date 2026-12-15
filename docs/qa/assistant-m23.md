# M23 教学知识覆盖与专业诊断增强

2026-12-14。在 [M22](assistant-m22.md) 的本机助手上，加入可直接浏览的制图专题和按 F9 报告分类的建议。沿用原来的编译器和过关标准。全程使用合成数据。

## 试一试

1. 点「快捷提问 → 制图专题 → 实体与触发 → 让两路开关共同解锁」。阅读三步说明和来源。打开专题不会切课、选中对象或修改草稿。
2. 输入「我想让两个按钮都按下才能开门」，查看 `multisource` 的解锁条件。再问「教我让按钮先开灯再延时开门」，查看 `multi_manager` 的相对时间。这两种做法只提供参考，助手不会拿单按钮课程来判定完成。
3. 问「ZHLT 编译报错 Mixed face contents 怎么处理」。即使草稿里选中了按钮，回答仍解释同一个笔刷各面的内容类型，不据此断定这张图有错。
4. 问「上次编译有什么警告」或点「上一次编译报什么错？」。先看「本机检查」中的版本、范围、状态和最多三条诊断，再按编号读「参考说明」。例如 `[1] [2]` 对应同类的两处贴图轴错误。Alt+F3 打开消息窗口。
5. 修改草稿后，旧结果会标明版本已过期。重新编译后再问，或点「复查刚才的问题」。没有记录时会说明无法判断。助手不会自行编译。

## 诊断边界

| 线索 | 重点核对 |
| --- | --- |
| BSP 泄漏、预检疑似漏图 | 区分实际日志和估算。点文件起点可能是实体位置，沿线查世界外壳 |
| 同一面光照样式过多 | 查看照到该面的不同样式，避免按灯的总数下结论 |
| Mixed face contents、Bad Surface Extents | 分别核对内容类型和纹理缩放、贴图轴 |
| MAX_MAP_CLIPNODES、MAX_MAP_PLANES | 分开比较碰撞划分与几何平面数，具体限制以使用的工具为准 |
| 退化面、共面冲突、无效贴图轴、未封闭笔刷 | 按报告中的对象和面定位，区分笔刷封闭与整图泄漏 |
| 空固体实体、目标异常、站立空间受阻 | 对照 FGD、名称和阻挡笔刷。传送或出生点的动态行为需要另测 |

共 14 类。通用编译器输出只识别已知报错开头。首条无法分类时给出按阶段查日志的方法。旧版、换图、派生输入、取消、超时或进行中的结果不会用于生成专项建议。局部编译与仅更新实体保留范围标识。报告原有的文字、位置和第一条建议仍属历史记录。编译是否通过仍由原逻辑决定。

## 教程依据

先按 [目录](../../resources/tutorials/catalog.json) 找主题，再按 [阅读索引](../../resources/tutorials/reading.json) 中的 URL 和 SHA-256 校验本地正文。33 篇专题的正文哈希均匹配，五种语言各有 33 个不重复的标题，每篇含三步说明。界面显示索引哈希前 12 位，§ 是正文按空行分段后从 1 起算的位置。[离线复现方法](../../services/tutorials/README.md)

| 本轮阅读的资料 | 段落或主题 |
| --- | --- |
| [TWHL · How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) | §16、22、34、40、64–72，辨认报告实体、外壳和点文件 |
| [ZHLT · Common mapping problems](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) | §27、33、43–44、72、85、91、94，平面、内容类型和容量问题 |
| [TWHL · The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) 与 [凸笔刷原理](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave) | 光照 §134–135，几何 §44–45 |
| [TWHL · Multisource](https://twhl.info/wiki/page/Tutorial:_Multisource) 与 [Multi_manager](https://twhl.info/wiki/page/Tutorial:_Multi_manager) | 联锁 §4、10、20，定时 §13、16、20 |
| [TWHL · Hint Brushes](https://twhl.info/wiki/page/Tutorial:_Hint_Brushes)、[R_Speeds](https://twhl.info/wiki/page/Tutorial:_R_Speeds) 和 [编译流程](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced) | 可见性、同视点比较和阶段检查 |
| [The303 · 镂空纹理](https://www.the303.org/tutorials/gold_texture_p2.htm)、[动画](https://www.the303.org/tutorials/gold_texture_p4.htm)、[水](https://www.the303.org/tutorials/gold_texture_p6.htm)、[天空](https://www.the303.org/tutorials/gold_texture_p8.htm) | 纹理命名、透明模式和资源核对 |
| [Hammer · Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm)、[GAMS 对象手册](../manual/objects.md) 和 [编译手册](../manual/compiler.md) | 固体实体绑定、目标与站立空间、预检及日志入口 |

## 合成证据

- x64 先在原实现运行两项新增测试，均失败。旧版用无关的上次编译摘要回答具体的术语问题，也没有专题入口。另用 x64 复现双按钮目标误给单按钮任务预览。保留 `red.xml` 和 `advanced-red.xml`。
- 两架构首次扩展回归均为 198/199。新增的天空盒快捷匹配绕过原有异步检索。已移除该匹配，保留原断言。x64 对天空盒、清空异步查询和双按钮目标复测 3/3。
- [问答测试](../../tests/integration/assistant_questions.cpp) 逐一触发 33 个菜单项，核对文章地址及最后一步。切换五种语言后核对各项标题。真实预检函数读取内存中的合成 FGD 和没有笔刷的门，门名故意写成另一条报错。助手按空固体实体解释，未把门名送进教学参考。
- 模拟报告覆盖错误优先、同类合并、第四条截断与状态变化。截图 `m23-diagnosis.png` 使用人为组合的三条诊断，仅验证展示和关联。

## 最终实测

| GoogleTest 组 | x64 | x86 |
| --- | ---: | ---: |
| 相关单元 | 51/51 | 51/51 |
| 聚焦界面 | 108/108 | 108/108 |
| 扩展界面 | 200/200 | 200/200 |

各组有重叠。原有 `VulkanReadback.DISABLED_FixedRoomTiming` 仍禁用，未计入通过数。新增 2 项单元和 6 项界面测试。既有八组中文问法各有 60、60、60、140、72、120、48、54 条，两架构均为 614/614。只反映固定样本。

### 助手面板

同机 x64 Release，M22、M23 各三轮，每种操作各 300 次，单位为毫秒。重复提问不触发额外正文改写。此处测量现有跟练操作，未单独计时全文检索。

| 版本 | 操作 | 中位数 | P95 | 正文变化次数 |
| --- | --- | ---: | ---: | ---: |
| M22 | 切换选区 | 0.08800 | 0.12590 | 300 |
| M22 | 连续问练习总结 | 0.01570 | 0.02840 | 0 |
| M22 | 交替问总结和推荐 | 3.02500 | 3.49240 | 300 |
| M23 | 切换选区 | 0.09085 | 0.12840 | 300 |
| M23 | 连续问练习总结 | 0.01590 | 0.03220 | 0 |
| M23 | 交替问总结和推荐 | 3.03275 | 3.46580 | 300 |

### Vulkan 对照

本轮复测 M22 和 M23。使用同一台 RTX 5070、x64 Release、480 × 270 视口、合成网格与固定点选序列。每版三组，每组交替关闭和开启按钮跟练各三轮。每轮预热后测 1,000 帧和 100 次点选，合并原始样本，不移除异常值。36 轮均确认 Vulkan，画面哈希和选择顺序一致，草稿字节和撤销状态无变化。单位为毫秒，变化量是同版本开启相对关闭的增幅。

| 版本 | 操作 | 每种状态样本 | 关闭中位数 | 开启中位数 | 变化 | 关闭 P95 | 开启 P95 | 变化 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| M22 | 帧间隔 | 9,000 | 0.31550 | 0.31560 | +0.03% | 0.4993 | 0.4983 | −0.20% |
| M22 | 点选事件 | 900 | 0.54005 | 0.47910 | −11.29% | 0.7359 | 0.6958 | −5.45% |
| M22 | 点选含重绘 | 900 | 9.56035 | 9.83905 | +2.92% | 10.8568 | 11.3270 | +4.33% |
| M23 | 帧间隔 | 9,000 | 0.31490 | 0.31450 | −0.13% | 0.4993 | 0.4981 | −0.24% |
| M23 | 点选事件 | 900 | 0.48690 | 0.51800 | +6.39% | 0.7338 | 0.7315 | −0.31% |
| M23 | 点选含重绘 | 900 | 9.53830 | 9.78660 | +2.60% | 10.7944 | 11.1083 | +2.91% |

M23 点选事件中位数增加 0.0311 毫秒，超过路线图建议的 5%。三组增幅依次是 −2.12%、+11.23%、−10.79%。含重绘 P95 的三组增幅为 +0.31%、+6.45%、+5.84%，其中两组超出建议。M22 同项为 +0.63%、+10.45%、+2.51%。计时覆盖一次视口重绘和事件处理，可能不含延后的面板绘制。开关影响整套跟练，无法把差异单独归因于 M23。

x64 两项性能测试通过，GoogleTest 核对的是测量过程和行为一致性，5% 建议值另行比较。方块、绑定、按钮三课分别切换工具 100 次，提示重绘 P95 分别为 12.27、11.47、9.45 毫秒。

## 本机交付

| 包 | ZIP 字节 | 解压字节 | 文件数 | 核对的工具文件 | 隔离启动退出码 |
| --- | ---: | ---: | ---: | ---: | ---: |
| GAMS-M23-x64.zip | 80,004,648 | 187,101,503 | 456 | 27 | 0 |
| GAMS-M23-x86.zip | 99,881,938 | 229,322,562 | 631 | 18 | 0 |

在 `build_release/assistant-m23` 完整解压对应 ZIP 后打开 `gams.exe`。复用已校验的本机 beta.18 包模板，逐一比对原工具文件，验证主程序与 MCP 的 PE 架构、ZIP 完整性及解压文件。清除子进程的 Qt 和 GAMS 环境变量，仅保留系统路径，执行 `gams.exe --smoke-test`。没有更改已安装工具。包摘要见[开发记录](../architecture/development.md)。

## 复测

使用项目内独立 MSVC 2022、Qt 6、CMake Ninja Release、GoogleTest 构建。将 QA 包中的 x64 和 x86 脚本分别放入空的 `build_qa/assistant-m23-x64` 和 `build_qa/assistant-m23-x86`。从项目根目录执行。对照脚本还需保留 M22 的 x64 测试程序。已存在的结果应另存，打包脚本只创建新文件。

```powershell
$q = 'build_qa/assistant-m23-x64'
& "$q/build.cmd" x64 amd64 5
& "$q/build.cmd" x86 amd64_x86 5
python tests/fixtures/viewport_grid.py "$q/grid.map"
pwsh -NoProfile -File "$q/turns.ps1" before
pwsh -NoProfile -File "$q/before.ps1"
foreach ($arch in 'x64','x86') {
    foreach ($suite in 'unit','focused','ui') {
        pwsh -NoProfile -File "$q/run.ps1" $arch $suite
    }
}
pwsh -NoProfile -File "$q/turns.ps1" verified
pwsh -NoProfile -File "$q/run.ps1" x64 perf
pwsh -NoProfile -File "$q/repeat.ps1"
python -X utf8 "$q/compare.py"
python -X utf8 "$q/turns.py"
python -X utf8 "$q/verify_guides.py"
```

**未验证**　未使用真实地图、GoldSrc 编译器、游戏或 HLDS。未测原生 32 位系统、其他显卡、真人学习效果及全项目回归。Qt 部署仍提示缺少系统翻译目录，应用自带语言与 Qt 系统对话框译文分别看待。主视口只用 Vulkan。本版未接入模型或调用 AI。
