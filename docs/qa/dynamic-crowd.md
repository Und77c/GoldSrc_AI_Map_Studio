# 大型 MAP 动态 SPR 与 MDL 压测

2026-12-20，Windows x64，Ryzen 5 5600X、RTX 5070、32 GiB 内存。使用 [ctrl-cycle 测试版](../../build_qa/ctrl-cycle/gams_ui_tests.exe)，MSVC 2022、Qt 6.8.1、CMake Ninja Release、GoogleTest。[程序和底图摘要](../../build_qa/dynamic-1220/hashes.txt)。当前提交 `8d95164a8c7c8f0520dab058332994400e5768eb`，开工时 [77 个已修改文件、42 个未跟踪项](../../build_qa/dynamic-1220/initial.txt)，[未暂存差异统计](../../build_qa/dynamic-1220/diff.txt)，无暂存差异。本轮只做 QA。

## 实测方法

把项目内合成的 [Abyss_empty.map](../../build_qa/round12/turbine/Abyss_empty.map) 原样作为底图，追加完整的 cycler 和 env_sprite 实体，再由编辑器 openMap 从磁盘打开。每张图含 38,802 个固体、194,412 个面、13 种贴图和 64 个原有点实体。动态数量按实例算。共用 24 份双骨骼风扇 MDL（33 帧）和 48 份 SPR（32 帧），动画速度 12 至 35 帧每秒。使用两种透明混合模式。不同密度按阵列间距缩放物体，保持覆盖范围相近。[输入文件校验](../../build_qa/dynamic-1220/inputs.csv)。

[实窗测试](../../tests/integration/editor_layout.cpp)使用原生 1920×1080、Vulkan 直接呈现、纹理模式、模型不限视距、地图视距 32768。开启模型动画、静态缓存、合批与空间剔除，关闭贴图动画、超采样和限帧。视角固定在 (−16, 0, 64)，朝 +X，水平视角 73°，阵列位于 x=210 和 220。预热后用相邻 Qt Paint 开始时间计算间隔，重绘频率为总间隔数除以总间隔时间。连续动画定时器目标间隔 10 ms。

打开时间只计 openMap 调用。首次重绘从打开开始计到设置资源、视图并首次调用 repaint 返回，早于切换到固定视角。每档两次独立进程，打开和首次重绘取两次中位数。内存每 100 ms 采样，取进程峰值工作集计数的最大值，含加载。每次采 10 秒，各 8,192 个的第二次采 30 秒。合并同档进程内间隔，P95 取升序第 ⌈0.95n⌉ 项。追踪轮另列。

## 实测结果

| 动态 MDL + SPR | 打开 / 首次重绘 ms | 重绘次数/秒 | 间隔中位 / P95 ms | 最慢 ms | 间隔数 | 峰值 MiB |
|---|---:|---:|---:|---:|---:|---:|
| 2,048 + 2,048 | 564 / 605 | 95.7 | 10.26 / 11.75 | 16.31 | 1,913 | 737 |
| 4,096 + 4,096 | 658 / 698 | 84.0 | 11.78 / 13.20 | 18.42 | 1,677 | 744 |
| 8,192 + 8,192 | 857 / 897 | 69.9 | 14.20 / 15.58 | 25.35 | 2,795 | 764 |
| 16,384 + 16,384 | 1,429 / 1,476 | 51.4 | 19.20 / 21.70 | 36.05 | 1,026 | 817 |
| 仅 8,192 MDL | 510 / 550 | 79.2 | 12.48 / 13.88 | 16.15 | 791 | 722 |
| 仅 8,192 SPR | 552 / 594 | 100.0 | 10.00 / 10.81 | 13.09 | 998 | 722 |

[各次结果](../../build_qa/dynamic-1220/results.csv)及同目录各标签的 .log、.csv、.mem.csv 文件分别保留测试输出、重绘时间戳和内存采样。13 次实窗测试均通过，点数与输入一致，omitted=0，直接呈现回退计数均为 0。[最高档追踪](../../build_qa/dynamic-1220/trace16k.log)记录到 16,384 个可见模型、2,359 次叠加绘制和约 2,326 万个三角形。该采样早于正式计时。叠加绘制含合批，不能据此逐个确认 SPR 的最终可见像素。

以 60 次/秒的 16.67 ms 作参考，各 8,192 个时 38/2,795 个间隔超过该值，各 16,384 个时全部超过，且一次超过 33.33 ms。两组单类对照各测一次、10 秒。相同数量的风扇对重绘速度影响更大，SPR 单独测试已接近动画定时器频率。按 [HINT 与 VIS 排查方法](hint-vis.md)核对慢视点，合成 MAP 没有 BSP 叶区或 PVS，两组阵列也都刻意放在相机正前方、第一排棱柱之前。未发现需要隔开的隐藏区域，未做 HINT 切分。

## 另测运动和动画正确性

[7 项 GoogleTest](../../build_qa/dynamic-1220/endurance.xml)通过，包括旧 OpenGL 设置下的 Vulkan 选择、SPR 缓存、动画点选和混合动画。[固定轨迹](../../build_qa/dynamic-1220/endurance.log)直接构造 8,192 个 MDL 和 32,768 个 SPR，逐个检查资产已解析，移动与转头两轮共 384 帧。此项不加载大图底图。同步回读的 383 个完成间隔中位数 16.47 ms、P95 21.60 ms，包含额外点选和画面摘要开销。32 次点选中位数 2.84 ms、P95 3.47 ms。两轮六对截图摘要均一致，第二轮纹理上传计数为零。

[另一次对照](../../build_qa/dynamic-1220/exact.log)也通过。关闭合批后的 Vulkan 参考画面、三角形数和可见模型数在 192 帧中逐帧相同。另取六帧与 CPU 混合对照，RGB 通道平均绝对差 0.30 至 0.48（满量程 255），单通道最大差 247，最多一帧 592 个像素有通道差超过 5。此对照不计入速度。

## 复测

原日志留在 [本轮 QA 目录](../../build_qa/dynamic-1220)。使用本机已有合成底图、WAD、[动画素材](../../build_qa/round14/assets)和测试程序。下列命令从项目根目录运行，使用新子目录防止覆盖。需要 Python 和 psutil。首轮 trace2k 的测试和数据写入成功，随后 Python 在终端打印日志时遇到 GBK 编码错误，后续使用 UTF-8。追踪轮均未计入主表。

```powershell
$src = "$PWD/build_qa/dynamic-1220"
$q = "$PWD/build_qa/dynamic-repeat"
New-Item -ItemType Directory -Path $q,"$q/tmp" -ErrorAction Stop
Copy-Item "$src/*.py" $q
$env:PYTHONUTF8 = '1'
$env:TMP = $env:TEMP = "$q/tmp"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_ENDURANCE_CYCLES = '2'
$exe = "$PWD/build_qa/ctrl-cycle/gams_ui_tests.exe"
& $exe '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance:ViewPerformance.VulkanAnimatedCrowd:ViewPerformance.VulkanSprite*:ViewPerformance.PointSamplingMatchesFullFrameAcrossAnimationAndOcclusion:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings' "--gtest_output=xml:$q/endurance.xml" *> "$q/endurance.log"
python -B "$q/run.py" trace2k,2048,2048,4 mix2a,2048,2048,10 mix4a,4096,4096,10 mix8a,8192,8192,10 trace8k,8192,8192,5 mix8b,8192,8192,30 mix4b,4096,4096,10 mix2b,2048,2048,10
python -B "$q/run.py" trace16k,16384,16384,5 mix16a,16384,16384,10 mdl8a,8192,0,10 spr8a,0,8192,10 mix16b,16384,16384,10
$env:GAMS_ENDURANCE_CYCLES = '1'
$env:GAMS_ENDURANCE_EXACT = $env:GAMS_ENDURANCE_COMPARE = '1'
& $exe '--gtest_filter=ViewPerformance.VulkanAnimatedEndurance' "--gtest_output=xml:$q/exact.xml" *> "$q/exact.log"
python -B "$q/audit.py"
python -B "$q/check.py"
```

## 范围与未验证项

本轮未修改应用程序、启动游戏、接触真实地图、编译 BSP 或打包。实测限于此机的编辑器视口与独立动画测试。未测显示器实际显示帧率、游戏帧率、真实地图、数千份各不相同的资源、长期内存变化或其他硬件。未估算性能上限。

## 清理与复核

按[清理清单](../../build_qa/dynamic-1220/cleanup.csv)逐项核对独立目录、重解析点、文件名与哈希，删除 6 份 MAP、72 份动画素材副本和 1 份 WAD 副本。确认 79 个路径均已移除，文件长度合计 148,387,991 字节（141.51 MiB）。保留原始合成素材、测试程序、本轮脚本、日志、摘要和测量数据。清理脚本仅适用于本次原始目录。
