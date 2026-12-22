# F5 行走预览压力测试 · 2026-12-21

[Windows x64 测试版](../../build_qa/walk-stress-1221/gams.exe) · [原始测量目录](../../build_qa/walk-stress-1221/) · [本轮工作区基线](../../build_qa/walk-stress-1221/baseline.txt)

## 范围

基于 56a1d5b 和现有工作区，保留原有 77 项未暂存修改、54 项未跟踪文件，无暂存差异。本轮仅增加可选 GoogleTest 和记录，主程序源码未改。Windows x64、MSVC 2022、Qt 6 Widgets、Ninja Release、Qt 100% 缩放。只用测试代码生成的 MAP 和项目固定合成样例。未运行全量回归、游戏或 HLDS，未修改真实地图、更新主程序或打包。

## 测试方法

- 在同一进程内打开带一条直路、两侧分布岩石、山体和拱桥的合成 MAP。初始位置为 (-5920, 0, 37)，水平朝 +X，水平视场 85°。以纹理模式进入 F5，开启动画纹理和模型，关闭省电和额外帧率上限。每轮检查文档修订号，整组结束核对 MAP 原始字节。
- 首次进入并稳定后依次站立、按 W、按 W 配合跳蹲、原地右键快速转向、V 飞行配合 W 和快速转向。关闭鼠标捕获，使用 Qt 输入事件。跳蹲每 150 个输入节拍为一组。转向使用 8 毫秒输入定时器，目标每次横向 5 像素，范围 ±180 像素。CSV 保留实际触发序号、请求的鼠标偏移和角色中心位置，实际事件间隔由系统调度决定。
- 计时按相邻 Paint 事件开始时刻的间隔，P95 和 P99 取升序第 ⌈N × 分位数⌉ 项。右上角 FPS 由程序独立统计完成的新帧，表中 HUD 取每段首秒之后的读数。缓存重绘也会触发 Paint。以上数据不能代替显示器实际扫描输出，也不能测量鼠标到屏幕的完整延迟。
- 每组只有首次会话跑完整路线，其余轮次连续切换 F5。进出计时从派发按键到处理一次排队的窗口更新。每次切换后另等 70 毫秒再采进程私有字节，不计入切换耗时。进程私有内存不代表显卡显存。

## 实测

六组均为 NVIDIA GeForce RTX 5070、Vulkan。每组独立进程，合计 404 轮进入和退出，五种动作合计采样 175 秒。[运行次序](../../build_qa/walk-stress-1221/runs.txt) · [逐组统计](../../build_qa/walk-stress-1221/summary.csv) · [分析脚本](../../build_qa/walk-stress-1221/analyze.py)

| 原始数据 | 固体数 | 实际视口 | 模式 | 轮次 | 每段秒数 | 直走 P95 毫秒 | 右键转向 HUD 中位数 | 飞行转向 HUD 中位数 |
|---|---:|---|---|---:|---:|---:|---:|---:|
| [direct](../../build_qa/walk-stress-1221/direct.csv) | 35,881 | 1004×647 | 直出 | 32 | 5 | 10.932 | 218 | 212 |
| [composite](../../build_qa/walk-stress-1221/composite.csv) | 35,881 | 1004×647 | 合成 | 32 | 5 | 10.950 | 216 | 210 |
| [largeDirect](../../build_qa/walk-stress-1221/largeDirect.csv) | 105,880 | 1328×768 | 直出 | 20 | 5 | 10.947 | 206 | 208 |
| [largeComposite](../../build_qa/walk-stress-1221/largeComposite.csv) | 105,880 | 1328×768 | 合成 | 20 | 5 | 10.856 | 220 | 218 |
| [endurance](../../build_qa/walk-stress-1221/endurance.csv) | 35,881 | 1004×647 | 直出 | 100 | 10 | 10.946 | 212 | 216 |
| [largeRepeat](../../build_qa/walk-stress-1221/largeRepeat.csv) | 105,880 | 1328×768 | 直出 | 200 | 5 | 10.969 | 216 | 214 |

### 帧间隔与 100 FPS

- 站立、直走和跳蹲的 HUD 在每段首秒后均为 100 FPS，各段帧间隔 P95 为 10.856 至 10.978 毫秒。全部动作共 25,670 个段内间隔，无超过 12 毫秒的样本。最大值 11.980 毫秒出现在 endurance 直走，起点约 (-4333.39, 0, 36.03)。此统计排除进出、预热和段间切换。
- 右键快速转向时六组都超过 100 FPS，HUD 读数范围为 202 至 226。飞行转向的 7,680 对相邻绘制中有 4,181 对角色中心相同，直走为 0 对。转向可改变视角，中心相同不等于图像完全相同。
- [视口代码](../../apps/desktop/map_editor.cpp) 中右键拖动从 mouseMoveEvent 调用 turnCamera、cameraMoved 和 requestFrame。行走 tick 每 10 毫秒也可请求绘制。两条刷新路径可以解释额外绘制。默认自动鼠标观察在 tick 内采样光标，本次未对默认模式注入连续物理鼠标移动。

### 进入和退出

各列为毫秒。P95 包含首次进入。数值只覆盖按键处理与窗口更新，未测量首帧真正上屏的时间。

| 组名 | 首次进入 | 进入中位数 | 进入 P95 | 退出中位数 | 退出 P95 | 最慢退出 |
|---|---:|---:|---:|---:|---:|---:|
| direct | 38.713 | 24.774 | 34.818 | 19.965 | 21.056 | 21.505 |
| composite | 18.513 | 17.529 | 18.513 | 13.235 | 14.075 | 14.332 |
| largeDirect | 60.403 | 44.076 | 46.372 | 27.471 | 28.465 | 29.174 |
| largeComposite | 41.191 | 38.184 | 41.191 | 21.481 | 22.505 | 23.262 |
| endurance | 38.210 | 24.703 | 26.909 | 19.896 | 21.906 | 22.971 |
| largeRepeat | 57.231 | 44.136 | 46.418 | 26.952 | 28.678 | 35.471 |

每轮均返回编辑器，文档修订号与原始字节检查通过。大场景直出连续 200 次进入均超过 33.33 毫秒。两档场景同时改变了固体数量、地面构成和视口大小，无法单独归因于固体数量。

### 进程私有内存

比较退出后前五次和最后五次的中位数。100 轮组从 800.391 增至 805.359 MiB。200 轮大场景组从 1563.270 增至 1573.066 MiB，按每 20 轮求均值依次为 1563.38、1565.63、1566.51、1567.24、1567.89、1568.45、1569.34、1570.22、1570.86、1572.07 MiB。后半程仍增长。未跟踪堆对象、分配器缓存、日志及驱动资源归属，无法判定内存泄漏。

本轮没有优化前后对照，未估算性能收益。未验证真实地图、其他硬件、高分辨率全屏或长时间连续行走。合成 MAP 未编译为 BSP，无可检查的 PVS。

## 复现

在本机 VS 2022 x64 开发环境，使用项目依赖和全新的 QA 子目录。构建使用以下命令，原构建见 [配置日志](../../build_qa/walk-stress-1221/configure.log)、[编译日志](../../build_qa/walk-stress-1221/build.log) 和 [文件哈希](../../build_qa/walk-stress-1221/hashes.txt)。

```powershell
$b='build_qa/walk-stress-repro'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams_ui_tests gams
```

本次运行使用保留的测试版。以下命令按原始组名列出，[脚本](../../build_qa/walk-stress-1221/stress.ps1) 会拒绝覆盖已有结果。复测原二进制时请更换组名。使用新构建时将脚本中的目录同步指向新构建，并创建 tmp 子目录。参数依次为组名、直出、大地形、大窗口、进出轮次和每段毫秒数。

```powershell
$b='build_qa/walk-stress-1221'
& "$b/stress.ps1" direct 1 0 0 32 5000
& "$b/stress.ps1" composite 0 0 0 32 5000
& "$b/stress.ps1" largeDirect 1 1 1 20 5000
& "$b/stress.ps1" largeComposite 0 1 1 20 5000
& "$b/stress.ps1" endurance 1 0 0 100 10000
& "$b/checks.ps1"
& "$b/stress.ps1" largeRepeat 1 1 1 200 5000
python -B "$b/analyze.py" direct composite largeDirect largeComposite endurance largeRepeat
```

## 移动和碰撞

[专项命令](../../build_qa/walk-stress-1221/checks.ps1) 中 15 项全部通过，见 [日志](../../build_qa/walk-stress-1221/verify.log) 和 [逐项结果](../../build_qa/walk-stress-1221/verify.xml)。覆盖 CS 1.6 参考轨迹 10 组各 190 步、薄墙逐个碰撞对照、空中贴墙滑动、受限空间蹲起、爬梯、水中出入、传送和使用门、旧 OpenGL 配置下 Vulkan 启动、F5 帧率显示和返回四视图。轨迹使用仓库内的参考 CSV，未现场运行游戏。测试完成只表明断言通过，压力测试单独评价 100 FPS 目标。

## 清理与复核

先保存测量数据，再按[清单](../../build_qa/walk-stress-1221/cleanup.txt)逐个移除本轮生成的 450 个编译中间文件、临时日志及缓存，按文件长度合计 560,437,616 字节（534.47 MiB）。保留测试版、运行依赖、测量脚本与日志。清理后运行 `gams.exe --smoke-test` [退出码为 0](../../build_qa/walk-stress-1221/smoke.log)，[重跑两项 F5 检查](../../build_qa/walk-stress-1221/standard.log) 均通过。
