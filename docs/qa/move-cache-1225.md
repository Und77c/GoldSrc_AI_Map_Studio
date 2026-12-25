# arte_drift.map 连续交替移动优化对照

**点实体提交和三轴起拖明显加快，三轴松开偶尔仍有短暂停顿。** 每版三轮各 384 次提交，全部成功。逐步比较位置和移动量，六轮结果一致。每次提交只增加一次修订，未发现回弹、点实体丢失或过期的固体版本。每轮末尾从草稿重新解析坐标，再依次撤销最后一次固体和点实体移动，摘要均恢复。原地图未改写。

## 实测结果

下表均为毫秒，斜线两侧分别是中位数和 P95。P95 表示 95% 的样本不超过该值。取自[汇总数据](../../build_qa/move-cache-1225/comparison.csv)，每版计数相同。

| 操作 | 每版次数 | 优化前 | 优化后 |
|---|---:|---:|---:|
| 定位点实体并刷新 | 192 | 36.09 / 38.57 | 7.24 / 8.30 |
| 点实体 G 放下停顿 | 96 | 56.57 / 59.63 | 20.72 / 22.65 |
| 点实体方向键停顿 | 96 | 57.27 / 61.38 | 21.13 / 22.60 |
| 固体 G 放下停顿 | 48 | 40.87 / 44.89 | 31.17 / 43.70 |
| 固体三轴松开停顿 | 144 | 97.02 / 100.81 | 39.52 / 46.31 |
| 全部提交停顿 | 384 | 58.05 / 99.29 | 29.79 / 44.84 |
| 三轴第一次移动 | 144 | 37.33 / 39.38 | 2.65 / 3.06 |
| 三轴后续移动 | 1,584 | 1.74 / 4.85 | 1.74 / 4.41 |
| G 连续移动点实体 | 1,152 | 1.81 / 4.25 | 1.78 / 4.20 |
| G 连续移动固体 | 576 | 13.49 / 15.60 | 13.64 / 16.07 |
| 全部移动单步 | 3,456 | 1.85 / 15.60 | 1.83 / 14.11 |
| 3D 连续绘制间隔 | 3,168 | 1.85 / 16.26 | 1.83 / 14.09 |

- 超过 50 毫秒的提交停顿从 336 次降到 1 次，超过 100 毫秒的从 14 次降到 0 次。最慢一次从 106.35 降到 62.73 毫秒，仍发生在三轴松开。点实体提交停顿中位数合并后从 56.89 降到 20.93 毫秒，未把原停顿移到下一次选固体，三轴操作前选择固体并刷新的中位数从 7.46 变为 7.66 毫秒。
- 后台仍需完成校验和刷新。三轴完成总耗时中位数从 106.98 降到 97.29 毫秒，最慢一次从 116.09 增至 135.44 毫秒。固体 G 完成中位数从 95.81 变为 95.64 毫秒。等待时可取消，后台时间内界面可响应。
- 超过 16.67 毫秒的移动更新从 155 次降到 10 次，新版全部出现在固体 G。该项持续移动未测出稳定提速，最慢一步 20.18 毫秒。新版三轴起拖最慢 4.92 毫秒。
- 新版各轮前 16 对与末 16 对合并比较，提交停顿中位数 26.69 → 27.04 毫秒，P95 为 44.84 → 45.35 毫秒。此长度内未见明显累积性变慢，更长会话未验证。

## 测试条件与实现

2026-12-25，基于 `7db42e6` 及[原有 433 项工作区状态](../../build_qa/move-cache-1225/baseline.txt)。[本轮改动](../../build_qa/move-cache-1225/changes.diff)只涉及编辑器、专项测试和文档。保留[独立测试版](../../build_qa/move-cache-1225/gams.exe)，未替换主程序或打包。

- [单点快速刷新](../../apps/desktop/map_editor.cpp#L14572)保留用于校验的最新摘要。渲染只复用没有变化的几何，2D 线框须与上一份固体列表匹配。完整重建时清空旧几何。G 预览沿用同一份静态网格，定位和居中使用只读遍历。
- [三轴起拖](../../apps/desktop/map_editor.cpp#L5875)在可见固体至少 1,024 个、选区小于 128 个固体且启用三轴和拖动预览的普通选择模式下保留 2D 背景。已有的比例、位置和尺寸检查继续生效。
- [三轴松开](../../apps/desktop/map_editor.cpp#L14076)在可见固体至少 1,024 个时进入后台选区任务，沿用 G 移动的校验和投影准备，保留轮廓，允许 Esc 取消。小地图和原有大选区逻辑沿用各自的处理方式。

Windows x64，MSVC 2022 Release，Qt 6.8.1，Ryzen 5 5600X，Vulkan，RTX 5070，1920 × 1040，100% 缩放，3D 控件 660 × 372，网格 16。打开 arte_drift.map 和三个 WAD 的独立副本，模型路径只读。848 条实体记录、4,363 个固体、175 个点对象、38 个模型实例。[测试前文件摘要](../../build_qa/move-cache-1225/input.csv)与[结束核对](../../build_qa/move-cache-1225/verified.csv)一致。

两版共用[同一套 GoogleTest 脚本](../../build_qa/move-cache-1225/arte.cpp)。[基线源码](../../build_qa/move-cache-1225/base/map_editor.cpp)来自本轮改动前的工作区，[构建适配](../../build_qa/move-cache-1225/prepare.ps1)只适配新函数签名。正式顺序为旧、新、新、旧、旧、新。每轮先预热 4 对，随后不撤销、不重载地完成 64 对操作。每对先用 G 或 2D 方向键移动 #636 env_sprite，再用 G 或 X/Y/Z 手柄移动 #460 func_group 的 Brush 310。通过选区接口定位，三轴根据实际渲染像素拖动，G 脚本改变视角并滚轮推拉，每段 12 步。首步统计从第一个移动输入开始，不含按下耗时。

停顿按每次提交期间 1 毫秒精确定时器的最大响应间隔统计，包含起止段。总耗时另计后台等待。单步计时覆盖输入和本次 Qt 更新，绘制间隔排除各段首帧之前的取景时间。16.67 毫秒为 60 Hz 参考值。没有测量显示器实际帧率、手动点选耗时、多选极限、磁盘保存后重开或游戏内表现。只跑专项验证。

## 排查和专项验证

前期使用桌面鼠标导航的自动化中，[旧版第 37 对](../../build_qa/move-cache-1225/pre1/result.log)、[新版预热](../../build_qa/move-cache-1225/postA/result.log)和[150% 的滚轮用例](../../build_qa/move-cache-1225/final150/result.log)出现预期外的非零位移，未计入正式对照。未确认外部输入来源。正式测试仅在隔离的测试配置关闭鼠标转向，仍通过相机接口逐步控制视角，滚轮、按键、三轴和坐标断言保留。主程序设置不变。正常鼠标导航期间的手动轨迹未验证。

[新增用例](../../tests/integration/door_preview.cpp#L989)验证连续移动点实体后线框复用、三轴起拖、预览保持、取消、单次提交和逐步撤销。隔离后在 [100%](../../build_qa/move-cache-1225/isolated100/result.log) 和 [150%](../../build_qa/move-cache-1225/isolated150/result.log) 下各通过 7 项。旧版对照目标第一次编译缺少测试目录常量，已用独立测试入口补齐并[构建成功](../../build_qa/move-cache-1225/pairBuild.log)。原有变量遮蔽等警告仍存在。

## 复现

项目根目录 PowerShell，使用新标签避免覆盖记录。[生成基线](../../build_qa/move-cache-1225/prepare.ps1)、[构建](../../build_qa/move-cache-1225/build.cmd)、[运行](../../build_qa/move-cache-1225/run.ps1)、[校验及汇总](../../build_qa/move-cache-1225/compare.py)。默认汇总读取报告里的六个正式目录。

```powershell
$b = 'build_qa/move-cache-1225'
& "$b/prepare.ps1"
& "$b/build.cmd"
$filter = 'Grab3D.PointOriginEditKeepsBrushGrabAndAxisDragCurrent:MoveAxes.PointThenLargeAxisDragReusesGridAndCommitsOrCancelsOnce:Grab3D.DoorHidesAxesPreviewsDistanceAndCommitsOnce:Grab3D.PointFollowsCameraAndEscapeOrFocusLossDiscards:Grab3D.LargeMapCachesMovingStrokesAndPublishesOneUndoableDrop:MoveAxes.PointSolidAndBrushEntityDragOnOneAxisAndUndo:MoveAxes.CompoundDoorMovesAsOneSelectionAndClearsAllGuides'
& "$b/check.ps1" -Tag again100 -Filter $filter
& "$b/check.ps1" -Tag again150 -Scale 1.5 -Filter $filter
foreach ($tag in 'preX','postX','postY','preY','preZ','postZ') {
    & "$b/run.ps1" -Tag $tag -Pairs 64 -Before:($tag.StartsWith('pre'))
}
python "$b/compare.py" preX postX postY preY preZ postZ
```

## 正式轮次原始数据

- 1 · 优化前 [结果](../../build_qa/move-cache-1225/pre2/result.xml) · [动作](../../build_qa/move-cache-1225/pre2/actions.csv) · [移动](../../build_qa/move-cache-1225/pre2/motion.csv) · [撤销核验](../../build_qa/move-cache-1225/pre2/stderr.log)
- 2 · 优化后 [结果](../../build_qa/move-cache-1225/post2/result.xml) · [动作](../../build_qa/move-cache-1225/post2/actions.csv) · [移动](../../build_qa/move-cache-1225/post2/motion.csv) · [撤销核验](../../build_qa/move-cache-1225/post2/stderr.log)
- 3 · 优化后 [结果](../../build_qa/move-cache-1225/post3/result.xml) · [动作](../../build_qa/move-cache-1225/post3/actions.csv) · [移动](../../build_qa/move-cache-1225/post3/motion.csv) · [撤销核验](../../build_qa/move-cache-1225/post3/stderr.log)
- 4 · 优化前 [结果](../../build_qa/move-cache-1225/pre3/result.xml) · [动作](../../build_qa/move-cache-1225/pre3/actions.csv) · [移动](../../build_qa/move-cache-1225/pre3/motion.csv) · [撤销核验](../../build_qa/move-cache-1225/pre3/stderr.log)
- 5 · 优化前 [结果](../../build_qa/move-cache-1225/pre4/result.xml) · [动作](../../build_qa/move-cache-1225/pre4/actions.csv) · [移动](../../build_qa/move-cache-1225/pre4/motion.csv) · [撤销核验](../../build_qa/move-cache-1225/pre4/stderr.log)
- 6 · 优化后 [结果](../../build_qa/move-cache-1225/post4/result.xml) · [动作](../../build_qa/move-cache-1225/post4/actions.csv) · [移动](../../build_qa/move-cache-1225/post4/motion.csv) · [撤销核验](../../build_qa/move-cache-1225/post4/stderr.log)

负数轮号是预热记录。正式两版均未插入内部计时器，动作文件中的 apply_ms 和 sync_ms 为未采样占位值，汇总未使用这两列。

## 测试清理

保留测试版、依赖、复现所需的基线源码、脚本、日志和测量记录。按[本轮清单](../../build_qa/move-cache-1225/cleanup.csv)逐项清理 449 个文件，包括地图与 WAD 副本、对照程序临时副本、编译中间文件和缓存，按文件长度释放 546,069,030 字节，约 520.8 MiB。清理后运行 `gams.exe --smoke-test`，[退出码为 0](../../build_qa/move-cache-1225/smoke.log)。
