# 在独立目录复测 3D 视口

第七轮沿用第六轮的独立场景和对照条件。[复测说明](../../tools/performance/README.md)列出分段计时、应答和桌面分析命令。[第七轮结果](VULKAN_ROUND7.md)区分编辑器打开调用、完整换图循环和单步桌面响应。

本轮采用 Windows 10 x64、MSVC 2022、Qt 6.8.1、Ninja、Release、BUILD_TESTING=ON、GAMS_VIEWPORT_LAB=OFF。不要用离屏 QPA 插件跑原生 Vulkan。先准备自己的 build_qa 子目录。保留优化前的测试程序和它配套的着色器资源，参考程序必须来自同一工作区的未优化版本。这里的 reference.exe 已嵌入当时的 QSB。

## 第六轮 Cinema

[换图内存、后台回收与刷新时刻](VULKAN_ROUND6.md)增加进程默认堆、窗口对象数及换图停止后内存采样。区分私有内存、工作集、堆计数和贴图缓存。见[测试工具](../../tools/performance/README.md)。

## 第五轮 Cinema

[刷新边界与换图](VULKAN_ROUND5.md)使用同一观察器记录三个起始时刻，按进程统计一秒内慢帧最密集的时段。两种换图方式各测 50 次。见[复现命令](../../tools/performance/README.md)。

## 第四轮 Cinema

[连续移动与单步响应](VULKAN_ROUND4.md)沿用第三轮的独立场景和 J.A.C.K. 测试副本，第四轮程序在 build_qa/vk-perf-r4 构建。见[测试命令](../../tools/performance/README.md)。

## 第三轮 Cinema

[原生交换链测试](VULKAN_ROUND3.md)和[三组测量命令](../../tools/performance/README.md)使用独立的 build_qa/vk-perf-r3。

## 第二轮原生 1080p

[复测命令](../../tools/performance/README.md)包括原生分辨率、两种合成模式、同窗换图和 DXGI 对照。先读[结果与限制](VULKAN_ROUND2.md)。

## 第一轮本机重跑

以下命令在项目根目录的 x64 开发者 PowerShell 中运行。输出目录要使用新名字。旧版基准程序支持固定长度测试。

```powershell
$q = "build_qa/vk-perf-r1"
$env:Path = "$PWD\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH = "$PWD\.deps\plugins"
$env:QT_QPA_PLATFORM = "windows"
$final = "build_qa/vk-perf-final"
# 仅在新 QA 目录首次配置时运行
if (!(Test-Path "$final/CMakeCache.txt")) {
    cmake -S . -B $final -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DGAMS_VIEWPORT_LAB=OFF `
        "-DCMAKE_PREFIX_PATH=$PWD/.deps" "-DGAMS_GTEST_SOURCE=$PWD/.deps/googletest-1.15.2" `
        "-DGAMS_QSB=$PWD/build_release/publish-beta13-dec11/host-qsb/qsb.exe" `
        "-DGAMS_VULKAN_HEADERS=$PWD/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include"
}
cmake --build $final --parallel 7 --target gams gams_ui_tests gams_tests
$exe = "$PWD/$final/gams_ui_tests.exe"
$maps = "arte_drift","cj_1937_Cinema","1930te_v2","arte_dela","grid14400","grid-rich","grid2400","grid100"
python tools/performance/viewport.py $q base2 @maps --exe reference.exe
python tools/performance/viewport.py $q current2 @maps --exe $exe
python tools/performance/compare_viewport.py $q/base2 $q/current2 $q/table2.csv
python tools/performance/viewport.py $q details2 1930te_v2 arte_drift --exe $exe --trace --repeat 1
python tools/performance/viewport.py $q cache2 1930te_v2 --exe $exe --trace --repeat 1 --largeCache 0 --batchTextures 0 --spatialCulling 0
python tools/performance/viewport.py $q long2 1930te_v2 --exe $exe --warm 15 --seconds 60
python tools/performance/lifecycle.py $q switch2 --exe $exe
python tools/performance/lifecycle.py $q soak2 --exe $exe --seconds 1800
python tools/performance/viewport.py $q noCull2 1930te_v2 --exe $exe --route --spatialCulling 0
python tools/performance/viewport.py $q cull2 1930te_v2 --exe $exe --route --spatialCulling 1
python tools/performance/compare_viewport.py $q/noCull2 $q/cull2 $q/routes2.csv
$env:GAMS_EDIT_BENCH = "$PWD/$q/scenes/grid14400/grid14400.map"
& $exe --gtest_filter=ViewPerformance.EditTiming
```

如发现更改头文件后没有重编译引用它的源文件，检查 Ninja 的 msvc_deps_prefix 和 cl /showIncludes 的实际编码。此次本机生成规则出现乱码，已在独立构建目录改为编译器实际输出的「注意: 包含文件:  」并强制重编译依赖文件。建议在新目录配置后先确认依赖项。

- 地图放在构建目录下 scenes/名称/名称.map。同目录放对应 WAD 和模型目录。只在本机使用副本。比较脚本依赖 Pillow，生命周期脚本依赖 psutil。
- 工具按画面固定、转头往返、交替点击分段写逐帧 CSV、截图、运行日志和 results.json。关闭 Qt 自动帧率上限和材质、模型动画，开启过滤，模型距离与远裁剪为 0。实际渲染器必须与参数一致，第二轮起窗口合成默认 --compose 0，复现第一轮请显式加 --compose 1。可加 --api opengl。
- 默认预热 30 帧，再测 720 帧原地强制重绘、240 步右键往返和 100 次点击。每步横向 2 像素，每 30 步反向，基准开头调用 MapEditor::frame。grid-rich 额外向前 9120 单位。固定场景处理 Qt 事件，转头测发送事件与同步重绘，点击排除下一帧高亮。--warm 和 --seconds 单位为秒，仅延长预热和转头阶段。长测试同步循环会占用测试窗口。--route 追加整圈转身、前进和上升各 240 步，每 60 步截图。参见 [相机输入](../../benchmarks/camera_paths/editor.json)。
- 1% Low 与 0.1% Low 采用最慢 ceil(n × 比例) 帧均值的倒数。分位数用最近上秩，P50 用中位数。总表取各轮指标中位数。240 帧里 0.1% Low 只代表最慢一帧。实际显示帧、输入到屏幕的延迟无法从这些数据推出。
- BSP 测试设置 GAMS_PERF_BSP 指向测试副本，可设置 GAMS_PERF_BSP_OUT 为截图路径前缀，运行 gams_ui_tests.exe --gtest_filter=ViewPerformance.BspRoute。启用 PVS 仅表示请求按叶区筛选。无可用数据时自动回退，不能假定 PVS 一定生效。
- 性能面板在聚焦的 3D 视口按 F3 打开。移动后看最近 600 次绘制的间隔，包含等待用户操作的时间。显示每 250 ms 更新，记录保留每次采样。停止后导出 CSV 或 JSON。GPU 是前三次采样的历史结果，开始时无数据。finish 包括 QRhi 结束离屏帧和读回，不能当作纯 GPU 时间。pick 只覆盖固体筛选和精确求交。
