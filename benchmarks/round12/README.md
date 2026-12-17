# Vulkan 第十二轮复测

在仓库根目录运行。只使用 `build_qa/round12` 的独立程序和合成数据，保持主屏原生 1920×1080、120 Hz。桌面采集需要无人操作。检测到其他输入、失焦、分辨率变化或该目录下出现 `secondary.stop` 时停止。先确认上一批进程已退出。中断目录留存，不覆盖。

## 文件与环境

本机 QA 目录保留了 `build.cmd`、`clean/before.exe`、`clean/gams_ui_tests.exe`、`display_clock.exe`、`proof.exe`、`hud.exe` 和 `turbine`。before 是加了相同点选计时的优化前测试程序。测试框架为每个用例指定临时 INI 目录。不会启动游戏。生成器和测量器分别使用 MSVC 2022、Python 3 及已有的 pywin32、psutil、Pillow。

```powershell
$qa = "$pwd/build_qa/round12"
& "$qa/build.cmd"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:GAMS_TURBINE = "$qa/turbine"
$env:GAMS_QA_VULKAN_ONLY = '1'
```

## 点选与高亮

`pick.py` 在 Abyss 副本的 worldspawn 最前面插入两个 SLATE 笔刷，另存为 Pick.map。相机位于 (−16, 0, 64)，朝 +X，水平视角 73°，远裁剪 32768。左右目标的近面 x=48，中心 y 分别为 11 和 −11，z=64。预期编号固定为 (0,0)、(0,1)。两个采样区均为 40×4 像素，在同一条 600×4 的 DXGI 采样带内。点击位置分别为 (738,501) 和 (1182,501)。

每轮打开新进程，静置预热 10 秒，每秒一次，交替投递 100 次左键按下和松开。default 保留直出缺省值，1 显式打开，0 显式关闭。三种情况都使用上述相同压力设置。旧程序开启直出后选中会回退，原测试的零回退断言会失败。保留退出码、错误和原始画面用于诊断。

```powershell
python -B benchmarks/round12/pick.py base --before
python -B benchmarks/round12/pick.py final
python -B benchmarks/round12/measure.py base final
```

已有 complete 且输入、参数、计时和文件完整的目录会跳过。复跑请用新的字母数字前缀。probe 开头的短测选择 verify 程序并记录 Qt 视图耗时，不列入正式组。每个目录有输入 events.csv、时钟原点 clock.txt、帧时间 display.csv、采样带 display.csv.bgra、窗口日志 launch.log 和逐条配对 paired.csv。采样带按 BGRA 读取。预期选中区至少 144 像素满足 R>150、G<65、B<75，另一区至少 144 像素满足 B>G>R、B≥70、R<120。还要求前一帧状态正确、实际命中和最终选择编号匹配、时间在本次点击与下次点击之间。第一条只查从空选择变为高亮。其余点击同时核对上一处高亮消失。与目标无关的动画不计入结果。

dispatch_ms 为两条同步 Windows 消息耗时，queue_ms 为发送到进入编辑器点选的时间，handler_ms 为点选函数耗时，point_ms 是其中查询点实体的部分。Qt 可能排队处理事件，各项存在重叠，不能相加。highlight_ms 取发送到首次正确桌面帧的间隔，不包含面板物理响应。按最近秩计算分位数。超时、未命中、错选和无法配对单独计数。pilot 仅用于标定颜色和核查 Esc 行为，不纳入统计。

## 运动、慢帧和资源

```powershell
python -B benchmarks/round12/motion.py run
python -B benchmarks/round12/motion.py report
python -B benchmarks/round12/slow.py
python -B benchmarks/round12/repeat.py
python -B benchmarks/round12/creation.py
python -B benchmarks/round12/paced.py
```

沿用第十一轮的滚轮轨迹、桌面变化阈值与 GPU 计数器，强制检查实际 Vulkan、原生尺寸、直出、时钟、输入路径、完整画面和零回退。基线、复测交替执行，运动每轮预热 10 秒后采集 30 秒。Abyss 另测 60 秒、带计时日志的诊断轮和转向。不同进程间不拼帧间隔。1% Low 和 0.1% Low 是最慢相应比例的间隔均值的倒数，样本数向上取整。aligned.csv 记录每个桌面变化之前最近的提交，遇到队列和桌面合成时无法确定两者一一对应。

## 固定画面、逻辑与寿命

verify.cmd 使用相同编译选项另建测试目录。clean 保留主矩阵计时程序，verify 是增加资源创建时间日志和临近刷新时局部重绘的最终构建。verify/diagnostic.exe 另存了只加时间日志、还没调整重绘时机的测试程序。三次构建的文件哈希分别见 finalHashes.txt、diagnosticHashes.txt、pacedHashes.txt。复测时请保留 before.exe 和已有原始输出。soak.py 使用排他方式新建日志，已存在时请为新测试选择单独的输出目录。先用同级别的独立目录保留上一轮图像，再进行新采集。Qt 设置由测试进程隔离。

```powershell
& "$qa/verify.cmd"
New-Item -ItemType Directory -Force -Path "$qa/images" | Out-Null
$env:GAMS_LOCAL_EDIT_QA = '1'
$env:GAMS_BOUNDARY_QA = '1'
& "$qa/verify/gams_ui_tests.exe" '--gtest_filter=ViewPerformance.*-ViewPerformance.DirectTranslucent*:ViewPerformance.BspRoute:ViewPerformance.EditTiming:ViewPerformance.Round11TurbineMatrix:ViewPerformance.Round11SceneSwitchSoak'
python -B benchmarks/round12/ui.py phase pixels --build clean
python -B benchmarks/round12/pixel_checks.py
foreach ($scale in '1','1.25','1.5') {
    python -B benchmarks/round12/ui.py paced quick --scale $scale
}
python -B benchmarks/round12/ui.py paced compat
python -B benchmarks/round12/ui.py paced edit
python -B benchmarks/round12/soak.py
python -B benchmarks/round12/resources.py
python -B benchmarks/round12/test_measure.py
python -B benchmarks/round12/check.py
```

## 原始数据索引

以下表格由本机 `build_qa/round12` 目录中的原始日志和像素带生成。Git 中保存脚本、统计和原始数据位置。快速回归日志按末尾编号递增，含 Interrupted 的文件仅作中断记录。每批标准采样须等前一批结束，脚本不依赖定时任务。

| 表格 | 依据和字段 |
| --- | --- |
| [主索引](index.csv)、[排除记录](excluded.csv) | path 相对于本机第十二轮 QA 根目录。18 轮点选和 54 轮正式运动。点选 status 是测试进程退出码，旧版主动直出保留 3 轮已知失败。 |
| [点选](clicks.csv)、[状态切换](transitions.csv) | paired.csv 及 launch.log。r12state 的 previous_ms 对应上个状态，swaps 统计该时间段发出的创建或调整请求，可能发生在记录 direct 之前。状态末尾缺少后继记录时记 N/A。 |
| [移动逐轮](motion.csv)、[移动合并](comparison.csv) | tag 指向原始目录。parameters.json、resources.json、events.csv、display.csv、display.csv.bgra、launch.log、proof.csv.bgra。Abyss 部分轮次另有 NVIDIA hud.csv.bgra。 |
| [慢帧](slow.csv)、[追踪分段](profile.csv) | trace 目录的 clock.txt、submits.csv、aligned.csv 和 pacing.csv。GPU 查询按同一槽位上一次提交回填，和 Qt 重绘用同一时钟。pipelines 是管线绑定次数，heap 为驱动报告的设备堆用量。 |
| [补测](repeat.csv)、[补测合并](repeat_comparison.csv)、[补测追踪](repeat_profile.csv) | 三对 Abyss 重复移动和三轮额外追踪。与主表分开，保留首批结果。 |
| [资源创建](creation.csv)、[额外诊断](diagnostic.csv) | 以计时起点为零，负数表示预热或初始化。时间测量的是 QRhi 创建调用，buffer_bytes 是缓冲区请求大小，不等于物理显存分配量。 |
| [重绘调整后](paced.csv)、[三轮合并](paced_comparison.csv)、[分段计时](paced_profile.csv) | verify 测试程序，tag 对应同名原始目录。flushes 只在带日志的追踪轮统计。 |
| [显存边界](budget.csv)、[局部编辑](edits.csv) | matrix1.log 的 boundary 行，red2cpu.log、localtests.log 的 local 行。upper=0/1 表示按完整笔刷向下或向上取整。 |
| [寿命](lifetime.csv)、[资源](resources.csv) | soak.log 每次换场景记录，soak.csv 每 5 秒采样进程。设备堆、私有内存、工作集按字节记录，句柄按个数记录。 |
| [离屏画面](pixels.csv)、[硬件与整数混合](interactive.csv)、[桌面直出](direct.csv) | images/vk-*.png，0、1、2、3 分别为着色、纹理、平面、线框。每像素取 RGB 三通道中的最大绝对差。phaseInitial 中受启动提示干扰的图像未纳入。 |

基线红灯和修复后日志请对照 [Vulkan 第十二轮报告](../../docs/performance/VULKAN_ROUND12.md)。图像参考另依赖第十一轮留存的 images/vk-*.png。复现脚本使用本机已有的 Python、pywin32、psutil 和 Pillow。脚本没有调整系统刷新率或安装驱动。
