# Vulkan 大选区遮罩驻留和纹理替换专项

2026-12-22，基于 `3c8c9b9` 与当前工作区已有修改。仅生成 [Windows x64 测试版（已清理）](refine-1224.md#archive-paint-gpu-1222)，没有改动正式程序或发布包。对照[上一版报告](paint-fast-1222.md)和[上一版汇总](../../build_qa/paint-fast-1222/summary.txt)。

## 视口和显卡传输

上一版[分步记录](../../build_qa/paint-fast-1222/direct.log)里，78,534 个面一次换名预览，控件同步回调约 42 毫秒，3D 视口重绘约 41 毫秒。原有线框边线驻留，但每帧仍由 CPU 生成遮罩三角形，并通过临时顶点缓冲上传。新增 [GoogleTest](../../tests/integration/walk_gpu.cpp) 用 13,089 个合成盒子、658 × 372 视口、9 个循环偏航角、42 帧，测量完整离屏绘制和回读。统计不含 2D 视图、输入事件或屏幕呈现。

| 同一测试的记录 | 改前 | 改后 |
| --- | ---: | ---: |
| 首次无过滤帧的几何和模型上传 | 34,265,664 字节 | 13,193,712 字节 |
| 第 42 帧的几何和模型上传 | 26,755,200 字节 | 0 字节 |
| 帧绘制耗时中位数 | 27.468 毫秒 | 6.720 毫秒 |
| 帧绘制耗时 P95 | 30.445 毫秒 | 7.084 毫秒 |

以上来自[改前记录](../../build_qa/paint-gpu-1222/gpu-before.log)和[改后记录](../../build_qa/paint-gpu-1222/gpu-after.log)。改前用例在 42 帧内持续触发新增的零上传断言，计时止于各帧断言之前。计时结束后，旧用例取消的盒子位于大场景画面之外，画面变化断言未生效，随后出现一次访问异常。最终用例改为取消中央 8 个盒子，并检查提交材质后的上传量。最终构建统一重编所有相关 C++ 对象。旧异常的确切原因未确定，不能据此认定原主程序也会崩溃。

[线框渲染](../../apps/desktop/editor_render.cpp)在选中全部面且满足缓存条件时，按文件顺序生成一次世界坐标三角形。[Vulkan 后端](../../apps/desktop/brush_vulkan.cpp)使用独立位置缓冲和[线框着色器](../../apps/desktop/brush_wire.frag)，以一次绘制在边线下方混合红色遮罩。转动视角由显卡完成投影、裁剪和混合。材质提交后，[缓存检查](../../apps/desktop/walk_gpu.cpp)核对每个固体的标识、边界、可见性、动画和顶点顺序。检查通过才保留边线和遮罩。几何和模型零上传不包含相机常量、图片或画面回读。

使用 64 位进程、至少 2,048 个面、完整有序选区，遮罩最多 64 MiB。部分选面、隐藏过滤、特殊渲染模式或超出预算时继续用原有按帧提交的 Vulkan 遮罩。CPU 负责角点和方向箭头，远处不够显示箭头的四边形省去构建贴图坐标和临时多边形。测试比对固定视点的完整图像、预览和提交后的图像、缩小选区、隐藏遮罩及丢弃文档后重绘。

## 批量操作

[面板](../../apps/desktop/surface_dialog.cpp)用按序选面编号和一个纹理名表示统一改名预览，避免为每个面另建两份预览表。逐面操作时展开为普通预览。按顺序读取固体，选择顺序不一致时再建查找表。五个投影字段与纹理名称合并遍历。

下表单位为毫秒，包含重绘。每版 3 次的组取中位数，单次只反映该次运行。直接预览、应用与「替换…」对话框分别计时。

| 操作 | 面数 | 每版次数 | 上一版 | 本版 |
| --- | ---: | ---: | ---: | ---: |
| [线框实时预览](../../build_qa/paint-gpu-1222/preview-wire.log) | 78,534 | 1 | 78.10 | 18.07 |
| [线框实时预览](../../build_qa/paint-gpu-1222/preview-big.log) | 235,602 | 1 | 232.65 | 42.06 |
| [线框实时预览](../../build_qa/paint-gpu-1222/preview-limit.log) | 600,000 | 1 | 602.03 | 100.34 |
| 预览后点应用 | 600,000 | 1 | 1,385.44 | 659.55 |
| 线框替换选区 | 78,534 | 3 | 158.50 | 118.00 |
| 线框替换选区 | 157,068 | 3 | 303.97 | 213.25 |
| 线框替换选区 | 235,602 | 3 | 441.21 | 310.88 |
| 线框替换选区 | 392,670 | 1 | 710.54 | 498.48 |
| [线框替换选区](../../build_qa/paint-gpu-1222/limit.log) | 600,000 | 1 | 1,111.02 | 805.40 |
| 实色替换选区 | 78,534 | 3 | 151.13 | 144.44 |

26 组场景、101 次提交、303 次内容核验全部通过。每轮核对替换、撤销、重做后的全部草稿字节、面数和场景纹理，检查源文件未被改写。线框预览均记录 Vulkan。见[分步数据](../../build_qa/paint-gpu-1222/steps.csv)及[统计结果](../../build_qa/paint-gpu-1222/summary.txt)。[同选区连续 72 轮](../../build_qa/paint-gpu-1222/endurance.log)替换含重绘中位数从 200.85 降到 144.63 毫秒，P95 从 210.94 降到 152.59 毫秒。重做后工作集第 64、68、72 轮为 2,075.6、2,108.8、2,111.1 MiB，未验证长期内存趋势。

60 万面替换时进程工作集峰值由 3,004.6 降到 2,075.9 MiB。进入纹理应用工具从 675.58 降到 331.68 毫秒。确定替换后，匹配准备 128.22 毫秒、写入回调 146.61 毫秒、恢复选区和其他同步刷新 338.58 毫秒，后续处理待绘制事件约 192 毫秒。极大选区仍有可感知的等待。显卡加速负责绘制，文件写入、历史记录和界面刷新仍依赖 CPU。

额外对大选区转动、文档释放和视图切换三个用例使用 `--gtest_repeat=5`，共 [15 次通过](../../build_qa/paint-gpu-1222/repeated.log)。每轮转动的 42 帧均无几何和模型重复上传，中位数在 6.34 至 6.48 毫秒间。未再出现访问异常。

## 条件和复现

Windows x64、Ryzen 5 5600X、RTX 5070、MSVC 2022、Qt 6.8.1、C++20、Ninja Release、GoogleTest 1.15.2、GAMS_QA_TRACE。窗口 1916 × 1040、3D 视口 658 × 372，大缓存开启，关闭直接呈现和限帧。仅使用临时配置、合成 Valve 220 MAP 与样例 workshop.wad。通过鼠标拖框选中全部固体，进入纹理应用工具，从 GAMS_RELAY 换为 BRICK_OXIDE。混合组保留 CAUTION_STRIP。一次填入完整名称，计时至处理完 Qt 待绘制事件，未测逐字输入。

在 VS 2022 x64 开发者 PowerShell 从仓库根目录使用[复现脚本](../../build_qa/paint-gpu-1222/reproduce.ps1)。脚本在新 QA 目录加载[专项 CMake 目标](../../build_qa/paint-gpu-1222/pressure.cmake)及[压力测试源码](../../build_qa/paint-gpu-1222/pressure.cpp)，根据[清单](../../build_qa/paint-gpu-1222/cases.csv)设置环境变量并逐个执行。以下保留实际命令，编译中间文件及专项程序会在交付前清理。

```powershell
$b = 'build_qa/paint-gpu-1222'
cmake --build $b -j 8 --target gams_ui_tests gams gams_replace_pressure
$env:GAMS_WIRE_BENCH = '1'
& "$b/gams_ui_tests.exe" '--gtest_filter=VulkanFaceSelection.WireDenseMask*'
$env:GAMS_WIRE_BENCH = $null
$filter = (Get-Content "$b/focused.log" -First 1) -replace '^Note: Google Test filter = ', ''
& "$b/gams_ui_tests.exe" "--gtest_filter=$filter"
& "$b/gams_replace_pressure.exe" --gtest_filter=TexturePressure.FullMarquee
& "$b/gams.exe" --smoke-test
& ./build_qa/paint-gpu-1222/reproduce.ps1
python -B ./build_qa/paint-gpu-1222/analysis.py
```

[编译](../../build_qa/paint-gpu-1222/rebuild.log)和[最终链接](../../build_qa/paint-gpu-1222/incremental.log)成功。[25 项专项](../../build_qa/paint-gpu-1222/focused.log)通过，涵盖旧 OpenGL 设置、遮罩、预览撤销和重做、贴图参数、隐藏、连线和文档切换。未运行全量回归，未测真实地图、存盘重开、游戏内表现、其他显卡或 x86。

## 交付

[独立启动检查](../../build_qa/paint-gpu-1222/smoke.log)使用临时设置，PATH 仅含系统目录。未发现 OpenGL 模块。保留测试版、依赖、源码、日志和测量数据。[清理明细](../../build_qa/paint-gpu-1222/cleanup.csv)仅涉及这次独立构建生成的临时程序、编译中间文件和可重建缓存。

清理前后启动检查均返回 0。临时地图和 WAD 副本随测试退出移除。按清单移除 485 个文件，按文件长度合计 657,011,424 字节，约 626.57 MiB，清单剩余 0 项。
