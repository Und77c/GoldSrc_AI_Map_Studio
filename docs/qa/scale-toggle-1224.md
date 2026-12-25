# 3D 缩放手柄与 G 直接移动专项验证

2026-12-24，Windows x64，MSVC 2022 Release，Qt 6.8.1，Vulkan，NVIDIA GeForce RTX 5070。仅构建独立[测试版](../../build_qa/scale-toggle-1224/gams.exe)。初始提交 `7db42e6`，无暂存改动，[状态](../../build_qa/scale-toggle-1224/baseline.txt)共 428 条，[已跟踪差异](../../build_qa/scale-toggle-1224/diff-stat.txt)涉及 376 个文件。保留原改动。[本轮修改的 13 个已有文件](../../build_qa/scale-toggle-1224/changes.diff)以工作区快照为准。当前主程序仍为 `sweep-1224`。

## 功能实测

- [100%](../../build_qa/scale-toggle-1224/final100/result.log) 和 [150%](../../build_qa/scale-toggle-1224/final150/result.log) 分别通过相同的 11 项测试。[100% 渲染记录](../../build_qa/scale-toggle-1224/final100/result.xml)和 [150% 渲染记录](../../build_qa/scale-toggle-1224/final150/result.xml)中普通门视图均为 Vulkan 直接呈现。[启动检查](../../build_qa/scale-toggle-1224/smoke.log)退出码 0。
- [3D 选项](../../build_qa/scale-toggle-1224/final100/options.png)中缩放手柄默认关闭。覆盖旧设置缺项、取消、保存、关闭后原位置点击、[只开缩放](../../build_qa/scale-toggle-1224/final100/scale-only.png)、模型与精灵等比缩放、移动轴和旋转互斥。
- [G 移动四视图](../../build_qa/scale-toggle-1224/final100/grab.png)直接显示选中对象，转向、移动和滚轮调距时不写草稿。检查了放下、取消、失焦、切换选区、混选间距和撤销。对比[移动中](../../build_qa/scale-toggle-1224/final100/held1.png)与[放下后](../../build_qa/scale-toggle-1224/final100/placed1.png)的 3D 图像，排除准星和距离文字，固体、精灵和模型分别要求超过 50 个像素发生变化，其中至少 95% 与放下后完全一致。
- 首次[图像检查](../../build_qa/scale-toggle-1224/livecheck/result.log)受到门放下后恢复路径线的影响。改用静态固体隔离位移，门本身仍保留独立检查。150% 连续开窗时复现[访问异常](../../build_qa/scale-toggle-1224/check150/result.log)，[调用栈](../../build_qa/scale-toggle-1224/stack.txt)定位到截图期间读取 Qt 绘图缓冲区。先识别截图目标，再检查窗口和缓冲区可用性，原操作复测通过。最终测试移除了临时诊断代码。

## 压力测试实测

合成地图共 4,225 个固体和 258 个点实体。窗口 1480 × 920，四视图，系统界面缩放因子 1，网格 16。每个场景预热 16 次后计 120 次。G 连续改变视点、角度和滚轮距离，缩放连续拖动模型或精灵手柄。每轮另做 20 次开关检查。检查移动和缩放中草稿版本不变，取消后地图字节不变。

计时从派发视点及滚轮变化或缩放拖动开始，到处理完本次 Qt 刷新事件为止，单位毫秒。P95 取排序后第 95 百分位向上取整的样本。初版为已改成直接移动、还未做缓存优化的版本，每项 120 个样本。最终列合并两轮，每项 240 个样本。

| 场景 | 初版中位数 | 初版 P95 | 最终中位数 | 最终 P95 | 最终最大值 |
| --- | ---: | ---: | ---: | ---: | ---: |
| G 单固体门 | 24.31 | 25.76 | 2.44 | 2.94 | 8.62 |
| G 128 块组合门 | 34.76 | 36.36 | 7.45 | 8.29 | 9.02 |
| G 精灵 | 23.94 | 24.66 | 2.22 | 2.56 | 2.81 |
| G 模型 | 23.87 | 25.39 | 2.03 | 2.32 | 5.13 |
| 精灵缩放 | 4.55 | 4.91 | 4.73 | 5.26 | 5.76 |
| 模型缩放 | 4.53 | 4.84 | 4.66 | 5.14 | 6.80 |

[初版](../../build_qa/scale-toggle-1224/firstbench/samples.csv)加入[静止 2D 画面缓存](../../build_qa/scale-toggle-1224/bench2/samples.csv)后，单门和组合门的中位数分别为 2.40 和 13.42 毫秒。尝试[所有移动固体都动态绘制](../../build_qa/scale-toggle-1224/bench3/samples.csv)后分别为 5.85 和 7.35 毫秒。因此最终单固体使用局部更新，多固体抓取期间动态绘制。[第一轮数据](../../build_qa/scale-toggle-1224/finalbench/samples.csv)与[第二轮数据](../../build_qa/scale-toggle-1224/repeatbench/samples.csv)共 1,440 次更新均未超过 16.67 毫秒。缩放耗时略有波动，没有测出加速。

[第一轮结果](../../build_qa/scale-toggle-1224/finalbench/result.xml)、[第二轮结果](../../build_qa/scale-toggle-1224/repeatbench/result.xml)、[绘制记录](../../build_qa/scale-toggle-1224/finalbench/stderr.log)、[组合门截图](../../build_qa/scale-toggle-1224/finalbench/live2.png)。压力场景走 Vulkan 回读合成，direct 列均为 0。耗时不包含首次抓取、放下、屏幕实际呈现或输入设备延迟，不能直接换算显示帧率。未测真实地图、长时间持续运行、其他硬件和 150% 下的压力负载。仅做专项验证，未跑全量回归、修改真实地图、启动游戏或打包。

## 复现

在项目根目录用 PowerShell 执行。[构建脚本](../../build_qa/scale-toggle-1224/build.cmd)使用[专项配置](../../build_qa/scale-toggle-1224/focus.cmake)仅保留相关 UI 测试单元。[完整编译日志](../../build_qa/scale-toggle-1224/full-build.log)、[窗口修复编译](../../build_qa/scale-toggle-1224/guard.log)、[移除诊断后重新链接](../../build_qa/scale-toggle-1224/final-build.log)。编译中有局部变量遮蔽和 Qt 自带翻译目录提示。[验证脚本](../../build_qa/scale-toggle-1224/check.ps1)设置独立临时目录及筛选条件，[统计脚本](../../build_qa/scale-toggle-1224/stats.ps1)按场景输出每轮结果。复跑请使用新的输出名。

```powershell
$b = 'build_qa/scale-toggle-1224'
& "$b/build.cmd"
& "$b/gams.exe" --smoke-test
& "$b/check.ps1" -Tag rerun100 -Scale 1
& "$b/check.ps1" -Tag rerun150 -Scale 1.5
$env:GAMS_GRAB_STRESS = '1'
$env:GAMS_PRESENT_TRACE = '1'
$env:QT_FORCE_STDERR_LOGGING = '1'
foreach ($tag in 'rerunA','rerunB') {
    & "$b/check.ps1" -Tag $tag -Scale 1 -Filter 'Grab3D.StressLiveMovement'
    & "$b/stats.ps1" $tag
}
```

## 清理核验

保留测试程序、运行依赖、报告、日志、原始测量和截图。按[本轮清单](../../build_qa/scale-toggle-1224/cleanup.csv)逐一核对路径与占用，移除编译中间文件、临时诊断文件及重复截图等 521 个文件，按文件长度合计 521,096,824 字节（496.96 MiB），无跳过项。[清理后启动检查](../../build_qa/scale-toggle-1224/post-clean.log)退出码 0。`git diff --check` 通过，相对初始状态仅新增本报告的文件条目。
