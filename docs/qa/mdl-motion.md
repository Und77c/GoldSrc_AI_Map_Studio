# Vulkan 动态 MDL 在大型 MAP 中的移动压测

2026-12-20。基线为 `8d95164a8c7c8f0520dab058332994400e5768eb` 加现有工作区改动。开工时[77 项修改、43 个未跟踪项](../../build_qa/mdl-perf-1220/initial.txt)，无暂存。[差异统计](../../build_qa/mdl-perf-1220/diff.txt)与[渲染相关差异](../../build_qa/mdl-perf-1220/initial.diff)已保存。保留原有改动，只构建 [x64 QA 测试版（已清理）](refine-1224.md#archive-mdl-perf-1220)。

## 查到的原因

Vulkan 复用模型缓冲区开头连续的顶点和材质批次。原先灯光等标记也从这里写入，只要它排在风扇前面，后面的模型就不能进入常驻区。两个风扇与两个灯光交错的合成测试里，旧版[连续五帧均上传 228,984 字节](../../build_qa/mdl-perf-1220/markers-red2.log)，包括动画时间相同的前两帧。最初用带拾取图的路径[没有复现](../../build_qa/mdl-perf-1220/markers-red.log)，该场景下标记已推迟提交，改用日常颜色绘制路径才复现。

[WalkGpu::marker 和 resolve](../../apps/desktop/walk_gpu.cpp)现在保留标记的原始绘制位置，只推迟写入临时几何。开启大缓存与纹理批处理且连续空间仍可用时，最多暂存 2,048 个标记，超过后沿用直接写入。开始新帧清除未提交数据，切图释放暂存空间。模型姿势、材质、动画速度、视距、三角形数量和遮挡次序未简化。[定向复测](../../build_qa/mdl-perf-1220/markers-fixed.log)通过，核对变化和重复姿势、转头、选中着色、整图颜色、实体编号及相对上传量。

另试过按屏幕区域重排分离的同类模型。[试验版数据](../../build_qa/mdl-perf-1220/paired.csv)显示最高档移动重绘提升 3.2%，其余四档下降 3.2% 至 10.5%。已撤下这项试验，最终结果只含标记暂存改动。

## 同图实测条件

使用 [上轮](dynamic-crowd.md)的合成底图及动画素材，重新生成 6 张 MAP、24 个 MDL、48 个 SPR 和 1 个 WAD 副本。[79 个文件的大小与哈希](../../build_qa/mdl-perf-1220/inputs.csv)均与上轮一致。本轮对比四档混合场景和仅 MDL 对照。每图 38,802 个固体、194,412 个面和 64 个原有点实体。数量为共享资源的实例数。每次从文件载入，Vulkan 直接呈现，1920×1080，纹理模式，视角 73°，开启大缓存、静态笔刷缓存、剔除、纹理合批与模型动画。地图视距 32,768，模型不限视距。关闭限帧、超采样与贴图动画。

Windows x64、Ryzen 5 5600X、RTX 5070、32 GiB、MSVC 2022、CMake Ninja Release、C++20、Qt 6.8.1 Widgets、GoogleTest。两版使用相同的[实窗测试入口](../../tests/integration/editor_layout.cpp)。旧渲染源与初始工作区 [Git 文件摘要](../../build_qa/mdl-perf-1220/baseline.sha)一致。每版每档两个独立进程，按相反顺序各测一遍。单独的追踪轮不计速度。

- 每次在 (−16, 0, 64) 朝 +X 预热，先采 5 秒固定相机的 Qt Paint 开始间隔，连续动画定时器目标 10 ms。
- 然后强制同步重绘 360 次。第 i 步用角度 t=i°，眼位为 (−16+40sin t, 32sin 2t, 64+8sin t)，偏航 12sin t 度，俯仰 4sin 2t 度。计入改变视角和 repaint 返回耗时。核对一视点一重绘。动画使用经过时间，两版相机路径相同，实际播放时长有差异。
- 每档移动合并 720 步。FPS 用间隔数除以累计秒数，P95 取升序第 ⌈0.95n⌉ 项。移动主动触发刷新，可以超过固定视角定时器频率。内存取两次进程峰值工作集的较大值，含加载。

## 结果

| 动态 MDL + SPR | 移动 FPS 旧 → 新 | 增幅 | 移动中位 / P95 ms 旧 → 新 | 静止 FPS 旧 → 新 |
|---|---:|---:|---:|---:|
| 2,048 + 2,048 | 107.5 → 226.6 | 110.8% | 9.24 / 10.02 → 4.39 / 5.17 | 99.8 → 100.0 |
| 4,096 + 4,096 | 93.0 → 170.8 | 83.6% | 10.79 / 11.66 → 5.83 / 6.80 | 97.5 → 100.1 |
| 8,192 + 8,192 | 72.6 → 118.9 | 63.9% | 13.75 / 15.79 → 8.43 / 9.96 | 80.9 → 100.1 |
| 16,384 + 16,384 | 49.7 → 68.9 | 38.6% | 19.98 / 23.71 → 14.40 / 17.83 | 58.8 → 83.0 |
| 仅 8,192 MDL | 97.5 → 193.8 | 98.7% | 10.17 / 11.02 → 5.13 / 5.76 | 92.6 → 100.1 |

[汇总与分次数据](../../build_qa/mdl-perf-1220/final.csv)，[旧版原始数据](../../build_qa/mdl-perf-1220/before)和[新版原始数据](../../build_qa/mdl-perf-1220/final)。每档每轮验证对象数、零省略、零呈现回退。最高档打开中位数 1.40 → 1.36 秒，峰值工作集 835.68 → 821.69 MiB。中小档打开时间和内存略有上升，未证实加载或内存整体改善。[旧版追踪](../../build_qa/mdl-perf-1220/before/trace16k.log)和[新版追踪](../../build_qa/mdl-perf-1220/final/trace16k.log)在同视角各记录一次，模型相关上传计数 15,013,800 → 7,473,960 字节，包含临时实体数据。两版均有 16,384 个可见模型、23,261,563 个三角形和 16,385 次模型绘制调用。

各 16,384 个时，移动间隔超过 16.67 ms 的次数从 694/720 降到 101/720。见[慢帧坐标和同一步对照](../../build_qa/mdl-perf-1220/slow.csv)。最慢的第二轮第 175 步位于 (−12.51,−5.56,64.70)，偏航 1.05°、俯仰 −0.69°，单步反而从 20.50 增到 26.01 ms。按 [HINT 与 VIS](hint-vis.md) 核对，该路线正对有意暴露的阵列，合成源 MAP 无 BSP 叶区或 PVS，未发现应被墙体隔开的区域，未作 HINT 改动。

## 动态水面、贴图、火车、电梯和闪烁

在各 8,192 和各 16,384 的底图上追加 16 个固体和四个路径点。[生成脚本](../../tools/performance/animated_world.py)写入合成 WAD 与 MAP。[测试入口](../../tests/integration/view_performance.cpp)读取文件，逐个核实模型和精灵数量。实测 Vulkan 1920×1080，38,818 个固体。以下是本机教程经验，原文按 [reading.json](../../resources/tutorials/reading.json) 的 URL 查找，已核对缓存正文 SHA-256。

- The303 的 [Animated Textures](https://www.the303.org/tutorials/gold_texture_p4.htm) 和 [Water Textures](https://www.the303.org/tutorials/gold_texture_p6.htm) 分别介绍连续编号动画、可平铺水纹与感叹号前缀。对应摘要前缀为 12e25ea8e04b 和 e438f1248c0e。
- TWHL [Water](https://twhl.info/wiki/page/Tutorial:_Water)、[Elevators using func_train](https://twhl.info/wiki/page/Tutorial:_Elevators_using_func_train)、[Func_train Tutorial](https://twhl.info/wiki/page/Vlatitude:_Func_train_Tutorial) 介绍水实体、移动固体和按中心定位的路径点。摘要前缀依次为 4dfae7379223、736540a62972、c1a334d8d5e0。

本次池面用 func_water 和十张循环水纹，箭头用 +0BELT 至 +9BELT。测试按 10 Hz 切换水纹，箭头由渲染器按同一时钟换帧。三节橙色列车和绿色升降台均用 func_train，分别沿两组 path_corner 水平往返 192 单位、垂直往返 48 单位。由测试代码驱动几何和纹理坐标。两块面板位置完全重合，前层使用 renderfx=9 慢闪露出后层，效果可重复。未依赖不可预测的深度冲突。固定视角逐项改变五种效果，分别验证图像改变，恢复后验证与原图一致。

这一组用同一相机路线，每 2° 取一步，每轮 180 帧，每版两轮。动画时间按步骤固定，每步推进 1/30 秒，实际耗时单独实测。逐帧提交世界几何并同步回读 8,294,400 字节颜色，包含更新运动和绘制的时间，保存图片在计时之外。该模式和上表的实窗直接呈现计时口径不同，只比较组内新旧版。

| 各类实例数 | 同步渲染 FPS 旧 → 新 | 中位 / P95 ms 旧 → 新 | 模型相关上传中位字节 旧 → 新 |
|---:|---:|---:|---:|
| 8,192 | 15.03 → 16.18 | 65.75 / 72.74 → 61.03 / 67.38 | 13,638,642 → 6,032,268 |
| 16,384 | 13.60 → 14.50 | 73.51 / 77.59 → 68.69 / 74.49 | 14,821,206 → 7,238,742 |

[汇总](../../build_qa/mdl-perf-1220/world.csv)、[各轮画面哈希](../../build_qa/mdl-perf-1220/screens.csv)和[复现输入摘要](../../build_qa/mdl-perf-1220/repro.csv)。同目录 base8、base16 为旧版，test8、test16 为新版，后缀 b 表示第二次。逐帧核对可见模型数、三角形数和世界上传字节，同一步均一致。两档各四个不同位置截图的同位哈希一致，保留每档一套供查看。参见[起点](../../build_qa/mdl-perf-1220/test16/start.png)、[升降台升起](../../build_qa/mdl-perf-1220/test16/step45.png)、[列车到另一端并露出背板](../../build_qa/mdl-perf-1220/test16/step90.png)。

两档均有明显卡顿。新版最慢帧分别为第 150 步 96.44 ms 和第 71 步 81.69 ms，前者慢于旧版最慢的 82.22 ms。按上面的路线把步号乘二即可还原视点。两档世界几何上传中位数均为每帧 12,189,150 字节。此实验为移动世界显式使用流式几何，静态场景缓存没有参与。当前数据不能单独量化水纹、移动几何、透明叠加或回读各占多少耗时。源 MAP 仍无 PVS，未进行遮挡切分。

## 验收与边界

[146 项回归](../../build_qa/mdl-perf-1220/regression.xml)全部通过，含旧版 OpenGL 设置下的 Vulkan 选择、F5、标记、模型、透明面、精灵缓存与点选。原有三项禁用测试未运行。独立 8,192 MDL + 32,768 SPR 的 [旧版](../../build_qa/mdl-perf-1220/ref.log) 和 [新版](../../build_qa/mdl-perf-1220/regression.log) 各 384 帧，12 个画面摘要和 32 次点选编号相同。点选中位 / P95 为 2.43 / 2.78 → 2.49 / 2.79 ms，未见提速。[192 帧 Vulkan 逐帧对照](../../build_qa/mdl-perf-1220/exact.log)通过。随后新增的综合场景两档共 8 次计时均通过。原生窗口压测先于综合场景测试代码加入，应用渲染逻辑相同。

仅验证本机合成场景。上述 FPS 是编辑器重绘或同步渲染速率。未测显示器最终呈现、长时间内存增长、真实地图、游戏内水波、火车触发、搭乘和碰撞。水纹与移动固体由测试夹具推进，没有给主程序新增游戏模拟器。未启动游戏、编译 BSP 或打包。Qt 部署工具提示缺少 .deps/translations/catalogs.json，未部署 Qt 翻译。旧版源码已有的编译警告仍保留。

## 复测

在项目根目录运行。使用 [QA 构建脚本](../../build_qa/mdl-perf-1220/build.cmd) 中的 MSVC、Qt 和 CMake 参数，改为独立的新目录。旧版使用相同测试程序源码，编译时将 walk_gpu.cpp 指向[原始工作区副本](../../build_qa/mdl-perf-1220/binbase/walk_gpu.cpp)，另加 apps/desktop 头文件目录，详见[旧版构建](../../build_qa/mdl-perf-1220/worldBaseBuild.log)与[新版构建](../../build_qa/mdl-perf-1220/worldBuild.log)。[实窗驱动脚本](../../build_qa/mdl-perf-1220/route.py)记录了完整环境变量，工作目录使用脚本所在的独立 QA 目录。实测组名 mix2、mix4、mix8、mix16、mdl8，后缀 a、b 对应正反两次。复核可用 [check.py](../../build_qa/mdl-perf-1220/check.py) 和 [check_motion.py](../../build_qa/mdl-perf-1220/check_motion.py)。

```powershell
$qa = "$PWD/build_qa/world-repeat"
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:QT_QPA_PLATFORM = 'windows'
$env:QT_FORCE_STDERR_LOGGING = '1'
python -B tools/performance/animated_world.py "$qa/input"
$exe = "$PWD/build_qa/mdl-perf-1220/gams_ui_tests.exe"
$env:GAMS_ANIMATED_WORLD = "$qa/input/motion16384.map"
$env:GAMS_ANIMATED_OUTPUT = "$qa/test16"
New-Item -ItemType Directory $env:GAMS_ANIMATED_OUTPUT
& $exe '--gtest_filter=ViewPerformance.VulkanAnimatedWorldRoute'
$env:GAMS_ENDURANCE_CYCLES = '2'
$env:GAMS_ENDURANCE_ASSETS = "$PWD/build_qa/round14/assets"
$env:GAMS_BOUNDARY_QA = '1'
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
& $exe '--gtest_filter=EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:ViewPerformance.*Vulkan*:ViewPerformance.*Marker*:ViewPerformance.PointSampling*:VulkanMixedOverlap.*:VulkanToolTransparency.*:VulkanFaceSelection.*:PointPicking.*:WalkEntities.*:SoftwareOverlay.*-ViewPerformance.VulkanAnimatedWorldRoute'
```

复测另一档时将文件改为 motion8192.map 并使用另一空目录。生成器需要本机上轮已保留的合成底图和动画资产。重新生成的 81 个文件与实测输入逐一校验一致。

## 末次复核

为防止覆盖旧截图，新增输出目录为空的检查后，首次调用把日志写入了该目录，[如预期被拦下](../../build_qa/mdl-perf-1220/verified/log.txt)。把日志移到输出目录外后，[各 8,192 个的综合场景](../../build_qa/mdl-perf-1220/confirm8.log)和[三项定向测试](../../build_qa/mdl-perf-1220/verified.log)再次通过。此轮不计入主表。保留输入生成脚本和代表截图，按哈希清除重复截图，并清除合成输入、副本及编译中间文件。

按[生成清单](../../build_qa/mdl-perf-1220/manifest.csv)核对，已[删除 662 个临时文件](../../build_qa/mdl-perf-1220/cleanup.csv)，按删除前文件大小合计释放 1,108,725,175 字节（1,057.36 MiB）。逐项复查无残留，保留本轮测试版、依赖、日志、数据及代表截图。
