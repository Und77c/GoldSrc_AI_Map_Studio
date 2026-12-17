# 第十四轮 Vulkan 动画长测

仅使用项目内的合成素材。所有程序和日志留在 `build_qa`。本轮复用上一轮的 MSVC 2022、Ninja、Qt 6.8.1 Release 构建目录，另在 `build_qa/round14` 保存独立输入、对照程序记录和测量数据。下列命令从项目根目录运行。

## 输入和程序

```powershell
$q = "$pwd/build_qa/round14"
$exe = "$pwd/build_qa/round13/clean/gams_ui_tests.exe"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_FORCE_STDERR_LOGGING = "1"
if (!(Test-Path "$q/assets")) { python -B benchmarks/round14/fixtures.py }
& "$q/build.cmd"
& $exe '--gtest_filter=ViewPerformance.VulkanSpriteCache*:ViewPerformance.VulkanAnimatedCrowd'
```

本机的 `build.cmd` 调用已有的 CMake 构建目录，目标为 `gams_ui_tests` 和 `gams`。已配置的开发者终端也可直接运行 `cmake --build build_qa/round13/clean --target gams_ui_tests gams -j 5`。生成器拒绝覆盖已有素材，生成前校验默认风扇与仓库中的二进制完全相同。

## 固定轨迹与画面

```powershell
$env:GAMS_ENDURANCE_ASSETS = "$q/assets"
$env:GAMS_ENDURANCE_CYCLES = "2"
$test = "--gtest_filter=ViewPerformance.VulkanAnimatedEndurance"
& $exe $test *> "$q/repeat.log"
$env:GAMS_ENDURANCE_COMPARE = "1"
& $exe $test *> "$q/compare-repeat.log"
Remove-Item Env:GAMS_ENDURANCE_COMPARE,Env:GAMS_ENDURANCE_CYCLES
python -B benchmarks/round14/summarize.py "$q/repeat.log" --out "$q/repeat.csv"
```

场景有 8,192 个 MDL 和 32,768 个 SPR。模型阵列为 128 列、64 行，精灵分四层排列。每轮按相同顺序绘制 192 帧。前 64 帧保持朝向，之后往返转头 21°，相机前后和左右移动。模型与精灵按帧号推进动画，循环开头恢复同一视点、动作和选择。每 12 帧查一次屏幕中心附近的实体编号，每 32 帧计算一次全图 SHA-256。固定轨迹计时含同步渲染与颜色回读。两次绘制完成之间还包括测量代码，因而相邻帧间隔可能受点选和摘要影响。

单独的 `GAMS_ENDURANCE_COMPARE` 在第一轮另画六张带点选编号的参考图，强制由 CPU 混合精灵，统计 RGB 通道误差和中心点命中。该模式只用于检查画面。

## 连续压力测试

```powershell
python -B benchmarks/round14/monitor.py $exe soak-repeat 600
python -B benchmarks/round14/monitor.py $exe direct-repeat 50 --direct
python -B benchmarks/round14/summarize.py "$q/soak-repeat.log" "$q/direct-repeat.log" --out "$q/summary-repeat.csv"
python -B benchmarks/round14/summarize.py "$q/soak-repeat.log" --minutes --out "$q/minutes-repeat.csv"
```

需要 Python 3.10 以上、psutil、pywin32 和 Windows 的 GPU Process Memory 计数器。监测器按测试进程编号读取专用显存、私有内存和工作集，约每秒采样一次。缺失显存样本用 -1 表示，不参与汇总。使用新标签避免覆盖原日志。直出会开启 1920×1080 窗口，需要原生尺寸和 100% 缩放。

按时长运行时关闭逐帧点选和摘要，每轮仍检查首帧是否一致。日志中 `frame` 行记录帧号、累计时间、单帧渲染耗时、相邻帧完成间隔、点选耗时、命中编号、Vulkan 设备本地堆用量、纹理缓存、回读字节、纹理数、上传张数、可见模型数、模型绘制次数、透明绘制次数、三角形数、录制毫秒、帧结束毫秒和异步 GPU 毫秒。前三个时间与点选使用纳秒。时间分位数按最近秩计算，单列第一帧冷启动。按分钟表按完成时间分桶，跨越终点的最后一帧归入最后一分钟。

## 本机数据

汇总中的 `base` 为开始时的程序，`mid` 只修复精灵缓存，`compact` 为加入精灵实例和投影复用后的版本。三者都跑两轮固定轨迹。原版最后的零深度回读断言如期失败，前 384 帧仍完整记录。`soak` 和 `direct` 为新版按时长运行的结果。测试记录见 [summary.csv](summary.csv) 和 [minutes.csv](minutes.csv)。纹理缓存和 Vulkan 堆列使用字节，Windows 进程统计列使用 MiB。

本机另用 `build_qa/round14/desktop.py` 在直出进程启动六秒后调用已有的独立 DXGI 测量器 `build_qa/round12/display_clock.exe`，区域参数为 `540 399 840 284 36`。采样带位于主屏中央，持续检查窗口归属。按覆盖区域至少 90% 且相邻像素摘要变化的时钟计算间隔。[原始时间戳](desktop.csv)仅包含数字和像素摘要。
