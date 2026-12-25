# F5 移动、碰撞和帧率专项 · 2026-12-21

[Windows x64 测试版（已清理）](refine-1224.md#archive-walk-pm-1221) · [程序与参考数据摘要](../../build_qa/walk-pm-1221/hashes.txt) · [原始记录](../../build_qa/walk-pm-1221/)

基于 [56a1d5b 与已有工作区](../../build_qa/walk-pm-1221/baseline.txt)。保留原有 76 项未暂存修改及 52 项未跟踪文件，暂存区为空。Windows x64、MSVC 2022、Qt 6 Widgets、Release、NVIDIA GeForce RTX 5070、Vulkan。只测合成场景和仓库现有参考轨迹。

## 对照依据与实现边界

参考 Valve 的 [Half-Life SDK 移动代码](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c) 和 [ReGameDLL_CS 的对应实现](https://github.com/rehlds/ReGameDLL_CS/blob/1f16a7f25c14225931f8df1abc51f68d18ded839/regamedll/pm_shared/pm_shared.cpp)。后者是[社区重建的 CS 服务端逻辑](https://github.com/rehlds/ReGameDLL_CS)，用于交叉核对。预览继续用编辑器自己的 C++ 实现和 MAP 凸体碰撞。

- 参考 [PM_CheckVelocity 和重力顺序](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L635-L742)，移动前半段重力之后、跳跃和摩擦之前分别检查三个速度分量。沿用每轴 2,000 单位/秒上限，非有限值归零。加速和推力之后再次检查。
- 参考 [PM_CheckStuck](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L1539-L1586) 及[偏移表](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L3026-L3075)。普通地面和空中移动利用起点检测识别固体内部，只有确实嵌入时才检查六个轴向和八个角向候选。只采用每轴 0.125 单位的小偏移。每次检查完整站立或蹲伏碰撞框，深度重叠时停止移动。没有套用大范围跳移。
- 参考 [PM_WaterMove](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L1247-L1314) 的水阻和补速方式。游泳转向时保留原有惯性。空格上浮只施加一次竖直速度。Ctrl 下潜、下潜后抬头反向游动的辅助控制和水面稳定处理属于编辑器规则。
- 按 [PM_CheckWaterJump](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c#L2465-L2523) 检查水深、下落速度、后退和朝向。沿水平方向探测 24 单位，低探针在人物中心上方 8 单位，高探针在头顶。低处有近乎竖直的岸壁、高处有开口时，再验岸顶和完整碰撞框的上升及前移空间。翻越时初始竖直速度 225，沿岸壁法线向内推 50，出水、受阻停止上升或两秒后结束。按住 Ctrl 时不自动翻岸。F5 单独传入朝向，不再把横移方向当作视线。

## 行为实测

[旧版](../../build_qa/walk-pm-1221/before.log)通过已有轨迹，未通过新增三项测试。人物在墙面和地面各重叠 0.0625 单位时无法沿墙移动。地面初速 3,000 时，10 毫秒后水平速度 2,000，位移 20。朝低岸前游且没有按空格时，停在 X=47.96875。

[中间版](../../build_qa/walk-pm-1221/probe.log)暴露抬头上游响应变慢和重复叠加上浮速度。保留原有断言并调整实现。[新版 39 项专项](../../build_qa/walk-pm-1221/physics.log)通过，包括浅层脱困、深层停住、高速薄墙、斜坡、18 与 19 单位台阶、跳蹲、梯子、水岸、传送与推力。相同超速测试得到 1,920 和 19.2。低岸可以自动翻过，背退、快速下降、朝向不对和低矮顶板均不能触发翻越。

用仓库内 [CS 1.6 的 100 Hz 参考轨迹](../../tests/reference/cs-pm-100hz.csv)回放 10 组各 190 步。对照[修改前](../../build_qa/walk-pm-1221/before.xml)及[修改后](../../build_qa/walk-pm-1221/physics.xml)，最大位置误差均为 0.000122 单位，最大速度误差均为 0.000137 单位/秒，落地与蹲伏标记无差异。水中行为由合成场景检查，未取得游戏逐帧水中轨迹。

## 帧率实测

35,881 个合成固体，F5 Vulkan 直出 1004 × 647。每版一次进入、600 次步进、行走和飞行各 4 秒。每段 401 次绘制、400 个间隔，重复位置均为 0。帧率取 1,000 除以平均间隔毫秒数，P95 取升序第 ⌈0.95 × N⌉ 个值。

| 项目 | 原版 | 新版 |
|---|---:|---:|
| 行走平均 FPS | 100.15 | 100.13 |
| 行走中位数 / P95（毫秒） | 10.01 / 10.82 | 10.01 / 10.87 |
| 飞行平均 FPS | 100.23 | 100.16 |
| 飞行中位数 / P95（毫秒） | 10.00 / 10.91 | 10.00 / 10.98 |
| 超过 16.67 毫秒的间隔 | 0/800 | 0/800 |
| 模拟步进中位数 / P95（毫秒） | 0.0096 / 0.0103 | 0.0099 / 0.0124 |
| 单次进入（毫秒） | 36.68 | 35.82 |

[原版数据](../../build_qa/walk-pm-1221/before-terrain.csv) · [新版数据](../../build_qa/walk-pm-1221/after-terrain.csv) · [统计](../../build_qa/walk-pm-1221/terrain.txt) · [设备和位移](../../build_qa/walk-pm-1221/after-terrain.log)。本轮目标是保持帧率，单次测试不能证明整体提速。

[8 个视口专项](../../build_qa/walk-pm-1221/display.log)通过，含旧 OpenGL 设置仍走 Vulkan、低上限和 HUD。另在 644 × 507 合成房间测试动画开关、手动限 100、限 144 及直出。站立、按 W 直至墙边和按 V 飞行各 2.2 秒，每段四次采样和一次结束读数，合计 [75 个 FPS 读数](../../build_qa/walk-pm-1221/summary.txt)均为 100。未改变刷新时钟、帧率计数或低上限设置。

未启动实际游戏或 HLDS，未测试真实地图、其他 GPU、显示器扫描输出和所有模组规则。未运行全量回归，未替换主程序、打包或发布。

## 复现命令

VS 2022 x64 环境，使用仓库已有依赖和独立 QA 构建目录。基线测试程序为添加首批复现用例后、修改移动代码前的构建。保留目录中的输出文件存在时请用新的测试目录或前缀，避免覆盖原始记录。

```powershell
$b='build_qa/walk-pm-1221'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 7 --target gams_ui_tests gams
& "$b/control.ps1"
& "$b/movement.ps1"
& "$b/pace.ps1"
python -B "$b/terrain.py"
& "$b/gams.exe" --smoke-test
```

[基线命令](../../build_qa/walk-pm-1221/control.ps1) · [移动测试过滤器](../../build_qa/walk-pm-1221/movement.ps1) · [帧率及视口命令](../../build_qa/walk-pm-1221/pace.ps1) · [房间采样](../../build_qa/walk-pm-1221/measure.ps1) · [房间统计](../../build_qa/walk-pm-1221/summary.py) · [地形统计](../../build_qa/walk-pm-1221/terrain.py)

## 清理与复核

核对本轮文件路径、重解析点和大小，按[清单](../../build_qa/walk-pm-1221/cleanup.txt)删除 450 个编译中间文件、静态库和缓存，共 559,543,238 字节（533.62 MiB）。合成地形由临时目录自动回收。保留测试版、基线测试程序、依赖、日志和测量数据。清理后[6 项复测](../../build_qa/walk-pm-1221/standard.log)通过，[启动检查](../../build_qa/walk-pm-1221/smoke.log)退出码为 0。
