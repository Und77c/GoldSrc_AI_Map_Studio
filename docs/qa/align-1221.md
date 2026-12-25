# 顶点对齐移动与方块练习专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-align-1221) · [助手入口](../../build_qa/align-1221/exercise/guide.png) · [起点引导](../../build_qa/align-1221/exercise/practice.png) · [练习图实时预览](../../build_qa/align-1221/exercise/practice-preview.png) · [两块一起跨高度预览](../../build_qa/align-1221/exercise/preview.png)

## 条件与范围

[基线](../../build_qa/align-1221/baseline.txt)为 56a1d5b，已有 79 个未暂存改动、59 个未跟踪文件、无暂存差异。保留工作区原有改动。Windows x64，VS 2022 MSVC 19.44，Qt 6 Widgets，C++20，CMake Ninja Release，GoogleTest。仅用合成固体与仓库固定练习样例。用户请求测试版，未运行整套回归，未打包发布。

[配置](../../build_qa/align-1221/config.log)、[基础编译](../../build_qa/align-1221/BUILD.log)、[重配置](../../build_qa/align-1221/configure-final.log)、[重编译](../../build_qa/align-1221/rebuild.log)、[首轮构建](../../build_qa/align-1221/check-build.log)、[视图定位构建](../../build_qa/align-1221/scoped-build.log)、[引导构建](../../build_qa/align-1221/guided-build.log)和[最终增量构建](../../build_qa/align-1221/exercise-build.log)均成功，编译日志含既有局部变量遮蔽等警告。

## 实测

- [初测](../../build_qa/align-1221/trial.log)通过 6/7。两个地图同时打开时，测试在共享工作区查找顶视图，点击后练习仍停在第一步。[原始截图](../../build_qa/align-1221/trial/practice.png)。将查找范围限定为练习图自己的地图窗口后，[单项复测](../../build_qa/align-1221/scoped.log)通过。随后将练习窗口最大化并标出要点的角，[引导复测](../../build_qa/align-1221/guided.log)通过 7/7。
- 最终版[普通缩放](../../build_qa/align-1221/exercise.log)和[两倍缩放](../../build_qa/align-1221/highdpi.log)各通过 7/7。[两倍缩放截图](../../build_qa/align-1221/highdpi/practice-preview.png)。程序显示蓝色圆点和绿色方点。检查半透明预览内两个固体的像素，确认三维视图同步变化。切换和移走目标、Esc 取消均未改写草稿。位移 (96, 32, 32) 确认后版本只增加一次，目标未动，一次撤销恢复原始字节。另测右键入口、右键取消、误点、无目标、两点已重合、跨视图起点和整座多面岩壁移动。
- 中文助手按旧名称检索并用自然语言问答。新图预选左块，顶视图按引导平移 (96, 32, 0)，两块贴齐，完成提示可见，原图版本未变。另检查基础操作筛选和原有练习播放入口。
- [Vulkan 专项](../../build_qa/align-1221/vulkan.log)通过 1/1。保留旧 OpenGL 偏好时，MAP 3D、F5、切图后 3D 均实测 Vulkan，设备 NVIDIA GeForce RTX 5070。[模块及翻译检查](../../build_qa/align-1221/modules.log)未见文件名含 OpenGL 的模块，四份翻译 JSON 可解析。[启动检查](../../build_qa/align-1221/smoke.log)退出码 0。[测试版 SHA-256](../../build_qa/align-1221/files.txt)。

## 复现

使用新的项目内测试目录。下列命令为最终专项提供同等条件。

```powershell
$b='build_qa/align-repeat'
New-Item -ItemType Directory "$b/tmp" | Out-Null
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSLANG=1033
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1'; $env:UseSharedCompilation='false'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON *> "$b/configure-final.log"
if ($LASTEXITCODE) {Get-Content "$b/configure-final.log" -Tail 12; exit 1}
cmake --build $b -j 5 --target gams gams_ui_tests
foreach ($scale in 1,2) {
    $env:QT_SCALE_FACTOR="$scale"
    $env:GAMS_ALIGN_SHOTS="$pwd/$b/shots-$scale"
    New-Item -ItemType Directory $env:GAMS_ALIGN_SHOTS | Out-Null
    & "$b/gams_ui_tests.exe" "--gtest_filter=MapEditor.PointLink*:BeginnerGuide.PointLink*:BeginnerGuide.OperationGuide*"
}
$env:QT_SCALE_FACTOR='1'
& "$b/gams_ui_tests.exe" --gtest_filter=EditorLayoutTest.VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice
Start-Process -FilePath "$pwd/$b/gams.exe" -WorkingDirectory "$pwd/$b" -ArgumentList '--smoke-test' -WindowStyle Hidden -Wait -PassThru
```

## 未验证与清理

未用真实地图、游戏、HLDS 或实际地图编译器测试。未测大图帧率，未邀请真人新手试用，无性能收益估算。预览显示几何位置，不能判断物体是否穿插。练习入口沿用中文地图助手。

保留报告、日志、截图、可启动程序和所需依赖。按[本轮清单](../../build_qa/align-1221/rebuildable.csv)核对工作区、文件大小、时间戳及链接属性，仅清理本轮可重建的测试工具、中间文件和缓存。

[清理实测](../../build_qa/align-1221/cleanup.log)移除 448 个文件，按已删除文件长度合计 589,401,835 字节（562.10 MiB），清单剩余 0 项。测试版哈希保持一致，[清理后启动](../../build_qa/align-1221/after-clean.log)退出码 0。已复核[工作区状态](../../build_qa/align-1221/final-status.txt)，无暂存内容，git diff --check 通过。
