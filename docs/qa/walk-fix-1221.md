# F5 行走节拍、切换与内存 · 2026-12-21

[测试版（已清理）](refine-1224.md#archive-walk-fix-1221) · [上轮压力测试](walk-stress-1221.md) · [基线数据](../../build_qa/walk-stress-1221/summary.csv) · [本轮工作区状态](../../build_qa/walk-fix-1221/start.txt)

## 条件和方法

基于 56a1d5b 和工作区原有 77 项修改、55 项未跟踪文件，暂存区为空。使用 Windows x64、MSVC 2022、Qt 6 Widgets、Ninja Release，Qt 缩放 100%。以同一台 RTX 5070 的 Vulkan 直出和合成绘制合成 MAP。未运行游戏、HLDS 或全量回归，未使用真实地图、更新主程序或打包。

按上轮的操作、采样和统计方式对照，两档实际视口为 1004×647 和 1328×768。每组独立进程，首轮依次站立、W 前进、跳蹲、右键转向、V 飞行转向。鼠标事件由 Qt 定时器每 8 毫秒注入。其余轮次连续进入和退出。每轮检查当前状态、渲染方式和地图修订号，结束时核对原始 MAP 字节。

按每段首秒之后读到的 HUD 统计完成的新帧，同时记录相邻 Paint 起始时间差。进入与退出单独计时，包括按键派发和处理一次 Qt UpdateRequest。每次切换后再等 70 毫秒采集进程私有字节。P95 为升序第 ⌈0.95 × N⌉ 项。统计不包含段间空档，不能代表显示器扫描输出、端到端输入延迟或独立显存占用。

## 100 FPS 实测（普通四视图）

六组 404 轮进出，共采集 175 秒动作数据。30 段动作的 HUD 在首秒后均为 100 FPS，上轮右键和飞行转向为 202 至 226 FPS。17,479 个段内绘制间隔的最大值 11.966 毫秒，各段中位数在 10.003 至 10.015 毫秒，P95 在 10.858 至 10.993 毫秒。飞行转向时角色中心连续相同的相邻绘制从 4,181 对降为 0 对，横向位移检查通过。

[逐段统计](../../build_qa/walk-fix-1221/summary.csv) · [两次测量对照](../../build_qa/walk-fix-1221/comparison.txt) · [对照脚本](../../build_qa/walk-fix-1221/compare.py) · [测试程序哈希](../../build_qa/walk-fix-1221/hashes.txt)

短循环的首次进入和进出中位数均为毫秒，长循环见下节。

| 原始数据 | 固体数 | 模式 | 轮次 | 首次进入 | 进入中位数 | 退出中位数 |
|---|---:|---|---:|---:|---:|---:|
| [direct](../../build_qa/walk-fix-1221/direct.csv) | 35,881 | 直出 | 32 | 27.124 | 10.820 | 9.192 |
| [composite](../../build_qa/walk-fix-1221/composite.csv) | 35,881 | 合成 | 32 | 13.187 | 8.781 | 6.944 |
| [largeDirect](../../build_qa/walk-fix-1221/largeDirect.csv) | 105,880 | 直出 | 20 | 34.862 | 12.707 | 9.638 |
| [largeComposite](../../build_qa/walk-fix-1221/largeComposite.csv) | 105,880 | 合成 | 20 | 21.871 | 11.194 | 7.958 |

## 进出与内存实测

下表以同配置长循环的进出计时对照，单位毫秒。首次进入包含在中位数和 P95 中。

| 组别 | 首次进入 | 进入中位数 | 进入 P95 | 退出中位数 | 退出 P95 |
|---|---:|---:|---:|---:|---:|
| 35,881 个固体直出 100 轮，原版 | 38.210 | 24.703 | 26.909 | 19.896 | 21.906 |
| [同组优化后](../../build_qa/walk-fix-1221/endurance.csv) | 27.882 | 11.212 | 12.393 | 9.390 | 10.118 |
| 105,880 个固体直出 200 轮，原版 | 57.231 | 44.136 | 46.418 | 26.952 | 28.678 |
| [同组优化后](../../build_qa/walk-fix-1221/largeFinal.csv) | 38.402 | 12.806 | 14.174 | 9.766 | 11.144 |

大场景 200 轮的进入中位耗时降低 71.0%，退出降低 63.8%。进入仍有 3 次超过 16.67 毫秒，其中首次为 38.402 毫秒。持续行走的 10 毫秒目标不包含场景初始化。

退出后进程私有内存以前五次和最后五次的中位数比较。大场景从原来增加 9.797 MiB 降为增加 0.973 MiB（1567.621 → 1568.594）。按每 20 轮求均值，从第 41 到第 160 轮的六段均为 1568.691 MiB，最后一段为 1568.594 MiB。小场景从原来增加 4.969 MiB 降为增加 3.883 MiB（792.000 → 795.883），后 50 轮每十轮均值在 795.883 至 795.910 MiB。两组后半程都没有延续上轮的增长趋势，未逐项追踪堆分配，不能证明所有场景都不存在泄漏。

选择保留进入前的分隔条刷新。[只处理退出布局的中间版本](../../build_qa/walk-fix-1221/largeRepeat.csv) 进入中位数为 10.443 毫秒，但同样 200 轮的内存增加 3.707 MiB，仍会先绘制小尺寸 HUD 再切换窗口。[最终版跟踪](../../build_qa/walk-fix-1221/trace4.log) 在同一合成地图内反复切换期间保持直出状态。

## 定位

右键输入会在 100 Hz 行走时钟之外请求额外绘制。保留每次输入的角度变更和俯仰限制，在下个有效步进统一通知视图。保持用户主动选择的更低帧率和节能限制。

进出时保留可复用的 Vulkan 呈现窗口，恢复四视图前先更新分隔条布局，绘制时重新检查显示条件。无光源且无发光材质时跳过遮挡物副本。普通静态世界按 Qt 共享的固体列表复用面检查和碰撞分组，变更或关闭文档时丢弃。角色、灯光、机关均独立初始化。编辑和预览各记一次相同设备信息，渲染器变化时重新记录。

带跟踪的诊断轮次单独保存，未计入性能对照。[首轮调整后](../../build_qa/walk-fix-1221/trace2.log) 可见恢复四视图时连续重建两次交换链。[分隔条调整后](../../build_qa/walk-fix-1221/trace3.log) 直接恢复到 662×382。单独启动诊断时曾缺少 Qt6Test.dll，已从项目依赖补齐。头文件改动后部分旧对象链接失败，已强制重编受影响对象。

## 布局复核与最终版

完成上述六组普通四视图测量后，[首轮专项检查](../../build_qa/walk-fix-1221/verify.log) 发现单独最大化并滚轮缩放俯视图时，进出 F5 后原画面未保持一致。[上轮程序](../../build_qa/walk-fix-1221/beforeLayout.log) 单项两次通过，[改动后](../../build_qa/walk-fix-1221/afterLayout.log) 两次复现。将进入前的分隔条刷新限定到普通四视图，保留独立窗口和已最大化布局的原切换顺序。[原图像断言连续两次通过](../../build_qa/walk-fix-1221/layout1test.log)。此修改保留了前面六组使用的四视图处理路径。

[最终测试版哈希](../../build_qa/walk-fix-1221/verified-hashes.txt) · [专项命令](../../build_qa/walk-fix-1221/verified.ps1) · [运行日志](../../build_qa/walk-fix-1221/verified.log) · [逐项结果](../../build_qa/walk-fix-1221/verified.xml)

最终版 30 项专项检查全部通过。覆盖旧 OpenGL 设置下使用 Vulkan、四视图恢复、鼠标自动观察、FPS 计数、缓存开关、照明、渲染资源生命周期、CS 1.6 参考轨迹、静态世界墙面改为 NOCLIP 再恢复、薄墙滑动、蹲起、梯子、水中出入、传送与门。压力测试使用关闭自动观察的右键拖动，未对默认捕获模式持续注入物理鼠标移动。未验证其他显卡、真实地图、4K 或长达数小时的会话。

最终版追加[同一大场景直出 200 轮](../../build_qa/walk-fix-1221/layoutFinal.csv)，见[统计](../../build_qa/walk-fix-1221/layout-summary.csv) 和 [GoogleTest 日志](../../build_qa/walk-fix-1221/layoutFinal.log)。五段动作 HUD 均为 100 FPS，2,496 个绘制间隔最长 11.947 毫秒。首次进入 35.162 毫秒，进入中位数 12.808、P95 为 14.158 毫秒，退出中位数 9.966、P95 为 11.053 毫秒。退出后私有内存前五轮和末五轮中位数为 1565.027 和 1567.426 MiB，增加约 2.40 MiB。第 41 至 160 轮均为 1567.523 MiB，最后 20 轮均为 1567.426 MiB。本组单独统计，未并入前述 404 轮。

## 复现

命令在项目根目录执行。VS 2022 x64 开发环境的 CMake 参数与[原报告](walk-stress-1221.md)一致，独立目录改为 `build_qa/walk-fix-1221`。[配置](../../build_qa/walk-fix-1221/configure.log) · [六组压测构建](../../build_qa/walk-fix-1221/fourth.log) · [最终链接](../../build_qa/walk-fix-1221/layout1.log) · [压测脚本](../../build_qa/walk-fix-1221/stress.ps1) · [运行记录](../../build_qa/walk-fix-1221/runs.txt) · [统计脚本](../../build_qa/walk-fix-1221/analyze.py)

```powershell
$b='build_qa/walk-fix-1221'
cmake --build $b -j 7 --target gams_ui_tests gams
& "$b/stress.ps1" largeFinal 1 1 1 200 5000
& "$b/stress.ps1" endurance 1 0 0 100 10000
& "$b/stress.ps1" largeComposite 0 1 1 20 5000
& "$b/stress.ps1" direct 1 0 0 32 5000
& "$b/stress.ps1" composite 0 0 0 32 5000
& "$b/stress.ps1" largeDirect 1 1 1 20 5000
& "$b/target.ps1"
python -B "$b/analyze.py" direct composite largeDirect largeComposite endurance largeFinal
python -B "$b/compare.py"
& "$b/verified.ps1"
& "$b/stress.ps1" layoutFinal 1 1 1 200 5000
python -B "$b/layout-stats.py" layoutFinal
```

以上记录原始命令。复测保留的测试版时跳过编译并为各组换用新名称，压测脚本拒绝覆盖已有 CSV。需要重新构建时先按原报告配置新目录，脚本中的测试目录也要同步更改。编译中间文件已经按项目要求清理。

## 清理

保存报告和测量数据后，按[实际删除清单](../../build_qa/walk-fix-1221/cleanup.txt)移除 460 个本轮生成的编译中间件、缓存、临时副本及空日志，合计 561,807,524 字节（535.78 MiB）。保留测试版、依赖和诊断数据。清理后执行 `gams.exe --smoke-test`，[退出码为 0](../../build_qa/walk-fix-1221/smoke.log)。[静止刷新、四视图返回和碰撞缓存三项复查通过](../../build_qa/walk-fix-1221/standard.log)。
