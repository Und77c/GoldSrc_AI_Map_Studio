# 开发日志 · GAMS

## 2026-12-17 · Windows 0.1.0-beta.20

**发布范围**　用户验收后将发布序号调至 20。Windows x64 与 x86 便携包包含本轮 Vulkan 线框、F5 漫游和 BSP 浏览更新。程序内分发 x64。两个包沿用各自 beta.19 的编译工具，逐文件比对一致。[下载与校验值](../../services/updates/README.md#现有发布流程)

**发布前修正**　首轮 x64 回归发现四种语言各缺 23 条界面文字，中文设置切到俄语后 3D 页横向溢出 24 像素。补齐翻译，将相关选项分行，允许 F3 提示换行。密集网格缩放测试曾在固定等待 200 毫秒后只观察到一次分配。现用测试跟踪属性等待定时器释放临时图层，保留两次分配与逐帧像素比对。三项回归在重建后的 x64 包上均通过。

**实测**　在 Windows x64 上，从解压目录分别运行 `gams_update_tests.exe` 和 `gams_ui_tests.exe` 的定向用例。x64 通过 13 项更新和 273 项界面与渲染测试。x86 连续两次在同一进程的大场景测试后触发 `VulkanLifetime.PressureEvictsUnusedTexturesBeforeReuploadingVisibleOnes` 内存分配异常，单独跑纹理组 5 轮均通过。MSVC 32 位桌面程序开启 `/LARGEADDRESSAWARE` 后按原顺序复测，13 项更新和 272 项界面与渲染测试通过，设备未提供 Vulkan 光线查询支持，跳过 1 项。两种架构各有一项原本禁用的测试未启用。两个包的启动、合成 RMF 导入与 MCP 初始化均通过。用 beta.18 和 beta.19 的原版安装脚本升级 x64 隔离副本，升级后各有 471 个文件与发布包逐字节一致，额外的合成地图未改变。未在原生 32 位 Windows、真实地图或游戏中验证。

## 2026-12-17 · Vulkan 复杂地形线框与 F5 漫游

**改动**　`brush_vulkan.cpp` 将只需要颜色的索引线段交给单颜色目标和专用着色器，保留多附件回退。需要深度时按原路径绘制。静态几何在 `walk_gpu.cpp` 按位收集可见块，再按源顺序合并。F5 在 `walk_entities.cpp` 建立分组包围盒，移动门扩大所在组的范围。`preview_walk.cpp` 用完整移动线段筛选，保持逐个笔刷检测的接触顺序。直出飞行原来会为导航和坐标显示分别请求重绘，现由同一次 Qt 更新处理。

**实测**　RTX 5070，35,881 个合成笔刷。每版四轮，全景 720 帧，贴地 720 帧，线段数和 96 对抽查画面摘要全部一致。全景同步绘制中位数从 2.03 降至 1.75 毫秒，GPU 计时从 0.69 降至 0.43 毫秒。直出步行重绘间隔 P95 从 13.02 降至 10.86 毫秒。直出飞行两轮合计小于 5 毫秒的重绘间隔从 486 次降至零。普通窗口线框转向保持约 8 毫秒，点选 P95 从 1.64 增至 1.75 毫秒。[分组数据与测试方法](../performance/VULKAN_ROUND16.md)

**回归**　测试版 `gams.exe --smoke-test` 返回 0。196 项定向 GoogleTest 中，首轮通过 191 项，4 项待指定合成素材，地形测试因复用了已有 CSV 文件名触发防覆盖检查。换用新路径并提供素材后补跑 5 项，全部通过。覆盖高速薄墙、蹲起、旋转门移出原包围盒、HUD、线框选中颜色和多附件回读、动画模型与精灵、BSP 可见性和旧渲染器配置。原有禁用项没有启用。

**未验证**　没有测试真实地图、其他驱动、屏幕扫描输出或 OpenGL 互切。本轮没有修改地图结构或打包发布。

## 2026-12-17 · MAP 和 F5 移除 OpenGL 渲染器

主程序启动时选用 Vulkan，不再读取旧版主程序或对照版的渲染器偏好，也不改写这些配置。移除主程序的渲染器菜单、OpenGL 着色器、上下文、离屏缓冲、专用点选路径及 Qt OpenGL 模块依赖。MAP 保留软件绘制兜底，BSP 继续使用 Vulkan。独立 Windows 对照版保留 Direct3D 11。多纹理墙面顺序与过滤测试改用 Vulkan，旧选项测试检查菜单消失和实际渲染日志。

**实测**　Windows、MSVC 2022 Release、RTX 5070。将旧测试目录中的 Qt6OpenGL.dll 移到备份目录，使用 `dumpbin /dependents` 和 Qt 部署清单确认主程序不依赖该模块。`gams.exe --smoke-test` 返回 0。测试期间 Windows 加载了系统 opengl32.dll，应用的 MAP 和 F5 日志均记录 Vulkan。空配置、auto、d3d11、opengl、software、vulkan 和未知值共七种配置都验证了主视口及 F5。使用合成场景的 72 项回归通过，原有固定房间计时测试仍禁用。8 张参考图的 RGB 像素一致。测试筛选见 [桌面模块说明](../../apps/desktop/README.md#map-和-f5-的-vulkan-渲染)。

**未验证**　本轮未运行独立对照版、真实地图或无 Vulkan 驱动的硬件。仅构建测试版。

## 2026-12-17 · 最大化前视图的密集线框

**定位与改动**　「前视 · YZ」在代码中叫 `sideView`。对整图缩放分段计时，150% 下关闭顶点时仅线段绘制就约 14 毫秒，开启后顶点绘制约 5 毫秒。原来的两轮覆盖检查也要反复访问同一片像素。现在 `map_editor.cpp` 中的并行绘制只处理一次每条边和每个可见顶点。对单色不透明图层，`wire_raster.h` 按设备像素绘制内部细线和 4 × 4 顶点。跨界、退化线段、取整敏感的顶点及中心标记仍用 Qt。保持多色顺序、线宽、顶点数量和 32 MiB 临时图层上限。

**实测条件**　沿用下节的 Windows 测试机、MSVC 2022 Release 和 35,881 个固体的合成场景。3D 窗格日志确认 Vulkan，2D 使用 CPU 绘制。分别以 `QT_SCALE_FACTOR=1.5` 和 `2` 启动，聚焦前视图并触发 `maximizeView`。实际绘制尺寸为 1031 × 618 和 732 × 662 设备像素，仅在同一比例内比较。每个版本每种组合各两轮，第二轮反向排列组合。每轮中心缩放和移动指针缩放各 120 步，连续放大 10 步后原路缩小 10 步。每步从发送滚轮事件计到处理完重绘，均确认窗格已重绘。表中耗时为毫秒，慢步按超过 1000/60 毫秒计。

| 显示缩放 | 顶点 | 中位数，前 → 后 | P95，前 → 后 | 最慢一步，前 → 后 | 慢步数 / 480，前 → 后 |
| --- | --- | ---: | ---: | ---: | ---: |
| 150% | 关 | 17.31 → 7.50 | 20.37 → 8.83 | 22.72 → 10.58 | 287 → 0 |
| 150% | 开 | 19.23 → 8.30 | 22.40 → 10.20 | 24.09 → 11.77 | 436 → 0 |
| 200% | 关 | 13.76 → 5.92 | 17.88 → 8.01 | 20.13 → 8.69 | 100 → 0 |
| 200% | 开 | 14.51 → 6.73 | 17.58 → 9.49 | 19.08 → 10.86 | 60 → 0 |

**验证**　新增 `WireRasterTest.*`，对照 Qt 逐条检查单像素线、半像素附近的顶点，以及不能直接写图层的情况。`EditorLayoutTest.DenseGridSideZoomMatchesSerialDrawingAtEveryStep` 增加最大化前视图，在默认、150% 和 200% 下逐步比对单线程与多线程结果，顶点开关两种状态均通过。相关回归 66 项通过，原有 `VulkanReadback.DISABLED_FixedRoomTiming` 仍禁用。最大化前视图 168 张、常规布局三视图 504 张和其他回归 8 张与各自参考图逐像素对照，均无 RGB 差异。

单独跑了一轮合成综合回归，旧版和新版均通过。联动平移间隔（398 / 400 个样本）中位数 8.00 → 8.00 毫秒，P95 8.70 → 8.88 毫秒。3D 线框点选（各 24 次）中位数 1.30 → 1.20 毫秒，P95 1.61 → 1.63 毫秒。这两项没有证实提速。

**范围**　合成场景使用 Qt 缩放因子，未切换 Windows 桌面缩放。数据不含显示器实际出帧等待。未验证真实工程、其他硬件或更大的绘制尺寸。多色、半透明、超过图层预算的场景继续走 Qt 绘制，不能据此推算同样的提速。

## 2026-12-17 · 高 DPI 下的三个 2D 视图

**问题和改动**　同一窗格内，有些批次的大部分线段在画面外，有些批次集中在可见山体内。原先固定轮流分配，最后一层会拖慢整帧。现在每个工作线程画完一批再领取下一批。每轮绘制分别为边、顶点和中心标记计数，图像仍由各线程独占。连续缩放期间复用尺寸、设备像素比和数量一致的临时图层。只清空这次会合并的行，包括标记和画笔边缘。保留每窗格 32 MiB 临时图层上限，停顿后释放。

**实测方法**　Windows、Ryzen 5 5600X、RTX 5070、MSVC 2022 Release。三维窗格确认 Vulkan，二维窗格由 Qt 绘制。合成地图含 35,881 个固体和 210,740 个面。用 `QT_SCALE_FACTOR=1.5` 和 `2` 分别模拟 150% 和 200%。按界面标题记录 XY 顶视、XZ 侧视和 YZ 前视。实际设备像素尺寸在 150% 下分别为 512 × 306、513 × 306、512 × 306，200% 下为 362 × 328、362 × 326、362 × 326。仅在相同窗格尺寸下比较前后。

每个版本、每种设置两轮，每轮围绕中心和跟随指针各 120 步，每 10 步改变缩放方向。移动路线在缩小时沿原路径返回，防止长期偏离山体。每步从发送滚轮事件计时到处理完重绘请求，核对了目标窗格确实重绘。以下为两条路线合计 480 步的 P95，单位为毫秒。

| 比例 | 顶点 | 顶视 XY | 侧视 XZ | 前视 YZ |
| --- | --- | ---: | ---: | ---: |
| 150% | 关 | 8.85 → 9.12 | 13.36 → 10.86 | 15.21 → 14.49 |
| 150% | 开 | 9.10 → 8.82 | 11.88 → 9.82 | 14.51 → 12.17 |
| 200% | 关 | 9.26 → 9.41 | 10.10 → 9.89 | 15.62 → 13.16 |
| 200% | 开 | 9.37 → 9.64 | 12.85 → 10.72 | 14.44 → 12.51 |

默认四视图每版共 5,760 步，中位数 / P95 从 8.13 / 13.61 降到 7.51 / 12.25 毫秒。最慢从 20.12 降为 15.88 毫秒，超过 16.67 毫秒的次数从 39 降为 0。顶视有三组 P95 略升。

**最大化补测**　通过“最大化 / 还原当前视图”放大每个 2D 窗格。150% 时为 1,031 × 618 设备像素，200% 时为 732 × 662。每种设置中心和移动各 60 步。与已启用动态分批、尚未复用临时图层的中间版比较，共 1,440 步，超过 16.67 毫秒的次数从 497 降为 285。最大化 YZ 仍有明显慢帧，150% 关闭和开启顶点时 P95 分别为 20.75 和 22.20 毫秒，200% 时分别为 17.78 和 18.31 毫秒。

**回归**　64 项桌面和 Vulkan 测试通过，原有 `DISABLED_FixedRoomTiming` 未运行。扩展 `EditorLayoutTest.DenseGridSideZoomMatchesSerialDrawingAtEveryStep`，在 150% 和 200% 下另行运行通过。112 座合成山体确保三种投影都触发并行路径，核对线程数改变前后的逐帧图像，以及连续缩放只申请一次临时图层、停顿后重新申请。504 张缩放截图和 8 张固定场景截图 RGB 差异为零。独立全流程中，联动平移间隔 398 次的中位数 / P95 从 8.00 / 8.64 变为 8.00 / 8.56 毫秒，3D 线框点选 24 次从 1.30 / 1.71 变为 1.20 / 1.69 毫秒。

**限制**　这里记录应用内事件与绘制时间，未验证实际显示器出帧、物理高分屏、真实地图和多色线稿性能。仅构建测试版。

## 2026-12-17 · 侧视图关闭顶点与 125% 显示缩放

**定位**　35,881 个固体的合成图中，顶点关闭时缩小到整张地图会重绘密集的重合边。125% 下还存在图层合并开销。单独计时 120 步，开启顶点时，原先两次合并的中位耗时分别为 1.72 和 2.06 毫秒，直接合并设备像素的实验版为 0.33 和 0.36 毫秒。

**改动**　关闭顶点且线稿密集时，每批先画约三分之一的边，合并后核对其余边和中心标记的覆盖范围。放大后线稿稀疏就直接绘制。并行线稿限定为同一种不透明颜色、无抗锯齿的透明底图层，按位或合并同位置像素，只遍历投影高度及画笔和标记需要的边缘。原有多色顺序、标记大小、拾取与 32 MiB 临时图像上限不变。

**实测**　Windows、MSVC 2022 Release、Ryzen 5 5600X、RTX 5070，3D 确认 Vulkan。使用同一合成图、1600 × 940 窗口和默认 XZ 侧视。100% 与 125% 分别为 500 × 321、588 × 344 设备像素。每个版本、每种组合各 3 轮，每轮围绕中心缩放 120 步，再移动鼠标锚点缩放 120 步。每 10 步切换方向。沿用本轮交替对照的原版读数，最终版独立复测。表中为中心缩放，单位为毫秒，从发送滚轮事件计到处理完待重绘请求。

| 显示比例 | 顶点 | 中位数 | P95 | 最慢 | 超过 16.67 毫秒的次数 / 360 |
| --- | --- | ---: | ---: | ---: | ---: |
| 100% | 关 | 9.55 → 8.48 | 17.42 → 10.91 | 21.24 → 13.57 | 20 → 0 |
| 100% | 开 | 8.59 → 7.45 | 12.08 → 9.68 | 14.67 → 13.21 | 0 → 0 |
| 125% | 关 | 11.69 → 9.63 | 17.43 → 14.13 | 21.07 → 16.33 | 25 → 0 |
| 125% | 开 | 12.17 → 8.65 | 14.65 → 10.08 | 17.92 → 12.19 | 4 → 0 |

移动锚点路线的 P95 按表中顺序分别从 11.20、9.06、11.24、11.75 降至 8.35、7.44、10.23、8.05 毫秒。两条路线合计每版 2,880 步，超过 16.67 毫秒的次数从 52 降到 0，每步都观测到目标窗格重绘。移动路线后段离开密集区域。

**回归**　64 项桌面与 Vulkan 测试通过，原有 `DISABLED_FixedRoomTiming` 未运行。在 `DenseGridSideZoomMatchesSerialDrawingAtEveryStep` 中扩展关闭顶点的逐帧串行与并行画面对比，另设 `QT_SCALE_FACTOR=1.25` 单独运行通过。四种设置的 168 张缩放截图和 8 张固定场景截图 RGB 差异为零。独立全流程中联动平移间隔 398 次的中位数 / P95 从 8.00 / 8.61 变为 8.00 / 8.64 毫秒，3D 线框点选 24 次从 1.31 / 1.97 变为 1.30 / 1.71 毫秒。

**限制**　这里只统计应用内重绘时间。未测显示器实际出帧、真实地图、其他显示比例或多色线稿性能。125% 通过 Qt 进程缩放模拟。仅构建测试版。

## 2026-12-17 · 减少侧视图开启顶点后的重复绘制

**改动**　缩小查看重叠山体时，顶点标记覆盖了大量同色线段。2D 同色线稿并行绘制时，先把可见顶点合并到现有透明图像中，各线程再读取合并结果。只有线段或中心标记的矩形范围连同画笔边缘都被完全覆盖时才跳过。各层仍由 Qt 按原尺寸绘制顶点，保持 32 MiB 的临时图像上限。中心标记按批绘制，减少临时分配。普通线稿和顶点绘制分开编译，关闭顶点后绘制循环不检查覆盖范围。单色线稿整体移出视口后，跳过空图层的生成与合并，追加固体时扩大投影范围。

**测量**　Windows、Ryzen 5 5600X、RTX 5070、MSVC 2022 Release，3D 使用 Vulkan。XZ 侧视开启顶点显示，在 35,881 个固体的合成图上交替运行改动前和最终测试版，开关顶点各测 3 轮，每条路线每轮 120 步。每 10 步切换放大和缩小，中心固定或按同一条路径移动鼠标。移动路线后段逐渐离开山体，另列每轮前 20 步。记录滚轮事件到处理完待重绘请求的耗时，单位为毫秒。

| XZ 路线 | 每版步数 | 中位数 | P95 | 最慢 | 超过 16.67 毫秒的次数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 中心，开启顶点 | 360 | 10.92 → 8.11 | 18.40 → 9.84 | 23.22 → 12.65 | 62 → 0 |
| 移动锚点，开启顶点 | 360 | 2.31 → 1.19 | 13.71 → 9.03 | 26.96 → 12.48 | 8 → 0 |
| 移动锚点前 20 步，开启顶点 | 60 | 11.40 → 8.03 | 18.90 → 10.96 | 26.96 → 12.48 | 8 → 0 |
| 中心，关闭顶点 | 360 | 10.22 → 9.62 | 17.26 → 17.54 | 20.70 → 20.28 | 22 → 26 |
| 移动锚点，关闭顶点 | 360 | 2.34 → 1.18 | 10.24 → 10.66 | 13.77 → 21.33 | 0 → 2 |
| 125% 显示缩放，中心，开启顶点 | 120 | 12.84 → 12.37 | 18.75 → 15.45 | 22.20 → 17.22 | 26 → 2 |
| 11,041 个固体，中心，开启顶点 | 120 | 5.62 → 4.76 | 9.43 → 5.58 | 10.06 → 6.06 | 0 → 0 |

**限制**　关闭顶点时，移到空白区域后耗时下降，但中心缩放和移动锚点的 P95 略高于原版。125% 通过 Qt 进程缩放系数测试。上述计时不含显示器扫描输出。未验证真实地图、多色线稿性能或其他后端。仅构建测试版。

**回归**　64 项桌面和 Vulkan 测试通过，原有 `DISABLED_FixedRoomTiming` 未运行。扩展 `DenseGridSideZoomMatchesSerialDrawingAtEveryStep`，核对切换顶点和移出地图后返回的画面。100% 与 125% 各 42 张缩放截图、8 张固定场景截图的 RGB 差异为零。独立全流程中，398 次联动平移间隔的中位数 / P95 从 8.00 / 8.84 变为 8.00 / 8.61 毫秒。3D 线框点选 24 次从 1.37 / 1.91 变为 1.31 / 1.97 毫秒，未见稳定变化。

## 2026-12-17 · 2D 侧视缩放

**视图名称更正**　默认布局中，`frontView` 显示「侧视 · XZ」，`sideView` 显示「前视 · YZ」。此前按对象名记录的 21.29 / 28.63 毫秒是前视 YZ，同轮侧视 XZ 为 12.76 / 16.86 毫秒。此处以界面标题和截图为准。

**改动**　原先按连续区间分配线稿，放大时一座山体的可见线条容易集中到一个线程。现在同色线稿每 256 个元素轮换一次绘制层，最多用 12 层，沿用 32 MiB 临时图像上限。根据绘制范围反算投影边界，排除完全越界的线段和顶点。跨屏线段仍由 Qt 裁剪，缩放锚点、拾取、精度和多色顺序保持原逻辑。

**实测**　Windows、Ryzen 5 5600X、RTX 5070、MSVC 2022 Release，3D 确认使用 Vulkan。35,881 个固体，四视图窗口 1600 × 940，XZ 窗格 500 × 321。每轮放大 10 步再缩小 10 步，重复 6 次。计时从发送滚轮事件到处理完待重绘请求，每一步都观测到目标窗格重绘。移动锚点路线后段会离开密集区域。下表每项为优化前 → 优化后，单位为毫秒。

| XZ 路线 | 每版步数 | 中位数 | P95 | 最慢 | 超过 16.67 毫秒的次数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 中心，关闭顶点 | 360 | 12.42 → 9.06 | 16.72 → 13.78 | 17.94 → 20.27 | 20 → 2 |
| 移动锚点，关闭顶点 | 360 | 3.99 → 2.18 | 14.09 → 10.16 | 17.33 → 19.64 | 1 → 1 |
| 中心，显示顶点 | 120 | 15.57 → 11.06 | 22.12 → 18.17 | 22.56 → 22.01 | 51 → 19 |
| 移动锚点，显示顶点 | 120 | 5.81 → 2.49 | 18.06 → 16.16 | 22.41 → 21.45 | 12 → 6 |

**回归**　64 项桌面和 Vulkan 测试通过，原有 `DISABLED_FixedRoomTiming` 未运行。新增 `DenseGridSideZoomMatchesSerialDrawingAtEveryStep` 逐帧核对单线程与并行绘图。合成压力图前后 XZ、YZ 各 84 张截图和 8 张固定场景截图 RGB 一致。独立全流程中，XZ 缩放 120 步从 12.76 / 16.86 降到 10.17 / 16.59 毫秒，YZ 从 21.29 / 28.63 降到 13.11 / 21.16 毫秒。联动平移间隔 398 次从 8.00 / 8.72 变为 8.00 / 8.84 毫秒，3D 线框点选 24 次从 1.33 / 1.59 变为 1.37 / 1.91 毫秒，后两项未见提升。

**限制**　关闭顶点的最慢单步耗时增加，显示顶点时仍会超过 60 Hz 单帧预算。上述滚轮耗时不含显示器扫描输出。未测真实地图、高 DPI、多色线稿性能或其他后端。仅构建测试版。

## 2026-12-17 · 大图连续建造时的解析和投影复用

最大合成图追加山体时，原先完整解析约用 201 毫秒，计算整份 SHA-256 约用 174 毫秒。对完整解析过的 MAP，追加时沿用旧实体和固体的不可变数据，在最终字节串里读取新增固体和后续实体。保留旧节点计数、实体闭合位置和固体数量校验。Windows 上大于等于 64 KiB 的 MAP 使用 CNG 计算完整摘要，失败时用 Qt。2D 视图核对旧几何、边界、标签和分组，按原变换追加线稿。旧固体变动和删除时重建。

**实测**　Windows、Ryzen 5 5600X、RTX 5070、MSVC 2022 Release，仅测 Vulkan。对照保留的第二轮测试程序，在同一张 35,881 固体的合成图中连续创建山体、岩石、巨型拱桥和岩壁各 3 次，最终 37,516 个固体。回车到重绘 12 次中位数从 645.45 降至 104.11 毫秒，最长从 665.48 降至 116.40 毫秒。12 次累计从 7.70 降至 1.26 秒。11,041 固体组中位数从第二轮的 240.44 降到 55.88 毫秒。几何压力组沿用缺失 GRID 材质时的显示路径。最大图四视图联动间隔中位数 / P95 前后均为 8.00 / 8.72 毫秒，线框点选事件 24 次从 1.31 / 1.77 变为 1.33 / 1.59 毫秒。侧视缩放 120 步从 20.93 / 28.38 变为 21.29 / 28.63 毫秒。

**回归**　31 项核心测试、63 项桌面和 Vulkan 测试通过。8 张固定截图 RGB 差异为零。另检查追加后与完整重读的偏移、摘要和面数据一致，以及连续两次撤销恢复底图。载入 GRID 后 F5 横穿 29.6 秒，2,958 次位置更新间隔的中位数 / P95 为 10.01 / 10.91 毫秒，最长 11.94 毫秒。测试入口见 MAP Core 和桌面模块 README。

**未验证**　原图有未知语法时仍完整解析。未测真实地图、批量删除耗时、长时间内存变化或游戏内性能。仅构建测试版。

## 2026-12-17 · Vulkan 静态地图的模式切换与追加绘制

贴图与明暗模式共享无光照贴图的 MAP 顶点。使用空闲的光照纹理坐标保存面亮度，切换时只改变世界几何的着色开关。材质表因使用次数变化而复制后，核对每个名称和像素缓存键。原网格及材质一致时，追加普通世界固体只构建新增几何，更新选择范围和空间索引。4～62 MiB 的完整驻留缓冲可多预留 2 MiB，保留原有分配失败回退及 64 MiB 驻留上限。

**实测**　对照上一轮的合成地图，MSVC 2022 Release、Ryzen 5 5600X、RTX 5070。35,881 个固体的长测中从贴图视图进入 F5 由 189.54 降至 43.18 毫秒，11,041 个固体时由 77.65 降至 29.94 毫秒，分别为单次。最大图建造山体、岩石、巨型拱桥和岩壁各 3 次，确认至重绘中位数由 772、758、771、771 降至 637、622、641、637 毫秒。回车事件本身仍耗时约 450 毫秒。几何压力组沿用缺失 GRID 的材质显示方式。线框点选事件 24 次，中位数 / P95 由 1.23 / 1.60 变为 1.21 / 1.58 毫秒。

**实测**　单独加载 GRID 后按相同方向飞行 29.6 秒。2,959 次位置更新的间隔中位数 / P95 为 10.01 / 10.88 毫秒，无超过 33.3 毫秒的间隔。线框转头中位数 8.02 毫秒。47 项回归通过，8 张固定截图 RGB 差异为零。2,400 个盒子追加 1 个盒子，几何上传从 5,186,160 降至 2,160 字节。测试还覆盖可见尾部、撤销、换贴图、选中着色、遮挡及 16～256 MiB 合成数据边界。

**未验证**　按本轮范围仅测试 Vulkan。没有测试真实地图、游戏、长期内存变化或动态光照下的性能。仅生成测试构建，未打包。

## 2026-12-17 · 大型合成地形的视图联动与建造预览

在保留工作区改动的基线上，用 921、11,041 和 35,881 个固体的合成 MAP 重放相同操作。2D 窗格复用静态线稿，单色密集投影分片绘制。拖动时仅联动窗格的线稿取最近设备像素，静止后恢复精确位置。创建工具不再因上次选中结构而反复重画整个背景。Vulkan 把岩石预览放进当帧缓冲，大批几何页并行核对摘要。无门、无光源和发光材质的 F5 漫游可复用静态几何。

**实测**　Windows、MSVC 2022、Release、Ryzen 5 5600X、RTX 5070。最大图四视图联动间隔中位数 / P95 从 124.33 / 222.00 降至 8.02 / 8.96 毫秒，样本从 23 增至 398。侧视缩放 120 步从 64.73 / 96.90 降至 21.87 / 29.02 毫秒。山体、岩石、巨型拱桥、岩壁各拖动 30 步，中位数分别从 374、403、366、371 降至 15、17、6、9 毫秒。每类确认 3 次，到重绘中位数从 1.76～1.85 秒降至 0.76～0.77 秒，仍有停顿。以上沿用缺失材质的几何压力基准。线框点选事件 24 次，中位数 / P95 从 1.09 / 1.33 变为 1.23 / 1.60 毫秒。进入 F5 单次从 93 变为 190 毫秒。

**实测**　另载入合成 GRID 材质，沿 X 从 -5920 到 5916 飞行 29.6 秒。Vulkan 位置更新间隔从 10.68 / 52.93 降至 10.01 / 10.93 毫秒，超过 33.3 毫秒的次数从 243 降到 0。OpenGL 从 10.52 / 28.82 变为 10.31 / 27.64 毫秒，最长一次 44.70 毫秒。线框转头两者中位数均约 8 毫秒。8 组固定视图 RGB 像素相同。GoogleTest 覆盖缩放与联动、创建及取消、静态缓存开关、光照和门的回退、临时固体深度与移除。

**未验证**　应用绘制间隔不等于显示器实际呈现时间。上述场景没有 BSP 叶区或 PVS，未估算 HINT 或 VIS 收益。未验证真实地图、动态照明场景提速、长时间内存变化和游戏帧率。仅构建测试版。

## 2026-12-17 · 第十五轮 Vulkan 动画帧间隔

沿用第十四轮 8,192 个动态模型与 32,768 个精灵的输入、分辨率和相机轨迹。相同播放速度和素材共享动画时间表。大批精灵并行投影和排序，透明混合仍保持等深度输入顺序。模型缓存按变化骨骼更新顶点块与包围盒。帧内复用材质绑定。Vulkan 视口在多时间表精灵或多帧模型播放期间提高静止视点的重绘频率，保留用户限帧和节能设置。

**实测**　同步渲染中位数从 27.25 降至 13.46 毫秒，P95 从 30.84 降至 16.45 毫秒。192 对 Vulkan 图像逐像素相同。材质复用版直出 12 分钟完成 87,615 帧，最终版另跑 4 分钟完成 29,714 帧。两轮预热后的进程专用显存均为 255.42 MiB。编辑器原生 1080p 静止动画实测直出每秒重绘 99.68 次，回读 61.72 次，回读仍有超出 16.67 毫秒的间隔。

**范围**　合成 MAP 完整文本超过节点上限。实窗测试保留 40,960 个实体，在测试场景内补充精灵混合字段。没有放宽解析限制。原有 CPU 与 GPU 混合差异仍在。只构建 QA 测试版。见[实测报告](../performance/VULKAN_ROUND15.md)与[复测步骤](../../benchmarks/round15/README.md)。

## 2026-12-17 · 第十四轮 Vulkan 动画长测

将合成阵列扩大至 8,192 个动态 MDL 和 32,768 个动态 SPR。原程序在 384 帧里出现 296 次额外深度回读。旧精灵帧占满缓存后，剩余透明图层落回 CPU。WalkGpu 现在按最近使用顺序替换旧纹理，保留当前提交需要的帧。精灵顶点改为每个实例一条记录，复用本帧投影，连续模型三角形复用相同的纹理编号。

**实测**　同轨迹渲染 P95 从 286.63 毫秒降至 30.86 毫秒。十分钟 22,007 帧，首帧单独统计，后续没有超过 50 毫秒的间隔。专用显存预热后保持 204.83 MiB。独立的桌面直出采样平均每秒更新 44.15 次，极限阵列未达到稳定 60 帧。CPU 与 Vulkan 混合存在少量较大像素偏差，见[报告](../performance/VULKAN_ROUND14.md)与[复测命令和数据](../../benchmarks/round14/README.md)。

在独立 QA 构建中完成 116 项相关测试，覆盖 Vulkan、OpenGL、切换、F5、精灵缓存、点选与合成大场景。未测试真实地图，未打包。

## 2026-12-16 · 第十三轮 Vulkan 动画高负载

先用合成旋转风扇与动态信标复现交错贴图、重复管线绑定和选中精灵时的整层 CPU 回退。Vulkan 按原顺序共用八个精灵贴图槽和模型实例缓冲，着色器在透明判断后处理精灵高亮。点选先排除不覆盖鼠标的精灵，再按当前姿态的顶点计算共享模型范围。保留原有画质、显示开关和 OpenGL 兼容路径。

**实测**　1920×1080，三轮各 100 个样本。4,096 个 MDL 与 12,288 个 SPR 混合场景的渲染 P95 从 15.02 降到 10.29 毫秒，点选 P95 从 4.99 降到 2.09 毫秒。单独验证精灵高亮时，渲染 P95 从中间版的 140.97 降到 6.33 毫秒。六组点选结果全部一致。硬件混合的颜色取整差异和测量范围见[报告](../performance/VULKAN_ROUND13.md)与[逐帧记录](../../benchmarks/round13/README.md)。

在 `build_qa/round13` 生成测试版。回归共 113 项通过，包含 Vulkan、OpenGL、切换、F5、动态模型与精灵交互、合成大场景和缓存边界。另有 BSP 路线未提供样例，OpenGL 跳过 Vulkan 专属光线查询。未打包，未启动游戏。

## 2026-12-16 · 第十二轮 Vulkan 视口

第十一轮验收、192 轮记录和 64 组结果核对完成后，以当时工作区直接建立基线。第十二轮只在 `build_qa/round12` 构建和测试。见[完整报告](../performance/VULKAN_ROUND12.md)与[数据和复测步骤](../../benchmarks/round12/README.md)。

- 点选前校验上帧快照。普通 Vulkan 选择采用射线筛选并保留单像素深度测试。优先调度未限帧的透视反馈，静止世界选择复用正交视图背景。三种设置各 300 次点选，优化前后均全部命中并配对。默认设置高亮 P95 从 484.46 ms 降至 26.23 ms，开启直出从 489.18 ms 降至 14.72 ms。
- 原生直出通过 GPU 对世界笔刷着色，支持平移虚线与 F5 顶部提示。保留默认开关、编辑辅助层和设备回退。Qt 交互视口只需颜色时可使用同一硬件混合，叠层取整与离屏整数参考存在差异，详见画面对照。
- Vulkan 静态常驻区仅局部更新布局兼容的单一不透明笔刷。25,000 个笔刷的合成样例中每次上传从 524,288 B 降到 2,160 B。核验 14 个预算边界，30 分钟寿命测试通过。没有实体小显存设备验证。
- Abyss 直出三轮平均有效更新 119.91 次/秒，1% Low 为 111.08，0.1% Low 为 80.94，尾部指标仍低于建议值。复测结果单列。已有形状菜单数量断言仍失败。未调整 OpenGL 性能、地图读取上限、正式程序或版本号。

## 2026-12-16 · 第十一轮桌面采样复核

八图续测已验收。[192 轮记录](../../benchmarks/round11/secondary_runs.csv)组成 [64 组对照](../../benchmarks/round11/secondary_comparison.csv)，复用八轮 Vulkan 纹理 control。Vulkan 纹理每秒有效变化 119.93～119.97 次，96 轮直出无回退。Reef 线框按 120 像素门槛为 101.94 次/秒，J.A.C.K. 为 113.99。用同一批桌面像素按 60 像素门槛复算，分别为 119.92 和 119.99。保留原统计，另交付[阈值复核](../../benchmarks/round11/reef_thresholds.csv)。续测工具 6 项测试、桌面采样工具 13 项测试和 check.py --secondary 均通过。

复核 clean 版主回归 116 项通过、2 项跳过，编辑补测 38 项通过、1 项旧版同样失败。未改形状菜单断言。约 30 分钟的小场景稳定性复测完成 897 次切换。纹理点选的 89.69 ms 中位数仅含消息处理，点击到正确高亮可见的时间留待第十二轮实测。详见[完整记录](../performance/VULKAN_ROUND11.md)。

按用户要求聚焦 Vulkan。八图续测仅保留 GAMS Vulkan 与 J.A.C.K. 对照，四种模式各测三轮，共 192 轮、64 组。两处续测入口使用同一队列，历史 GAMS OpenGL 数据保留。新增队列范围测试，连同原五项合成脚本测试一起运行。

核对原始输入和画面采样，排除未完整发送输入的 oldgamstex1 及 906 条输入晚于最后采样的 oldjackwire1。Abyss 的 42 组正式移动记录没有使用这两次结果。在[复测工具](../../benchmarks/round11/README.md)增加八张对照图的断点续测、输入时序检查、后端和模式核验、独立汇总及空闲桌面保护。五项合成脚本测试覆盖已有结果复用、截断、延迟、错误路径及漏采。测试程序沿用本轮 clean 构建。

## 2026-12-16 · 第十一轮大地图缓存与 GPU 线框

在原工作区复现 48 MiB 整批失效、线框没有 GPU 输出、重复模型提交、局部编辑重传和互不覆盖的精灵未合批。先写失败用例，再为 Vulkan 加入最多 64 MiB 的常驻前段、可见尾段和局部上传。Vulkan 与 OpenGL 3.3 支持按笔刷去重的索引线段。Vulkan 复用相同模型姿态，连续单批模型按实例绘制。保留选择、辅助和漫游时的合成回退。

Abyss 合成 MAP 原生 1080p、120 Hz，三个独立进程各连续移动 30 秒。桌面有效更新率，纹理从 39.00 到 119.87 次/秒，线框从软件的 1.99 到 Vulkan 的 119.97 次/秒。线框独立显存增加约 86 MiB。另测 60 秒直出、双后端四模式、点选、模型与透明层、30 分钟合成场景切换。普通地图和小显存硬件仍待验证。直出保持自选。只在 build_qa 下构建测试版。

详见[本轮记录](../performance/VULKAN_ROUND11.md)、[线框](../performance/WIREFRAME_GPU_OPTIMIZATION.md)、[J.A.C.K. 对照](../performance/JACK_COMPARISON_ROUND11.md)和[复测入口](../../benchmarks/round11/README.md)。

## 2026-12-16 · 第十轮 Cinema 起步和贴图批量上传

Windows 主屏刷新周期为 8～10 毫秒时，从首步的刷新余量决定能否保持较早的绘制目标。Vulkan 静态场景缓存透明工具面的分类、平面和中心，逐帧重算朝向和顺序。绘制加快后，初版在两次长测的第 31～40 秒分别出现 74 和 66 个慢间隔。定时器跨过最后 1 毫秒时仍保持下一次刷新目标，避免交替立即绘制和等待。补充两项修复前失败的合成节奏用例。

Vulkan 对至少 16 张、共 4～64 MiB 符合条件的新贴图尝试共用一个临时上传缓冲区，保留 QRhi 多级纹理和逐张回退。新增 64 张贴图释放源图、缩小采样、过滤切换和工具面缓存对照。性能工具细分录制成本，仍可读取旧日志。

Cinema 原生 1080p 的首次 3D 绘制中位数从 67.41 降到 53.21 毫秒，WAD 本身未确认提速。两次 60 秒长测合并，1% Low 从 113.76 升至 115.52，0.1% Low 从 95.76 升至 107.34。12 次起步首秒慢间隔从 4 个降至 1 个。固定节奏单步慢 0.10 毫秒，错时单步快 0.46 毫秒。

仅构建 build_qa/vk-perf-r10 测试版。核心 52 项、Windows 界面 154 项、离屏 BSP 5 项和性能工具 13 项通过，主程序冒烟通过。原始地图和 WAD 哈希不变，未打包。见[第十轮数据与局限](../performance/VULKAN_ROUND10.md)。

## 2026-12-16 · 第九轮 Cinema 首帧和点实体

用合成不透明图复测多级纹理判断，改为逐行汇总像素与首像素的差异，保留透明度和纯色判断。静态笔刷使用预算检查得出的顶点数预留上传空间。新增带填充行、纯色、局部透明以及不同宽度的像素测试。五个连续标记的绘制次数测试在修改前失败。Vulkan 无需编号图时按连续顶点、视图矩阵和选中状态合并相邻标记。选中中间标记时分三次绘制，请求编号时仍分五次，保留顺序和点选结果。

第八轮与第九轮各 6 次独立进程，Cinema 原生 1920×1080。3D 首帧中位数从 83.49 降至 69.71 毫秒，自动取景下应用内旋转重绘吞吐提升 14.7%。同一位置的统计帧三角形数不变，绘制调用从 941 降至 534。两组 60 秒桌面长测的慢间隔仍为 3 个，12 次起步首秒仍有 4 个慢间隔。单步响应受输入时刻影响。四视图交替换图超过 200 毫秒的应答从 10 次降到 5 次，超过 150 毫秒的均为 18 次。

仅在 build_qa/vk-perf-r9 构建 Release 测试版。核心 52 项、界面 150 项、离屏 BSP 5 项、性能工具 13 项通过，主程序冒烟通过。见[第九轮实测及限制](../performance/VULKAN_ROUND9.md)。未修改原始地图和 WAD，未打包。

## 2026-12-16 · 第八轮 Cinema 起步与换图

先用合成输入复现单次晚到 1.65 毫秒导致刷新目标来回切换的问题。Windows 主屏原生 Vulkan 直出根据消息间隔和刷新提前量识别抖动，已决定延后的帧为桌面合成留出余量。独立滚轮继续即时重画。用 12 次起步和提交时间对齐，发现三窗重画一次会占去约 25 毫秒。大地图普通绘制保留新背景，下一次相机标记联动可以直接使用。

按原始纹理名合并重复计数，再解码名称。WAD 图片按原预算顺序分批并行解码，归档淘汰和结果发布留在界面线程。打开新文档时用只读场景预先计算三个平面投影，取景避免复制共享列表。新增刷新抖动、预算与透明色、大小写和撤销、密集线框及换图回归。桌面采样工具增加反复起步和首秒统计，静止时间不参与 Low。

第七轮与最终版各两组 60 秒桌面实测，1% Low 从 101.21 升至 113.80，0.1% Low 从 59.84 升至 95.56。12 次起步首秒最长间隔从 41.59 降至 16.82 毫秒。每版 8 次原生 1080p 的首次平面和 3D 绘制合计从 188.74 降到 136.40 毫秒，3D 首帧本身仍有较大波动。错时单步改善，固定节奏单步略慢。

仅在 build_qa/vk-perf-r8 构建 Release 测试版。使用 Cinema 副本对照第七轮和 J.A.C.K.，另测四视图交替换图，详见[第八轮报告](../performance/VULKAN_ROUND8.md)。未打包。

## 2026-12-16 · 第七轮 Cinema 加载和桌面呈现

原生大图由后台线程解析并准备场景和网格缓存。保留打开接口，等待期间仍处理绘制和系统消息，用户输入延后。短整数和短定点数直接转换，其余字段继续使用 Qt 检查。连续导航在原生 Vulkan 直出时缩小 Qt 背景的重绘区域，保留首个滚轮事件的完整同步重绘。加入 CPU 提交时间与桌面变化的对照，修复同工程重开后首帧设备信息缺失。

Cinema 的打开调用中位数由 172.39 降到 112.36 毫秒，界面上的场景构建和刷新由 25.57 降到 3.48 毫秒。同窗交替打开 20 次的系统消息应答 P99 由 388.41 降到 287.82 毫秒，超过 200 毫秒的次数仍为 18。原生 1080p 两次 60 秒长测合并的 0.1% Low 从 54.39 升到 56.05，1% Low 从 97.32 降至 92.16。错时滚轮中位数为第六轮 6.63、第七轮 6.71、J.A.C.K. 5.08 毫秒。

通过核心 52 项、原生窗口 119 项、离屏补跑 5 项、脚本 10 项及启动冒烟。另有 3 项窗口测试跳过。详见[第七轮实测、变体和限制](../performance/VULKAN_ROUND7.md)。仅构建测试版，未打包。

## 2026-12-16 · 第六轮 Cinema 同窗换图和刷新调度

Windows 完整 WAD 调色板的大图使用独立内存页，Vulkan 复用原生图像上传，省去直出帧的 CPU 颜色图。场景分片内共享同名材质，透明面复用临时空间。合并换图后的堆整理请求，避开导航并在后台执行。直出滚轮首步同步请求绘制，连续输入增加刷新漂移恢复和快速帧定时取整。合成测试覆盖内存页寿命、调色板、材质名大小写、读回、滚轮、计时边界和换图应答探针。

同窗第 6 到 80 次，工作集净增 66.9 → 33.4 MiB，窗口应答 P99 从 430 降到 388 毫秒。私有内存终点仍高于对照。原生 1080p 三组短测 0.1% Low 从 72.08 降到 59.77，长测 60.12 → 60.04，单步响应收益随输入时刻变化。见[第六轮数据和限制](../performance/VULKAN_ROUND6.md)。仅构建 build_qa/vk-perf-r6，未打包。

## 2026-12-16 · 第五轮 Cinema 慢帧和换图

Vulkan 直接呈现使用最近五次绘制耗时中位数判断刷新边界，主屏连续移动最多请求延后 4 毫秒。更换文档时释放隐藏视口持有的旧场景和材质。重新装入材质后只移除旧图像。Windows 大地图切换或关窗后按默认堆空闲空间尝试合并回收。新增尖峰、缓存更换、纹理寿命和回收阈值合成测试。分析工具增加最长连续慢帧、一秒内最多慢帧、分组合并和长轮换图取样。

三个指定起始时刻下的原生 1080p 桌面变化合并 1% Low 为 58.45 → 103.91，J.A.C.K. 为 87.64。关窗组第 6 至 50 次私有内存增量由 194.3 降至 11.6 MiB。同窗组第 50 次少 119.4 MiB，仍有预热后增长。见[第五轮数据、补充长测与限制](../performance/VULKAN_ROUND5.md)。仅构建 build_qa/vk-perf-r5，未打包。

## 2026-12-16 · 第四轮 Cinema 连续移动

普通 Vulkan 直接呈现用单颜色附件和预乘混合，合并连续同材质的透明面，保留拾取和抓图的精确路径。在主屏连续相机输入接近桌面刷新周期时平滑调度，孤立操作直接请求绘制。测试工具增加逐间隔导出、错时输入、指定初始刷新提前量和采样带匹配。三个测试进程合并后，超过 16.67 毫秒的间隔由 147 降至 50，1% Low 由 54.81 升至 57.66，J.A.C.K. 为 84.11。单次滚轮响应中位数由 13.25 降至 8.36 毫秒。见[实测、回归和残余波动](../performance/VULKAN_ROUND4.md)。只构建 build_qa/vk-perf-r4 测试版。

## 2026-12-16 · 第三轮 Cinema 直接呈现

在 build_qa/vk-perf-r3 的 Windows 原生 Release 构建中加入可选的 Vulkan 直接呈现。主视口在无需 CPU 合成的浏览帧里复用 MRT 颜色附件，通过交换链直接显示。加入透明标记、精灵的有序 GPU 混合及屏幕分块调度，保留叠加辅助线和混合渲染的回退。精灵动画测试另暴露解码帧复用问题，增加按资产与动画帧缓存及资产释放时的纹理回收。

用户改用 cj_1937_Cinema.map 后，基线与两个编辑器全部改用该地图的测试副本。三轮 1080p 桌面测试中 GAMS 单次响应中位数从 39.09 降至 9.91 毫秒，J.A.C.K. 为 5.09 毫秒。GAMS 绘制开销向显卡转移，透明面有小范围像素差异。详见[实测和限制](../performance/VULKAN_ROUND3.md)。仅 QA 构建，未打包。

## 2026-12-16 · 第二轮原生 1080p 与窗口句柄

用 1930te_v2 测试副本，在相同的 1920×1080 GPU 输出上比较第一轮逻辑和本轮实现。增加可选的原生分辨率。Vulkan 大地图缓存路径将不透明点实体标记移至模型之后绘制，移动帧省去 8294400 字节的深度读回。颜色仍需同步读回。取消强制 Qt Vulkan 窗口合成，保留 Vulkan 主视口与 F5，以及 OpenGL 切换。

复现每重建一个窗口增加两个进程句柄的现象。最终版相同进程 20 次交替加载，关窗采样保持 1203，复用窗口保持 1265。主动强制恢复旧窗口合成后，句柄断言再次检出 1222 → 1236 的增长。未判定长期内存走势。三轮内部转头重绘中位数从每秒 131.42 次升至 317.13 次。26 对截图逐像素一致。两款编辑器桌面变化率接近，GAMS 单次操作响应仍慢。见[对照结果、样本和局限](../performance/VULKAN_ROUND2.md)。仅编译 QA 版，未打包。

## 2026-12-16 · Vulkan 大地图性能专项

保留当前工作区作为比较起点。在独立 build_qa 的 MSVC Release 中对 4 张源图副本和 4 个合成场景做重复采样。补充 F3 历史时间戳与上传计数、分档缓存、相邻纹理合批、三维可见性查询、固体射线筛选、可选 BSP PVS 和跨草稿版本的固体网格复用。多模型图原先触发缓存失效，主测可将相机转动时的重复资源上传消除。独立测试过开关剔除、编辑缓存与完整重建的一致性。

[结果与限制](../performance/VULKAN_OPTIMIZATION_REPORT.md) · [审计](../performance/VULKAN_PERFORMANCE_AUDIT.md) · [回归](../performance/PERFORMANCE_REGRESSION_CHECKLIST.md) · [J.A.C.K. 对比条件](../performance/JACK_COMPARISON.md)。屏幕呈现、跨产品达标与验证层结论尚未验证。仅构建本地测试版。

## 2026-12-16 · 主程序可选 OpenGL 3.3

按用户要求更新项目规则。主程序保留 Vulkan 默认值，在「扩展 → 3D 渲染器」增加 OpenGL，切换时同步 MAP 标签和 F5，独立对照版保留 D3D11。复用离屏 OpenGL，延迟创建上下文。OpenGL 光追预览使用 CPU 查询。BSP 视图不变。

根据黑白格测试和同图基线，复用不透明纹理的多级过滤规则，静态墙面按原顺序每组最多使用八张纹理。静止后保留点实体编号，合成需要时才读回深度。实测合成图转头 174.9 → 443.5 FPS，点选中位数 10.60 → 1.33 毫秒。Vulkan 同条件为 356.7 FPS 和 1.23 毫秒。[配置、样本数、误差与复测步骤](../qa/opengl-vulkan-2026-12-16.md)

在 MSVC 2022 x64 Release 环境执行 `cmake --build build_qa/renderer-choice-x64 --target gams gams_ui_tests -j 10`。Windows 原生平台上，`ctest --test-dir build_qa/renderer-choice-x64 -R ^desktop_start$ --output-on-failure` 通过。`gams_ui_tests --gtest_filter=EditorLayoutTest.*Renderer*:EditorLayoutTest.TexturedCameraKeepsDetail*:OpenGL*.*:VulkanFiltering.*:VulkanReadback.*:VulkanLifetime.*:VulkanToolTransparency.*:Hardware/BrushRendererTest.*:BspWorkspace.Vulkan*` 共 57 项，56 项通过，OpenGL 跳过 1 项 Vulkan 专用光追设备复用测试。两种后端的同图测试均通过。只测试合成数据，未打包。

## 2026-12-16 · 地图助手随选区显示快捷操作

用户截图中两座山合计 256 块固体，原先「当前选择」只报数量，需要展开多层菜单才能连接。[地图助手](../../apps/desktop/map_assistant.cpp) 现在按当前选区显示一个快捷按钮。普通世界固体沿用续建和弯道预览，单个实体沿用属性窗口，可连接的实体沿用 Ctrl+K 的方向和命令。普通触发方已有目标时不提供快捷连接。点击前再次核对文档、修订、选区及连接方向。

[山体识别](../../apps/desktop/mountain_join.cpp) 与演示共用山体标记、完整组合、两块矩形底面、高度和朝向检查。选中时不复制地图或生成三角柱。点「连接这两座山（练习副本）」才检查端面、转角空间并创建练习图。保留「更多工具」入口，供查看示例或排查不符合条件的选区。

**实测**　MSVC 2022、Qt 6、Windows x64 Release，运行 `ninja -C build_qa/selection-tools-x64 -j 9 gams gams_ui_tests`。设置 `QT_QPA_PLATFORM=windows`，在该目录执行 `gams_ui_tests --gtest_filter=MapAssistant.*:BeginnerGuide.Mountain*:EditorLayoutTest.SelectionCurve*:EntityLink.*:SelectionCurve.*:VulkanLifetime.StationaryBrushSelectionPreservesStaticPassUntilSceneChanges`，43 项全部通过。新增用例覆盖顶视图框选 256 块山体、新开副本且原图字节与修订不变、弯道预览取消、打开实体属性、连接按钮和门并撤销、拒绝过期点击、切换工具和漫游时隐藏入口。结果见测试目录的 `regression.xml`。只用合成数据，未验证真实地图，未打包。

## 2026-12-16 · BSP 实体名称显示距离

[实体浏览器](../../apps/desktop/entity_browser.cpp) 在「实体名称」旁增加「距离」输入框。默认 512 个地图单位，允许 0～65536，箭头步长 64。0 解除距离限制，遮挡检查保持生效。修改立即刷新当前视图的名称和选中坐标轴，清除旧标注的点击区域。通过 `userPreferences::rememberNumber` 记住数值，供新开的标签和独立浏览窗口使用。已经打开的其他视图保留当前设置。

**实测**　MSVC 2022、Qt 6、Windows x64 Release 测试版。执行 `ninja -C build_qa/bsp-visibility-x64 -j 9 gams gams_ui_tests`。使用上一轮相同筛选器，Windows 原生 Vulkan 通过 29 项，offscreen 通过 56 项，去重后为 84 项。`BspWorkspace.VulkanLabelDistanceAppliesImmediatelyAndPersistsAcrossBrowsers` 验证默认值、键入 128、调到 1024 后原位显示、重新打开独立窗口恢复偏好和 0 值保存。`BspWorkspace.VulkanLabelsRequireNearbyUnobstructedEntitiesEvenWhenSelected` 验证无限距离仍受墙面遮挡。只使用合成数据，未在真实地图上测试，未打包。

## 2026-12-16 · BSP 名称距离和墙体遮挡

依据用户截图，BSP 名称、目标箭头和选中坐标轴按相机到实体中心的直线距离筛选，本轮采用 512 个地图单位。无论是否选中，都先检查中心是否可见，再排布文字和登记点选范围。右侧列表继续保留远处和墙后实体，支持双击定位。

[BspView](../../apps/desktop/bsp_view.cpp) 在存在候选标注或触发框时请求当前画面的倒数深度。点实体需要区分自身遮挡时读取实体 ID，固体对照可见像素在自身表面的位置。对触发框逐段插值倒数深度，只画露出的线段，估算框中心被遮挡时也取消点击区域。保留原有 MAP 渲染行为。

**构建与实测**　保留运行中的旧版。MSVC 2022、Qt 6、Windows x64 Release 测试版，执行 `ninja -C build_qa/bsp-visibility-x64 -j 9 gams gams_ui_tests`。使用上一条记录的 Windows 原生 Vulkan 和 offscreen 测试筛选器，分别通过 28 和 56 项，去重 83 项。新增 `BspWorkspace.VulkanLabelsRequireNearbyUnobstructedEntitiesEvenWhenSelected` 验证 480 与 544 单位处的名称变化、实体和触发框完全被挡时的像素一致性、墙面点选、只挡住半边的触发框。原命名实体定位测试的初始视点移入房间，保留单击、双击、飞行和全屏断言。

**开销和限制**　使用 `BspWorkspace.DISABLED_VulkanBrowserTiming` 合成场景复测一轮，1280×720 每组 80 帧。自由浏览同步绘制中位数 / P95 为 5.299 / 6.196 毫秒，25 次点选为 0.825 / 1.022 毫秒。遮挡需要额外的深度读取，上一版自由浏览两轮中位数为 3.806 和 3.699 毫秒。较大实体可能只露出一角，中心被挡时名称仍然隐藏。未验证用户实际地图和桌面最终帧率，未打包。

## 2026-12-16 · BSP 浏览器右上角实时帧率

[BspView](../../apps/desktop/bsp_view.cpp) 在 Vulkan 图像和标注绘制成功后累计帧数。工作区在菜单栏右侧显示 FPS，避开地图窗口控制按钮。独立浏览器在工具栏右侧显示。用单调时钟每约 500 毫秒按实际经过时间采样。切换 BSP 时重新计数，切回 MAP 时隐藏并停止采样。F11 全屏保留。静止无动画且无重绘时显示 0 FPS，不为读数额外绘制地图。

**实测**　用 MSVC 2022、Qt 6、Windows x64 Release 执行 `ninja -C build_qa/bsp-trigger-x64 -j 9 gams gams_ui_tests`。在 Windows 原生平台运行 `gams_ui_tests --gtest_filter=EditorLayoutTest.ClosingLastMap*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:VulkanReadback.*:VulkanFiltering.*:VulkanLifetime.*:VulkanToolTransparency.*:SoftwareOverlay.*:PointPicking.*`，27 项通过。新增 `BspWorkspace.VulkanFrameRateTracksVisibleBspAndSleepsWhenStill` 验证静止、移动、窗口按钮避让、全屏、切换 MAP 和重置采样。用上一轮相同的 offscreen 筛选器通过 56 项，两组去重后共 82 项。只用合成场景。

**限制**　读数反映视图成功绘制的帧数。未测桌面合成后的实际呈现帧率和不同缩放比例的多屏环境。未打包。

## 2026-12-16 · BSP 浏览性能

基线为 `da5581d` 加工作区已有的 BSP 浏览器改动。首先对比开启和关闭标注与触发区域的耗时。标注重叠时，即便文字最终没有显示，原版也会反复测量文本宽度。选中实体或场景含 `+` 纹理还会绕过静态地图缓存。现在按需缓存标注和宽度，按选中固体及纹理模式复用静态几何。单像素点选在两次绘制前共用候选面。键盘飞行按屏幕刷新率调整更新间隔。

**实测方法**　同一台电脑，MSVC 2022、Qt 6、Windows x64 Release 测试版。执行 `ninja -C build_qa/bsp-trigger-x64 -j 9 gams gams_ui_tests`。设 `QT_QPA_PLATFORM=windows`，运行 `gams_ui_tests --gtest_also_run_disabled_tests --gtest_filter=BspWorkspace.DISABLED_VulkanBrowserTiming`，检查每组 `vulkanFrame`。合成 BSP 场景为 1280×720、12,288 个面、256 个命名点实体、48 个触发区域。前后各运行两轮，每轮每组预热 8 帧，采集 80 次同步绘制和 25 次点选。视点、转动、滚轮移动和点选序列相同。每个单元格是两轮分别测得的中位数 / P95，单位为毫秒。静止组主动要求重绘。

| 场景 | 优化前第 1 轮 | 优化后第 1 轮 | 优化前第 2 轮 | 优化后第 2 轮 |
| --- | --- | --- | --- | --- |
| 静止重绘 | 9.648 / 10.022 | 3.663 / 3.901 | 10.509 / 12.427 | 3.789 / 4.146 |
| 环绕转动 | 9.893 / 11.098 | 3.838 / 4.346 | 9.462 / 9.971 | 3.790 / 4.244 |
| 自由浏览 | 10.207 / 10.851 | 3.806 / 4.306 | 10.033 / 10.667 | 3.699 / 4.226 |
| 选中固体 | 14.029 / 15.428 | 3.837 / 4.287 | 13.292 / 15.526 | 3.963 / 4.541 |
| 选中点实体 | 13.839 / 15.815 | 3.848 / 4.479 | 13.394 / 14.752 | 3.842 / 4.501 |
| 固定 + 纹理 | 12.995 / 13.850 | 3.682 / 4.212 | 14.035 / 16.971 | 3.802 / 4.406 |
| 隐藏标注和触发区域 | 1.727 / 2.111 | 1.716 / 1.925 | 1.768 / 2.287 | 1.835 / 2.099 |
| 自由浏览点选 | 6.447 / 6.838 | 0.823 / 1.091 | 6.444 / 6.716 | 0.829 / 1.060 |

**回归与画面**　Windows 原生 `gams_ui_tests --gtest_filter=EditorLayoutTest.ClosingLastMap*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:VulkanReadback.*:VulkanFiltering.*:VulkanLifetime.*:VulkanToolTransparency.*:SoftwareOverlay.*:PointPicking.*` 通过 26 项。设 `QT_QPA_PLATFORM=offscreen`，`gams_ui_tests --gtest_filter=BspWorkspace.*:EditorLayoutTest.MapTabs*:EditorLayoutTest.NewMapKeepsDirtyDraftAndClosePromptsOnlyForItsOwnMap:EditorLayoutTest.ClosingLastMap*:EditorLayoutTest.ClosingTheWorkspace*:EditorLayoutTest.WindowMenuNavigates*:EditorLayoutTest.MapWindowCanBeRecovered*:EditorLayoutTest.FullscreenShortcut*:InstalledGameModels.*:WadBrowser.*:BspTransfer.*:MapImport.*:BrushClipboard.*:SpecialPaste.*:EntityLibrary.*:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:Desktop.OpensArchivedV1ReportAndNewEntityHistory-BspTransfer.Vulkan*:BspWorkspace.Vulkan*` 通过 56 项，去重后共 81 项。对照两个视点的 234 个点选位置，结果与完整几何检测一致。第一轮关闭标注和触发区域的截图逐像素一致。文字改为透明图像合成，边缘抗锯齿有细微差异。修改标记结构后，增量构建漏编依赖该头文件的测试，曾在首组结束后出现访问异常。重新编译所有引用该头文件的源文件后，两轮完整测试均通过。

**限制**　单帧计时包含输入事件与同步重绘。未测桌面实际呈现帧率、真实地图及其他硬件。隐藏两层的基线已较快，未观察到稳定收益。本轮未修改真实地图，未启动游戏或打包。

## 2026-12-16 · BSP 隐藏触发器、模型和固体复制

录屏中的门在 BSP 中只剩五个渲染面，旧版只检查可见面能否闭合，因而没有生成剪贴板内容。[BspSource](../../apps/desktop/bsp_transfer.cpp) 现在利用子模型 Hull 0 的平面和实心叶恢复凸块。[meshBspCell](../../core/map_core/brush_mesh.cpp) 裁剪多余平面并检查范围。复制时复核每个凸块的面、顶点和面积，一项失败就拒绝整组。Ctrl+V 保持原坐标并居中选区。无可见面的触发器也支持显示、点选和双击定位，箭头标出目标。

[BspAssets](../../apps/desktop/bsp_assets.cpp) 在后台读取游戏及编译器 FGD，复用 MAP 的模型、精灵和资源搜索逻辑。工具栏显示载入数量，属性表提示字段定义。独立浏览窗口在焦点切换时出现过一次 Esc 关闭窗口，改在对话框处理按键，飞行中先退出飞行。修复后 Windows 原生回归连续两轮通过。

- **构建**　MSVC 2022、Qt 6、Windows x64 Release 测试版，`ninja -C build_qa/bsp-trigger-x64 -j 9 gams gams_ui_tests gams_tests`。未打包。
- **实测 · 合成数据**　`gams_tests --gtest_filter=Wad.*:Qa.*:Bsp.*:MapDocument.*:VulkanMesh.*:SelectedBrush.*:PlayerClearance.*:MapDraft.*` 通过 63 项，已有禁用计时项未运行。设 `QT_QPA_PLATFORM=offscreen`，`gams_ui_tests --gtest_filter=BspWorkspace.*:EditorLayoutTest.MapTabs*:EditorLayoutTest.NewMapKeepsDirtyDraftAndClosePromptsOnlyForItsOwnMap:EditorLayoutTest.ClosingLastMap*:EditorLayoutTest.ClosingTheWorkspace*:EditorLayoutTest.WindowMenuNavigates*:EditorLayoutTest.MapWindowCanBeRecovered*:EditorLayoutTest.FullscreenShortcut*:InstalledGameModels.*:WadBrowser.*:BspTransfer.*:MapImport.*:BrushClipboard.*:SpecialPaste.*:EntityLibrary.*:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:Desktop.OpensArchivedV1ReportAndNewEntityHistory-BspTransfer.Vulkan*:BspWorkspace.Vulkan*` 通过 56 项。验证隔离剪贴板下跨标签复制粘贴缺面的门和无面的触发器，分离凸块保留空隙、整组撤销、无效形状拒绝复制。
- **实测 · Vulkan**　设 `QT_QPA_PLATFORM=windows`，`gams_ui_tests --gtest_filter=EditorLayoutTest.ClosingLastMap*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:VulkanReadback.*:VulkanFiltering.*` 通过 14 项。验证触发区域开关、选择、定位、游戏与编译器 FGD、显式 MDL/SPR、缺失资源回退、飞行和纹理。跨平台重复一项，合计 132 个不同用例。
- **实测 · 经授权只读检查**　对 `bhop_c21.bsp` 使用本地测试程序，逐项调用复制序列化、剪贴板解析、内存空 MAP 粘贴、重建场景和撤销，未使用系统剪贴板。138 个 func_door、76 个 func_illusionary、38 个 trigger_teleport、1 个 trigger_multiple 全部通过。#118 门、#273 门、#274 触发器均重建出六个面，#274 的 target 为 healingdoor。检查前后 BSP 的 SHA-256 一致。没有保存或安装真实地图。
- **估算与未验证**　只有模型范围时用虚线提示，估算范围不写入 MAP。缺失材质用 NULL 或 AAATRIGGER，原始笔刷切分、丢失的材质和旋转中心不保证可还原。未测试其他真实地图、用户本机的全部资源路径、重新编译、游戏运行或 x86。

## 2026-12-15 · BSP 实体标注、双击定位和直接粘贴

按用户提供的 bspguy 截图调整只读 BSP 视图。Vulkan 绘制亮粉色点实体，地图叠加名称、红色选中标签和三色坐标轴。底栏同步显示相机位置、角度和选中实体。F11 临时收起工具栏、标签和侧栏。单击仅选择，双击列表行、名称或实体时对准点坐标或固体包围盒中心，飞行时也可定位。无有效位置的行会显示提示。[操作说明](../manual/objects.md#从-bsp-复制实体到-map)

在 BSP 按 Ctrl+C，点目标 MAP 标签后直接按 Ctrl+V，按原坐标插入一组实体。MAP 自动聚焦当前视图，粘贴时重新校验 BSP 剪贴板内容，选中新对象并合并为一次撤销。Ctrl+Shift+V 保留特殊粘贴，普通 MAP 剪贴板仍在网格上放置。

- **构建**　保留运行中的旧版，在 `build_qa/bsp-locate-x64` 以 MSVC 2022、Qt 6 和 Ninja 构建 Windows x64 Release 测试版，执行 `ninja -C build_qa/bsp-locate-x64 -j 9 gams gams_ui_tests gams_tests`。未打包。
- **实测**　`gams_tests --gtest_filter=Wad.*:Qa.*:Bsp.*:MapDocument.*` 通过 52 项。设 `QT_QPA_PLATFORM=offscreen`，`gams_ui_tests --gtest_filter=BspWorkspace.*:EditorLayoutTest.MapTabs*:EditorLayoutTest.NewMapKeepsDirtyDraftAndClosePromptsOnlyForItsOwnMap:EditorLayoutTest.ClosingLastMap*:EditorLayoutTest.ClosingTheWorkspace*:EditorLayoutTest.WindowMenuNavigates*:EditorLayoutTest.MapWindowCanBeRecovered*:EditorLayoutTest.FullscreenShortcut*:WadBrowser.*:BspTransfer.*:MapImport.*:BrushClipboard.*:SpecialPaste.*:EntityLibrary.*:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:Desktop.OpensArchivedV1ReportAndNewEntityHistory-BspTransfer.Vulkan*:BspWorkspace.Vulkan*` 通过 45 项。用隔离剪贴板验证列表复制两个点实体、双击定位后从视图复制一扇门。只点标签再按 Ctrl+V 即检查草稿，核对小数坐标、目标引用、门的几何范围、撤销及源 BSP 内容。
- **实测**　设 `QT_QPA_PLATFORM=windows`，`gams_ui_tests --gtest_filter=EditorLayoutTest.ClosingLastMap*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:VulkanReadback.*:VulkanFiltering.*` 通过 12 项。检查命名实体、中文标签、双击定位、飞行状态、无位置提示、F11 视图尺寸和布局恢复。首次运行中关闭最后一张 MAP 的测试有一次新建窗口数未达预期，单项重试和随后两轮原生测试均通过。两平台有一项重复，合计 108 个不同用例通过。
- **未验证**　用户截图中的真实地图、外部 MDL 外观、烘焙光照、超大地图性能和 x86。点实体使用方块标记。未估算帧率，未执行两项默认禁用的计时基准。

## 2026-12-15 · BSP 和 MAP 共用窗口，BSP 只显示 3D

按 Ctrl+O 打开 BSP 后，主窗口新增只读标签。参考 [bspguy](https://github.com/wootguy/bspguy) 的三维浏览和实体查看方式，沿用本项目的地图子窗口、Vulkan 渲染和实体面板。BSP 只创建一个三维视图，F5 切换自由浏览，Esc 返回环绕。MAP 仍保留原有布局。见[操作说明](../manual/objects.md#浏览-bsp-纹理和自由飞行)。

- **构建**　MSVC 2022、Qt 6、Windows x64 Release，执行 `ninja -C build_qa/bsp-workspace-x64 -j 9 gams gams_ui_tests gams_tests`，仅生成测试版。
- **实测**　`gams_tests --gtest_filter=Wad.*:Qa.*:Bsp.*:MapDocument.*` 通过 52 项。设 `QT_QPA_PLATFORM=offscreen`，执行 `gams_ui_tests --gtest_filter=BspWorkspace.*:EditorLayoutTest.MapTabs*:EditorLayoutTest.NewMapKeepsDirtyDraftAndClosePromptsOnlyForItsOwnMap:EditorLayoutTest.ClosingLastMap*:EditorLayoutTest.ClosingTheWorkspace*:EditorLayoutTest.WindowMenuNavigates*:EditorLayoutTest.MapWindowCanBeRecovered*:EditorLayoutTest.FullscreenShortcut*:WadBrowser.*:BspTransfer.*:MapImport.*:BrushClipboard.*:SpecialPaste.*:EntityLibrary.*:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:Desktop.OpensArchivedV1ReportAndNewEntityHistory-BspTransfer.Vulkan*:BspWorkspace.Vulkan*` 通过 44 项。覆盖混合标签、同名文件、重复打开、关闭最后一张 MAP、复制两个实体并在未保存的 MAP 中粘贴与撤销。切回编辑器时刷新粘贴命令，避免在其他标签复制后 Ctrl+V 失效。
- **实测**　设 `QT_QPA_PLATFORM=windows`，执行 `gams_ui_tests --gtest_filter=EditorLayoutTest.ClosingLastMap*:BspWorkspace.Vulkan*:BspTransfer.Vulkan*:VulkanReadback.*:VulkanFiltering.*` 通过 11 项。合成房间确认仅有一个 Vulkan 视图，可加载外部纹理、点选实体、切换飞行和跨标签恢复。关闭最后一张 MAP 后再打开文件的用例在两种平台各运行一次，合计 106 个不同用例通过。该用例此前在离屏平台取消选图后丢失焦点，上一测试版也能复现，已在离屏测试中重新激活主窗口，保留原断言。
- **未验证**　真实地图、大图性能、x86 和游戏运行效果。两项默认禁用的计时基准未运行，未估算帧率。未打包。

## 2026-12-15 · BSP 纹理浏览与自由飞行

BSP 浏览器显示内嵌贴图，后台按名称和尺寸查找外部 WAD3。支持手动加载、搜索、预览和查看来源。自由浏览共用 Vulkan 渲染和点选，支持从出生点或选中实体附近出发、穿墙移动、右键转向、滚轮前进后退及 Esc 返回环绕。详见[使用手册](../manual/objects.md#浏览-bsp-纹理和自由飞行)。

- **构建**　上一版测试程序运行中，保留该窗口，改用独立的 `build_qa/bsp-flight-x64`。MSVC 2022、Qt 6、Windows x64 Release，执行 `ninja -C build_qa/bsp-flight-x64 -j 9 gams gams_ui_tests gams_tests`，未打包。
- **实测**　`gams_tests --gtest_filter=Wad.*:Qa.*:Bsp.*:MapDocument.*` 通过 52 项。设 `QT_QPA_PLATFORM=offscreen`，执行 `gams_ui_tests --gtest_filter=WadBrowser.*:BspTransfer.*:MapImport.*:BrushClipboard.*:SpecialPaste.*:EntityLibrary.*:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:Desktop.OpensArchivedV1ReportAndNewEntityHistory-BspTransfer.Vulkan*` 通过 34 项。覆盖四级 mip、透明色、截断调色板、外部 WAD 匹配顺序和手动替换、预览筛选及原有复制粘贴。
- **实测**　设 `QT_QPA_PLATFORM=windows`，执行 `gams_ui_tests --gtest_filter=BspTransfer.Vulkan*:VulkanReadback.*:VulkanFiltering.*` 通过 9 项。用合成固体核对内嵌纹理开关前后像素以及恢复后的完整图像。用合成房间和外部 grid.wad 核实出生点起飞位置和 Vulkan 视口中的贴图，另测移动、转向、失焦停止和 Esc 退出。两项默认禁用的计时基准未运行。
- **未验证**　真实地图、大图性能和 x86。未估算帧率。预览未还原 BSP 烘焙光照和游戏逻辑，加载的 WAD 不写入 MAP。

## 2026-12-15 · 只读打开 BSP 并把选中实体复制到 MAP

在 `da5581d` 基础上增加独立 BSP 浏览器，复用 BSP 校验、实体关系、Vulkan 绘制和 MAP 组合粘贴。源 BSP 与当前草稿分开，浏览不会替换文档。支持搜索、二维和三维点选、Ctrl 多选、网格放置和原位粘贴。[操作与限制](../manual/objects.md#从-bsp-复制实体到-map)

- **实测**　MSVC 2022、Qt 6、CMake 和 Ninja，Windows x64 Release，独立目录 `build_qa/bsp-transfer-x64`。执行 `ninja -C build_qa/bsp-transfer-x64 -j 9 gams gams_ui_tests gams_tests`。首次增量编译遗漏了窗口头文件依赖，旧对象混用导致窗口用例异常。重新构建受影响的目标后复测通过。
- **实测**　`gams_tests --gtest_filter=Bsp.*:Qa.*:MapDocument.*` 通过 42 项。设 `QT_QPA_PLATFORM=offscreen`，运行 `gams_ui_tests --gtest_filter=BspTransfer.*:MapImport.*:BrushClipboard.*:SpecialPaste.*:EntityLibrary.*:Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity:Desktop.OpensArchivedV1ReportAndNewEntityHistory-BspTransfer.Vulkan*` 通过 29 项。设 `QT_QPA_PLATFORM=windows`，运行 `gams_ui_tests --gtest_filter=BspTransfer.Vulkan*:VulkanReadback.*` 通过 4 项。两项默认禁用的计时基准未运行。
- **实测**　合成房间的出生点、灯光写到独立 MAP 后重开，保留原坐标、亮度和目标地图设置。合成门移除原 BSP 模型号后生成六面固体，可和点实体一起移动、撤销。验证中文搜索、重复键、无效坐标、截断文件、越界模型、缺面和重复面。Windows 上核实 Vulkan 预览有实际画面，并在顶视图、三维视图中点选合成门。
- **未验证**　真实地图、x86、游戏内行为和重新编译后的效果。未估算性能收益，未打包或改动真实地图。复杂或带旋转中心的模型需要原始 MAP。纹理、外部资源和未选中的引用对象不会随实体一并复制。

## 2026-12-15 · Windows 0.1.0-beta.19 发布验证

按用户确认的发布范围，构建 Windows x64 与 x86 便携版，发布序号 19。GitHub 提供两版，自动更新服务分发相同的 x64 ZIP。[下载、校验值和升级说明](../../services/updates/README.md#现有发布流程)

- 使用 MSVC 2022、Qt 6 和 Ninja，在 `build_qa/asset-path-x64` 与 `build_qa/assistant-m30-x86` 中执行 `ninja gams gams_mcp gams_update_tests gams_ui_tests`。Release 关闭视口对照和可选模型接口，3D 视口及 F5 使用 Vulkan。
- 在 `build_release/publish-beta19` 核对 ZIP 完整性、程序架构、版本、五语手册和编译工具。两版均通过隔离启动、合成 RMF 导入、MCP 初始化。x64 另用 `tests/integration/shared_dotnet_package.py` 验证共享运行库和导入结果。
- 运行 `gams_update_tests.exe`，两版各通过 13 项。运行 `gams_ui_tests.exe` 的发布回归子集，覆盖 F1 参数对照、资源浏览、实体仓库、沿笔画续建和 Vulkan 等。x64 通过 241 项，x86 通过 240 项。两版均未启用默认禁用的固定房间计时基准。
- 用两个旧版本自带的安装脚本分别在隔离目录升级，升级后 471 个文件与新包逐一相同，附加的合成地图未变。

**验证范围**　在 Windows x64 上测试两个便携包，x86 使用 WoW64。x64 通过 254 项，x86 通过 253 项，均无失败。x86 未检测到支持 Vulkan 光线查询的设备，跳过 1 项。两版均通过万块固体拖动和自动分段测试。已在隔离副本验证从 x64 beta.17 和 beta.18 原地升级。未测试原生 32 位 Windows、真实地图和游戏运行。

## 2026-12-15 · 万块山体的控制点拖动

**实测问题**　[原测试](../../build_qa/asset-path-x64/large-red.xml)的 36 段折线需要 9,216 个端面采样单元，拖动时每帧仍要构造 36,872 个面和 37,136 条边。另一组 36 段界面测试中，移动处理用时中位数为 10.87 ms，顶视图重绘间隔为 45.60 ms。

**调整**　[地形预览](../../apps/desktop/stroke_extension.cpp)按原始端面数量乘采样段数判断，超过 2,048 时简化临时显示。每个控制点都保留，起笔接缝及当前控制点附近使用密集采样。其他区间根据中心线的高度选择原有截面，山坡细节会暂时减少。每个截面仍检查折叠和范围。两控制点间的侧边线性插值，预览按整个区间检查交叉。松手后后台仍使用完整采样，按实际生成数量自动分段。36 段几何测试的无选点预览降至 4,952 个面。

**测量方法**　Windows x64、MSVC 2022 Release、Qt 6，主视口日志为 Vulkan · NVIDIA GeForce RTX 5070。[合成用例](../../build_qa/asset-path-x64/stroke-large.cpp)在同一 1920 × 1040 窗口、128 块源山体、视点与缩放下，对同一控制点往返拖动 3 轮。每版每组 51 次移动、48 个相邻顶视图 Paint 开始间隔、12 次控制点单击和 3 次松手。表中每格为中位数 / P95，单位为毫秒。[优化前](../../build_qa/asset-path-x64/large-before.xml) · [优化后](../../build_qa/asset-path-x64/large-tuned.xml)

| 新固体与拖动位置 | 原重绘间隔 | 新重绘间隔 | 原单击处理 | 新单击处理 |
| --- | --- | --- | --- | --- |
| 12,267 块，首个弯角 | 33.12 / 37.21 | 15.31 / 16.49 | 0.007 / 0.058 | 0.007 / 0.050 |
| 12,270 块，末个弯角 | 31.60 / 34.00 | 14.63 / 15.53 | 0.007 / 0.043 | 0.009 / 0.047 |
| 18,390 块，首个弯角 | 45.60 / 48.54 | 16.09 / 17.17 | 0.008 / 0.045 | 0.010 / 0.050 |

**验证**　三组生成片段的 SHA-256 分别与原结果相同，均通过撤销和重做。12,267 块样例的[拖动顶视图](../../build_qa/asset-path-x64/large-visual-after/drag-top.png)和[拖动三维视图](../../build_qa/asset-path-x64/large-visual-after/drag-camera.png)显示简化轮廓。松手校验后的[顶视图](../../build_qa/asset-path-x64/large-visual-after/final-top.png)和[三维视图](../../build_qa/asset-path-x64/large-visual-after/final-camera.png)两张 PNG 分别与原版逐字节一致。18,390 块样例的松手事件处理用时中位数为 3.19 ms，后台完整校验至预览就绪约 1.15 秒，含事件循环及测试轮询。

**范围**　在 `build_qa/asset-path-x64` 执行 `ninja -j 4 gams_ui_tests gams`。用 `gams_ui_tests.exe --gtest_filter=MapEditor.StrokeExtensionLargeDrag*:MapEditor.StrokeExtensionDragsOver*` 复测大规模拖动。[桌面回归记录](../../build_qa/asset-path-x64/large-regression.xml)覆盖撤销、取消、相交检测、自动分段和控制点编辑。未测万块已有选区、真实地图、显示器实际呈现帧率或游戏内表现。未打包。

## 2026-12-15 · 沿笔画续建自动分段

**复现**　[修复前两项测试失败](../../build_qa/asset-path-x64/stroke-split-red.xml)。8 个平齐端面沿直线续建 256 步可生成 2,048 块，再增一步就无法预览。山体的截面估算值即使小于 2,048，切分折面后也可能在完整生成时超限。

**处理**　[沿笔画续建](../../apps/desktop/stroke_extension.cpp)按同一条路径同时推进所有端面，以每排实际生成的固体数分段。每段最多 2,048 块，折面切成的两个三角柱始终留在一起。相邻段共用截面顶点和累计采样距离。自交检查覆盖整条路径，分块包围盒先排除远处的笔画。每段独立解析和网格化，最后跨段检查 SOLIDHINT 接缝。整份草稿仍受 [MAP 容量和语法节点限制](../../core/map_core/source.h)约束。

[后台任务](../../apps/desktop/map_editor.cpp)允许中途取消。预览显示段数和新固体总数，确认时只向原实体提交一次。任一段失败、预览取消或草稿过期时不会写入部分结果。

**实测**　在 `build_qa/asset-path-x64` 运行 `ninja -j 5 gams_ui_tests gams gams_tests`。MSVC 2022、Qt 6、Windows x64 Release 下 [51 项桌面回归](../../build_qa/asset-path-x64/stroke-split-final.xml)和 [9 项 MAP 文档测试](../../build_qa/asset-path-x64/stroke-split-core.xml)全部通过。用 `gams_ui_tests.exe --gtest_filter=MapEditor.StrokeExtensionAutoSplits*` 复测自动分段。2,048 块保持一段，2,056 块分为 2,048 和 8 块。合成直线山体生成 10,240 块，分为 5 段。验证了段与段的边界、跨段贴图、取消、撤销和重做。

**视口复测**　Vulkan · NVIDIA GeForce RTX 5070，使用同一座 128 块合成山体和 1920 × 1040 窗口。[原压力测试](../../build_qa/asset-path-x64/stroke-async-second.xml)中被拒绝的三条折线均已成功构建。[六组压力测试](../../build_qa/asset-path-x64/stroke-split-stress.xml)用 `stroke-split.exe --gtest_filter=Series/StrokeStress.*` 运行，每组 5 次拖动，100 个顶视图重绘间隔，5 次松手。下表均为毫秒，重绘及松手列给出中位数 / P95。就绪时间包含事件循环和测试轮询等待。

| 新固体 | 段数 | 顶视图重绘间隔 | 松手事件处理 | 松手至预览就绪中位数 |
| --- | --- | --- | --- | --- |
| 2,144 | 2 | 18.67 / 19.75 | 2.54 / 2.73 | 139.71 |
| 2,609 | 2 | 23.71 / 24.86 | 4.14 / 4.54 | 166.26 |
| 3,008 | 2 | 24.40 / 25.62 | 3.19 / 3.51 | 189.44 |

**未验证**　10,240 块样例只测了几何和草稿操作。未测该规模的交互帧率、真实地图、实际编译器容量和游戏内表现。只构建测试版，未打包。

## 2026-12-15 · 复杂路径的沿笔画续建

**问题与处理**　拖动时会重复采样未变的山体，松手时界面还要等待完整 MAP 生成、解析和边线去重。[截面缓存](../../apps/desktop/stroke_drag.h)只保留上一份截面，按草稿版本、选区、端面、位置和朝向复用。山体还要匹配累计路径长度，避免调整前段后错误复用下游高度。[高度采样](../../apps/desktop/stroke_extension.cpp)先排除采样线范围外的固体。密集预览批量画线，二维暂用细线，[三维投影](../../apps/desktop/editor_render.cpp)对完全位于近远裁剪面之间的多边形省去裁剪。

[编辑器](../../apps/desktop/map_editor.cpp)以端面数乘采样段数作为工作量估计，达到 96 时在草稿副本上异步执行完整验证和边线去重。等待期间可继续拖动，按 Enter 或右键可登记确认。新拖动、撤销和 Esc 会作废旧请求。回到界面线程后检查请求、文档、版本、选区和路径，只有有效结果允许提交。全路径折返、相交与单次 2,048 块上限保留。

**压力测试实测**　Windows x64、MSVC 2022 Release、Qt 6、Vulkan · NVIDIA GeForce RTX 5070。使用 1920 × 1040 窗口和同一座 128 块合成山体，固定视点，每条路径拖动第一个弯角 5 轮，每轮 21 次移动。记录 100 个顶视图相邻 Paint 事件开始间隔、5 个松手事件处理耗时。每格单位为毫秒，给出中位数 / P95。[优化前](../../build_qa/asset-path-x64/stroke-stress-final.xml) · [优化后](../../build_qa/asset-path-x64/stroke-async-second.xml)

| 新固体 | 拖动间隔原值 | 拖动间隔现值 | 松手处理原值 | 松手处理现值 | 松手到检测到检查结束的中位数 |
| --- | --- | --- | --- | --- | --- |
| 725 | 12.44 / 14.19 | 11.83 / 12.78 | 44.07 / 48.59 | 1.72 / 1.93 | 56.55 |
| 1,178 | 14.65 / 15.36 | 13.73 / 15.02 | 70.22 / 70.68 | 2.07 / 2.16 | 79.37 |
| 1,691 | 18.05 / 19.10 | 16.95 / 18.47 | 100.19 / 102.66 | 2.50 / 3.02 | 104.95 |

最后一列包含事件循环和测试轮询的等待。另三条超限路径均提示分段绘制，确认后新增固体数为零。最长路径的拖动间隔仍有 24.46 ms，中位数较原先 26.84 ms 缩短。拖动前段会改变后续采样距离，可复用的截面较少。

**回归实测**　在 `build_qa/asset-path-x64` 运行 `ninja -j 4 gams_ui_tests gams`，以 `gams_ui_tests.exe --gtest_filter=MapEditor.StrokeExtension*:StrokeExtensionPreview.*:MapEditor.AssistantStroke*` 复测主要功能。[相关回归共 48 项通过](../../build_qa/asset-path-x64/stroke-check3.xml)，包含缓存与全量预览逐面逐边对比、近远裁剪、阻塞后台线程时取消和重拖、撤销及右键确认。独立 [6 组压力测试](../../build_qa/asset-path-x64/stroke-async.cpp) 以 `stroke-async.exe --gtest_filter=Series/StrokeStress.*` 运行。[413 块样例基线](../../build_qa/asset-path-x64/stroke-qa-before.xml)与回归各测 12 次控制点单击，中位数均为 0.006 ms，P95 从 0.032 ms 到 0.024 ms。40 次重绘间隔中位数从 10.14 ms 到 9.67 ms，P95 从 10.43 ms 到 10.06 ms。[完整顶视图](../../build_qa/asset-path-x64/stroke-async-visual/extension-final-top.png)和[完整三维视图](../../build_qa/asset-path-x64/stroke-async-visual/extension-final-camera.png)的 PNG 哈希分别与原记录相同。

**未验证**　未测实际显示器呈现间隔、真实地图和游戏内表现。只构建测试版，未打包。

## 2026-12-15 · 沿笔画续建的拖动预览

**实测问题**　[旧版同场景记录](../../build_qa/asset-path-x64/drag-baseline.xml)中，连续拖动控制点时，每次鼠标移动都会生成 MAP 笔刷文本、重新解析、构造网格并去重所有边。移动处理占用了约 26 毫秒，顶视图连续两次重绘开始之间的间隔中位数超过 43 毫秒。

**处理**　[拖动预览](../../apps/desktop/stroke_drag.h)与[最终生成](../../apps/desktop/stroke_extension.cpp)共用端面、路径校验、截面和高度采样。拖动期间只连接截面，省略中间端盖并减少横向线条，保留沿路径的采样点。[视口](../../apps/desktop/map_editor.cpp)移动时清除上次可提交的数据，松手后按最后位置执行完整生成与校验。一笔拖动仍只占一个撤销步骤。

**对比方法**　MSVC 2022、Qt 6、Windows x64，主视口记录为 Vulkan · NVIDIA GeForce RTX 5070。用 [MapEditor.StrokeExtensionTurnsCameraWithDensePreviewBeforeCommit](../../tests/integration/map_editor.cpp) 在相同 1920 × 1040 窗口、视点和 128 块合成山体上，对同一弯角往复移动 41 次。每次发送鼠标移动后处理事件，记录移动事件的同步处理用时和顶视图相邻 Paint 事件开始的间隔。拖动撤销后再确认，前后都生成 413 块固体。

| 测量项 | 样本数（每版） | 优化前中位数 | 优化后中位数 | 优化前 P95 | 优化后 P95 |
| --- | --- | --- | --- | --- | --- |
| 移动事件处理 | 41 | 25.599 ms | 0.610 ms | 26.461 ms | 0.745 ms |
| 顶视图重绘间隔 | 40 | 43.381 ms | 9.956 ms | 44.458 ms | 10.518 ms |

**回归**　`cmake --build build_qa/asset-path-x64 --target gams gams_ui_tests`。[45 项通过](../../build_qa/asset-path-x64/drag-final.xml)，覆盖山体和方块的预览与最终包围盒、折返、最后落点、无效释放、Esc、撤销、岩壁模拟编译和语言资源。用 `gams_ui_tests.exe --gtest_filter=MapEditor.StrokeExtension*:StrokeExtensionPreview.*` 可复测主要场景。对照[拖动时的顶视图](../../build_qa/asset-path-x64/extension-drag-top.png)、[松手后的顶视图](../../build_qa/asset-path-x64/extension-final-top.png)、[拖动时的三维视图](../../build_qa/asset-path-x64/extension-drag-camera.png)和[松手后的三维视图](../../build_qa/asset-path-x64/extension-final-camera.png)，弯道走向和山峰轮廓相符。

**未验证**　拖动时的表面用于观察形状，最终分片、材质与碰撞仍以完整生成后的结果为准。未测真实地图、显示器实际呈现间隔和端到端延迟。未启动游戏或打包。

## 2026-12-15 · 沿笔画续建的起笔、弯角编辑与撤销

**合成复现**　[旧版测试](../../build_qa/asset-path-x64/stroke-before.xml)中，起笔沿端面偏了 7 像素再向外画，首段没有向外分量，无法续建。拖出折返后按 Ctrl+Z 会清空整条预览。双击路径的第一次单击会开始新笔画。三项新增用例均复现。

**改动**　[顶视图与预览记录](../../apps/desktop/map_editor.cpp)在首次松手且原路径失败时，尝试略过起点 8 像素内连续的中间点，保留首尾，并交给原有端面和几何检查。拖点时不做这项修正。双击虚线加点，Delete 删点，红线表示无法生成。预览期间 Ctrl+Z / Ctrl+Y 只切换笔画状态，拖动整次记一步。生成后仍整段撤销。单击选点只更新高亮，同一位置的释放事件跳过重复生成。[操作手册](../manual/objects.md#沿笔画续建) · [合成弯角截图](../../build_qa/asset-path-x64/extension-bend.png)

**实测**　MSVC 2022、Qt 6、Windows x64，`cmake --build build_qa/asset-path-x64 --target gams gams_ui_tests`。[43 项回归通过](../../build_qa/asset-path-x64/stroke-regression.xml)，覆盖五项新用例、山体、岩壁、普通固体、撤销、预览修复、模拟编译、手册和翻译。主视口记录为 Vulkan · NVIDIA GeForce RTX 5070。核心操作可用 `gams_ui_tests.exe --gtest_filter=StrokeExtensionPreview.*:MapEditor.StrokeExtension*:MapEditor.AssistantStroke*` 复测。

**选点耗时**　[测试](../../tests/integration/map_editor.cpp)中的 `MapEditor.StrokeExtensionTurnsCameraWithDensePreviewBeforeCommit` 使用相同的 128 块合成山体、同一路径和视点，前后均生成 413 块。各交替点击首尾控制点 12 次，计时范围为同步派发鼠标按下、释放到处理返回。中位数从 24.959 ms 降至 0.006 ms，P95 从 25.814 ms 降至 0.024 ms（12 次的最近秩为最大值）。[优化后数据](../../build_qa/asset-path-x64/stroke-after.xml)。这项计时不含异步重绘，未测端到端显示延迟、持续拖动帧率或真实地图。Qt 部署工具提示缺少内置翻译目录索引，GAMS 自有语言资源测试通过。未启动游戏或打包。

**教程与项目证据**　本机目录检索后，按 `reading.json` 中的 URL 和 SHA-256（`c071c04035d84f8cc07e8d521f8a3e33293a66b56d0d6ab767fea47d0835e59a`）核对 [TWHL《Advanced Terrain Creation》](https://twhl.info/wiki/page/Tutorial:_Advanced_Terrain_Creation) 的 Triangular Prisms 段落。文章讲解分块地形和贴图接缝。本轮保留原几何与贴图算法，起笔容差和预览历史依据本项目的合成操作验证。

## 2026-12-15 · F1 编译器手册与 F9 参数核对

[中文手册](../manual/compiler.md)按编译入口、阶段组合、选项、出错后的处理和历史操作整理。更新[工具配置说明](../compiler/configuration.md)，区分 Valve SDK 的四个程序与统一命令行 HLTools。中、英、俄、日、韩手册均增加参数对照表，使用[参数选择器](../../apps/desktop/compiler_parameters.cpp)及本地翻译中的用途说明。每份表有 144 个不同的参数名、150 行说明。按工具组和阶段分别统计，SDHLT 有 171 项，HLTools 有 110 项，其中包括只供查看的项目。

**实测**　MSVC 2022、Qt 6、Windows x64，使用 `cmake --build build_qa/asset-path-x64 --target gams gams_ui_tests gams_tests` 构建测试版。[新增测试](../../tests/integration/editor_layout.cpp)在旧手册中未找到对照表。首轮界面回归发现「运行地图」的第一个搜索结果落在表格，已将首次操作说明放在表格前，保留原断言。另测搜索 `-aorays` 能选中并显示 RAD 参数行。

- [界面回归 30 项通过](../../build_qa/asset-path-x64/compiler-manual-final.xml)。覆盖五语参数与各阶段下拉列表逐项比对、手册搜索、切换语言、F9 设置、模拟编译、历史和单独重算光照。
- [合成回归 34 项通过](../../build_qa/asset-path-x64/compiler-manual-core.xml)。覆盖 MAP 预检、前置文件、参数复用、输出检查、阶段副本与快照重跑。两份 XML 列出了本轮执行的测试名称。

**未验证**　未逐项运行第三方编译器参数，未测试真实地图和游戏。未下载或替换编译器，未打包。

## 2026-12-15 · 地图标签、计数与重复打开

[主窗口](../../apps/desktop/map_workspace.cpp)在菜单下方显示地图数量和标签。计数包含未命名草稿，同一地图的多个视角只算一张。当前标签加粗并带下划线，未保存时加星号，同名文件补充能区分它们的目录。点数量按钮可按完整路径切换。关闭标签沿用原有的保存确认。详见[窗口操作](../manual/views.md)。

从[打开地图](../../apps/desktop/editor_window.cpp)或[打开工程](../../apps/desktop/window.cpp)再次选中同一文件时，切回原窗口并保留草稿和撤销记录。单独打开的 MAP 可以接入对应工程。如果另一个工程也指向这张图，保留当前工程设置并提示。去重范围为同一主窗口。

**实测**　[新增测试在改动前未找到标签栏](../../build_qa/asset-path-x64/map-tabs-before.xml)。使用 MSVC 2022、Qt 6 和 Windows 原生窗口构建 x64 测试版。[35 项合成回归通过](../../build_qa/asset-path-x64/map-tabs-final.xml)，覆盖同名不同目录、重复打开地图和工程、取消关闭、撤销、保存副本、最小化恢复、关闭最后一张图及模拟 F9。可用 `gams_ui_tests.exe --gtest_filter=EditorLayoutTest.MapTabs*:EditorLayoutTest.MultiSelectOpens*:EditorLayoutTest.NewMapKeeps*` 复测主要操作。[测试截图](../../build_qa/asset-path-x64/map-tabs.png)显示主视口使用 Vulkan 和 NVIDIA GeForce RTX 5070。

原控制台隔离测试在地图导入测试之后执行时，首次绘制的设备信息可能写在测试标记之后。[旧构建](../../build_qa/texture-import-x64/tabs-recheck-old.log)连续三轮复现。让[测试](../../tests/integration/editor_layout.cpp)先等窗口显示再写入标记，保留原断言。`--gtest_filter=MapImport.*:EditorLayoutTest.ToolWindowsBelong* --gtest_repeat=3` [三轮均通过](../../build_qa/asset-path-x64/tabs-recheck-fixed.log)。

**未验证**　未使用真实地图、真实编译器或游戏，未测试跨进程行为。仅构建测试版，未打包。

## 2026-12-15 · 资源管理器按路径定位与大目录浏览

保留原工作区及图片导入改动。[资源管理器](../../apps/desktop/asset_manager.cpp)可粘贴路径选中已索引的文件，也能复制候选路径、双击路径列或用「定位文件」在 Windows 中选中对应文件。WAD 目录项定位到外层包。[资源浏览器](../../apps/desktop/resource_browser.cpp)打开文件后同步目录树和完整路径。[操作手册](../manual/materials.md#定位资源文件)

**实测**　在 [AssetIndex 合成测试](../../tests/unit/assets_spr.cpp)中放入一个 2 GiB 加 1 字节的 WAV 占位文件和一个实际引用的 SPR。[原扫描器](../../build_qa/asset-path-x64/before.xml)返回 `Asset scan exceeds 2 GiB`，资源列表为空。[修改后](../../core/assets/index.cpp)保留两个文件，SPR 具有完整 SHA256，WAV 仅保留路径和大小。引用本身超限时只展示文件列表，历史快照继续严格校验。另用两个同名 SPR 验证了含中文、空格和逗号的路径，读取 Windows 文件资源管理器的[实际选中项](../../build_qa/asset-path-x64/reveal-result.txt)确认是第二个目录中的文件。

MSVC 2022、Qt 6、x64 测试版通过 [20 项单元测试](../../build_qa/asset-path-x64/index.xml)和 [18 项原生窗口集成测试](../../build_qa/asset-path-x64/assets.xml)。其中 10 项在 [offscreen 环境](../../build_qa/asset-path-x64/offscreen.xml)复测，包含剪贴板内容检查。界面截图见[路径筛选](../../build_qa/asset-path-x64/selection.png)和[大目录](../../build_qa/asset-path-x64/large.png)。

```powershell
cmake --build build_qa/asset-path-x64 --target gams_tests gams_ui_tests gams
build_qa/asset-path-x64/gams_tests.exe --gtest_filter=AssetIndex.*:Sprite.*:Wad.*
build_qa/asset-path-x64/gams_ui_tests.exe --gtest_filter=AssetBrowser.*:ResourceBrowser.*:InspectorDesktop.*:WadBrowser.*:EditorMaterials.*Image*:MapEditor.ImportsPngJpegAndBmpIntoAnUntitledDraft
```

**未验证**　未扫描用户的真实游戏目录，未测量大型实际资源库的耗时，未启动游戏或打包。

## 2026-12-15 · 从图片添加水纹理和透明纹理

沿用 `03bf5ef` 上已有的工作区改动。[添加图片窗口](../../apps/desktop/editor_window.cpp)提供自动、普通、水和透明四种选择，显示原图、输出尺寸、减色提示和实际编码预览。水下雾色默认 `#306070`，浓度 32，可自行调整。透明纹理可在缩放前去掉纯蓝底。缩放后全部透明或没有镂空的图片不能按透明纹理添加。[操作说明](../manual/materials.md#添加自定义图片)

**教程依据**　按 catalog 和 reading 索引核对 THE303 的[透明纹理](https://www.the303.org/tutorials/gold_texture_p2.htm)与[水纹理](https://www.the303.org/tutorials/gold_texture_p6.htm)本机正文，SHA-256 前缀分别为 `51ce33168dbf` 和 `e438f1248c0e`。前者说明二值镂空和调色板末项，后者说明水纹理的前缀和索引 3、4 的用途。128 × 128 无缝平铺是建议尺寸。原图像素上限和 16–512 的边长范围沿用本项目导入规则。

**实测**　在独立目录 `build_qa/texture-import-x64` 使用 MSVC 2022、Qt 6 和 CMake 构建 x64 测试版。以下两组 GoogleTest 分别通过 [10 项](../../build_qa/texture-import-x64/wad.xml)和 [23 项](../../build_qa/texture-import-x64/native.xml)。界面组在 Windows 和 [offscreen](../../build_qa/texture-import-x64/materials.xml) 各跑一次。检查合成图片的四级 mip 避开水雾索引、雾色与浓度回读、Alpha 127 和 128、减色预览、纯蓝底切换、重名及超限输入。原生窗口截图见[水纹理](../../build_qa/texture-import-x64/water.png)和[透明纹理](../../build_qa/texture-import-x64/masked.png)。

```powershell
cmake --build build_qa/texture-import-x64 --target gams_tests gams_ui_tests gams
build_qa/texture-import-x64/gams_tests.exe --gtest_filter=Wad.*
build_qa/texture-import-x64/gams_ui_tests.exe --gtest_filter=EditorMaterials.*:WadBrowser.*:MapEditor.ImportsPngJpegAndBmpIntoAnUntitledDraft
```

**未验证**　未使用真实地图或启动游戏，未验证游戏中水波、雾效和性能。未打包。

## 2026-12-15 · 实体仓库与 KZ 计时器

从 `03bf5ef` 和已有的 80 个修改文件、127 项未跟踪记录开始，未暂存改动。本轮涉及的原有文件副本放在 `build_qa/assistant-m32-x64/warehouse-before`。新增[仓库](../../apps/desktop/entity_library.cpp)、[对话框](../../apps/desktop/entity_library_dialog.cpp)、[数字生成器](../../apps/desktop/entity_kit_assets.cpp)及[合成测试](../../tests/integration/entity_library.cpp)。[用法](../manual/objects.md#实体仓库)。

**教程依据**　按 `resources/tutorials/catalog.json` 检索主题，用 `reading.json` 的 URL、SHA256 和本机缓存核对原文。参考 [Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) 的点实体与固体实体放置方式、[Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 的触发名称与等待、[Multi_manager](https://twhl.info/wiki/page/Tutorial:_Multi_manager) 的相对延迟和输出数量、[Multisource](https://twhl.info/wiki/page/Tutorial:_Multisource) 的开关条件，以及 THE303 的 [WAD](https://www.the303.org/tutorials/gold_texture_p1.htm) 和 [SPR](https://www.the303.org/tutorials/gold_sprite.htm) 教程。另对照 Valve SDK 的[计数与设值](https://github.com/ValveSoftware/halflife/blob/master/dlls/maprules.cpp)、[继电器与目标切换](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp)、[切换墙](https://github.com/ValveSoftware/halflife/blob/master/dlls/bmodels.cpp)和[精灵显隐](https://github.com/ValveSoftware/halflife/blob/master/dlls/effects.cpp)核对模拟中的事件含义。

**地图实测**　只读筛选用户指定的 `F:\maps` 根目录 BSP 实体段，用 bspguy 的 `get_entities` 分页核对。以下为文件 SHA256 前 12 位。未载入实图进行编辑或运行。

| 样本 | 读到的实体与属性 |
| --- | --- |
| 5oXen_minipit.bsp · f995fa41fc89 | 42 个 func_wall_toggle，五位分别为 6、10、6、10、10 个显示实体 |
| 5oXen_hb_tsl.bsp · c728d8dbd142 | 42 个 env_sprite。与上一张图一样有 57 个 game_counter、5 个 game_counter_set、102 个 trigger_relay 和 4 个 trigger_changetarget |
| 5oXen_down.bsp · ef0871ee3e8e | 使用 func_train 和 path_corner。另有五组 trigger_multiple 与 func_door，门的 dmg 为 -10000、lip 为 -32、wait 为 0.1 |

**实现取舍**　按最新需求同时提供整套和组件。重新生成五位计时、进位与清零接线，另加清零按钮，不复制实图贴图、SPR、实体原文和地图固体。开始先切断旧循环，0.12 秒后发出第一拍，之后按 0.1 秒触发；进位后延迟 0.04 秒重置这一位的计数器。停止切断待触发的启动与循环。每套共 245 个实体。数字采用自绘七段字形，资源由用户选择目录导出。自定义模式使用外部文件名，预览仍为默认示意图。

**验证**　在 MSVC 2022 x64 下执行 `cmake --build build_qa/assistant-m32-x64 --target gams gams_ui_tests -j 10`。GoogleTest 覆盖 `EntityLibrary.*`、`ShapeLibrary.*`、`BrushClipboard.*`、`SpecialPaste.*`、`EntityLink.*`、`MapAssistant.*`、`VulkanReadback.*`、`EditorLayoutTest.Language*`、`LocalizedLayout.DesktopDialogsAndToolPages` 和混合编号组选区。首轮语言检查发现新增的「保存当前选区…」键重复，去重后复测。Windows 平台通过 63 项，另用 `QT_QPA_PLATFORM=offscreen` 通过 2 项隔离剪贴板测试，默认禁用的 Vulkan 性能计时未启用。`ctest -R "^desktop_start$" --output-on-failure` 通过。数字 WAD 与 SPR 解码像素相同。测试覆盖两种 MAP 格式平移后的纹理对齐、切换显示、进位到一分钟、停止、重新开始、清零、存取混合组合和单次撤销。截图和默认资源在 `build_qa/assistant-m32-x64/offline-qa`。

**未验证**　未对实图编译、启动游戏或 HLDS。合成事件队列没有模拟服务器帧延迟、多人同时按键和回合重启，实际计时精度、游戏内显示与加血受具体游戏影响。Qt 部署工具仍提示系统翻译目录缺少 `catalogs.json`，应用内语言表测试通过。只构建测试版，未打包。

## 2026-12-15 · 顶部工具栏的地图助手入口

在 `03bf5ef` 和已有工作区上增量修改，保留 80 个跟踪文件的改动和 127 项未跟踪记录。[主窗口](../../apps/desktop/editor_window.cpp)在「地图编辑器」图标右侧增加蓝色问号气泡，与「帮助 → 地图助手」共用当前窗口的 `openQuestions` 动作和语言表。[使用方法](../../apps/desktop/README.md#地图助手)。

**实测**　[工具栏测试](../../tests/integration/editor_layout.cpp)先复现缺少图标，加入后验证图标在工具栏末尾且图像独立。1920 × 1040 测试窗口中关闭侧栏再点击可恢复，重复点击仍只有一个面板。截图位于 `build_qa/assistant-m32-x64/offline-qa/assistant-toolbar.png`。窄窗口沿用 Qt 的工具栏折叠行为。

**验证**　在 MSVC 2022 x64 环境运行 `cmake --build build_qa/assistant-m32-x64 --target gams gams_ui_tests -j 10`。在该目录执行 `gams_ui_tests.exe --gtest_filter=EditorLayoutTest.MapAssistantIconReopensTheCurrentDockAtEndOfToolbar:EditorLayoutTest.MapToolPictogramsRemainDistinctAtToolbarSize:EditorLayoutTest.ClassicCommandBarChangesPixelsVisibilityAndExports:MapAssistant.*:Desktop.ToolsMenuOpensIndependentReusableWindows:LocalizedLayout.DesktopDialogsAndToolPages:VulkanReadback.*`，23 项通过，另有 1 项视口计时测试默认禁用。`ctest -R "^desktop_start$" --output-on-failure` 通过。Qt 部署工具仍提示缺少系统翻译索引，内置中文提示已核对。只使用合成数据和 Vulkan 主视口，未打包。

## 2026-12-15 · 固体结构和编译问题分步修复

基线为 `03bf5ef` 及工作区已有的 80 个改动文件和 126 项未跟踪记录。相关文件副本在 `build_qa/assistant-m32-x64/structure-before`。新增 [assistant_structure.cpp](../../apps/desktop/assistant_structure.cpp)。[操作示例](../../apps/desktop/README.md#修复固体和编译错误)。

**教程依据**　检索 [catalog.json](../../resources/tutorials/catalog.json) 的 convex、errors、compile、leak，用 [reading.json](../../resources/tutorials/reading.json) 对应 URL 校验本机正文 SHA-256 后阅读。[Why brushes can't be concave](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave) 和 [Common Half-Life mapping problems](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) 用于核对凸体、共面和无效平面。[Compiling Introduced](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced) 说明编译阶段，[How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) 区分点文件起点与外壳缺口。正文哈希前缀依次为 `71272c907001`、`fdf335155987`、`fe489086c360`、`523027b12e67`。[离线复现](../../services/tutorials/README.md#本机原文与离线复现)。

**项目证据**　原来的固体和编译清单只刷新报告。三项新增测试因找不到定位按钮失败，见 `offline-structure-red.txt`。现在用报告条目对应的源编号、坐标或日志行定位。可绘制的固体在二维视图描边，无法绘制时可对照源文本行。输入后先对单块临时文本做预检，小固体按三轴缩放估算体积。保存后再用 `checkBrushInput` 读取原实体中的实际固体。用相邻固体记录的有序摘要防止删除后误认同号固体。切分、合并或同一实体中的其他固体改变时，可能需要重新选择。助手不会替用户编辑或启动编译。

**编译核对**　[BuildEvidence](../../apps/desktop/build_evidence.cpp) 按报告顺序保留前三条诊断的位置，另外保留全部警告的类别。另一次完整编译要匹配当前文档、版本和输入哈希。用模拟工具实际走 F9 时，重复面修复后仍有独立的出生点警告，最初要求零警告使该步骤无法完成，见 `offline-structure-full.txt`。调整为成功且原类别未再出现，保留其他警告。相同类别即使藏在第四条仍不能通过，同类但位于别处的警告也会保守地阻止通过。未知诊断按规则 ID 判断。没有坐标或编号时只提示日志，未推断需要删除的对象。

**合成实测**　在 MSVC 2022 x64 环境运行 `cmake --build build_qa/assistant-m32-x64 --target gams gams_ui_tests gams_tests -j 10`。C++20、Qt 6、Release、Vulkan 主视口，模型和对照后端开关均关闭。在构建目录用项目配套模拟编译器执行下表测试，测试进程不设置 `GAMS_TEST_UNIFIED_HLTOOLS_DIR` 和 `GAMS_EDITOR_QA_ROOT`。结果见 `offline-structure-{unit,regression}.xml`、`offline-structure-start.txt` 和 `offline-qa/fix-{brush,brush-save,size,build,leak}.png`。Qt 部署工具仍报告缺少系统翻译索引，内置多语种界面测试通过。未运行真实地图、外部 GoldSrc 编译器、游戏、HLDS 或性能测试，未打包。

| 命令 | 实测 |
| --- | --- |
| `gams_tests.exe --gtest_filter=MapDiagnostics.*:Inspector*.*:TutorialReading.*:Guidance*.*:SelectedBrush.*:PlayerClearance.*:TerrainSeam.*:CompilerBuild.LeakFindingPointsToHoleInsteadOfEntityOrigin:*.ClassifiesOnlyRecognizedRulesOrCompilerHeadings` | 57 项通过 |
| `gams_ui_tests.exe --gtest_filter=StructureRepair.*:MapEditor.F9AssistantGuidesDuplicateFacesThroughMockRebuild:ProblemLocation.*:EditorLayoutTest.PastedCoordinateSuggestsBrushesWithoutSelectingOrChangingCompileInput:EditorLayoutTest.DoubleClickBuildErrorLocatesUnrenderableSourceAndUndoRestoresExactBytes:EditorLayoutTest.GoToSourceBrushByNumberAndClearSelection:CompileOptions.*:MapEditor.F9DuplicatePlaneDoubleClick*:MapEditor.F9OppositePlaneDoubleClick*:MapEditor.F9InvalidTextureAxisDoubleClick*:MapAssistant.*:AssistantEvidence.*:AssistantQuestions.*:AssistantFollowUp.*:LessonFocus.*:TutorPanelChecks.*:VulkanReadback.*:LocalizedLayout.DesktopDialogsAndToolPages:PointPicking.*` | 135 项通过，另有一项视口计时测试默认禁用 |
| `ctest -R "^desktop_start$" --output-on-failure` | 启动通过 |

其中 [StructureRepair](../../tests/integration/assistant_questions.cpp) 验证重复面、取消、重新编号、尺寸、撤销重做、F9 设置和过期、局部、派生、超时等不完整结果。[F9AssistantGuidesDuplicateFacesThroughMockRebuild](../../tests/integration/map_editor.cpp) 从合成副本实际走通 F9 预检失败、定位冲突面、移除高亮的重复行、保存和再次 F9，最后复查仍显示独立的 `map.player_spawn` 警告。

## 2026-12-15 · 地图助手高亮与逐步核对

基于 `03bf5ef` 的现有工作区。开发前有 80 个已修改的跟踪文件和 126 项未跟踪记录，相关文件副本在 `build_qa/assistant-m32-x64/focus-before`。先用合成草稿复现未选中目标时仍可点「下一步」，见 `offline-focus-red.txt`。使用方法见[跟着助手修复问题](../../apps/desktop/README.md#跟着助手修复问题)。

**操作与证据**　[编辑器](../../apps/desktop/map_editor.cpp)将原有定位、属性窗口、点实体工具和本图的顶视图接入[修复步骤](../../apps/desktop/assistant_repair.cpp)。复用 LessonFocus 指示按钮。按报告的实体 ID 和原始键名定位[属性表](../../apps/desktop/object_properties.cpp)中的值，智能标签和语言不影响定位。输入框、添加、属性值与确定按钮使用不截获鼠标的边框。输入停顿后预检，名称匹配复用本次窗口的接收方索引。位置和字段检查使用临时草稿。只有原草稿版本变化后复核通过，才显示「复查」。操作中止、选错、改错、撤销、关闭助手或切换文档时更新或清除提示。脱离编辑器的说明面板仍可翻页。

**合成实测**　[集成测试](../../tests/integration/assistant_questions.cpp)在 Qt 属性窗口实际输入并点击。取消后草稿未变，保存负延迟时保留修改步骤，改成 `0.5` 后进入复查，撤销与重做同步回退和恢复。另测改错属性、重名、大小写不同、动态名、补加缺失的 `origin`、放灯与放出生点、隐藏与恢复蓝框。出生点站立空间只作估算。静态名称匹配不代表游戏效果，固体、绑定和编译记录等需人工核对的项目保持「待验证」。未测试真实地图、真实编译、游戏、x86 或性能变化。未打包。

**复现与验收**　在 MSVC 2022 x64 开发环境运行 `cmake --build build_qa/assistant-m32-x64 --target gams gams_ui_tests gams_tests -j 10`。沿用 C++20、Qt 6、Release 和 Vulkan 主视口，本地模型、Gemini 与视口对照开关均关闭。以下命令在该构建目录运行。日志与截图见 `offline-focus-*.txt`、`offline-focus-*.xml`、`offline-qa/fix-{open,field,confirm,verified}.png`。部署工具仍提示缺少 `.deps/translations/catalogs.json`，内置界面语言测试通过，系统对话框翻译未验证。

| 命令 | 实测结果 |
| --- | --- |
| `gams_tests.exe --gtest_filter=MapDiagnostics.*:Inspector*.*:TutorialReading.*:Guidance*.*:SelectedBrush.*:PlayerClearance.*:TerrainSeam.*` | 56 项通过 |
| `gams_ui_tests.exe --gtest_filter=MapAssistant.*:Assistant*.*:BeginnerGuide.*:FirstMap*.*:Interior*.*:LessonFocus.*:Door*.*:EntityGuide.*:TutorPanel*.*:WorkshopLessons.*:VulkanReadback.*:LocalizedLayout.DesktopDialogsAndToolPages:PointPicking.*:*.ObjectPropert*:*.FgdProperties*:*.BrowseButtonsFillIndividualResourceProperties:*.SoundBrowserStagesOnlyTheChosenSoundProperty:*.OpeningPlayerProperties*:*.ExternalClosePromptsAboveProperties*:InspectorDesktop.*` | 262 项通过，3 项可选性能测试跳过，另有 1 项计时测试默认禁用 |
| `gams_ui_tests.exe --gtest_filter=MapAssistant.*:AssistantEvidence.M23*:AssistantEvidence.M26*:AssistantEvidence.M24*:AssistantQuestions.M26*:AssistantQuestions.LocalizedExamplesResolveInAllFiveLanguages:*.ObjectPropert*:*.FgdProperties*:*.ExternalClosePromptsAboveProperties*:TutorPanelChecks.*:VulkanReadback.*:LocalizedLayout.DesktopDialogsAndToolPages` | 完善错误提示及接收方索引后复测 47 项全部通过，不重复计数 |
| `ctest -R "^desktop_start$" --output-on-failure` | 启动测试通过 |

## 2026-12-15 · 地图助手分步修复指导

基于 `03bf5ef` 和现有工作区，保留 80 个跟踪文件的改动及 125 项未跟踪记录。新增 [assistant_repair.cpp](../../apps/desktop/assistant_repair.cpp)。开发前的相关文件副本在 `build_qa/assistant-m32-x64/steps-before`。

**教程经验**　按 [制图目录](../../resources/tutorials/catalog.json) 检索，用 URL 查询 [正文索引](../../resources/tutorials/reading.json)，校验本机原文 SHA-256 后阅读相关段落。[Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) 说明选中对象后用 Alt+Enter 查看属性。[Doors](https://twhl.info/wiki/page/Tutorial:_Doors)、[Multi_manager](https://twhl.info/wiki/page/Tutorial:_Multi_manager) 和 [Multisource](https://twhl.info/wiki/page/Tutorial:_Multisource) 分别用于解释目标名、定时输出和联锁输入。[Why brushes can't be concave](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave) 与 [How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) 用于核对凸固体和点文件提示。[离线复现方法](../../services/tutorials/README.md#本机原文与离线复现)。

**项目证据**　[原有报告](../../apps/desktop/assistant_diagnosis.cpp)只有定位与复查。新增测试在没有「教我修复」链接时失败。现按生成报告的规则和实体 ID 绑定步骤，保留原有排序，避免从地图字符串推断指令。选区变化时保留步骤，草稿变化时撤下旧证据。按原实体核对延迟、计数、静态目标和解锁名，重名、动态目标、跳过的几何与编译记录不能据此判定修复成功。落点净空只作估算。[面板使用范围](../../apps/desktop/README.md#跟着助手修复问题)。

**合成验证**　[GoogleTest](../../tests/integration/assistant_questions.cpp) 模拟点击、改选、编辑、撤销、删除、换图和漫游。延迟从负数改为 0.5 后通过，另一条缺失目标仍在报告中。增加三条优先级更高的计数错误后，原先缺失的目标仍显示「仍需修改」。补上唯一同名接收方后仅确认静态名称匹配。另测五语界面、固体选区与模拟编译记录。主程序及测试用 MSVC 2022 x64 Release、Qt 6、C++20，Vulkan 主视口，模型与对照构建开关均关闭。

在 MSVC 开发环境执行 `cmake --build build_qa/assistant-m32-x64 --target gams gams_ui_tests gams_tests -j 10`。在该目录运行下表命令，结果见 `offline-steps-*.xml` 和 `offline-qa/repair-panel.png`。Qt 部署工具仍提示本机缺少 `.deps/translations/catalogs.json`。助手使用内置语言表，五语步骤切换实测通过。未覆盖系统对话框翻译、真实地图、真实编译、游戏效果、x86 或性能变化。未打包。

| 命令 | 实测 |
| --- | --- |
| `gams_tests.exe --gtest_filter=MapDiagnostics.*:Inspector*.*:TutorialReading.*:Guidance*.*:SelectedBrush.*:PlayerClearance.*:TerrainSeam.*` | 56 项通过 |
| `gams_ui_tests.exe --gtest_filter=MapAssistant.*:Assistant*.*:BeginnerGuide.*:FirstMap*.*:Interior*.*:LessonFocus.*:Door*.*:EntityGuide.*:TutorPanel*.*:WorkshopLessons.*:VulkanReadback.*:LocalizedLayout.DesktopDialogsAndToolPages:PointPicking.*` | 246 项通过，3 项可选性能测试跳过，另有 1 项计时测试默认禁用 |
| `gams_ui_tests.exe --gtest_filter=MapAssistant.*:AssistantEvidence.M23*:AssistantEvidence.M26*:AssistantEvidence.M24*:AssistantQuestions.M26*:AssistantQuestions.LocalizedExamplesResolveInAllFiveLanguages` | 补充未知编译消息的第二步、收窄凹形提示后复测 29 项通过，未重复计数 |
| `ctest -R ^desktop_start$ --output-on-failure` | 通过 |

## 2026-12-15 · 离线地图助手的定位和复查

在 `03bf5ef` 及原工作区改动上继续，保留 80 个已修改的跟踪文件和 125 项未跟踪记录，暂存区为空。仅构建 x64 测试版，两个模型开关与视口对照构建均关闭。

- **复现**　[本机按钮](../../apps/desktop/map_assistant.cpp)清除了上一次检查范围，显示新结果时没有记住新范围。单选中继、排查、修改延迟、改选另一个实体再复查，原来未连接的 `old_gate` 消失。另一项合成整图测试中优先显示的是实体 #2 的延迟错误，但没有定位入口。两项新测试在修复前均失败。
- **处理**　复用 `remember` 和已有复查命令，按钮标明实体编号、整张地图或上次编译。选区切换不替换复查对象，复查按当前版本重算。[诊断](../../apps/desktop/assistant_diagnosis.cpp)把实体 ID 随问题一同排序，只为展开的实体问题提供定位。点击时先同步文档与版本，再核对本次报告和问题编号。实体字段按纯文本展示。只有点链接才调用 `MapEditor::locateEntity`，会显示并选中目标，能取得位置时居中视图。站立空间仍是估算。

- **实测**　MSVC 2022、Qt 6、Ninja、C++20。执行 `cmake --build build_qa/assistant-m32-x64 --target gams gams_ui_tests gams_tests -j 10`，再在该目录执行下列合成回归。测试记录和截图见该目录下的 `offline-*.xml` 和 `offline-qa/offline-report.png`。未使用真实地图、游戏或模型服务，未测 x86、性能变化和全项目回归，未打包。

| 验证命令 | 结果 |
| --- | --- |
| `gams_tests.exe --gtest_filter=MapDiagnostics.*:Inspector*.*:TutorialReading.*:Guidance*.*:SelectedBrush.*:PlayerClearance.*:TerrainSeam.*` | 56 项通过 |
| `gams_ui_tests.exe --gtest_filter=MapAssistant.*:Assistant*.*:BeginnerGuide.*:FirstMap*.*:Interior*.*:LessonFocus.*:Door*.*:EntityGuide.*:TutorPanel*.*:WorkshopLessons.*:VulkanReadback.*:LocalizedLayout.DesktopDialogsAndToolPages:PointPicking.*` | 241 项通过，3 项可选性能测试跳过，另有 1 项默认禁用的计时测试未运行 |
| `gams_ui_tests.exe --gtest_filter=MapAssistant.*:AssistantEvidence.M26*` | 加强鼠标点击、编译消息和落点断言后，12 项复测通过，不重复计数。覆盖五语界面、切换实体和文档、撤销、过期链接与 F5 漫游状态 |
| `ctest -R ^desktop_start$ --output-on-failure` | 测试版启动通过 |

## 2026-12-15 · F2 的 Google Gemini 接口

按用户要求，把先前的一次性转接验证接入专用 QA 构建。默认 P1 构建保持两个模型开关关闭。沿用原工作区，未改写地图、启动游戏或打包。

- [配置页](../../apps/desktop/gemini_settings.cpp)只保留进程内的密钥。初次启用和换密钥须先点「测试连接」，用固定题和一条示例验证回复格式。测试成功后点「应用」或「确定」，所有地图窗口显示 AI 标签，新窗口沿用本次会话。取消编辑不替换已生效的配置。关闭时取消请求，清除输入和会话配置。
- [请求预览](../../apps/desktop/tutor_preview.cpp)显示固定 Google HTTPS 地址和模型，密钥只用于鉴权请求头。Google 与本机模型的发送条件分别校验，拒绝地址类型与密钥不匹配、请求正文带密钥、重定向和不符合协议的回复。云端解释沿用一次一确认，不自动附加地图值。
- [合成验证](../../tests/integration/assistant_questions.cpp)覆盖密钥遮蔽、拒绝未验证设置、无效权限和配额、编辑期间迟到的回复、取消预览、响应校验与多窗口关闭。仅使用替身网络及虚构密钥。此前经临时转接取得过 Google 回复，本次没有使用聊天中的密钥，直接通过 Qt 连接真实服务仍未验证。
- 使用 MSVC 2022、Qt 6、C++20，在 `build_qa/map-assistant-x64` 配置 `-DGAMS_GEMINI_ASSISTANT=ON -DGAMS_LOCAL_TUTOR_MODEL=OFF`，构建 `gams` 与 `gams_ui_tests`。运行 `gams_ui_tests.exe --gtest_filter=undefined`。共 140 项，137 项通过，3 项需单独启用的性能测试跳过。 另将两个开关同时打开，仅构建测试目标，用 `--gtest_filter=GeminiSettings.*:Desktop.ConfigurationPagesAndApplyCancel:AssistantQuestions.Preview*:AssistantQuestions.RightSide*:MapAssistant.*:AssistantModel.*:AssistantQuestions.FakeModel*:EditorLayoutTest.Language*:LocalizedLayout.*` 交叉验证，20 项通过。

## 2026-12-15 · 地图助手与可选对话

在 `03bf5ef` 和已有工作区改动上开发，沿用右侧停靠栏与帮助菜单。默认按选区显示「当前选择」「地图检查」「学习中心」，一次展示一项本机结果。关闭后可从「帮助 → 地图助手」恢复。首次引导与进行中的跟练保留原有入口。

- `MapEditor::setupQuestions` 传递当前版本的实体和固体编号。两个世界固体的所属实体相同，切换时仍需刷新尺寸、纹理和检查结果。单块尺寸来自面平面重建的轴对齐包围盒。预检上限及省略条件见[桌面说明](../../apps/desktop/README.md#地图助手)。
- [选项面板](../../apps/desktop/map_assistant.cpp)直接调用所选实体、触发链、故障、固体、全图和上次编译的只读检查。工具教学与课程复用已有菜单。点击选区不触发全图检查。
- `AssistantQuestions::setApiState` 控制第二个标签、输入区与进一步分析入口。仅独立适配器构建提供手动启用。启用时不探测网络。请求预览仅允许已有协议中的教学资料和用户核对的问题。禁用后清理本次配置与输入。原先依赖对话记录的回归用例在模拟启用状态下检查历史，另测默认无输入框、切换固体、清除结果、实体专题及模拟连接失败。
- 构建使用 MSVC 2022、Qt 6、Ninja 和 `build_qa/map-assistant-x64`。独立适配器测试目标使用 `-DGAMS_LOCAL_TUTOR_MODEL=ON` 和模拟网络。运行 `gams_ui_tests.exe --gtest_filter=AssistantModel.*:MapAssistant.*:AssistantQuestions.M29*:AssistantQuestions.M28*:AssistantGoals.M32*:AssistantGoals.AuditIdentical*:AssistantQuestions.Preview*:AssistantQuestions.RightSide*:AssistantQuestions.SelectedPractice*`，22 项通过。配置、交接、取消预览、关闭一共 0 次提交，预览未出现合成实体的私有目标名。其他传输用例使用模拟回复。
- 恢复 `-DGAMS_LOCAL_TUTOR_MODEL=OFF`，执行 `cmake --build build_qa/map-assistant-x64 --target gams gams_ui_tests -j 8` 和 `gams_ui_tests.exe --gtest_filter=MapAssistant.*:Assistant*.*:BeginnerGuide.*:FirstMap*.*:Interior*.*:LessonFocus.*:DoorGuidance.*:EntityGuide.*:TutorPanel.*`。共 206 项，203 项通过，3 项需显式开启的性能测试跳过。另测 `LocalizedLayout.DesktopDialogsAndToolPages` 发现俄语「排查故障」需要 151 像素，按钮宽度 148 像素。将译文改为「Диагностика」，布局、五语示例和助手界面共 6 项复测通过。 截图显示主视口为 Vulkan，设备为 NVIDIA GeForce RTX 5070。未测真实 API、云端密钥、真实地图或性能变化。未打包。

## 2026-12-15 · 特殊纹理半透明加速

基线为 `03bf5ef` 加本轮开始时的工作区，保留前一轮 Vulkan 过滤、读回和 F5 改动。仅用独立 x64 测试版与合成场景，未打包。

原先 [rasterizeMap](../../apps/desktop/editor_render.cpp) 把所有半透明辅助面留给 CPU。开启过滤且三个 CLIP 面覆盖整个 720p 视口时，单帧中位耗时为 67.18 毫秒。先扩充 [GoogleTest](../../tests/integration/walk_gpu.cpp)，复现仅有透明面仍传回整张深度图，以及选中标记时仍分配 CPU 深度数组的情况。

[Vulkan](../../apps/desktop/brush_vulkan.cpp) 现在在显卡上分批合成，复用当前尺寸的一张背景纹理，只复制当前批次所需区域。保留透明面顺序、孔洞、点选与深度。GPU 和 CPU 混画时以首个需要 CPU 绘制的点实体为界。上述场景降至 0.935 毫秒。640×360 合成窗口重绘间隔中位数从 4.508 降至 0.684 毫秒，点选目标一致，截图有 3 个边缘像素不同。详见[测试条件、结果和限制](../qa/vulkan-tools-2026-12-15.md)。

## 2026-12-15 · Vulkan 远处纹理、叠加绘制和 F5 提示

基线为 `03bf5ef` 加已有工作区改动。保留选区缓存、诊断和其他未提交工作。只编译 x64 测试版，使用合成数据，未打包。

- [纹理与读回](../../apps/desktop/brush_vulkan.cpp) 开启过滤时，原来远处黑白格平移一个纹素会从黑跳到白。首次上传时为不透明的非纯色贴图生成多级缩小图后，两次均接近中灰。保留近处细节和透明孔洞，额外像素计入 [WalkGpu](../../apps/desktop/walk_gpu.cpp) 的纹理预算。
- [叠加绘制](../../apps/desktop/editor_render.cpp) 原来每帧分配深度数组并逐像素复制整张颜色图。改为同尺寸复用深度数组、原地恢复背景，由 QImage 接管颜色数据。在 RTX 5070 上，720p 合成房间带标记组单帧中位耗时从 3.754 降到 2.839 毫秒，P95 从 4.142 降到 3.106 毫秒。默认设置下原生小窗口重绘与点选中位数基本不变。
- [F5 提示](../../apps/desktop/map_editor.cpp) 在 320 像素宽视口把「空存点」截成「空…」，旧构建可复现。操作反馈出现时按宽度精简旁边的快捷键和槽号，补测 260 像素宽视口下的提示及帧率位置。

见[合成回归、计时与限制](../qa/vulkan-display-2026-12-15.md)。未测真实地图或其他显卡。

## 2026-12-15 · M32 复杂制图目标和多轮修改

基线为 `03bf5ef` 的当前工作区，暂存区为空，已有 77 个跟踪文件改动和 118 项未跟踪记录。保留已有改动，状态、差异和相关源码副本保存在 `build_qa/assistant-m32-x64`。

**复现**　[目标问答](../../apps/desktop/assistant_goals.cpp) 每次进入 `handleGoal` 都先清除待确认计划，追加需求时不能沿用前文。原解析也无法把单独的出生点短句并入带门的多阶段任务。[新对话测试](../../tests/integration/assistant_goals.cpp) 基线通过 14/40，首轮 39/40，允许同一轮移除灯和关联的亮度检查后通过 40/40。

**实现**　[面板](../../apps/desktop/assistant_questions.cpp) 在有预览时先判断是否修改计划。按阶段名或最新预览的编号编辑副本，核对依赖、编译顺序和阶段数量。整次调整可核对后才更新预览。修改失败时收起开始按钮，允许恢复上一版。切换文档和清空对话时一并清除恢复记录。支持的对象仍由现有课程核对，没有新增编辑操作或模型调用。

**实测**　MSVC 2022 x64 Release，70 项相关单元测试、207 项界面与集成测试通过，包括 6 项 M32 专项和 Vulkan 读回。启动检查退出码 0。仅测合成数据，未测真人、实际地图、x86 或性能变化。未打包。[教程依据、错题和复测方法](../qa/assistant-m32.md)

## 2026-12-15 · M31 中文助手改口与连续追问

从 `03bf5ef` 的工作区继续，开始时暂存区为空，已有 77 个跟踪文件改动和 115 项未跟踪记录。保留已有改动。基线状态、原差异、有关源码副本与测试日志在 `build_qa/assistant-m31-x64`。

**复现**　[面板测试](../../tests/integration/assistant_acceptance.cpp) 增加编译记录读取计数。原有两组题通过 120/120，新调试题通过 15/60。用户说「别看上次编译结果，只查整图」时，原助手按编译关键词读取了记录。整组有 9 次非预期读取。合成草稿同时含有断链和编译错误时，按编号追问也未能保持用户指定的范围。

**修改**　[中文对话](../../apps/desktop/assistant_dialogue.cpp) 分别识别两个短句中的拒绝和请求。相互矛盾时先确认范围，明确取消时清除旧检查话题。整图检查排除编译记录时，只在本次上下文副本里移除编译证据。[追问逻辑](../../apps/desktop/assistant_follow_up.cpp) 保留这个选择，让澄清、按编号提问和复查使用同一范围。补充「整张图里有多少实体」的概况问法。

**实测**　x64 Release 测试版调试题和留出题各通过 60/60，M30 原题通过 120/120。四组均无非预期编译记录读取。相关单元测试 70 项、界面与集成测试 201 项通过，含 Vulkan 读回测试。独立启动检查退出码 0。仅用合成数据，未调用模型，未打包。真人效果、性能变化和 x86 未验证。[题目、结果与复测命令](../qa/assistant-m31.md)

## 2026-12-15 · 选中山体后替换内部纹理

**复现**　在两座合成山体中只点一座，从聊天输入框提交「把内部纹理替换成null」。旧版退回「批量替换墙面纹理」手册，未显示内部面数量。先在 [界面测试](../../tests/integration/interior_texture.cpp) 验证 168 面和 NULL 两个断言无法满足，记录见 `build_qa/assistant-basics-x64/interior-red.log`。

**教程依据**　从本地目录检索贴图与可见性主题，通过阅读清单的 URL 和 SHA-256 核对缓存。TWHL 的 [Advanced Terrain Creation](https://twhl.info/wiki/page/Tutorial:_Advanced_Terrain_Creation) 第 499 行讨论地形背面和 SOLIDHINT。[Hint Brushes](https://twhl.info/wiki/page/Tutorial:_Hint_Brushes) 第 11 至 15 行介绍 HINT 面与 SKIP 的配合，[How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) 第 125 行提醒两者可能引发泄漏。界面据此区分用途。面数和覆盖判断来自本项目的合成数据。

**实现**　[InteriorTexture](../../apps/desktop/interior_texture.cpp) 优先处理中文内部面指令。单独点中带山体标记的未编组固体时，沿同一实体内双向完全贴合的面扩选，显示范围。手动多选只处理所选固体。先用 `jointCoversFace` 检查单个相邻固体，再用凸固体的边界逐片扣除被多个邻块覆盖的部分。共面距离容差为 0.001 单位，多个邻块联合判断最多处理 64 个候选、128 个剩余片段。预览使用青色虚线，核对文档、版本、工具、选区和可见性后用一次 `paintFaces` 提交纹理名。演示使用临时练习图，选区所含固体作为世界几何复制，未选择时用内置山体。

**实测**　已编组与未编组山体均选中 64 块、320 面，168 面改为 NULL，另 152 面和旁边一座山体未改。逐面比对顶点与贴图轴，撤销后草稿原文一致。三个合成墙块紧贴时识别 5 面，在两块小墙之间留 2 单位缝隙后只替换 2 面，大墙保留 6 面原纹理。另测五种目标纹理、雕刻门洞、CLIP、不同实体、歧义和否定问题、取消、过期预览、独立演示和撤销。

**验证范围**　MSVC 2022 x64 测试版，Vulkan 主视口。首次合成界面回归 299 项通过。增加未编组山体扩选后，运行 `gams_ui_tests.exe --gtest_filter=InteriorTextureTest.*:InteriorSelection.*:SurfaceProperties.*:BrushSelection.*:CarveReviewTest.*:AssistantQuestions.*:BeginnerGuide.Mountain*`，74 项通过，含 10 项内部纹理测试。相关单元测试 70 项通过，`gams.exe --smoke-test` 返回 0。各轮有重叠，详见测试目录的 `interior-regression.log`、`interior-final.log` 和 `interior-unit.log`。未验证真实地图、BSP 编译、游戏效果或 x86，未打包。

## 2026-12-15 · 斜切与不规则雕刻修复

**复现**　在合成 func_wall 上用楔形刀具斜切，另切一块八边形固体。旧版能提示 0.124996 和 0.0628342 单位的短边，但两个用例都无法生成修复预览。先在 [CarveReviewTest](../../tests/integration/carve_review.cpp) 复现，记录见测试目录的 `complex-red.log`。

**教程依据**　按本地教程目录和阅读清单核对缓存哈希。TWHL 的 [Why brushes can't be concave](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave) 说明用多个平面围成凸固体的约束，ZHLT 的 [Common Half-Life mapping problems & compile errors](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) 说明同一固体中共面定义的风险。下面的调整量、搜索范围与实测数据来自项目实现及合成测试。

**实现**　[BrushReshape](../../apps/desktop/brush_reshape.cpp) 保留本次雕刻前的固体边界、刀具切面和输出编号范围。[助手](../../apps/desktop/carve_review.cpp) 收到「自动修复雕刻」后，从当前问题起最多查 8 处。优先调整同一原固体内两块碎片的共同分界，检查切口边界和总体积。若找不到方案，只尝试将当前碎片的新切面向切口内平移 0.125 至 1 单位，预览会提示切口变窄。检查原始斜面边界、顶点移动范围、附近固体和点实体。在草稿副本中重新解析并检查几何与贴图轴，预览通过后点「应用修复」才写入。每次应用可单独撤销。

**实测**　斜切样例平移新切面 0.5 单位，最短边从 0.125 增至 0.8321。岩石刀具使用种子 37，切出 17 块，其中 4 块需复核。此次只重划第 8 和第 7 块的分界，第 8 块最短边从 0.4241 增至 6.291。其余 15 块原文逐字节一致，总体积差在 1e-7 以内。14,430 个采样位置的覆盖层数均未改变，撤销后恢复原文。另覆盖八边形、球体、圆柱、点实体阻挡、取消和失效预览。

**验证范围**　在 `build_qa/assistant-basics-x64` 构建测试版。Vulkan 主视口下运行 `gams_ui_tests.exe --gtest_filter=CarveReviewTest.*`，11 项通过。包含这 11 项的合成界面回归 273 项通过，相关单元测试 70 项通过，筛选条件和结果见 `complex-regression.log` 与 `complex-unit.log`。`gams.exe --smoke-test` 返回 0。复杂修复依赖本次雕刻记录，跳过分组、超过 32 个面的碎片和无法验证的方案。未验证真实地图、BSP 编译或 x86，未打包。

## 2026-12-15 · 雕刻碎片自动检查与加厚预览

**复现**　在合成草稿中分别切割普通墙和 func_wall，留下 16 × 1 × 32、0.0625 × 1 × 32、0.0625 × 1 × 128、0.0625 × 1 × 256 四种长方体。旧版助手按体积识别了两块体积为 2 的小笔刷，遗漏体积为 8 和 16 的四块极薄碎片。原始结果在 `build_qa/assistant-basics-x64/carve-probe.txt`。新增检查前先用同一组样例验证「极薄」断言失败。

**判断依据**　下节 ZHLT 教程涉及平面错误。厚度、短边、小面和体积判据来自本项目的 [雕刻分块算法](../../apps/desktop/brush_reshape.cpp) 和合成样例。它们用于提醒复核，不能预测某次编译的结果。

**实现**　[CarveReview](../../apps/desktop/carve_review.cpp) 与雕刻算法共用 `measureCarve`。按面法线计算每个面的最大内侧距离，再取最小值作为厚度。厚度小于 0.31 且最小面面积小于 0.4 时沿用原有极薄风险标记。同时提示厚度或边长小于 0.5、面积小于 0.25 的情况。普通手动检查也使用相同测量。雕刻结束时，按最终替换集合和累计字节偏移定位实际写入的所有新固体，跳过被删除的刀具、移除的实体和未命中的邻块。仅在有风险时自动打开中文助手，按风险分组，选中并放大当前碎片。

**修复边界**　预览只移动未分组矩形薄片的一侧新切面，原外侧面保持不动，厚度增加至 1。显示切口缩小量。用完整场景检查加厚部分与其他固体包围盒及点实体原点，拒绝越过原墙边界、可能碰撞、未完整绘制、复杂斜切和不确定的方向。通过草稿副本试提交，再检查输出笔刷。实际应用需要点「应用修复」并再次核对文档、版本、工具和选区。每次一对一替换，其他待检查块的编号保持不变。撤销和其他编辑使原记录失效。

**界面测试**　[CarveReviewTest](../../tests/integration/carve_review.cpp) 使用编辑器雕刻动作，覆盖实体薄片、刀具在前导致编号变化、跨多个目标、未切到的相邻旧墙、正常门洞、取消、失效预览、相邻块和点实体阻挡、两次应用及分步撤销。首次测试发现焦点在助手输入框时 Esc 只切换焦点，已补充输入框与修复面板的取消处理。可运行 `gams_ui_tests.exe --gtest_filter=CarveReviewTest.*:BrushCarve.*-BrushCarve.Compiled*:BrushCarve.PrecisionOnly*` 单独复测。

**实测**　x64 Release、MSVC 2022、Qt 6，主视口显示 Vulkan。最终构建重跑原 8 组样例，助手对 6 组极薄碎片均发出提示，2 组正常墙均未报警。「笔画错误」和「笔刷错误」两种问法结果一致。记录见 `build_qa/assistant-basics-x64/review-answer.txt`，其中 `checkBrushInput` 仅统计通用检查，下一行显示叠加雕刻测量后的实际回答。268 项界面、70 项单元测试全部通过，独立启动退出码 0。记录见同目录的 `carve-regression.log`、`carve-unit.log`、`smoke.log`。

**未验证**　未使用真实地图、GoldSrc 编译器或游戏，未评测大型连续雕刻的耗时与内存，未打包。加厚检查不覆盖点实体模型的实际外形、通行空间或实体的运行时运动范围。

## 2026-12-15 · 助手检查所选笔刷和修正笔画预览

**复现**　在合成草稿中选中方块，从外面向端面反向画线。旧版助手没能报告方向或修正预览，按 Enter 后草稿版本仍为 1。失败记录在 `build_qa/assistant-basics-x64/stroke-red.log`。

**教程与项目证据**　按本机 catalog 和 reading 核对 [ZHLT · Common Half-Life mapping problems & compile errors](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html)，本地正文 SHA-256 为 `fdf33515598788fda29073afe822c39c3f3a6ca882b71939e8d10cb01a2289f1`。第 47 至 67 行解释面定义点重合、共面等几何问题。实际诊断由 [MAP 输入检查](../../services/compiler/map_diagnostics.cpp) 的平面、贴图轴和体积计算提供。路径方向与线宽候选通过本项目的续建、手绘几何函数验证。

**实现**　[中文助手](../../apps/desktop/assistant_questions.cpp) 新增「检查笔画错误」和「修复笔画预览」。[编辑器检查](../../apps/desktop/assistant_stroke.cpp) 核对草稿标识、版本、选区与当前预览。无笔画时按源编号检查选中固体，点实体转入实体诊断。未完成拖动、跨实体续建、闭环续建和无法验证的修正均不提交。检查只读。明确请求修正时只更新预览，保留 Enter 提交和 Esc 取消。

**合成样例**　[界面用例](../../tests/integration/map_editor.cpp) 分别在 worldspawn 和 func_wall 画反续建路径，检查问句和否定句不更改草稿，修正后按 Enter 只向原归属追加一块，撤销恢复原始字节。另测 96 单位宽的 U 形山体笔画缩窄后取消、空选区、light 和跨实体选区。[单元用例](../../tests/unit/player_clearance.cpp) 对照正常方块、重复面、缺面、退化面和源编号。可用 `gams_ui_tests.exe --gtest_filter=MapEditor.AssistantStroke*` 与 `gams_tests.exe --gtest_filter=SelectedBrush.*:MapDiagnostics.*` 复测。

**回归**　MSVC 2022、Qt 6、x64 Release 测试版，主视口 Vulkan。238 项界面、70 项单元全部通过，独立启动检查退出码 0。日志位于 `build_qa/assistant-basics-x64` 下的 `stroke-regression.log`、`stroke-unit.log` 和 `smoke.log`。

**未验证**　没有使用真实地图、外部模型、GoldSrc 编译器或游戏。尚未逐一验证所有交叉、折返、连续重合点及大型选区组合。已有固体的面只检查和提示，助手不会自动删面。未打包。

## 2026-12-15 · 在练习副本连接横纵山体

**复现**　中文助手输入「将一个横向山体跟纵向山体连接起来」，旧版留在原窗口，没有连接段。先用 [BeginnerGuide.Mountain 系列](../../tests/integration/first_map.cpp) 复现问答缺少端面说明和未打开副本，记录在 `build_qa/assistant-basics-x64/mountain-red.log`。

**教程依据**　按 catalog 和 reading 索引核对本地 [TWHL · Why brushes can't be concave](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave)，SHA-256 为 `71272c9070012bb28b0357c11aa16ec57f5376247122a6d32326140ddb871783`。文章说明平面围成的单个固体应当是凸体。下面的端面识别、三角划分和验证方法来自项目实现与合成样例。

**实现**　[助手](../../apps/desktop/assistant_questions.cpp) 区分执行、询问和紧跟问题的「演示一下」。[山体连接](../../apps/desktop/mountain_join.cpp) 优先读取选中的世界山体，否则按 X 或 Y 方向的空隙拆分两座山。没有山体且未选择固体时使用内置示例。检查矩形占地、底高、方向和连续端面，在局部坐标中处理镜像和轴互换。保留原端面轮廓，将转角拆成三角柱，逐块重新解析 MAP 平面并核对六个顶点，允许误差 0.03 单位。

**隔离**　只复制两座山体到临时练习文档，改用内置砖纹和条纹。相机朝向与顶视图对齐。演示复用编辑器选择、预览、确认及草稿撤销。每次推进检查文档标识、版本、选区和预览，生成时校验源固体摘要。暂停切图或取消预览不会向原图提交编辑。

**合成地图实测**　两座山分别占用 (-320, -48, 0) 至 (-64, 48, 128) 和 (0, 0, 0) 至 (96, 256, 128)，均为 8 段，种子 37、73。原句经输入框回车后，128 个固体先显示预览，然后增加 13 个三角柱。逐一核对 8 个接缝面，每个都有唯一的反向匹配面，四个顶点吻合。一次撤销恢复副本原始字节，源图的版本和字节不变。另测分组点选、不同段数和高度、8 种轴向与镜像组合、单组选取、漏选、平行山体、暂停、切图、取消和否定问法。

**回归**　MSVC 2022、Qt 6、x64 Release。主视口消息显示 Vulkan。沿用下文 `build_qa/assistant-basics-x64` 的助手回归命令，单元筛选追加 `TerrainSeam.*`。助手界面 226 项、单元 56 项、曲线和地形 7 项全部通过。独立运行 `gams.exe --smoke-test` 退出码 0。日志为 `mountain-regression.log`、`mountain-unit.log`、`mountain-terrain.log` 和 `smoke.log`。在该目录可单独复测。

```powershell
.\gams_ui_tests.exe '--gtest_filter=BeginnerGuide.Mountain*'
.\gams_ui_tests.exe '--gtest_filter=SelectionCurve.*:*.StrokeExtension*Mountain*:*.StrokeExtensionSplitsFoldedTerrain*:*.RandomMountains*:*.TerrainDrawing*'
```

**边界**　练习副本不包含周围物体，不检查原图建筑碰撞。暂不支持无标记的手工山、斜向地形、相交山体或不同底高。未验证真实地图、BSP 编译、游戏和 x86，未打包。

## 2026-12-15 · 助手在练习副本实操

中文助手新增[单项演示和连续演示](../../apps/desktop/README.md#在练习图看实际演示)。只在新建的内置练习副本启动。窗口回调核对文档标识、版本和当前窗口，[ToolPractice](../../apps/desktop/tool_practice.cpp) 再比对内置 MAP 字节。输入来自固定动作表，问题文本不作为可执行命令。黄色指针使用视图局部坐标，定时向练习视图发送 Qt 鼠标和确认键事件。沿用现有工具、草稿提交和撤销流程。仅接受演示事件期间对应工具的成功回调。演示进度与手动跟练分开，不累计个人操作次数。

暂停或切走会停下计时器，未完成的拖动从头重放，已提交编辑保留。演示过程中草稿版本意外变化、操作无法确认或缺少练习资源时停止。查看其他地图不会把事件转发过去。

**实测**　x64 Release、MSVC 2022、Qt 6、Vulkan，使用内置合成练习图。新增 [BeginnerGuide.LiveDemo 系列](../../tests/integration/first_map.cpp)。画方块测试先复现缺少入口，再验证预览暂停、生成第二个固体、撤销还原。移动测试中断拖动并切图，恢复后验证方块实际右移。连续演示 11 项，检查草稿版本、材质、灯、贴花和两个路径点，检查个人操作计数为零。本轮 222 项界面、53 项单元全部通过，独立启动退出码 0。沿用下节的构建目录和回归命令，日志为 `demo-regression.log`、`demo-unit.log` 和 `smoke.log`。

**未验证**　未逐项单独验证所有独立入口、其他 FGD、x86 和真人学习效果。未使用真实地图、外部模型、编译器或游戏，未打包。

## 2026-12-15 · 基础操作问答和分步演示

在工作区已有的新手引导上增加 [88 项操作](../../apps/desktop/basic_operations.cpp)。中文「基础操作」菜单与文字问答共用操作表。按完整名称、别名和常见语序查找，支持「方块怎么画」和「怎么画方块」。多修饰键的查询先合并加号两边的空格，例如 Ctrl + Alt + L。编译结果、字段和跟练命令仍使用原有判断。

只从最近一条操作回答取标题和步骤号。翻页只重绘问答并提示对应工具，不触发工具动作。工具栏的快捷键从 QAction 读取。蓝框透传鼠标，5 秒后移除，换题、清空、隐藏或离开文档时提前撤下。为保持快捷提问首层的七项上限，把字段来源移到「检查问题」。[使用说明](../../apps/desktop/README.md#基础操作问答)

**实测**　同一批 56 个中文固定问法，改动前 5 个、改动后 56 个返回包含预期操作提示且带出处的答案。断言只查关键词、出处非空和未回退到异步搜索。面板测试逐项触发全部 88 个入口，翻至末步、查看全部步骤，检查 11 个工具的标记、改键、工具选择与草稿版本。另测反向语序、跟练插问、编译记录与换图。相关用例见 [问答测试](../../tests/integration/assistant_questions.cpp) 和 [菜单测试](../../tests/integration/first_map.cpp)。

本机 MSVC 2022、Qt 6、x64 Release 测试目录 `build_qa/assistant-basics-x64`。使用合成数据，模型关闭。界面 219/219、单元 53/53，通过独立启动检查。以下命令从项目根目录运行，Qt bin 已加入 PATH。

```powershell
$b = 'build_qa/assistant-basics-x64'
$env:GAMS_ASSISTANT_QA = (Resolve-Path $b).Path
& "$b/gams_ui_tests.exe" '--gtest_filter=Assistant*.*:BeginnerGuide.*:FirstMap*.*:WorkshopLessons.*:DoorLesson.*:DoorGuidance*.*:LessonFocus.*:TutorPanel*.*:EntityGuide.*:EntityLink.*-AssistantAcceptance.VulkanComparison:AssistantAcceptance.CardPaintAndMemory:AssistantAcceptance.CoachTurnTiming'
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams.exe" --smoke-test
```

**未验证**　陌生问法的命中率、真人独立完成率、性能变化、x86 和真实地图。没有调用外部模型、启动游戏或打包。

## 2026-12-15 · 工具跟练的拖动反馈和暂停恢复

`ToolPractice` 在操作视图标明左键、右键、组合键和拖动方向。拖到终点时用绿色和「松开左键」同时反馈，移开则恢复蓝色。不在拖动中接受 Enter。到达终点和松手检查使用同一个距离判断，过关仍以编辑器返回的实际结果为准。换纹理时按当前列表的有效材质定位条纹缩略图，选到原纹理会保留提示。放灯误拖在提交前取消。路径已有起点时只提醒点终点。

关闭助手或点「暂停跟练」后，`AssistantQuestions` 恢复对话，把原来的引导按钮改成「继续跟练」。恢复时重新计算标记并把焦点还给操作视图。仅在同一打开的练习文档内保留状态，暂停期间发生草稿版本变化会结束旧课程。没有持久化用户地图或练习进度。

扩展 `BeginnerGuide` 的实操测试，覆盖拖入和移出目标、拖动中提前确认、取消、精确选材、错点路径、放灯误拖、暂停再确认裁切、关闭助手再打开以及暂停期间修改草稿。

实测在 `build_qa/assistant-beginner-x64` 用 MSVC 2022 构建测试版，16 组 193 项相关 GoogleTest 通过。筛选条件及结果见该目录的 `coach-regression.log`，`coach/tools-release.png` 可核对绿色松手提示及 Vulkan 设备信息。`gams.exe --smoke-test` 返回 0。仅验证合成练习，未测试真实地图或打包。

## 2026-12-15 · 11 个制图工具逐项跟练

新手引导新增「跟练 11 个工具」，原来的六步房间练习保留为「第一张地图」。入口将内置的单方块样例 `tool-practice.map` 和 `workshop.wad` 复制到独立临时目录。跟练逻辑只挂在练习文档上，不调用 AI，不编译地图。结束后可继续操作练习图，重新进入时从第一项开始。

`ToolPractice` 按实际工具动作定位按钮。透明标记跟随控件和顶视图投影，按需要显示圆圈、拖动起终点、Shift 或 Enter。工具、视图、按键或位置不符合要求时给出对应提示。拖动偏离终点时在应用几何前取消手势。切回原文档时隐藏标记，关闭助手时解除跟练。

`MapEditor` 复用已有操作的成功结果推进课程。缩放、选中、取样和相机由视图的实际变化或命中判断。顶点、裁切、换面、贴花、方块、实体、路径由编辑结果判断。切换工具、取消或单独预览均不加进度。练习仅验证放置贴花标记，未验证游戏里的贴花资源和显示效果。

合成回归见 `tests/integration/first_map.cpp` 中的 `BeginnerGuide.ElevenToolsRequireRealResultsAndCorrectMistakes` 和 `BeginnerGuide.PracticeMarkersStayInTheirDocumentAndCloseWithTheAssistant`。前者跟随画面标记操作，覆盖错键、错视图、拖偏、同纹理、取消、缺少路径终点、原图版本不变和完成退出。后者覆盖切换文档和提前关闭。设置 `GAMS_BEGINNER_QA` 为测试构建目录内的截图目录即可留存关键画面。

本轮使用 MSVC 2022 在 `build_qa/assistant-beginner-x64` 构建 `gams` 与 `gams_ui_tests`。新手引导、房间练习、助手、相关编辑操作和语言资源等 16 组 193 项测试通过，筛选条件和结果见该构建目录的 `tools-regression.log`。截图状态栏显示 Vulkan。`gams.exe --smoke-test` 返回 0。仅使用合成数据，未运行游戏或打包。

## 2026-12-15 · 简化助手对话和新手工具教学

保留现有跟练、问答和检查入口。首次进入只显示练习与跳过，普通空白对话的常驻按钮从 9 个减为 3 个，分别是「新手引导」「更多」「发送」。选课和低频操作折叠到「更多」，需要选择对象或确认计划时再显示对应操作。新手跟练保留进度和当前动作，收起完整清单。

左侧 11 个工具的说明由编辑器提供，助手直接读取工具栏图标、名称、当前快捷键和用法。移开鼠标恢复跟练目标，悬停不产生对话记录。按工具名和快捷键提问使用同一套本机说明。「这个工具怎么用」优先解释课程目标，「当前工具怎么用」读取实际选中的工具。中文、英语、俄语、日语和韩语资源已更新。

在 `build_qa/assistant-beginner-x64` 中构建 x64 测试版。实测 `gams.exe --smoke-test` 退出码为 0。运行 `gams_ui_tests.exe --gtest_filter=BeginnerGuide.*:FirstMap*.*:LessonFocus.*:WorkshopLessons.*:DoorLesson.*:DoorGuidance*.*:AssistantQuestions.*:AssistantFollowUp.*:AssistantGoals.*:AssistantEvidence.*:TutorPanel*.*`，14 组 182 项全部通过。用合成草稿检查浮动提示、工具切换、快捷键重映射、输入保留、暂停恢复和跟练进度。中文界面截图保存在测试目录的 `beginner` 中，消息栏确认使用 Vulkan。未测试真人上手速度、所有语言的视觉布局或真实游戏，未打包。

## 2026-12-15 · 首次启动的新手引导

在 `03bf5ef` 及工作区已有助手代码上接入「第一张地图」。普通启动等待保存的布局恢复后显示欢迎卡，显示一次记入 `assistant/beginnerGuideShown`。跳过后可从帮助菜单重开。只有主动开始才新开内置练习副本，单独使用六步课程，原窗口的多阶段任务不带入。未接入推理服务。

操作提示复用 DoorLesson 和 LessonFocus。蓝框跟随实际控件，顶视图显示编号拖动范围和建议放置位置。厚度框在布局更新后滚到可见区域，F9 入口复用原命令，避免在窄窗口被工具栏收起。已补中、英、俄、日、韩界面文本。

教程依据与实测分开记录。通过 `catalog.json` 的 leak 条目和 `reading.json` 核对 [TWHL · How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) 的本地正文，SHA-256 为 `523027b12e67b791777eb2143e3b5c31a5c15e66f21856f433a7c4755bd3b4cc`。第 21、79 行解释了房间缺口和实体原点在外部的风险。256 × 256、绘制厚度 160 和墙厚 16 来自现有练习示例。界面只根据草稿推进，不能由此判定无泄漏。

验证目录为 `build_qa/assistant-beginner-x64`，MSVC 2022、Qt 6、Release、Vulkan。此前测试窗口仍在运行，保留原进程和程序文件。用 `cmake --build build_qa/assistant-beginner-x64 --target gams gams_ui_tests` 构建。复测命令如下，在测试目录运行。

```powershell
.\gams.exe --smoke-test
.\gams_ui_tests.exe '--gtest_filter=BeginnerGuide.*:FirstMap*.*:LessonFocus.*:WorkshopLessons.*:DoorLesson.*:DoorGuidance*.*:AssistantQuestions.*:AssistantFollowUp.*:AssistantGoals.*:AssistantEvidence.*'
```

实测启动冒烟退出码 0，12 组 172 项回归全部通过。在 1110 × 730 中文界面核对各步截图，消息栏报告 Vulkan 和 NVIDIA GeForce RTX 5070。首次引导测试使用独立设置和合成练习图，覆盖首开、跳过、再次启动、帮助重开、隐藏工具栏恢复、暂停继续、画房间、纹理、出生点、灯和亮度，最后检查入口绑定的 F9 命令。设置 `GAMS_BEGINNER_QA` 为可写测试目录可保留各步截图。未运行实际地图编译、游戏或真人新手试用，未打包。

## 2026-12-14 · M30 第二轮错题和 Vulkan 点选优化

从 `03bf5ef` 的首轮工作区继续，开始时有 65 个跟踪文件改动、101 项未跟踪记录，暂存区为空。对照程序、原始差异和复测记录在 `build_qa/assistant-m30-x64/pass2`。只构建 x64、x86 测试版，使用合成数据，未打包。

先补测试复现放灯、澄清、信号来源和日常问题误匹配。调整跟练意图、口语问法和教程检索后，两套原题从 58/60 和 56/60 提到各 60/60。新增组合任务、否定说法和游戏菜单等边界用例。原题已用于调试，真人教学效果仍待验证。

复现了只读点选复制共享固体列表、取消选择后静态顶点重新上传。改用只读遍历和有大小上限的 Vulkan 选区缓冲，保留原有的场景和材质核对。x64 六组开关对照中，开启跟练的点选含重绘 P95 从 11.3479 降至 9.1855 毫秒，六组极差从 1.7650 降至 0.2091 毫秒。新版 P95 增幅均低于 5%，中位数仍有两组超过建议线。选区、草稿和四视图画面一致。

两个架构各通过单元 58 项、专项 7 项、界面 242 项、选区 20 项和卡片 2 项。Vulkan 与点选测试 x64 通过 22 项，x86 通过 21 项，因光线查询设备不可用跳过 1 项。启动检查通过。详见[第二轮实测和复核方法](../qa/assistant-m30.md)。

## 2026-12-14 · M30 本机助手综合验收与优化

从 `03bf5ef` 的 M29 工作区继续。开始时暂存区为空，已有 65 个跟踪文件改动、98 项未跟踪记录。保留原工作区，状态、原始差异、未跟踪文件摘要及改动前 x64 测试程序在 `build_qa/assistant-m30-x64`。x86 独立构建，仅生成测试版，未打包。

先用合成草稿复现两组对话错误。5 句拒绝查询的话触发了 4 次编译记录读取，部分信号方向和纠正问句没有按指定方向返回实体。调整完整问句识别后拒绝查询读取 0 次，正常提问仍能查询。另测浮动面板连续换选 100 次，只有对象标签改变时，正文绘制次数从 10 降为 0。保留变更提示及刷新标签的测试。

调试题 x64 从改动前 51/60 提高到 58/60，另留的 60 道题两架构各答对 56 道。两套均核对最后一条界面回答或实际派发的课程。每种架构通过相关单元 57 项、专项 6 项、重点界面 148 项、扩展界面 240 项，分组重叠。跨进程复测和启动检查通过。只在合成练习中验证了连接、撤销、恢复和提示同步。用户确认尚无首次使用者记录，真人教学效果待验证。[测量结果、错例与复测方法](../qa/assistant-m30.md)

两架构卡片绘制最高 P95 为 16.4173 毫秒。x64 Vulkan · RTX 5070 对照中，点选含重绘 P95 开关差异首批为 +5.01%，交换版本顺序追加三组为 +4.25%，六组合并为 +4.60%。六组中有三组超过 5% 建议线，画面摘要和选区一致，未确认稳定提速。

## 2026-12-14 · M29 主动教学与智能陪练

从 `03bf5ef` 和 M28 工作区继续。暂存区为空，已有 65 个跟踪文件改动、96 项未跟踪记录。状态、原始差异、未跟踪文件摘要与 M28 包摘要保存在 `build_qa/assistant-m29-x64`，x86 独立构建。用户已要求以后先测试，明确提出「更新版本」时再打包。已写入 AGENTS.md。M29 仅生成本机测试版，未生成发布包或 QA 压缩包，M28 三个包的 SHA-256 复查一致。

在自动指导中加入 `Coaching` 和 [陪练面板](../../apps/desktop/assistant_coach.cpp)。沿用既有重复操作与本次提示节奏，提炼为一个当前可做的动作。只在点击后请求标记。收起按问题去重，暂停按本课生效。修正反馈要求同一房间、同一对象、同一主题的相邻版本检查明确通过。未新增学习记忆字段。

接入前两种架构各 3 个新界面测试未通过。首轮通过后根据截图改进坐标提示，补充越界轴切换和出生点竖直偏移测试。最终每个架构各通过相关单元 57 项、M29 专项界面 4 项、重点界面 143 项、扩展界面 235 项，各组有重叠。原有 614 条、M27 的 72 条固定样例及 M28 跨进程测试通过。出生点、亮度和贴图各预热 5 次再测 100 次，面板离屏绘制 P95 为 2.2565 至 4.5677 毫秒。[实测与复测命令](../qa/assistant-m29.md)

两个测试版独立启动退出码均为 0。x64 Vulkan · RTX 5070 的画面摘要和点选序列一致。M29 启用跟练后点选含重绘 P95 从 10.737 升至 11.277 毫秒，增加 5.03%，略高于 5% 建议值。仅测合成场景，未验证真实用户体验或版本间性能收益。

## 2026-12-14 · M28 学习记忆与个性化复习

从 `03bf5ef` 和 M27 工作区继续。暂存区为空，已有 65 个跟踪文件改动、95 项未跟踪记录。状态、原始差异、未跟踪文件及 M27 交付摘要保存在 `build_qa/assistant-m28-x64`，x86 独立构建。M27 三个包的 SHA-256 复查一致。

新增 `LearningRecord`，十个主题固定编码。右侧助手提供查看、主动开启、复习错题、保留和确认清除。只在当前用户的本机设置中保存 12 字节记录。曾通过的实操、卡点和自测结果分开保留。跟练检查和当前草稿进度不受历史成绩影响。关闭时继续沿用本次练习记录。

原有助手库在两个架构的首批 5 项新增界面测试上均未通过。接入后 x64 重点测试首次通过 138/139。发现确认清除后当前窗口的旧练习总结仍显示待复习数，现按回答类型移除摘要、自测和总结，保留其他问答。最终 x64 和 x86 各通过 54 项相关单元、139 项重点界面、231 项扩展界面测试，集合有重叠。既有 614 条和 M27 的 72 条中文样例均通过。使用临时 INI 配置，每种架构分别启动四个进程，顺序验证保存、重答、清除和关闭状态。两个便携包通过隔离启动检查。[验证范围与复测](../qa/assistant-m28.md)

Vulkan · RTX 5070 的画面摘要与点选结果一致。M28 默认关闭学习记忆，开启跟练后点选含重绘 P95 合并增幅 3.88%，其中两组高于 5% 建议值。未验证开启学习记忆时的写入延迟或版本性能收益。仅使用合成数据。

| 包 | SHA-256 |
| --- | --- |
| GAMS-M28-x64.zip | `f5dba28cfc77cc12e0688be32b7c52dae6bc6718a9cf2b53f2c31376a1cfa986` |
| GAMS-M28-x86.zip | `11c6e9e02997c20c6e18585017893a4af2212810c137be0d106b063472c6a7ef` |
| GAMS-M28-QA.zip | `204c1b7e31bbf51aa358fdde301e625662bda11940950a6bb04cc02c16b41282` |

## 2026-12-14 · M27 中文口语与连续追问

从 `03bf5ef` 和 M26 工作区继续。暂存区为空，已有 65 个跟踪文件改动、93 项未跟踪记录。状态、原始差异、未跟踪文件和 M26 包摘要保存在 `build_qa/assistant-m27-x64`。x86 使用独立目录。M26 三个包复核 SHA-256 一致。

新增 `assistant_dialogue.cpp`。完整中文问句按意图复用地图概况、触发链、故障诊断及已有 F9 记录。范围不清时提供三个按钮。前一个实体与当前单选不同时提供两个候选，按对象编号、类型和文档核对。诊断列表里能按编号追问一项，草稿或相关记录变化后须复查。识别不改写输入、草稿或选区，不调用 AI。

两种架构在原有程序上均复现首批三组测试的缺口。新增 72 句固定样例接入前符合预期 8 句，接入后 72 句。首次 x64 重点测试误把同一条链的第二跳当成无关结果，补入独立分支后分别核对。最终 x64 和 x86 各通过相关单元 51 项、重点界面 133 项、扩展界面 225 项，原有固定样例各 614/614。集合有重叠。两个便携包均通过隔离启动检查。[范围、实测与复现](../qa/assistant-m27.md)

实测 Vulkan · RTX 5070 画面摘要与选区一致。M27 开启跟练后，点选含重绘的 P95 从 10.9338 增至 11.2244 毫秒，增幅 2.66%。未验证版本间性能收益。仅使用合成数据。

| 包 | SHA-256 |
| --- | --- |
| GAMS-M27-x64.zip | `6d9378b5b31aec227603746b3521278d8f62e38c01969b0eca6fc40892befd90` |
| GAMS-M27-x86.zip | `13fb14f88e80ec4173728261a1a2f2201ced6e3bbb0af0e2eb8d9302428b4a49` |
| GAMS-M27-QA.zip | `81fd3ba2c648f002cae8b2535ae4c8a02a541fadfd8599f4031cf45f1c23f0c9` |

## 2026-12-14 · M26 深度故障诊断与原因排查

从 `03bf5ef` 和 M25 工作区继续。暂存区为空，65 个跟踪文件已改动，另有 91 个未跟踪文件。状态、原始差异、未跟踪文件和 M25 包摘要保存在 `build_qa/assistant-m26-x64`。x86 使用独立目录。M25 三个包的 SHA-256 复查一致。

新增 `assistant_diagnosis.cpp`。单选排查沿 M25 追踪到的对象和信号查找问题。整图排查使用 M24 实体索引和经过版本核对的 F9 证据。候选按类别稳定排序，只保留前三条证据和对应建议。复查重新读取当前草稿并保留原对象或整图范围。诊断不写入草稿，不启动编译，不调用 AI。

旧实现上 x64 首批 6 项、x86 扩展后 8 项新测试都复现了缺口。接入后首轮 x64 重点测试为 127/129。两项新测试按「复查刚才的问题」截取最后一条回答，提示文字也引用了同一句话，截取位置越过了证据。改为读取最后一段「本机检查」，保留原断言，两项均通过。见 QA 包 first-focused.xml 和最终 focused.xml。[设计边界、实测与复现](../qa/assistant-m26.md)

两个架构各通过 51 项相关单元、129 项重点界面和 221 项扩展界面测试，集合重叠，中文固定样本各 614/614。1000 个实体各测 100 次，回答中位数分别为 2.26045 和 2.74875 毫秒，不含几何检测和界面绘制。Vulkan 对照的画面和点选结果一致。M26 开启跟练后点选含重绘 P95 增幅 5.09%，略超 5% 建议值。未验证性能收益。两个便携包隔离启动退出码均为 0。

| 包 | SHA-256 |
| --- | --- |
| GAMS-M26-x64.zip | `a32bd29ebe1f595a739570099e9edda9432df4175958582ca5bad5c1f5c1d23d` |
| GAMS-M26-x86.zip | `fd6e5846f015c468b8de4c3a0e86aeb6d94f928c0ae554673fdcebb6864d505f` |
| GAMS-M26-QA.zip | `31eea3efe069861801ddb2a99f917497273e7fc3aec9b1b244e84774a35d8bfd` |

## 2026-12-14 · M25 复杂实体逻辑与触发链分析

从 `03bf5ef` 和 M24 工作区继续。暂存区为空，65 个跟踪文件有改动，另有 88 个未跟踪文件。状态、原差异、未跟踪文件和 M24 交付包摘要保存在 `build_qa/assistant-m25-x64`。两个架构使用独立构建目录。原三个 M24 包摘要复查一致。

把 M24 检查使用的节点、引用与索引声明移到桌面端私有头文件 `map_overview_p.h`。新增 `trigger_chain.cpp`，按用户指明的方向追踪信号。分开记录当前路径和已经展开的节点，区分回路和多支路汇合。定时输出沿用项目的键名与 16 项限制，单独核对解锁条件，按发送实体去重。复查沿用原来的对象编号和方向，按当前版本重算。

两套构建各在原实现上复现 7 项失败。最终各通过 51 项相关单元、121 项重点界面和 213 项扩展界面测试，集合有重叠。既有中文问法各 614/614。1000 个实体的合成草稿各测 100 次，x64 和 x86 的回答中位数分别为 1.6447 和 1.8664 毫秒，不含绘制。两套便携包隔离启动退出码均为 0。未使用真实地图、游戏、HLDS 或实际 GoldSrc 编译器，未调用 AI。[来源、界面说明和验收记录](../qa/assistant-m25.md)

Vulkan x64 性能组 2/2，六组画面和点选编号一致。M25 开启跟练后，点选含重绘中位数与 P95 分别增加 3.43% 和 3.49%。第三组的 P95 增幅为 6.45%，超过 5% 建议值。未证实性能收益。

| 包 | SHA-256 |
| --- | --- |
| GAMS-M25-x64.zip | `f6efdc79ab4ce6791853d510c2919b8b33733adf3b7aebcd8d5cd0aa59d0d210` |
| GAMS-M25-x86.zip | `6504e0ffbae2cd9b7e086b1cdb2d3261efb9fcc5678ed523b478e4491741dc48` |
| GAMS-M25-QA.zip | `d9036abd8d74578723510823baa0272f6f7d2ba0fe76d9c6137a2de3e3ddce45` |

## 2026-12-14 · M24 地图综合检查与实体诊断

以 `03bf5ef` 和现有 M23 工作区为起点。暂存区为空，65 个跟踪文件已有改动，另有 86 个未跟踪文件。状态、原差异和未跟踪文件摘要保存在 `build_qa/assistant-m24-x64`。两个架构均使用独立构建目录。

新增桌面端 `map_overview.cpp`。在提问时读取草稿，按实体编号说明目标引用、重复字段及可能受阻的站立位置。门向前查找触发来源，按钮向后查找接收对象。解锁条件单独标明，避免把同名或经过中继的关系当成直连成功。复查沿用话题标识，重新读取当前草稿。检查截图时发现定时器输出重复显示了名字，已在 x86 增加失败用例，再将实际延迟与用于匹配的名字分开。

x64、x86 各通过 51 项相关单元、114 项重点和 206 项扩展界面测试，集合重叠。中文固定样本各 614/614。533 个实体的合成场景各测 100 次，整图回答中位数为 0.7621 和 0.9623 毫秒，此项不含几何检查和绘制。两个便携包隔离启动退出码均为 0。[教程、范围与验收记录](../qa/assistant-m24.md)

Vulkan x64 性能组 2/2。M24 开启跟练后，点选含重绘中位数和 P95 增幅分别为 2.74% 和 4.00%。单独点选事件中位数增加 0.03765 毫秒（7.62%），超过建议值。未验证性能收益。没有使用真实地图、实际 GoldSrc 编译器、游戏或 HLDS。

| 包 | SHA-256 |
| --- | --- |
| GAMS-M24-x64.zip | `5066ca51e0b09eb2cf968d4ccaef8f2b6a7b7751ed20290c8b40fd891c3053cf` |
| GAMS-M24-x86.zip | `9c29ce8ea8d731a9d4a395817f2d92b3566afa8d9847578bc9eb75f8d7201736` |
| GAMS-M24-QA.zip | `7cca307b44f62ca5af06b2416dfdbb0cfb78e19ba407819788dd8299edec08ab` |

## 2026-12-14 · M23 教学知识覆盖与专业诊断增强

从 `03bf5ef` 和 M22 工作区继续。暂存区为空，修改前 64 个已跟踪文件有差异，另有 91 个未跟踪文件。状态、差异和摘要保存在 `build_qa/assistant-m23-x64`。x86 同样单独构建。未改动历史构建或真实地图。

原先具体术语可能被当作上次编译查询，两个按钮的联锁请求会收到单按钮任务预览。x64 先用测试复现。现在可在六组菜单中直接选取已有的 33 篇教程。专业问题通过 `services/tutorials/troubleshooting.cpp` 区分术语、教学主题与 F9 规则。`BuildEvidence` 在截取最多三条报告时同步分类，问答核对输入和状态，给同类问题合并说明，同时保留全部对应编号。只读规则不参与编译成败或课程评分。没有引入模型或 AI 调用。

两端首轮扩展回归发现天空盒查询绕过后台检索，撤掉该快捷匹配并保留原测试。详情、来源和复测脚本见 [M23 验收](../qa/assistant-m23.md)。便携包复用本地 beta.18 模板，两个架构的编译工具文件与各自模板一致，隔离启动退出码均为 0。

最终 x64、x86 各通过 51 项相关单元、108 项聚焦和 200 项扩展界面测试，集合有重叠。两端既有中文问法均为 614/614。x64 性能组 2/2。实测 Vulkan 开启跟练后，点选含重绘的中位数和 P95 增幅在 M22 为 2.92% 和 4.33%，M23 为 2.60% 和 2.91%。M23 单独点选事件中位数增加 6.39%（0.0311 毫秒），超过 5% 建议。分组波动大，未证实 M23 有性能收益。测试仅使用合成场景，未运行游戏、HLDS 或实际 GoldSrc 编译器。

| 包 | ZIP 字节 | SHA-256 |
| --- | ---: | --- |
| GAMS-M23-x64.zip | 80,004,648 | `c915046f93ec872fd16d38f7b9febed0a50db75a6f519529595807ee48350d23` |
| GAMS-M23-x86.zip | 99,881,938 | `039e0d4d6673e809c6317dc029793b0a4a37e0173b2feacec6def345d8666369` |
| GAMS-M23-QA.zip | 5,384,736 | `d50312bb504d86dc4975c6c686fa187db5068dffaeb73841c9a6128d297ffd36` |

## 2026-12-14 · M22 复杂操作理解与多步骤纠错

从 `03bf5ef` 和 M21 工作区继续，保存 64 项未暂存差异、90 个未跟踪文件的状态与摘要，暂存区为空。使用独立 `build_qa/assistant-m22-x64` 和 `build_qa/assistant-m22-x86`。M21 的两个便携包和 QA 包摘要未变。

旧版房间复查只返回第一处问题。进入编译阶段后，即使先前灯光证据已失效，问「我卡住了」仍会提示 F9。`StageProof::collect` 逐步核对房间、单独灯光、贴图及连接证据，分别记录问题和依赖关系。`QuestionContext::reviewPlan` 只在跟练面板显示首项，按需提供「修正顺序」。重读当前版本，撤销或重做后重新判断。没有自动切课、改图或执行编译。

双架构先用旧实现跑首批 5 项新增界面测试，均未通过。最终新增 6 项通过。每套通过 49 项相关单元、102 项聚焦和 194 项扩展 UI，集合重叠。x64 性能组通过 2 项。本轮复测 M21 和 M22，开启跟练后点选含重绘的中位数增幅分别为 +3.14% 和 +3.35%，P95 增幅分别为 +5.29% 和 +4.45%。M22 合并样本的六项增幅均在建议的 5% 以内，但第一和第三组点选含重绘的 P95 增幅分别为 7.92% 和 5.65%，超过建议值。分组波动、使用示例和边界见 [M22 验收](../qa/assistant-m22.md)。

交付在 `build_release/assistant-m22`，两个便携包解压后隔离启动均返回 0。

| 文件 | 解压字节 | SHA-256 |
| --- | ---: | --- |
| GAMS-M22-x64.zip | 187,036,210 | `d3bca337cd269cf21eb1a48e0acf829b059e9cc29fb4ba93d9032b3a31014417` |
| GAMS-M22-x86.zip | 229,260,853 | `095580a40f298ba11b9b7312b3ac07e1ff8769e820f501ce4b9027a2c58431b6` |

## 2026-12-14 · M21 主动观察与个性化教学

基线为 `03bf5ef` 和 M20 工作区的 64 项未暂存差异、89 个未跟踪文件，暂存区为空。保存状态、差异及原文件摘要。使用独立 `build_qa/assistant-m21-x64` 和 `build_qa/assistant-m21-x86`。M20 的三个交付包已复核摘要，保持原样。

`FirstMapProgress::check` 在原有房间检查中返回刚刚通过的同一个对象。`Session::confirmPlacement` 核对相邻版本、练习项、编号和字段摘要。只有用户实际修正，才更新这项练习的自动提示节奏。常规为 45 秒内两次，提前为一次，减少为三次。详细和简短模式仍由用户选择。入口「提示节奏」按需解释，沿用同一面板。没有新定时器、额外地图遍历、自动编辑或学习档案落盘。

在两个架构先用旧实现跑新增 4 项界面测试，均未通过。M21 新增的 4 项单元和 4 项界面测试均通过。两端分别通过 49 项相关单元、96 项聚焦、188 项扩展 UI。集合有重叠。x64 性能组通过 2 项。本轮复测 M20 和 M21，开启跟练后点选含重绘的中位数增幅分别为 +2.78% 和 +2.85%，P95 增幅分别为 +3.03% 和 +4.84%。本次合并样本的六个增幅都在建议的 5% 以内。分组看，第一和第三组点选含重绘 P95 增幅分别达到 7.05% 和 7.63%，超过建议值。复测方法见 [M21 验收报告](../qa/assistant-m21.md)。

两个便携包在 `build_release/assistant-m21`，解压后隔离启动均返回 0。

| 文件 | 解压字节 | SHA-256 |
| --- | ---: | --- |
| GAMS-M21-x64.zip | 187,017,986 | `5c2d1b412f8de46d4fb4b36db9ee05223df55018d9c3158234089f20d5f589c3` |
| GAMS-M21-x86.zip | 229,241,093 | `424291e038ccbe13ff04f8cc792fa3ec2cd3b0adf05c377f4688b7f8eee54487` |

## 2026-12-14 · M20 自然语言理解与连续对话

沿用 M19 的 `03bf5ef` 工作区，开始时有 64 项未暂存差异、87 个未跟踪文件，暂存区为空。保存状态、差异和文件摘要。在独立 `build_qa/assistant-m20-x64` 与 `build_qa/assistant-m20-x86` 编译。M19 两套便携包及 QA 包的哈希保持不变。

两种架构先运行 5 项新增测试，旧版均失败。新增 54 条固定对话中各通过 8 条。实测「我想看看这盏灯的亮度」进入任务预览，「那亮度呢」转去搜索教程。`AssistantQuestions::fieldDialogue` 在任务解析前处理整句字段问法。`clarify` 给出两个编号和三种操作。点击时先同步上下文，重读当前草稿。对比复用现有字段显示，保持原始值和选区。`followUp` 增加口语复查和后续步骤。补充四种界面译文、字段边界与否定问句测试。

两端新增对话均为 54/54。各自通过 45 项相关单元、92 项聚焦和 184 项扩展 UI。集合重叠，不合并计数。x64 性能组 2 项通过。本轮复测 M19 和 M20，开启跟练后点选含重绘的中位数增幅分别为 +2.36% 和 +2.97%，P95 增幅分别为 +2.28% 和 +3.52%。本次合并样本的六项变化均未超出建议的 5%，但第三组点选含重绘的中位数和 P95 增幅分别为 5.25% 和 5.85%。结果只代表合成场景。复现、计时和未覆盖内容见 [M20 验收报告](../qa/assistant-m20.md)。

交付在 `build_release/assistant-m20`，两个便携包均通过解压与独立启动检查。

| 文件 | 解压字节 | SHA-256 |
| --- | ---: | --- |
| GAMS-M20-x64.zip | 186,995,225 | `09358e096c348c48619209838f1dc78f3a1f8b8f0dd43479be1b6e1f0c442eda` |
| GAMS-M20-x86.zip | 229,220,380 | `4a23cafb25428536aaa43d9ece055d52020ff72f95c3b87ea16f7e6be208256f` |

## 2026-12-14 · M19 助手审核与性能优化

基线为 `03bf5ef` 和全部 M18 工作区改动。记录了 64 项未暂存差异、86 个未跟踪文件和空暂存差异，按文件保留原始摘要，并核对 M18 两个便携包和 QA 包的 SHA-256。两个架构都先用未修复的实现运行新增合成用例，复现 2 项会话判断和 6 项界面失败。

本轮审查助手的操作识别、课程路由、复习入口、练习进度与文字刷新。重新配对途中选择无关实体会断开连续尝试。只改数字写法不会触发分步纠错，原始字段照常保留。查看复习内容会使旧计划失效。过关条件或总步数变化后清除过期总结。连续输入相同命令时重新执行判断，完整答复仍相同才复用当前显示。首次修改误将同一对对象的选区刷新判为中断，由原有单元用例检出并已更正。

连续询问同一份练习总结时，300 次请求引起的正文变化从 300 次降至 0 次。同步处理的中位耗时从 3.25350 毫秒降至 0.01340 毫秒，P95 从 3.60930 毫秒降至 0.02420 毫秒。该测试单独计时助手面板，不包含显示器输出。本轮复测 M18 和 M19，开启跟练后点选含重绘的中位数增幅分别为 +2.76% 和 +2.46%，P95 增幅分别为 +2.77% 和 +3.52%。本次合并样本的六个增幅都在建议的 5% 以内。Vulkan 对照覆盖整个跟练开关，不能直接归因于本轮改动。

x64 和 x86 各通过 45 项单元测试及 178 项界面测试，另跑的 86 项重点测试包含在界面测试中。每套回归 488 条已有问法、72 组双轮对话。构建使用 `build_qa/assistant-m19-x64` 和 `build_qa/assistant-m19-x86`。`build_release/assistant-m19` 中两套便携包的隔离启动退出码均为 0。复现数据和未测范围见 [M19 验收](../qa/assistant-m19.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M19-x64.zip | 186,980,085 | `df31bce4ceb648e9c9634d4ad61ed3f015a7ccb5da41912074dd0e6179762701` |
| GAMS-M19-x86.zip | 229,207,288 | `d09701697cc90643ac0575dbe0aafe2df0342cc25bd1f7677705286c8c9da59d` |

## 2026-12-14 · M18 连续教学与自主复习

沿用 `03bf5ef` 和 M17 工作区，开始时 64 项未暂存修改、83 个未跟踪文件，无暂存差异。构建使用 `build_qa/assistant-m18-x64` 和 `build_qa/assistant-m18-x86`。保留所有原文件和改动，复核 M17 两套便携包与 QA 包 SHA-256。

在两个架构的 M17 实现上，三个新增用例都复现了缺少练习总结、下一课建议和自测入口的问题。`DoorLesson::cue` 在已有证据达到重复纠错条件时产生主题编号，`ReviewBook` 分开记录历史卡点和每个主题最近一次答题结果。`AssistantQuestions` 在本次跟练中提供「练习总结」「推荐下一课」「开始自测」。推荐读取当下课程的完成条件和前序复查结果。先前答对或仅有按钮连线都不会放行后续阶段。复习不会改变选区、草稿或课程，不写入持久档案，不调用 AI。

x64 和 x86 各通过 43 项相关单元测试和 172 项界面测试，另跑的 80 项重点测试包含在界面测试中。每套回归 488 条已有问法与 72 组双轮对话。本轮复测 M17 和 M18，开启跟练后点选含重绘的中位数增幅分别为 +2.60% 和 +3.39%，P95 增幅分别为 +3.29% 和 +5.12%。M18 点选含重绘的 P95 增加 0.5436 毫秒，略超 5% 建议值。此对照测量按钮跟练开关，未单独测量自测答题速度或学习效果。

`build_release/assistant-m18` 包含便携包、解压目录及 `GAMS-M18-QA.zip`。两套隔离启动退出码均为 0。复测方法和限制见 [M18 验收](../qa/assistant-m18.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M18-x64.zip | 186,976,501 | `adacb958d6986984a4c24a5460c04c99be126816773563d51e980cdc7e2e2e8f` |
| GAMS-M18-x86.zip | 229,203,704 | `70acbf73a68fbf49d095463af95c80447e8878921b8ae84a84c51b49ef2f4cfb` |

## 2026-12-14 · M17 教学诊断与个性化指导

以 `03bf5ef` 的 M16 工作区为基线，开始时 64 项未暂存修改、82 个未跟踪文件，无暂存差异。保留全部已有改动，独立使用 `build_qa/assistant-m17-x64` 和 `build_qa/assistant-m17-x86`。前后校验 M16 两套便携包和 QA 包的 SHA-256。

旧版已经能指出选错或重复操作。两套架构都在新用例中复现三项缺口，分别为重复贴图和多次修改出生点后缺少分步说明，以及无法手选指导方式。`Session` 在最近 20 条事件中按操作、对象、结果和错误码计数，另为当前房间问题保留一份摘要。`DoorLesson` 核对当前证据，`AssistantQuestions` 在右侧原提示内展开。时间窗为 45 秒。仅本次跟练保留讲解方式，暂停或漫游时不展开。没有引入模型、调用 AI 或替用户改图。

首轮新增用例发现房间课的详细模式重用了原有尺寸说明，被去重后没有新内容。已补上选方块、拖矩形和确认预览的顺序。简短模式下主动查看进度仍显示完整清单。x64 和 x86 各通过 41 项相关单元测试、166 项界面测试，其中 74 项重点测试另跑一次。每套通过 488 条已有问法和 72 组双轮对话。本轮复测 M16 和 M17，开启跟练后点选含重绘的中位数增幅分别为 +2.46% 和 +2.78%，P95 增幅分别为 +4.21% 和 +4.22%。M17 的点选事件中位数增加了 0.0336 毫秒（+6.56%），超过 5% 建议值。该性能对照只测按钮跟练开关。真人学习效果未验证。

`build_release/assistant-m17` 包含便携包、解压目录和 `GAMS-M17-QA.zip`。两包隔离启动退出码均为 0。步骤与边界见 [M17 验收](../qa/assistant-m17.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M17-x64.zip | 186,949,170 | `b731da90320135966b13b65ad951af84bfb15aa0f3da6e0914ba7eda3a3c1069` |
| GAMS-M17-x86.zip | 229,174,837 | `133ee102f4ddcd96cbf00785e987835c7408b86b5c2e41281b336be4f4d43a52` |

## 2026-12-14 · M16 跨阶段复查与任务修正

沿用 `03bf5ef` 及 M15 工作区。开始时 64 项未暂存修改、81 个未跟踪文件，无暂存差异。保留原有文件和改动，复核 M15 两套便携包和 QA 包的 SHA-256。独立使用 `build_qa/assistant-m16-x64` 和 `build_qa/assistant-m16-x86`。

M15 在 `MapEditor::beginChatLesson` 切换课程时重置了上一课的临时证据，`canStartNextStage` 只看当前课。两个架构均用合成输入复现四个遗漏。最初一项测试读取了旧版本中不存在的按钮，已修正测试并重跑旧版。`DoorLesson` 现在按课程保存当前窗口的对象编号、房间范围、固体几何及纹理名，按草稿版本复查并缓存结果。遇到失效条件时先指出最早的阶段，停止提供下一阶段入口。「复查前面步骤」列出全部前序结果。「回去修正」由用户触发，恢复对应清单，随后仍逐段核对。静态直连不能证明门会移动。没有自动撤销、改图、调用 AI 或引入大模型。

x64 和 x86 各通过 39 项相关单元测试、161 项界面测试，包含另跑的 69 项重点测试。每套通过 488 条旧问法和 72 组双轮对话。本轮复测 M15 和 M16，开启跟练后点选含重绘的中位数增幅分别为 +2.23% 和 +2.32%，P95 增幅分别为 +2.18% 和 +1.10%。本次合并样本的六个增幅都在建议的 5% 以内。该专项测量按钮跟练，未单独测量大型草稿的跨阶段复查成本。

`build_release/assistant-m16` 包含两套便携包、解压目录和 `GAMS-M16-QA.zip`。两包隔离启动退出码均为 0。复测步骤及边界见 [M16 验收](../qa/assistant-m16.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M16-x64.zip | 186,930,654 | `ed45cc0844be21b6af41c9985f290a6e71588a7373f48c54303348b5133008b9` |
| GAMS-M16-x86.zip | 229,155,809 | `5d065c2fee24f0541cf33b2c20f831a7db29ae27f30044b763cbb4a4d7a80b03` |

## 2026-12-14 · M15 分阶段任务与跟练性能

从 `03bf5ef` 和 M14 工作区继续。开始时 64 项未暂存修改和 79 个未跟踪文件，无暂存改动。保留已有文件与改动，复核两套 M14 便携包和 QA 包的 SHA-256。单独使用 `build_qa/assistant-m15-x64` 和 `build_qa/assistant-m15-x86`。

在修改前用新增 GoogleTest 复现四项问题。连续更新 12 次跟练提示时，`AssistantQuestions::sync` 通过 `clear` 和 `render` 重建了 12 次标题。现在只在同一类简短提示中替换正文，标题重写降为 0 次。保留旧对话清除规则，详细帮助按需生成。连续换选时按 40 毫秒间隔合并浮动助手标签和正文的重复绘制，首次点选不等待，最后一次提示可能稍后显示。首轮发现先画方块再建房间被合并，已修正并补测反向顺序。本轮复测 M14 和 M15，开启跟练后点选含重绘的中位数增幅分别为 +6.86% 和 +2.43%，P95 增幅分别为 +4.91% 和 +4.31%。本次合并样本的六个增幅都在建议的 5% 以内。

`assistant_goals.cpp` 把可识别的连续操作拆成最多五段，限制长度便于核对预览。`MapEditor` 按文档维护当前阶段和后续课程。点击下一阶段前复查当前草稿和课程进度。`DoorLesson` 将静态直连与用户在 F5 中确认门移动分开。后续阶段不会追踪先前对象。没有增加模型、AI 调用或自动编辑。

x64、x86 各通过 39 项相关单元测试和 156 项界面测试，包含另行复跑的 64 项重点测试。每套通过 48 条新增问法、440 条既有问法和 72 组双轮对话。两套便携包通过隔离启动测试。解压目录、便携包和 `GAMS-M15-QA.zip` 在 `build_release/assistant-m15`。详见 [M15 验收](../qa/assistant-m15.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M15-x64.zip | 186,901,380 | `5ea8bce173fcc99193528732befd98b7504642349cf02f45585374eea36382d3` |
| GAMS-M15-x86.zip | 229,126,023 | `a9d44eff1ba7c61a84582dd322038bcedf8f73607991508f9722120e1d673d9b` |

## 2026-12-14 · M14 制图意图理解与任务引导

基于 `03bf5ef` 和 M13 工作区，开始时 64 项未暂存修改、75 个未跟踪文件，无暂存改动。保留原有文件与 M13 交付物，复核 M13 两个便携包和 QA 包的 SHA-256。

新增 `assistant_goals.cpp`。本机规则把常见中文制图要求转为任务预览，经用户确认才开始跟练。已有课程负责单项任务。「第一张地图」按任务选取六步中的所需步骤，检查和提示沿用当前草稿证据。新练习窗口只继承任务范围。保留原六步课、选中对象的完整检查及 M13 追问。没有新增模型、AI 调用、自动改图或自动编译。

在首轮截图中发现「查看计划」重复显示同一份预览。合并重复预览并加入断言，补测不支持的房间附加要求和否定用语。两套架构各通过 39 项相关单元测试、149 项界面测试，包含单独复跑的 57 项重点测试。新增 120 条任务问法，回归 320 条既有问法和 72 组双轮对话。x64 在 RTX 5070 上完成两项专项，另复跑两组 Vulkan 对照。三组合计每种状态 900 次点选，含重绘的中位数由 9.50 增至 10.22 毫秒（+7.55%），P95 由 10.83 增至 11.50 毫秒（+6.24%）。两项都超过路线图建议的 5%。

独立构建目录为 `build_qa/assistant-m14-x64` 和 `build_qa/assistant-m14-x86`。`build_release/assistant-m14` 中有两套便携包、解压目录和 `GAMS-M14-QA.zip`。两包隔离启动退出码均为 0。测试范围、复测命令和未验证项见 [M14 验收](../qa/assistant-m14.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M14-x64.zip | 186,881,896 | `afca154509cde41e98e2723444c182930707c2dfb3b32a5aece2f0dd75d152ec` |
| GAMS-M14-x86.zip | 229,107,051 | `0376e9c03fcb5a0044f4e80af9cc35fe4d4d5bf5be5385da51d87608d3567f70` |

## 2026-12-14 · M13 上下文记忆与连续追问

基于 `03bf5ef` 和 M12 的工作区继续开发。开始时 64 项未暂存修改、71 个未跟踪文件，无暂存改动。已保留原有文件。复核 M12 两套便携包和 QA 包 SHA-256，均与上轮记录一致。

新增 `assistant_follow_up.cpp` 和对话测试。回答附带话题类型，对话栏仅为复查保留短期对象标识、字段、房间与版本等线索。旧回答仍在选区或草稿变化时清除。明确指代原对象时，用当前草稿和稳定编号重查。身份、课程或版本不再匹配时给出澄清或失效说明。超过八次修订未复查时忘记旧话题，此界限由本版选定。新增五语言「复查刚才的问题」快捷入口和中文短句识别。没有添加模型调用、持久记忆或自动改图。

首轮构建启动后才加入新源文件，重新生成 CMake 构建规则后链接成功。首轮对话回归发现换选后「它现在怎么样了」误入教程搜索。扩展状态问句的时间词识别，补测旧问题解决后转向下一盏灯。两套架构各通过 39 项单元测试、142 项界面测试，含另行复测的 50 项重点测试。原有 320 条中文问法和新增 72 组双轮对话均通过。x64 在 RTX 5070 上完成两项 Vulkan 和界面专项。点选含重绘中位数从 9.59 变为 10.02 毫秒（+4.45%），P95 从 10.94 变为 11.26 毫秒（+2.91%）。

独立构建目录为 `build_qa/assistant-m13-x64` 和 `build_qa/assistant-m13-x86`。`build_release/assistant-m13` 中有两套便携包、解压目录和 `GAMS-M13-QA.zip`。两包隔离启动退出码均为 0。范围、复测步骤和未验证项见 [M13 验收](../qa/assistant-m13.md)。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M13-x64.zip | 186,847,535 | `1d02319d45860734bd104245c21f51989633f59128c50363b0df246bec3bfee5` |
| GAMS-M13-x86.zip | 229,070,642 | `d4676052465d6b07d118cd9a7e1c2944637e338eec5a43a2800f0c15f882c2cd` |

## 2026-12-14 · M12 判断准确性与误判修复

延续 M11 工作区，起点为 `03bf5ef`。基线有 60 项未暂存修改和 69 个未跟踪文件，无暂存改动。保留原有文件、M11 包和早期 M1/M2 使用的 `assistant-m12` 目录。本轮分别在 `build_qa/assistant-m12-x64` 和 `build_qa/assistant-m12-x86` 构建。

- `BuildEvidence` 记录完整、局部和仅更新实体三种请求范围。问答与课程均处理成功状态附带错误的情况。只将当前完整草稿的四阶段无警告成功计作完成。
- `probePlayerClearance` 将候选坐标加入静态碰撞检查，随后移除假想实体。初次编译暴露 QtConcurrent 对原单参数函数类型的依赖，故保留原函数签名，增加带候选点的独立入口。
- `FirstMapProgress` 每版记录出生点、室内灯及亮度问题。单选和本步唯一变化的对象优先，支持手动轮看和返回。面板和问答复用同版本的判断。方块、房间、贴图课按局部几何和目标材质重查。删除无关固体导致索引变化时，可找回唯一匹配组。
- 新增 140 条中文问法与四套译文。无需大模型，不调用 AI。提示只读，不自动修改地图或触发编译。

**实测**　两个架构各通过 39 项单元、128 项界面测试和 320 条中文问法。36 项重点复测通过。x64 两项专项通过。RTX 5070 Vulkan 开启按钮跟练后，点选含重绘中位数从 9.58 增至 10.20 毫秒（+6.49%），超过 5% 建议值。P95 从 10.99 增至 11.36 毫秒（+3.28%）。详见 [M12 验收与未验证项](../qa/assistant-m12.md)。

**本机交付**　`build_release/assistant-m12-guidance` 内有以下便携包、对应解压目录及 `GAMS-M12-QA.zip`。两个架构的隔离启动退出码均为 0。

| 便携包 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M12-x64.zip | 186,826,840 | `949675f1f99df9a823257900303c67a9bf8a0f3a5c4de33f4b253b9637f83a13` |
| GAMS-M12-x86.zip | 229,049,435 | `3fb22f56f52a9bfe0acde5b9bdbbb3116ffb5c5c9afbb0e03c14836550987be0` |

## 2026-12-14 · M11 跟练位置指引

在 `03bf5ef` 及 M10 工作区继续开发。检查 Git 状态和差异时有 60 项未暂存修改、68 个未跟踪文件，无暂存改动。原路线图没有预定 M11 主题，本轮延续 M10 的位置提示。M10 两个便携包与 QA 包保留，便携包摘要与原记录一致。

跟练中点「我卡住了」或输入「指给我看」，当前窗口的二维顶视图会标出需要检查的点实体、阻挡固体或刚贴图的面。标记按文档和版本核对，复用顶视图绘制循环，并将目标纳入底图缓存判断。对照截图后给点实体标签留出间距，并让画面外的箭头避开左上角视图菜单。手动提示可用「收起标记」关闭。未新增自动编辑、模型调用或地图写入。

**实测**　双架构各通过 34 项单元、121 项界面测试和 180 条中文问法。x64 两项专项通过。RTX 5070 Vulkan 开启按钮跟练后，点选含重绘中位数从 9.41 增至 10.21 毫秒，P95 从 10.40 增至 11.55 毫秒，增幅超过路线图建议值。未单独测量二维标记的耗时。

**本机交付**　独立构建目录为 `build_qa/assistant-m11-x64` 和 `build_qa/assistant-m11-x86`。两个便携包及 `GAMS-M11-QA.zip` 位于 `build_release/assistant-m11`。复测步骤、合成数据及限制见 [M11 验收](../qa/assistant-m11.md)。

| 文件 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M11-x64.zip | 186,796,951 | `8a55725605740698be628db5233549118c3e0e9963702df00343e6181f6ed777` |
| GAMS-M11-x86.zip | 229,021,594 | `228ed597dea7e4bb0a3b14d7a045073a2b094980a6ab119d20553dbae20d8c7f` |

## 2026-12-14 · M10 主动纠错与操作理解

在 `03bf5ef` 和已有 M9 工作区继续开发。基线有 60 项未暂存修改、67 个未跟踪文件，无暂存改动。保留 M9 构建和交付目录，复核两份 M9 ZIP 的 SHA-256 与原记录一致。

`guidance::Session` 在 20 条窗口事件内识别相隔至多 45 秒的重复预览取消、创建失败、选反和同面贴图。编辑器在三维右键返回后传递结果及面编号。跟练结合当前草稿、实际连接状态及课程进度更新提示，复用原面板和暂停控制。第一张地图把站立空间检查的行号换成当前草稿实体 ID，指出阻挡固体，区分边界、坐标异常和灯光字段问题。新增四种译文。没有添加模型请求、自动改图入口或体积上限。

**实测**　独立目录 `build_qa/assistant-m10-x64`、`build_qa/assistant-m10-x86` 各通过 34 项单元和 117 项界面测试。各 180 条中文问法均符合预期。x64 两项专项通过。开启跟练时，Vulkan 点选含重绘中位数从 9.48 增至 10.10 毫秒，P95 从 10.55 增至 11.66 毫秒。首轮测试修正、复测命令、原有禁用项和未验证范围见 [M10 验收](../qa/assistant-m10.md)。

**本机交付**　`build_release/assistant-m10` 下两份 ZIP 通过完整性、解压、架构、工具文件比对和隔离启动自检。`GAMS-M10-QA.zip` 保存测试结果、截图、打包和复测脚本。未对外发布。

| 文件 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M10-x64.zip | 186,786,699 | `00d66a401f464a4118af5b2697bc90bb0c5861f396f32db510242ec2afa12c6b` |
| GAMS-M10-x86.zip | 229,009,806 | `522c77ea3d8c049e2533e18f5b06e314c9e2bba7518b136b77fcf6e89b7780c5` |

## 2026-12-14 · M9 第一张地图

在 `03bf5ef` 及已有 M1～M8、资源浏览器等工作区改动上继续开发。取消 x64 解压后 200 MB 的交付限制，继续统计实际大小。保持轻量构建。第九课用同一窗口的墙面坐标、纹理、出生点站立空间、灯和 F9 记录决定下一步。撤销后回退，重做后恢复，窗口间隔离。补测发现删除墙体时未解释回退原因，已增加提示并验证。实现、教程依据、测试边界和复测方法见 [M9 记录](../qa/assistant-m9.md)。

**实测**　x64、x86 各通过 32 项单元和 113 项界面集成测试，原有 FixedRoomTiming 禁用项未运行。x64 另通过两项专项。Vulkan 按钮跟练对照中，点选含重绘中位数增加 0.67 毫秒。只使用合成数据与模拟报告，未测新课大型地图性能、实际游戏及真实编译效果。对应架构的构建目录为 `build_qa/assistant-m9-x64` 和 `build_qa/assistant-m9-x86`。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m9-x64').Path
$env:GAMS_ASSISTANT_QA = $b
$env:GAMS_GUIDE_CAPTURE = $b
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams_ui_tests.exe" '--gtest_filter=FirstMapLessons.*:FirstMapExercise.*:WorkshopLessons.*:BrushReshape.HollowDialogCanCancelAndRejectThicknessThenWalkInside:MapEditor.WorkbenchGripsPrimitivesPathsPaintAndDecals:AssistantAcceptance.M7ChineseRouting:AssistantAcceptance.SameDraftAndUndoWithOrWithoutCoach:AssistantAcceptance.LocalChineseRouting:AssistantAcceptance.FreshChineseRouting:AssistantEvidence.*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorLayoutTest.Language*:LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
```

**本机交付**　`build_release/assistant-m9` 内两份便携包通过 ZIP 完整性、实际解压与启动自检。`GAMS-M9-QA.zip` 保存复核材料。

| 文件 | 解压字节 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M9-x64.zip | 186,761,610 | `71d2540e759dc2223e67c780c6043443d64bf94226d7add8c711654b3a07cd45` |
| GAMS-M9-x86.zip | 228,983,181 | `736ad7e9a8bf7ca1ca1088c7de97ae08e9c32ecebcb80a6f3fd7f137adabadf3` |

## 2026-12-14 · M8 房间、贴图、亮度与编译排错

基于 `03bf5ef` 与已有 M1～M7 和资源浏览器工作区。保留原四课编号，新增四节本机课程。新增「新开本课练习图」在单独文档跟练。编辑器仅在掏空或右键贴图提交成功后传递结果，课程记录内容摘要。核对灯光只读当前选中实体的坐标和 _light。编译课读取同一文档和版本的 F9 状态，按报告规则识别泄漏，不执行日志内容。未改动编译器、运行真实游戏、打开真实地图或调用 AI。依据、限制与复现方法见 [M8 报告](../qa/assistant-m8.md)。

**实测**　独立目录 `build_qa/assistant-m8-x64`、`build_qa/assistant-m8-x86`，Qt 6 Widgets、C++20、MSVC 2022、Ninja Release，GAMS_LOCAL_TUTOR_MODEL 与 GAMS_VIEWPORT_LAB 均关闭。补测暴露并修复换纹理口语识别及取消选择后亮度仍显示完成的问题。每版通过 32 项相关单元和 108 项界面集成测试。x64 另通过 2 项专项测量。原有禁用项 FixedRoomTiming 未运行。实际 Vulkan 设备为 NVIDIA GeForce RTX 5070。固定场景开关跟练对照中，计入重绘的点选中位数多 0.83 毫秒。编译排错使用模拟报告，真实光照、游戏和真人试用未验证。以下命令在对应架构的构建环境运行。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m8-x64').Path
$env:GAMS_ASSISTANT_QA = $b
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams_ui_tests.exe" '--gtest_filter= WorkshopLessons.*:BrushReshape.HollowDialogCanCancelAndRejectThicknessThenWalkInside:MapEditor.WorkbenchGripsPrimitivesPathsPaintAndDecals:AssistantAcceptance.M7ChineseRouting:AssistantAcceptance.SameDraftAndUndoWithOrWithoutCoach:AssistantAcceptance.LocalChineseRouting:AssistantAcceptance.FreshChineseRouting:AssistantEvidence.*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorLayoutTest.Language*:LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
```

**本机交付**　`build_release/assistant-m8` 内两份试用包已完成 ZIP 校验、解压和启动自检。另存 `GAMS-M8-QA.zip` 供复核。

| 文件 | 解压字节数 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M8-x64.zip | 186,731,547 | `91927235b62837b9e796e0786a8f0d95e63eea12ee9b0c5fdba927f57423a641` |
| GAMS-M8-x86.zip | 228,954,654 | `17b1df0bca9a3e21aa8b2a542a6f47c0cd173d871808703d72e73afba2b3d814` |

## 2026-12-14 · M7 本机操作纠错与主动提示

沿用 `03bf5ef` 和当前工作区，保留原有资源浏览器等修改。重跑未通过的 `AssistantQuestions.CoachCorrectsSoloDoorWithoutClearingAValidButton`，复现 4 条失败断言。排查确认普通单击门板后编辑器仍可记住按钮，且共用视图区不能按首个顶视图确定所属文档。修复后提示保留第 3 步和 Ctrl+K，在未修改的内置练习场标出记住的按钮。清除选择后重新取证，暂停清除高亮。助手从当前文档窗口跟随清空选区快捷键。未改动地图选择和连接的实现。

**中文问答**　支持句尾的教学请求、带方向的追问与近期编译问题。补充纠错或取消语气的课程切换保护。M6 的两组各 60 题通过。M7 新题首测 59/60，因“三种”匹配无关教程。先以 `TutorialReading.QuantitiesAloneAreNotMappingTopics` 复现，再过滤数量词，保留有主题的查询。三组回归均通过。新增四种界面译文。

**构建与测试**　M6 旧目录的资源浏览器对象文件与当前构造函数不一致，改用全新的 `build_qa/assistant-m7-x64` 和 `build_qa/assistant-m7-x86`。使用 MSVC 2022、C++20、Ninja、Qt 6、Release，关闭模型与对照视口。布局测试原来只数独立对话框，资源浏览器合并后为 12 个。测试改为同时检查独立窗口下限、四页可见资源浏览器和工具页总数。x64 与 x86 各通过 32 项相关单元和 101 项界面集成测试，关键纠错测试每版额外连跑 5 次全部通过，原有禁用的 FixedRoomTiming 未计入。x64 另通过 2 项专项测试。Vulkan 实测最高卡片 P95 为 12.66 毫秒，计入重绘后点选中位数增加 0.63 毫秒（6.49%）。具体分项与未验证范围见[M7 验收](../qa/assistant-m7.md)。以下命令在配置好对应架构 Qt 的构建环境中复测。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m7-x64').Path
$env:GAMS_ASSISTANT_QA = $b
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams_ui_tests.exe" '--gtest_filter= AssistantAcceptance.M7ChineseRouting:AssistantAcceptance.SameDraftAndUndoWithOrWithoutCoach:AssistantAcceptance.LocalChineseRouting:AssistantAcceptance.FreshChineseRouting:AssistantEvidence.*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorLayoutTest.Language*:LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantQuestions.CoachCorrects*' '--gtest_repeat=5'
```

**本机交付**　复用本机 beta.18 的运行库、工具集和许可，更新程序、手册和试用说明。两包均在 `build_release/assistant-m7` 解压并通过启动自检。另存 `GAMS-M7-QA.zip`。未对外发布，未使用真实地图、启动游戏或调用模型。真人跟练和独立 32 位系统未验证。

| 文件 | 解压字节数 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M7-x64.zip | 186,685,649 | `23beda97251d2d4e1980b2d5313a811294a09e902b264b78cee43e3d3c803010` |
| GAMS-M7-x86.zip | 228,909,268 | `92399f5fbf25823557bf621e840c8e654d2989d1c021b93f251859c011f9b996` |

## 2026-12-14 · 统一资源浏览器并跟随游戏目录

基于 `03bf5ef` 和工作区已有改动，将模型、精灵、声音、天空盒并入「工具 → 资源与预览 → 资源浏览器」。保留独立 WAD 浏览器、工程资源管理器和属性选择器。资源管理器打开 MDL、SPR、WAV 时沿用原有哈希校验并切到对应页签。

`ResourceBrowser::setRoots` 优先使用已应用的 Mod 目录，接着按游戏配置解析主目录和执行文件旁的游戏子目录。工程资源根及已检测到的模型目录可从下拉框切换。浏览器内选择文件夹仅对当前窗口生效。F2 应用游戏路径或配置后同步工作区的地图窗口。换目录保留页签，清空旧选择与预览。文件树和天空盒在显示对应页签时才开始读取目录。

**实测**　MSVC 2022、Qt 6、Ninja Release x64，独立目录 `build_qa/resource-browser`。25 项 GoogleTest 通过。两套合成目录覆盖主目录识别、相对 Mod 路径、已打开窗口更新、取消未应用的输入、多地图同步、目录缺失、四类预览及回切。核对四个页签截图，回归属性选用、资源管理器、WAD、声音与音域预览。主视口日志为 Vulkan · NVIDIA GeForce RTX 5070。未验证真实游戏目录、超大资源库或 x86。未启动游戏或 HLDS。

```powershell
$b = 'build_qa/resource-browser'
cmake --build $b --target gams_ui_tests gams -j 10
$env:QT_QPA_PLATFORM = 'windows'
$env:GAMS_RESOURCE_SCREENSHOTS = (Resolve-Path $b).Path
& "$b/gams_ui_tests.exe" '--gtest_filter=ResourceBrowser.*:AssetBrowser.*:SoundBrowser.*:MdlBrowser.*:Desktop.ToolsMenuOpensIndependentReusableWindows:Desktop.DetectedSteamModelDirectoryFollowsProfileWithoutSavingPaths:Desktop.SwitchProfileLoadsItsToolsAndOnlyCommitsOnApply:EditorLayoutTest.SoundBrowserStagesOnlyTheChosenSoundProperty:EditorLayoutTest.SkyBrowserChecksFacesBeforeStagingWorldName:EditorLayoutTest.SoundRangeFollowsSelectionInAllFourViews:SoundRangeTest.*:WadBrowser.*:EditorLayoutTest.EditingAndBrowserPreferencesRestoreWithoutEditingTheNewMap:EditorLayoutTest.ToolWindowsBelongToTheMapThatOpenedThem:InspectorDesktop.AssetManagerSnapshotFollowsDraftRefreshAndProjectIdentity'
```

## 2026-12-14 · 选中声源时预览覆盖范围

在 `03bf5ef` 和已有工作区改动上增加只读视图辅助线。「视图」菜单和工具栏共用一个默认开启的开关。选中可见声源时，三张正交图显示等比例圆，Vulkan 三维画面上叠加线框球和相机距离。拖动时跟随选区位移。全图播放只给提示，`env_sound` 单独展示房间音效半径。F5 不绘制这些辅助线。

**依据与估算**　通过 `catalog.json` 和 `reading.json` 定位 [TWHL 的 ambient_generic 教程](https://twhl.info/wiki/page/Tutorial:_ambient_generic)，本机原文 SHA-256 为 `27e61d3f7a7cf6d398d14d7f82c60b8e0991a9ccc093db66de3466b7c54cca97`。第 29 行解释全图播放和三档半径。标志优先级与缺省中档按 [Valve SDK 的 CAmbientGeneric::Spawn](https://github.com/ValveSoftware/halflife/blob/master/dlls/sound.cpp#L158-L177)，小、中、大三档采用 [AlliedModders 的 CS 参考值](https://wiki.alliedmods.net/CAmbientGeneric_(CS))，最大音量下约 800、1250、2000 个地图单位。没有测量实际听感、墙体遮挡或模组自定义衰减。

**实测**　独立目录 `build_qa/sound-range/verified`，MSVC 2022、Qt 6、Ninja Release x64。合成地图包含一面隔墙、两个环境声源及一个房间音效区。核对四视图截图、切换与关闭预览、草稿版本不变、三档优先级、全图标识、范围边界、无效半径和二维缩放。三维日志确认 Vulkan · NVIDIA GeForce RTX 5070。以下 13 项测试通过。未启动游戏或 HLDS，未读写真实地图。

```powershell
$b = 'build_qa/sound-range/verified'
cmake --build $b --target gams_ui_tests gams -j 6
$env:QT_QPA_PLATFORM = 'windows'
& "$b/gams_ui_tests.exe" '--gtest_filter=SoundRangeTest.*:SoundBrowser.*:EditorLayoutTest.Sound*:EditorLayoutTest.TargetLinkToggleDrawsGreenInAllFourViews:EditorLayoutTest.MapToolPictogramsRemainDistinctAtToolbarSize:EditorLayoutTest.ClassicCommandBarChangesPixelsVisibilityAndExports:EditorLayoutTest.OrthographicEntityColorsAndNames:EditorLayoutTest.SelectedFgdDoorShowsDirectionUntilItsFgdIsRemoved:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings'
```

## 2026-12-14 · M6 本机分步教学候选版验收

在 `03bf5ef` 和已有 M1～M5 工作区上继续。保留原改动，使用独立 `build_qa/assistant-m6-x64`、`build_qa/assistant-m6-x86`，MSVC 2022、Qt 6、C++20、Ninja Release。关闭 `GAMS_LOCAL_TUTOR_MODEL` 与 `GAMS_VIEWPORT_LAB`。仅合成数据，未运行真实 AI、游戏、HLDS 或改动真实地图。详见[实测、方法和限制](../qa/assistant-m6.md)及[新手试用表](../qa/assistant-first-run.md)。

**变更**　补充教学意图的礼貌用语、常见错字、门板与按钮课程澄清、诊断和步骤追问。合并一次透视点选产生的多次跟练刷新，隐藏的教学窗口跳过排版，仅选区标签变化时保留跟练阅读位置。新增开关对照、中文分流、卡片重绘、内存和 Vulkan 采样。原题从 41/60 到 60/60，未用于调试的第二组首测 54/60。原题与新题的 SHA-256 依次为 `3a420d3dd8086a682abb5fe593bfb3007185b8ad0ab4d77b24901822b7fda4fb` 和 `05c172fe163579e9f35fb6e0821f7f9add25f9f02d0d59007a4bd4b57f5dec14`。

**验证**　两版各通过 31 项单元测试与 98 项界面测试。x64 另通过两项专项测量。提示 P95 最高 12.77 毫秒。开启跟练时点选事件处理中位数由优化前 1.0769 降至 0.4626 毫秒。计入下一次重绘的中位数比关闭时多 7.61%，P95 多 10.14%。首次使用者成功率、真实模型、32 位操作系统均未验证。以下命令用于已配置的对应架构开发环境，切换架构时更换目录和 Qt 路径。

```powershell
$b = (Resolve-Path 'build_qa/assistant-m6-x64').Path
cmake --build $b --target gams gams_ui_tests gams_tests -j 5
$env:GAMS_ASSISTANT_QA = $b
$env:GAMS_GUIDE_CAPTURE = $b
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams_ui_tests.exe" '--gtest_filter= AssistantAcceptance.SameDraftAndUndoWithOrWithoutCoach:AssistantAcceptance.LocalChineseRouting:AssistantAcceptance.FreshChineseRouting:AssistantEvidence.*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorLayoutTest.Language*:LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
```

**本机交付**　`build_release/assistant-m6` 的两份试用包均解压并通过启动自检。另存 `GAMS-M6-QA.zip`，包含两版 GoogleTest XML、中文题组与错题、x64 初测与最终采样和统计脚本。未对外发布。

| 文件 | 解压字节数 | ZIP SHA-256 |
| --- | ---: | --- |
| GAMS-M6-x64.zip | 186,637,220 | `097318e1d74786bc855bc0482ede4028ef6ea0c334116730c6dd51bfe341a64d` |
| GAMS-M6-x86.zip | 228,862,887 | `d15c08ffd0458653c45077d96d00e7ec97d96971d4cc34286a034a2e2265ba36` |

## 2026-12-14 · M5 离线资料预览与模型接口模拟验证

沿用 `03bf5ef`、工作区已有的 M1～M4 以及原有可选适配器。P1 不调用真实 AI。将[请求格式与验证](../../apps/desktop/tutor_request.cpp)、[预览](../../apps/desktop/tutor_preview.cpp)和[可选传输](../../apps/desktop/tutor_model.cpp)分开编译。默认离线包可查看编号资料和实际编码的示例请求，修改本次问题，选择是否附上内置课程名和进度。预览不附加原始草稿、选择编号、日志和对话历史。只有 QA 构建启用传输模块，本轮所有提交测试均注入内存中的 FakeNetwork。

**教学体验**　输入「帮我做个门」先在两节课间澄清，用户点击后才切换。输入「换个说法」「说简单点」可继续问刚才的字段或当前跟练步骤。「接下来怎么做」「点哪里」复用本机提示。字段示例优先解释 speed、target 和 targetname，课件来自现有手册和教学材料。新增五种界面的按钮与提示文案。[使用说明](../../apps/desktop/README.md#m5-资料与请求预览)

**模拟验证**　沿用本机回环地址和一次确认机制。增加请求编号、课程候选范围、意图和引用校验。收到建议后只展示可在「选课」中找到的标题。模拟用例核对预览与实际提交字节相同，检查拒绝、连接失败、取消、超时、重定向、畸形回复、越权动作、旧编号、课程变化和草稿变化。45 秒超时检查定时器配置并在测试中缩短触发时间。未使用真实模型，未提交真实用户问题。

**实测**　独立目录 `build_qa/assistant-m5`，MSVC 2022、C++20、Qt 6、Ninja、x64 Release，`GAMS_VIEWPORT_LAB=OFF`。先启用可选适配器，17 项问答与模拟接口测试通过，另将 4 项接口用例重复 5 轮，全部通过。随后关闭适配器重建，31 项单元与 95 项界面集成测试通过。两种构建有重叠用例，分别统计。Vulkan 识别 NVIDIA GeForce RTX 5070，原有禁用项 FixedRoomTiming 不计入。以下命令在已有配置的 MSVC 构建环境中复测。

```powershell
$b = 'build_qa/assistant-m5'
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_PLUGIN_PATH = (Resolve-Path '.deps/plugins').Path
cmake -S . -B $b -DGAMS_LOCAL_TUTOR_MODEL=ON -DGAMS_VIEWPORT_LAB=OFF
cmake --build $b --target gams_ui_tests -j 7
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantModel.*:AssistantQuestions.*'
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantModel.*:AssistantQuestions.FakeModel*' --gtest_repeat=5
cmake -S . -B $b -DGAMS_LOCAL_TUTOR_MODEL=OFF
cmake --build $b --target gams gams_ui_tests gams_tests -j 7
& "$b/gams_tests.exe" '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& "$b/gams_ui_tests.exe" '--gtest_filter=AssistantEvidence.*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorLayoutTest.Language*:LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
```

**交付**　检查 Ninja 构建清单和 `lib.exe /LIST gams_ui.lib`，保留请求与预览对象，排除 tutor_model.cpp.obj。试用包 `build_release/assistant-m5/GAMS-M5-x64.zip` 复用已校验的 beta.18 便携依赖与许可，编译工具目录 27 个文件逐字节一致。ZIP 为 79,793,729 字节，SHA-256 为 `dc8fa0a1144b4f28efed83b3e26999fc94f1ae08cb129a4b42f7b78983935e07`。解压 456 个文件共 186,634,170 字节，比 M4 多 29,621 字节，低于 200,000,000 字节上限。隔离 Qt 路径后 `gams.exe --smoke-test` 退出码为 0。

**未验证**　真实模型服务兼容性、开放式中文意图识别、解释质量、x86 和性能对照尚未测试。输入筛查只能识别部分敏感文本格式。仅使用合成数据和模拟编译器，未打开实际地图或启动游戏，未对外发布。

## 2026-12-14 · M4 离线问答、字段来源与编译摘要

在 `03bf5ef` 和工作区 M1～M3 基础上扩展[桌面助手](../../apps/desktop/README.md#智能问答)。右侧「快捷提问」可解释所选对象、追问单个字段的来源、检查选区和查看上次 F9。新增手册标题检索及常用问法，教程与本机检查分开呈现。问答不推进课程，不改图，不主动执行编译。

**依据和边界**　按教程目录检索 door、entities 和 errors，用 reading.json 的 URL 和 SHA-256 校验本机缓存。[TWHL Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 第 31、33 行介绍按钮目标和门名，[Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) 第 27、39 行介绍实体类型和属性，[ZHLT 常见编译错误](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) 第 3、13～21 行列举常见编译问题和泄漏。Doors 的目录摘要哈希与本机正文索引哈希不同，核对原文使用与 reading.json 一致的 edbb935e4d43…，未替换资料。以上仅作教学参考。实际判断来自选区编号、草稿版本、原始字段、当前 FGD 定义类和 Inspector 已有索引。静态连接不能证明运行效果。

**诊断范围**　此前读取通用报告，其他检查可覆盖上次 F9。现在 [BuildEvidence](../../apps/desktop/build_evidence.cpp) 按窗口保存一份 F9 输入标识和任务结果。校验文档、版本和地图哈希，派生输入另行标明，错误优先显示，保留首项已有建议。不读取旧报告文件。合成用例验证两个窗口的编译结果互不混用，构建编号来自模拟编译输出目录。另以构造报告覆盖错误、取消、旧记录及仅编译可见对象等分支。草稿未填、空串、显式 0、继承字段和无 FGD 状态均有单独断言。

**实测**　MSVC 2022 x64、C++20、Qt 6、Ninja、Release，`GAMS_LOCAL_TUTOR_MODEL=OFF`、`GAMS_VIEWPORT_LAB=OFF`。选定的 31 项单元和 93 项界面集成测试全部通过。另将 4 项 AssistantEvidence 测试重复 5 轮，均通过。Vulkan 识别 NVIDIA GeForce RTX 5070。原有禁用项 FixedRoomTiming 未计入。

```powershell
cmake --build build_qa/assistant-m4 --target gams gams_ui_tests gams_tests -j 7
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_PLUGIN_PATH = (Resolve-Path '.deps/plugins').Path
& .\build_qa\assistant-m4\gams_tests.exe '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& .\build_qa\assistant-m4\gams_ui_tests.exe '--gtest_filter=AssistantEvidence.*' --gtest_repeat=5
& .\build_qa\assistant-m4\gams_ui_tests.exe '--gtest_filter=AssistantEvidence.*:EditorLayoutTest.MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow:EditorLayoutTest.Language*:LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
```

**交付**　`build_release/assistant-m4/GAMS-M4-x64.zip` 沿用已校验的 beta.18 便携包依赖和许可，27 个编译工具文件逐字节一致。ZIP 为 79,779,297 字节，SHA-256 为 `a8bdc232931c2a9638d6f15c3a1e33c342fee673f3401632af6de2c936a1b31b`。实测解压 456 个文件共 186,604,549 字节，比 M3 多 38,666 字节，低于十进制 200 MB。解压目录隔离 Qt 路径运行 `gams.exe --smoke-test` 返回 0。

**未验证**　未运行真实地图、外部 GoldSrc 编译器、游戏或模型。未测 x86、帧率变化或开放式问答准确率。仅本地试用，未对外发布。

## 2026-12-14 · M3 制图跟练、定位与暂停恢复

沿用工作区的 M1 / M2 和 beta.18 基线。新增[课程清单](../../resources/guidance/courses.json)和 [LessonFocus](../../apps/desktop/lesson_focus.cpp)。助手可左右停靠和浮动，从画方块、绑定滑动门到按钮连接逐课跟练，另保留点光源课。只有草稿检查通过才开放下一课。点「我卡住了」后提示跟随实际操作和改键，控件边框可穿透点击。切图暂停原课，回到原图可继续。详见[跟练说明](../../apps/desktop/README.md#互动跟练)。

**依据**　检索本地教程目录的 door、entities，按 reading.json 的网址和 SHA-256 核对缓存原文。[TWHL Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 第 13、31、33 行讲门与按钮的命名和指向，[Hammer Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) 第 9、13、29～41 行讲固体实体的创建。实际提示依据 GAMS 当前命令、草稿和角色编号。合成练习中顶视图沿用原投影，先圈按钮，再圈门板。普通草稿只圈已确认的对象。静态连接和 F5 试门反馈分开记录。

**复现与修复**　新增用例 `LessonFocus.DockMovesKeepsDraftInputAndAdvancesOnlyAfterRealEdits` 复现跟练中将面板移到左侧后关闭窗口时崩溃（0xc0000005）。隐藏窗口时 `MapEditor::hideEvent` 触发 `DoorLesson::suspend`，暂停信号让 `AssistantQuestions::sync` 读取已经析构的草稿。隐藏时用 `QSignalBlocker` 阻止这次回调，继续时重新核对草稿。

**实测**　独立目录 `build_qa/assistant-m3`，MSVC 2022 x64、C++20、Qt 6、Ninja、Release，`GAMS_LOCAL_TUTOR_MODEL=OFF`、`GAMS_VIEWPORT_LAB=OFF`。31 项单元测试和 83 项界面集成测试通过。另将 5 项跟练用例连续跑 5 轮，全部通过。Vulkan 实测设备为 NVIDIA GeForce RTX 5070。原有禁用项 FixedRoomTiming 未计入。

```powershell
cmake --build build_qa/assistant-m3 --target gams gams_ui_tests gams_tests -j 7
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_PLUGIN_PATH = (Resolve-Path '.deps/plugins').Path
& .\build_qa\assistant-m3\gams_tests.exe '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& .\build_qa\assistant-m3\gams_ui_tests.exe '--gtest_filter=LessonFocus.*:AssistantQuestions.InlinePractice*' --gtest_repeat=5
& .\build_qa\assistant-m3\gams_ui_tests.exe '--gtest_filter=LessonFocus.*:DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout'
```

**便携包**　`build_release/assistant-m3/GAMS-M3-x64.zip` 为本地试用包。沿用已校验的 beta.18 x64 依赖，工具集 27 个文件逐字节一致。ZIP 共 79,762,372 字节，SHA-256 为 `4ccfc3d9c22532f8653d09ee644af196fdff76ab0c36cb2c51fd70124695d802`。解压到空目录后 456 个文件合计 186,565,883 字节，较 M1 / M2 增加 37,926 字节，低于 200,000,000 字节。清除 Qt 路径依赖后，解压目录的 `gams.exe --smoke-test` 退出码为 0。

**未验证**　仅使用合成数据，未调用模型、打开真实地图或启动游戏。没有测试 x86、其他显卡和帧率变化。试用包未对外发布。

## 2026-12-14 · M1 / M2 本机操作识别和按钮连接跟练

基于 `03bf5ef` 及工作区已有的右侧问答、互动跟练、练习图和连接预览。新增 [gams_guidance](../../services/guidance/README.md)，按文档和窗口记录最近 20 条操作，核对草稿版本、绑定、选取顺序、命令和撤销重做结果。原有操作统计保留。轻量构建关闭模型适配器。现有的[教学方案](../roadmap/assistant-v1.md)包含后续阶段，本次先实现本地识别和跟练。

**复现与修复**　同一合成练习中，旧界面在反向选择时仅提示清空，撤销连接时未说明对象仍在。新增两条断言在改动前失败。现在按用户分次选择的顺序纠错，用连接计划与当前字段复核结果。框选不推断先后，取消选择不撤销进度。测试还发现迟到的连接结果可能被记在撤销之后，现已拒绝这种结果。

**实测**　独立目录 `build_qa/assistant-m12`，MSVC 2022 x64、Qt 6、Ninja、Release，`GAMS_LOCAL_TUTOR_MODEL=OFF`、`GAMS_VIEWPORT_LAB=OFF`。下列合成回归 31 + 72 项通过。Vulkan 识别 NVIDIA GeForce RTX 5070。原有 FixedRoomTiming 用例禁用，未计入通过数。

```powershell
cmake --build build_qa/assistant-m12 --target gams gams_tests gams_ui_tests -j 6
$env:PATH = (Resolve-Path '.deps/bin').Path + ';' + $env:PATH
$env:QT_PLUGIN_PATH = (Resolve-Path '.deps/plugins').Path
& .\build_qa\assistant-m12\gams_tests.exe '--gtest_filter=Guidance*.*:AiBroker.*:Inspector.*:InspectorTools.*:Explanation.*:TutorialReading.*'
& .\build_qa\assistant-m12\gams_ui_tests.exe '--gtest_filter=DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*'
```

**便携包**　沿用已校验的 beta.18 x64 ZIP 中的运行库、许可与工具，打入新构建的主程序、MCP、对应手册和试用说明。工具目录 27 个文件逐字节一致。原包解压 185,822,725 字节，本轮 456 个文件共 186,527,957 字节，低于 200,000,000 字节上限。差值包含工作区其他尚未发布的功能。ZIP 为 79,749,625 字节，SHA-256 为 `7f8b447a060c6c0d03443eb80618bda5eca68c6f1ecec37ef499ccc974ee90cd`。解压后隔离 Qt 环境运行 `gams.exe --smoke-test` 退出码 0。

**未验证**　未测 x86、真实地图、游戏运行、模型问答和性能收益。未对外发布。试用程序保留 beta.18 的版本号。

## 2026-12-14 · 编辑器右侧 AI 助手对话

将智能问答从独立窗口移入每个地图窗口右侧的 `QDockWidget`，在布局初始化前加入。对象属性和纹理仍在原来的工作区内。底部输入框接受回车，问题与回答从上往下排列，可以回看最近八轮。选中实体时使用已有百科介绍，跟练时同步任务和暂停状态。普通问答只读取本机资料，模型补充仍需预览和单次确认。

**检查中发现**　在合成练习场里，选中按钮后追问「target 是什么意思？」会收到类名不受支持的提示。原因是 FGD 的 Target 基类被当作实体。问答现在只把可放置的 FGD 类作为实体候选。用带 Target 基类的最小 FGD 和练习场分别检查追问能否给出字段含义和草稿原值。另将问答的强制刷新移到 FGD 更新处，避免打开百科就清空对话。

**实测**　Windows x64、MSVC 2022、Qt 6 Widgets、Release。合成工作区在 1440×900 和 1110×730 下显示右侧对话和对象属性，回车、发送、关闭再打开、连续追问、切图清空、暂停和结束跟练均通过。练习场选中按钮后，追问 target 显示草稿未填写及字段含义，修订号未改变。共 16 组 78 项通过，原有 FixedRoomTiming 用例禁用。Vulkan 设备为 NVIDIA GeForce RTX 5070。启动烟测退出码 0。Qt 部署工具仍提示缺少 .deps/translations/catalogs.json，应用内五种语言用例通过。

```powershell
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
$env:GAMS_GUIDE_CAPTURE = "$pwd\build_qa\entity-guide"
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*:EditorLayoutTest.NormalCloseRestoresLastLayoutAndPreservesExplicitDefault:EditorLayoutTest.DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor:EditorLayoutTest.IndependentWindowsAndPanelPositionsSurviveRestart:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.FullscreenShortcutFollowsLoadedAndResetLayout
build_qa/entity-guide/Release/gams.exe --smoke-test
```

**未验证**　模型适配器仅使用模拟回复，未调用真实模型。未加载真实地图、启动游戏或发布到 GitHub。没有估算性能收益。

## 2026-12-14 · 第五阶段带我排查与连接预览

在「检查按钮与门」和「智能问答」的门诊断中增加「带我排查」。仅当静态检查已匹配且关联对象唯一时，才填入另一端。相似名字仍须自己选择。互动跟练的指定模式按文档与实体 ID 保留两端，定位前检查版本和漫游状态。当前选区不对应指定的两个对象时，不提示连接其他对象。暂停、换图和撤销绑定时不使用旧的定位结果。

**教程与实际检查**　从 catalog.json 的 door 条目读取 [TWHL Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 的 URL，按 reading.json 的 SHA-256 校验本机原文，阅读按钮目标与门名段落。教程说明二者的关系。实际值来自当前草稿，使用 GAMS 手册中的 Ctrl+K 和 Alt+Enter。提取只读 `DoorConnection::plan`，复用编辑器的命名、字段 ID 和冲突判断。跟练只显示计划，用户在编辑器操作时重新计算。预览不表示写入或运动已成功。

**实测**　Windows x64、MSVC 2022、Qt 6 Widgets、Release。合成草稿预占 door_1、door_2、door_3 后，预览和原有命令都选择 door_4，字段 ID 保留。另用合成练习场点选两端并按 Ctrl+K，得到 door_1，修订号只增加一次。最初脚本误以为撤销后仍有有序选区。核对既有撤销行为后，脚本检查两个指定 ID 保留、连接命令不可用、进度回到 2/4、重做恢复 4/4。最后 15 组 69 项通过，包含 8 项新增排查测试。Vulkan 识别 NVIDIA GeForce RTX 5070，原有 FixedRoomTiming 计时用例禁用。启动烟测退出码 0。

```powershell
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=DoorGuidance*.*:TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*
build_qa/entity-guide/Release/gams.exe --smoke-test
```

**未验证**　仅覆盖按钮直连滑动门的指定教学。未使用真实地图、模型、游戏或 HLDS，未测 x86 和大型草稿性能，无性能估算。Qt 部署仍报告缺少 `.deps/translations/catalogs.json`。项目五语言预览测试和四份翻译表的新增键、占位符检查通过。

## 2026-12-14 · 第四阶段制图助手与问题定位

新增按需打开的 `TutorPanel`。每个编辑器在自己的视口布局内停靠，允许浮动。将实体百科、互动跟练、智能问答和检查集中到一个入口。读取草稿时只按用户点击执行检查，定位前再次核对文档、版本、漫游状态、实体 ID 和选区范围。定位使用原有的显示、选择与居中操作。关闭或切图清空面板。问答里的检查入口保留未变更上下文的对话。

**检查依据**　从 catalog.json 检索 `door` 和 `entities`，按 reading.json 中的 URL 和 SHA-256 校验本机正文。阅读 TWHL [Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 中按钮目标与门名的段落，以及 Hammer [Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) 中点实体与固体实体的区别。这些资料提供教学背景。当前连接的判断以草稿的字段原值、固体归属和唯一性为准。

`tutor_checks.cpp` 供整图检查与问答共用。一次索引收集所有目标名、有效按钮和滑动门。只有按原文精确匹配才计入直连。大小写或首尾空格不同的名字只在候选门唯一时提示定位。选区检查沿用 Inspector，按字段、静态引用与资源索引显示结果。没有索引、旧版本或历史构建都不能证明文件缺失。整图检查与选区检查的范围各自标明，未读取新资源文件。

**实测**　MSVC 2022、Windows x64 Release、Qt 6 Widgets，独立工作区 `build_qa/entity-guide`。合成回归 13 组共 61 项通过，其中制图助手新增 9 项。覆盖重名、重复键、近似名字、选区范围、资源记录、修改后拒绝旧定位、真实控件定位两端、撤销重做、切图收起浮动面板、五语言与文本转义。Vulkan 识别为 NVIDIA GeForce RTX 5070。原有 FixedRoomTiming 用例禁用。启动烟测退出码 0。

```powershell
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=TutorPanel*.*:InspectorDesktop.*:AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*
build_qa/entity-guide/Release/gams.exe --smoke-test
```

**未验证**　未运行真实模型、真实地图、游戏或 HLDS。未测 x86、新手试用与大型草稿性能，无性能估算。Qt 部署工具仍报告缺少自带翻译目录文件，项目的四份翻译表通过解析、重复键与新增占位符检查。

## 2026-12-14 · 第三阶段智能问答本地试用

`AssistantQuestions` 从帮助、单实体右键菜单、百科和跟练进入。每次提问在主线程读取当前文档、草稿版本、选区、FGD、跟练提示或当前报告中的编译问题。仅在查询直连门时遍历目标名。其他制图主题将问题和语言的副本交给后台教程检索。切换地图、重置对话或上下文改变后，原来的请求失效。最多保留八轮，不写入项目或用户设置。

`tutorial_answer.cpp` 区分本机证据和教学说明。参考 TWHL 的 [Doors](https://twhl.info/wiki/page/Tutorial:_Doors)、[The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) 和 Hammer 的 [Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm)。在 catalog.json 按主题查 URL，用 reading.json 指定的 SHA-256 核对本机原文，阅读按钮目标、点光源与实体分类段落。教程中的 hall_door 是示例。合成草稿独立核对目标名大小写、重复键、重名和固体，按钮与门匹配只建议再进 F5 验证。

默认 P1 构建不编入模型适配器。独立 QA 构建可开启 `GAMS_LOCAL_TUTOR_MODEL`。适配器只在用户确认预览后向固定回环地址发送本次问题与编号教材，45 秒超时。取消、响应超限、重定向、未知引用或多余操作字段均不替换本机回答。回复按纯文本显示，没有编辑器命令通道。自动化测试通过模拟 QNetworkReply 返回数据，未向实际推理服务发请求。

**实测**　Windows x64、MSVC 2022 Release、Qt 6 Widgets。关闭模型开关时先通过 5 项问答测试。开启后补测五语言示例和切换地图，在 10 组中通过 50 项，含 9 项问答用例及原有百科、跟练、实体连接、F5、布局和视口回归。Vulkan 识别为 NVIDIA GeForce RTX 5070。原有 FixedRoomTiming 禁用。烟测退出码 0。以下命令在已配置依赖的构建目录上复测。

```powershell
cmake -S . -B build_qa/entity-guide -DGAMS_LOCAL_TUTOR_MODEL=ON
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=AssistantQuestions.*:DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*
build_qa/entity-guide/Release/gams.exe --smoke-test
```

**未验证**　未运行真实模型、游戏、HLDS 或真实地图，未评估模型回答质量、x86 或性能收益。部署工具仍提示缺少 Qt 自带的翻译目录文件 `.deps/translations/catalogs.json`，应用自带的五语言问答示例已单独验证。本轮没有估算数据。

## 2026-12-14 · 第二阶段补全基础课与 F5 跟练

从「帮助 → 互动跟练」或实体百科切换四节离线课。完成方块和绑定后可以直接继续下一课。创建方块只在原有创建命令成功并确认新增一块方块后记录草稿摘要，取消虚线预览不算完成。新草稿、切课、选择不支持的形状、撤销和重做均按当前文档复核。点光源检查类、固体归属和唯一的三维有限坐标值。辅助提示按课程步骤解释操作，相关控件可见时就地提示。

新增独立合成练习场 `resources/tutorials/door-walk.map`，含地面、门洞、条纹按钮、未连接的滑动门和出生点。保留原来的两块固体练习图。F5 提示读取 WalkControls 的使用键。离开时只记录用户选择的观察结果。更换文档、按钮、门或草稿版本后旧结果失效。课程不写入草稿、不代按按键、不调用模型。

**资料与验证**　按目录 URL 查 `reading.json`，用 SHA-256 匹配本机正文。阅读 [Creating Entities](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) 中的点实体与固体实体说明、[Doors](https://twhl.info/wiki/page/Tutorial:_Doors) 中的按钮触发段落和 [The Complete Guide to Lighting](https://twhl.info/wiki/page/Tutorial:_The_Complete_Guide_to_Lighting) 第 1.1 节。课程操作按 GAMS 当前手册与编辑器动作核实。教程建议、草稿中的属性、用户的 F5 观察各自独立。

**实测**　MSVC 2022 x64 Release、Qt 6 Widgets、Windows 原生窗口，Vulkan 识别为 NVIDIA GeForce RTX 5070。练习场测试在顶视图点选、Ctrl 加选并用 Ctrl+K 连接，用自定义 F 键试门，检查开门前后画面。另在同一合成草稿的 WalkEntities 中验证，门洞中心起初被挡，触发后推进 24 次、每次 0.05 秒，门洞中心可以通行。F5 前后草稿原文和版本不变。两种用户反馈分支均经测试，撤销后不沿用旧报告。

```powershell
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
$env:QT_QPA_PLATFORM = 'windows'
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=DoorLesson.*:WalkEntities.ButtonMovesBothPanelsAndTheirCollisionWithoutEditing:WalkEntities.WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor:WalkEntities.F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*
build_qa/entity-guide/Release/gams.exe --smoke-test
```

41 项通过，其中跟练 6 项。原有计时用例默认禁用，烟测退出码 0。项目语言资源包含全部新增提示，Qt 部署工具仍提示其自带翻译目录缺少 catalogs.json。

**范围限制**　本轮未测试真实地图、地图编译、游戏、服务器或灯光烘焙，未估算性能收益。方块课严格核对创建成功后的草稿摘要，后续其他修改也可能让该课要求重新确认。练习场是编辑器漫游样例，不是可发布的完整地图。

## 2026-12-14 · 第二阶段第一课，按钮控制滑动门

从实体百科和帮助菜单打开 `DoorLesson`。以用户点选的实体 ID 记录按钮与门，按当前文档和版本复核类型、固体、选区方向、可用命令及目标名。手动绑定、撤销与重做后重新判断。目标唯一性按草稿版本与名称缓存。切换地图隐藏旧课程。练习副本用内置 `button-door.map` 和项目原有合成 `workshop.wad`，单独打开，保留原作品和新建工程使用的空白模板。

**依据**　按 `catalog.json` 的 door 条目找到 [TWHL Doors](https://twhl.info/wiki/page/Tutorial:_Doors)，经 `reading.json` 验证本机正文 SHA-256 为 `edbb935e4d434eb20f17848fdb154d464d55963975ef0d996ecfac77824d3279`。阅读 “Opening doors with a button” 段，采用按钮目标指向门名的做法。选择、清空、绑定与连接快捷键以 GAMS 手册及 MapEditor 实现为准。静态验收按草稿实际字段与 DoorConnection 的精确名称规则进行，无模型调用。

**实测**　独立 `build_qa/entity-guide`，Windows x64、MSVC 2022 Release、Qt 6 Widgets。多文档测试限定在练习窗口的顶视图，修正了误点旧窗口的问题。反序多选时再次单击可能保留多选，提示先按 Ctrl+Q。验证 Ctrl+T、Ctrl+K、旧目标替换提示、重复字段、重名、空白名称、暂停与预览取消、五语言提示、撤销重做和原文档不变。合成样例得到 `target = door_1` 和 `targetname = door_1`。以下 36 项通过，含 4 项跟练用例。原有一个计时用例禁用。Vulkan 识别为 NVIDIA GeForce RTX 5070。烟测退出码 0。

```powershell
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
$env:QT_QPA_PLATFORM = 'windows'
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=DoorLesson.*:EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*
build_qa/entity-guide/Release/gams.exe --smoke-test
```

**未验证**　未用真实地图，未启动游戏、服务器或编译练习图。4/4 仅确认直接连接。未验证开门运动或估算性能收益。部署工具报告本机 Qt 缺少 `.deps/translations/catalogs.json`，Qt 自带翻译未打包。课程使用 GAMS 自己的语言资源。

## 2026-12-14 · 本地试用的离线实体百科

基于 `03bf5ef` 及未提交的工作区改动。在帮助菜单、当前选择和实体右键菜单加入只读百科。窗口显示时从同一文档的选区提取原始字段和固体数，切换地图隐藏旧窗口。例子按实体类绑定内置目录中的 10 篇教程，覆盖 11 个类。其余类显示当前 FGD 能提供的定义。无模型调用、无地图写入、无外部发布。

教程依据为 TWHL 的 Doors、Ladder Tutorial、Multi_manager、Multisource、The Complete Guide to Lighting、ambient_generic，以及 The303 的 Creating Scrolling Textures、Creating Skies、GoldSrc Sprite Tutorial 和 GoldSrc func_vehicle。按目录 URL 查 reading.json，核对本机正文 SHA-256 并阅读相关段落。GAMS 快捷键按对象手册和编辑器代码核对。运行时只展示目录中的本地化摘要与出处。教程示例不参与草稿判定。

**实测**　独立目录 `build_qa/entity-guide`，MSVC 2022 x64 Release、Qt 6 Widgets、Windows 原生窗口。新增用例暴露了未收录类搜索无结果时仍显示旧字段的问题。修复后以下 32 项合成测试全部通过，含 5 项百科测试，另有一个原有计时用例默认禁用。Vulkan 回归识别到 NVIDIA GeForce RTX 5070。主程序启动烟测退出码为 0。

```powershell
cmake --build build_qa/entity-guide --config Release --target gams_ui_tests gams --parallel 3
$env:QT_QPA_PLATFORM = 'windows'
build_qa/entity-guide/Release/gams_ui_tests.exe --gtest_filter=EntityGuide.*:EntityLink.*:StudioDesktop.*:LocalizedLayout.*:VulkanReadback.*:VulkanLifetime.*:PointPicking.*
build_qa/entity-guide/Release/gams.exe --smoke-test
```

**未验证**　未在真实地图、游戏或服务器运行。五种语言均检查了教程内容是否载入，未逐条审校各游戏 FGD 翻译。未测性能收益。交互课程进度、自由问答仍属后续计划。

## 2026-12-14 · 系统信息、手动诊断和异常退出报告

在 `03bf5ef` 和原工作区改动上，新增本地系统信息、只读 JSON 预览、复制与导出，保留 GitHub 和邮件模板。Windows 主程序以独占标记区分多实例，正常退出删除标记，异常时尽量写入异常码。下次启动仅提示，不上传。勾选后附带当前硬件，无法据此还原崩溃前的设备状态。帮助菜单、弹窗和手册同步五种语言。

用户选择中国大陆后才可发送到 [HTTPS 收件箱](../../services/feedback/README.md)。其他地区打开 GitHub 草稿。确认选择采用用户声明，不查询地理位置。保留约 30 天、最多 10000 条。独立 nginx 站点、动态用户和 SQLite 私有目录部署在 114.55.10.104，保持原 HTTP 更新站点。部署前后 `latest.json` 的 SHA-256 同为 `cfbc6fa55253cc45bac134ec5a07708ae3a1e359a09d70631086840c66438115`。

**实测**　Windows x64、MSVC 2022 Release、Qt 6.8.1，使用 `build_qa/editor`。命令在已配置 Qt 和 CMake 的环境运行。

```powershell
cmake --build build_qa/editor --config Release --target gams gams_ui_tests gams_update_tests --parallel 6
build_qa/editor/Release/gams_ui_tests.exe '--gtest_filter=Diagnostics.*:EditorHelp.Feedback*:EditorLayoutTest.LanguageResourcesHaveMatching*:VulkanReadback.*:VulkanLifetime.*:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings'
build_qa/editor/Release/gams_update_tests.exe
ctest --test-dir build_qa/editor -C Release -R '^(feedback_receiver|desktop_start)$' --output-on-failure
```

界面、语言、主视口 Vulkan 和报告 13 项通过，原有固定房间计时用例仍禁用。更新 13 项通过。两项 CTest 通过，包含 3 项 Python 回环测试和桌面启动。Windows 原生截图核对系统信息与退出提示。Qt 部署工具提示缺少自身翻译资源，应用内五份词典键与占位符检查通过。

**联网实测**　只使用合成字段。拒收无地区标记的请求。系统代理下连接被关闭，显式选择直连后 Qt Schannel 成功。带虚构设备的请求收到 201。独立 QA 进程模拟异常回调并中断，重启后通过对话框直连提交，不含设备字段。逐条核对两条记录后已清理。GitHub 草稿在本地拦截，核对地址与正文，没有公开发布。

**限制**　未验证 x86、全部代理和浏览器、真实驱动崩溃或强制断电，未对公网服务压测。异常处理器无法覆盖启动标记之前或未传递到处理器的异常。未发布新版客户端或改动签名更新清单。未启动游戏或 HLDS。

## 2026-12-13 · beta.18 三语窗口排版与便携包

以 `be96975` 为基线，在 `build_qa/trilang` 和 `build_release/publish-beta18` 使用 MSVC 2022 Release 构建。两种架构的主视口均使用 Vulkan。用合成房间检查了编辑器、独立工具窗口、设置页、F1 手册、F9 普通和专家模式、属性与检查对话框。窗口过窄时，工具页保留滚动条，手册改用章节列表。二维视图先为所选实体预留名称位置，再排其他名称。四个候选位置均被占用时，暂时不绘制该名称。

**排版实测**　Windows x64 的 100% 缩放下，俄语 F2 游戏数据页原先需向右滚动 119 个逻辑像素才能看全，修复后无需横向滚动。俄语编译历史和 BSP 检查器原先最窄分别为 1,211 和 1,091，修复后在 960 宽的窗口中均可完整显示按钮。模型绘制负载表第一列原宽 27，低于标题所需的 54，长表头换行后第一列约 320。语言切换时重新计算主题框的宽度。

**测试**　运行 `gams_ui_tests --gtest_filter=LocalizedLayout.*`，分别将 `QT_SCALE_FACTOR` 设为 1、1.25、1.5。两个架构共六轮，每轮记录 221 个页面状态，均通过。记录数包含三种语言、页签、工具模式及切换语言后的重复访问。自动测量控件尺寸、表头和同级控件交叠，并人工复查重点截图。额外的 Qt 离屏宽字体回归通过。

**发布检查**　[两个 ZIP 的大小和 SHA-256](../../services/updates/README.md#现有发布流程)。沿用对应架构 beta.17 的编译工具并逐文件校验，验证 ZIP 完整性、PE 架构、解压启动、合成 RMF 导入、MCP 标准输入输出和本地 HTTP 通信。x64 的 SDHLT、HLTools 及 x86 的 SDHLT 都通过合成房间的 CSG、BSP、VIS、RAD 四阶段检查。在解压副本中运行 `gams_ui_tests` 定向回归和 `gams_update_tests`，x64 通过 190 + 13 项，x86 通过 189 + 13 项。x86 未检测到 Vulkan 光线查询设备，跳过 1 项相关测试。两个架构均保持固定房间计时用例默认关闭。

**未验证**　x86 通过 WoW64 运行，未在原生 32 位 Windows 上测试。没有穷举所有字体、第三方 FGD、系统文件选择器和动态错误弹窗，未打开真实地图或启动游戏。未调整独立的签名更新服务。

## 2026-12-13 · 中英俄界面与使用手册校对

以 `7ef1e82` 为基线，逐条比对 2,181 条中文键及英俄译文。草稿状态与删除按钮分开后每份词典有 2,182 条。修正镜像、雕刻、声音播放、实体报告、底图方向和 NULL 作用范围等文字。日、韩词典同步更新共用键。三语 README 和每种语言的 8 章手册同步说明 F9 编译步骤、顶点对接、测距与编译诊断。带游戏标记的 F5 按钮仅在相应开发版中提供。

**实测**　在 `build_qa/trilang` 用 MSVC 2022 Release 和 Qt 离屏平台测试合成数据。新增的草稿状态回归在旧译文上失败，更新后通过。运行 `gams_ui_tests` 的语言、手册、底图、草稿、贴图与资源浏览器等定向用例 36 项，以及 `gams_tests --gtest_filter=Qa.*` 的 17 项用例，全部通过。beta.17 两包 SHA-256 与发布记录一致，按 ZIP 目录汇总解压后文件大小，x64 约 177.0 MiB，x86 约 217.3 MiB。

**未验证**　未逐窗检查不同字体和显示缩放下的排版，未打开真实地图或启动游戏。未重新发布便携包。

## 2026-12-13 · F5 按钮直接显示 CS 或 Half-Life

工具栏在「行走预览 F5」和「结束行走 F5」后显示当前移动规则。应用游戏配置或切换界面语言时同步更新按钮，悬停仍可查看速度上限。

**实测**　[5 项合成测试](../../build_qa/editor/f5-button.xml)及 `desktop_start` 通过。在 1240 × 800 的测试窗口中核对 Half-Life 标签可见且按钮宽度足够，验证 CS 与 Half-Life 来回切换、进入和退出行走、界面语言切换、速度读数和 Vulkan 回读。未逐一验证其他窗口尺寸和系统缩放比例。

## 2026-12-13 · F5 随游戏配置选择移动规则

CS 系列沿用 CS 1.6 的移动、速度档位和旧设置。其他游戏默认使用 Half-Life。F2 分别保存两套速度，F5 按钮悬停显示当前规则和速度。切换到另一套规则时结束正在进行的试走，下次 F5 按新规则进入。

Half-Life 的站立视角、蹲伏过渡和高速起跳限制参考 [Valve 的共享移动代码](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c)，慢走参考 [客户端输入](https://github.com/ValveSoftware/halflife/blob/master/cl_dll/input.cpp)。先将每轴 400 乘以 0.3，再限制合成速度。预览默认上限选用 320 u/s，另提供 270 u/s，取值参考 [Half-Life Featureful SDK 速度说明](https://freeslave.github.io/halflife-featureful/docs/entity-guide/player/#maximum-speed)。预览不读取服务器设置。

**实测**　修复前在临时配置把 CS 设成 230，Half-Life、Sven Co-op 和自定义模组都读到 230。修复后默认读到 320，切回 CS 仍为 230。合成地板上 Half-Life 直行慢走为 120 u/s，站立眼高相对身体中心为 28 u，连续两跳起跳垂直速度相同。CS 旧轨迹回放 1,900 帧，最大位置和速度误差分别为 0.000122 u、0.000137 u/s。

MSVC 2022 Release 构建。运行 `gams_ui_tests.exe --gtest_filter=EditorWalkControls.*:WalkEntities.*:EditorLayoutTest.*Walk*:EditorLayoutTest.*Wheel*:VulkanReadback.*:VulkanLifetime.*`，[88 项合成回归](../../build_qa/editor/f5-profiles.xml)通过。补充飞行切换和读点断言后重测通过。`ctest --test-dir build_qa/editor -C Release -R ^desktop_start$` 通过。

**环境差异**　[额外配置测试](../../build_qa/editor/f5-profiles-ui.xml)中，`Desktop.ConfigurationPagesAndApplyCancel` 在带编译器 FGD 的目录中读到 14 个点实体，测试预期 2 个。将改动前的同日测试程序放到同一目录也得到 [14 个](../../build_qa/f5-profile-probe/before.xml)。新版在仅有测试用 FGD 的[隔离目录](../../build_qa/f5-profile-probe/isolated.xml)通过。保留原断言。

**未验证**　没有运行游戏或 HLDS，未对照 Half-Life 引擎逐帧轨迹、真实地图及模组自定义移动规则。

## 2026-12-13 · 内置 AI 助手第一版方案

新增[分步教学开发方案](../roadmap/assistant-v1.md)，整理选区、草稿版本、实体绑定和连接的检查方法。核对 TWHL《Doors》本机原文、GAMS 手册及编辑器代码。只更新文档，未接入模型或修改编辑器。

**实测**　已有 `build_qa/editor/Release` 中 28 项基础测试与 2 项合成实体连接测试通过。测试命令见方案末节。课程交互、模型准确率、Vulkan 视口影响及新手完成时间均待验证。

## 2026-12-13 · beta.17 自动更新

GitHub 发布后，将同一份 x64 包推送到自动更新服务器。公网清单签名验证通过，软件序号由 16 变为 17，编译器条目保持不变。

**实测**　在隔离配置下按 beta.13 至 beta.16 的发布序号分别构建更新模块，这四版和 beta.17 的更新界面、清单解析与安装脚本源码相同。直连时四版均自动提示新版，手动检查也通过。beta.16 模块从公网下载并校验 ZIP，显示重启安装按钮。用四个标签中的原版安装脚本将这份 ZIP 分别装到对应的旧版便携副本中。升级前后启动自检通过，逐份核对 432 个包内文件和额外的合成 MAP，内容全部一致。beta.17 手动检查显示已是当前版本。x86 beta.13 提示手动下载，没有提供 x64 安装按钮。

**限制**　本机启用系统代理时，默认网络设置下出现间歇性检查超时和下载失败，未确定原因。检测与安装分段验证，未在日常安装中操作重启。测试记录在 `build_qa/auto-beta17`。

## 2026-12-13 · Windows x64 和 x86 beta.17

基于 `fed3a46`，发布序号从 16 调至 17。更新中文发行说明和中、英、俄文下载入口。沿用 GitHub 版本标签 `v0.1.0-beta.17`，两个便携包使用同一份代码和更新日志。GitHub 发布时尚未更新独立的签名服务器，后续推送见上节。[包大小和 SHA-256](../../services/updates/README.md#现有发布流程)

**构建**　MSVC 2022 Release，x64 使用 `build_release`，x86 使用 `build_release/publish-beta17-dec13/x86-build`。x86 首次复用 beta.13 构建目录时出现旧版 `MapEditor::setSelection` 链接错误，改用全新构建目录后通过。两版均使用正式 Vulkan 视口。以各自上一版的 ZIP 为依赖来源，核对摘要后保留原有工具组。x64 沿用 beta.16 的 SDHLT 和 HLTools，x86 沿用 beta.13 的 SDHLT。未下载或替换编译器。

**便携包**　实测 ZIP 完整性，检查编辑器、MCP、导入器及 Qt 关键文件的 PE 架构。在独立解压副本中验证启动、合成 RMF 导入、标准输入输出与 HTTP MCP。随包的三组编译工具分别完整编译合成房间，均无警告。x64 使用 beta.16 原版安装脚本更新临时副本，核对了全部 432 个文件和额外的合成 MAP。x86 在 Windows 10 x64 的 WoW64 环境验证。前述 205 张合成图的双编译器统计来自 x64 回归，未在原生 32 位 Windows 上重复。

**测试说明**　两个架构的更新测试各通过 13 项。x64 首轮桌面测试进程在资源浏览用例中异常退出，单独重复该组 3 次均通过，原因尚未确认。两版并行跑桌面测试时有窗口操作超时，改为串行执行后，x64 桌面测试通过 196 项，x86 桌面测试通过 195 项，未检测到支持 Vulkan 光线查询的设备，跳过 1 项。两版均未启用固定房间计时测试。两版的雕刻集成测试均调用本机 x64 SDHLT，随包 x86 SDHLT 另用合成房间验证。构建日志仍有变量遮蔽、整数转换等警告，x64 的 Qt 部署提示缺少 `.deps/translations/catalogs.json`。未验证真实地图、游戏运行或独立更新服务器推送。

## 2026-12-13 · 岩石连续雕刻的薄斜面与裁剪顺序

**实测结论**　与上轮 `carve-facet-1213/final` 的同一批 205 张合成图相比，6 张岩石图减少了编译器警告，无新增双编译器零警告地图。24 张岩石图仍只有 `rocks-20` 双端日志清零，它仍有 4 个小笔刷，两端各有 12 条非预设未配对边、4 个面几何问题。其余 23 张中，`rocks-02`、`rocks-18` 仅 HLTools 报警。205 张图中，116 张两端编译日志均无警告，其中 92 张也通过附加检查，24 张仅附加检查有问题。其余 89 张有编译警告。

| 范围及编译器 | 日志有警告的图数 | 非法笔刷 | 空间冲突 | 非预设未配对边 | 面几何问题 |
|---|---|---|---|---|---|
| 24 张岩石图 · SDHLT 1.2.0 x64 | 21 → 21 | 47 → 47 | 171 → 165 | 747 → 747 | 89 → 89 |
| 24 张岩石图 · HLTools 1.26.0 | 23 → 23 | 84 → 80 | 499 → 488 | 781 → 776 | 88 → 88 |
| 全部 205 张 · SDHLT | 64 → 64 | 77 → 77 | 230 → 224 | 1618 → 1618 | 190 → 190 |
| 全部 205 张 · HLTools | 89 → 89 | 151 → 147 | 593 → 582 | 1712 → 1707 | 199 → 199 |

**逐图变化**　HLTools 在 `rocks-05`、`rocks-10`、`rocks-11`、`rocks-17` 各少 1 个非法笔刷。`rocks-06` 的空间冲突在 SDHLT 下由 15 降至 9，在 HLTools 下由 18 降至 10。HLTools 在 `rocks-17`、`rocks-23` 又分别少了 2 处、1 处冲突。冲突按受影响的 BSP 区域计数，HLTools 会合并日志。逐图逐工具比较，表中各项均未增加。岩石组中含短边的源笔刷从 412 个减到 407 个，含小面的从 193 个减到 191 个，仍有 247 个体积不足 8 的小笔刷。

**复现和处理**　旧代码下，`RockBevelsPreserveSolidAndAvoidFragileSplits` 复现了 `rocks-05` 窄面先于宽面裁剪和 `rocks-06` 留下面积约 0.13016 的薄斜面。现在对带完整雕刻标记、本刀命中的未分组世界固体，`orderRockFaces` 检查连续窄面与另一端面上的间距风险。对符合条件的 5 至 8 面笔刷，按法线方向的跨度降序排列整行面记录，重新计算标记并验证可重建。对同一原块内短边靠近切面的薄斜面，`separatePlanes` 尝试重新分配内部隔面，要求两块都消除短边、小面和小体积风险，厚度至少 0.5，间距至少 0.15。小规模切分最多 4 块时，`improveJoints` 也可交换非相邻刀面。阈值用于选择候选，未修改警告判定。重分块核对体积和有向外边界。试验中出现边界变化、碰撞抽样差异或新增检查问题的方案均未采用。

**复测**　在项目的 `build_qa/carve-default-1213/b` 中使用 MSVC 2022 Release 构建。`gams_ui_tests.exe --gtest_filter=BrushCarve.*` 通过 40 项，`--gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。主程序构建成功，Qt 部署仍提示找不到 `.deps/translations/catalogs.json`。选项单测独立运行。全量回归使用 `build_qa/carve-seam-1213/run.ps1 final -Tests -All`，重新生成 192 张基础图和 13 张扩展图，两套工具分别执行 CSG、BSP、VIS、RAD，410 次均成功。两项选项关闭，命令和日志核对了默认 simple 外壳，未缩放、未修缝、未精度复编。

**核验与限制**　194 张源图逐字节相同，7 张仅面记录顺序变化，4 张重分块。将 MAP 双精度定义点转为整数比，逐实体抵消内部分界后，205 张成图和 360 份中间输入的有向外边界与上轮一致。每套工具抽查站立碰撞外壳 592040 点，差异为零。等形以优化前结果为准。例如 `rocks-05` 的点约为 (−63.37, −0.53, −6.33)，在第三刀原始刀具内约 0.005 单位，两版雕刻结果均仍为实心。未改变旧版的边界容差处理。未验证连续空间内的全部碰撞、真实地图、游戏画面或性能。尚未证明余下警告不能用等形方法消除。

**本地记录**　`build_qa/carve-seam-1213` 下的 `rock-comparison.csv` 列出 24 张岩石图，`remaining.csv` 列出 113 张仍有问题的图，`final/warning-locations.csv` 列出警告和检查位置。`carve-seam-qa.zip` 收录本轮与基线的源图、日志、哈希、测试记录和核验脚本。

## 2026-12-13 · 岩石连续雕刻的顶点与切面间距

**实测结论**　以上轮岩石等形合并后的 205 张合成图为基线。24 张岩石图中，10 张的非法笔刷或空间冲突减少，另 1 张仅附加检查改善，13 张问题计数不变。`rocks-20` 在两套编译器的全部阶段均无警告，`rocks-02` 在 SDHLT 下清零，HLTools 仍有 8 处空间冲突。仍有 23 张岩石图在至少一套工具下报警。全部 205 张图中，编译器报警的图由 90 张降至 89 张，仅有附加检查问题的图由 23 张增至 24 张。两类合计仍为 113 张，92 张通过全部检查。

**复现和改动**　旧版 `rocks-02` 的一处顶点距离另一切面约 0.00846，所在块最短边约 0.565，单靠短边检查会漏掉。新 GoogleTest 在旧代码上复现了间距不足和 `rocks-20` 第 46 号笔刷的 SDHLT 警告。现在 `CarveQuality` 在测量厚度时也记录顶点到不相接平面的最小正距离。连续岩石雕刻时，接近切面的短边可尝试交换相邻两刀。在本次命中的完整标记、未分组世界固体内，`separatePlanes` 可延长已有侧面或绕原棱转动内部隔面。同一原块内间距小于 0.04 的候选要求调整后至少为 0.1，并清除小块、短边和小面风险。选择候选用的距离是合成测试经验值，未改变原有报警阈值。

**取舍**　交叉切口和已有薄片采用局部检查。要求间距增加且至少达到 0.06，最短边至少 0.1，不增加体积不足、薄片提示和小面计数，允许每对最多增加两条短边。保持分块闭合、总体积和有向外边界一致。`rocks-20` 含短边的笔刷由 6 个变成 8 个，仍有 4 个小笔刷，两套工具的成品各有 12 条非预设未配对边和 4 个面几何问题。岩石组含短边的笔刷总数从 423 降至 412，小笔刷从 251 降至 247。试验中增加编译问题、影响后续切口或改变碰撞抽样的方案已舍弃。

**全量复测**　从头生成 192 张基础图和 13 张扩展图，逐图直接执行两套本地编译器的 CSG、BSP、VIS、RAD，各阶段单线程。410 次编译全部成功。命令和 CSG 日志确认使用默认 simple，关闭修复雕刻接缝和兼容碰撞外壳，未缩放、未做精度复编。空间冲突按报告的冲突处数统计，HLTools 可能将多处冲突合为一条日志。

| 范围及编译器 | 日志有警告的图数 | 非法笔刷 | 空间冲突 | 非预设未配对边 | 面几何问题 |
|---|---|---|---|---|---|
| 24 张岩石图 · SDHLT 1.2.0 x64 | 23 → 21 | 53 → 47 | 175 → 171 | 769 → 747 | 90 → 89 |
| 24 张岩石图 · HLTools 1.26.0 | 24 → 23 | 97 → 84 | 509 → 499 | 806 → 781 | 89 → 88 |
| 全部 205 张 · SDHLT | 66 → 64 | 83 → 77 | 234 → 230 | 1640 → 1618 | 191 → 190 |
| 全部 205 张 · HLTools | 90 → 89 | 164 → 151 | 603 → 593 | 1737 → 1712 | 200 → 199 |

**核验与限制**　11 张岩石图改变分块，其他 194 张源图字节一致。逐图逐工具比较，表内各项均未增加。独立脚本将双精度定义点转为精确整数比，逐实体抵消内部接缝，205 张最终源图和 360 份中间输入的外边界均无差异。每套工具对世界模型站立碰撞外壳抽查 592040 点，与基线差异为零。未验证全部碰撞位置、真实地图、游戏画面或性能。未证明剩余问题没有等形解。

**复测记录**　在 `build_qa/carve-default-1213/b` 使用 MSVC 2022 Release 构建。`gams_ui_tests.exe --gtest_filter=BrushCarve.*` 通过 39 项，`--gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。独立选项测试与上述合成图编译分开执行。主程序构建成功，Qt 部署仍提示缺少 `.deps/translations/catalogs.json`。本地 `build_qa/carve-facet-1213` 中的 `run.ps1 final -Tests -All` 用于全量复测，`shape.py final`、`stages.py final`、`rocks.py final` 用于复核。岩石组对照见 `rock-comparison.csv`，全部余项见 `remaining.csv`。编译器和 GAMS 警告明细见 `final/warning-locations.csv`，冲突叶节点范围仅供定位。输入、命令、源码和日志见 `carve-facet-qa.zip`。

## 2026-12-13 · 岩石连续雕刻的等形合并与短边

**实测结论**　以上轮斜棱优化后的 205 张合成图为基线。24 张连续岩石雕刻图中，12 张的非法笔刷或空间冲突减少，7 张只在小笔刷或未配对边等附加检查中改善。`rocks-00`、`rocks-03`、`rocks-07`、`rocks-10`、`rocks-11` 的问题计数不变。24 张仍各有至少一套编译器报警。全部 205 张中仍有 113 张存在问题，90 张有编译器警告，另 23 张仅有附加检查问题。92 张继续通过全部检查。逐图逐工具核对下列计数及重复顶点等检查，未见增加。

**复现和改动**　新增 `BrushCarve.FractionalRockCutsRejoinShortSeamsWithoutFillingTheRecess`，在地板上连续使用四个带小数坐标的六段岩石刀具。旧代码留下 79 块，新代码留下 77 块，其中含长度小于 0.5 的边的块数从 15 降至 13。测试还检查切口内外覆盖、雕刻标记、撤销和重做。对应的 `rocks-12` 房间另有五块墙和顶板，共 84 → 82 块。

`BrushReshape::carve` 只对本次命中、带完整雕刻标记且未分组的世界固体追加岩石处理。`improveRockPair` 在原始面点互为反向的邻块中寻找可合并的凸块。去掉隔面后可沿用两块各自的外面，重合面须保留相同的面记录。不能合并时，对部分短边尝试绕原棱调整隔面，或延长已有侧面。较宽面上的延长仅限同一原块内部。沿用网格重建、双精度总体积和有向外边界核验，不增加薄片清理、不改警告阈值。试验中一些局部改动影响了下一刀的切口，或改变了碰撞抽样，最终没有采用这些方案。

**双编译器复测**　重新生成 192 张基础图和 13 张扩展图，逐图直接执行两套本地工具的 CSG、BSP、VIS、RAD，每阶段单线程。410 次全部从头运行并成功。核对每条命令和 CSG 日志，修复雕刻接缝、兼容碰撞外壳两项均关闭，碰撞采用默认 simple。没有启用缩放或精度复编。表中冲突按 BSP 报告的冲突数统计，HLTools 会把多处冲突汇为一条提示。

| 范围及编译器 | 日志有警告的图数 | 非法笔刷 | 空间冲突 | 非预设未配对边 | 面几何问题 |
|---|---|---|---|---|---|
| 24 张岩石图 · SDHLT 1.2.0 x64 | 23 → 23 | 59 → 53 | 194 → 175 | 793 → 769 | 90 → 90 |
| 24 张岩石图 · HLTools 1.26.0 | 24 → 24 | 105 → 97 | 539 → 509 | 830 → 806 | 91 → 89 |
| 全部 205 张 · SDHLT | 66 → 66 | 89 → 83 | 253 → 234 | 1664 → 1640 | 191 → 191 |
| 全部 205 张 · HLTools | 90 → 90 | 172 → 164 | 633 → 603 | 1761 → 1737 | 202 → 200 |

**外形和碰撞**　岩石组笔刷总数由 3268 降至 3249，小笔刷由 260 降至 251。全套小笔刷由 562 降至 553。仅 20 张岩石图改变内部分块，其余 185 张源图字节一致。独立脚本把双精度定义点转成精确整数比，逐实体抵消内部接缝。205 张最终源图和 360 份中间输入都未发现外边界变化，包括 15 份分块有变化的中间输入。每套工具对世界模型站立碰撞外壳抽查 592040 点，与上轮差异为零。抽样不保证所有位置一致。本轮未验证真实地图、游戏画面或性能，也未证明剩余问题没有等形解。

**复测记录**　在 `build_qa/carve-default-1213/b` 使用 MSVC 2022 Release 构建。`gams_ui_tests.exe --gtest_filter=BrushCarve.*` 通过 37 项，`--gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。独立选项测试与地图回归分开。主程序构建成功，Qt 部署仍提示缺少 `.deps/translations/catalogs.json`。本地 `build_qa/carve-rock-1213` 中的 `run.ps1 final -Tests -All` 用于全量复测，`shape.py final`、`stages.py final` 和 `rocks.py final` 用于复核。岩石图细项见 `rock-comparison.csv`，全部余项见 `remaining.csv`。编译器和 GAMS 警告及可用定位信息见 `final/warning-locations.csv`，冲突叶节点范围仅供定位。输入、命令、日志和数据见 `carve-rock-qa.zip`。

## 2026-12-13 · 雕刻时沿斜棱调整内部隔面

**本轮实测**　以紧接上一轮的 205 份输出为基线。115 张问题图中，25 张至少一项检查改善，其中 5 张减少了编译器报告的非法笔刷或空间冲突。`slope-16` 和 `slope-22` 清除了全部检查问题，双编译器和附加检查都通过的地图由 90 张增至 92 张。仍有 113 张待处理，其中 90 张有编译器警告，23 张仅有额外检查问题。只有 `corner-05` 从两套工具的警告并集中移除，仍有源图小块。`mixed-20` 在 SDHLT 下清除了日志警告，HLTools 仍有警告。逐图逐工具核对下表各项和小笔刷、重复顶点等计数，均未增加。

**复现和处理**　用新增的斜坡 GoogleTest 复现两处球形切口附近的尖角。修改前各触发 1 次风险提示，最小块体积约 4.031 和 4.789，低于原阈值 8。调整后分别为 12.506 和 12.616。新算法用隔面和切口面共有的两个原始 MAP 定义点固定转轴，保留这两个点，只为内部隔面生成第三点。轮流尝试从相邻两块中的一侧向另一侧转移材料。两块必须重新闭合、体积合计一致、短边不增加、无小块或过薄风险。有向边界检查将转轴上的同一段边按所在面分别记账，抵消内部接缝。新增共棱测试验证缝隙、重叠和退化转轴都会被拒绝。

**适用范围**　第一次雕刻仅在同一未分组世界固体的输出内尝试，限多目标或非六面目标。连续雕刻仅给带圆锥标记的刀具追加斜棱检查，保留原有分块和合并流程。早期试验将新规则用于连续自由形状切割时，两张岩石图后续切口外形有差异，拼砖图也出现碰撞抽样变化。最终排除了这些方案。没有改变警告阈值、删除尖角或放大切口来消除本轮警告。

**全量复测**　重新生成 192 张基础图和 13 张扩展图。直接以两套本地编译器逐图执行 CSG、BSP、VIS、RAD，每阶段单线程。410 次全部从头运行。核对命令与日志，均使用默认 simple 碰撞外壳，未启用修复雕刻接缝、兼容碰撞外壳、缩放或精度复编。

| 编译器 | 成功构建 | 日志有警告的地图 | 非法笔刷 | 空间冲突 | 非预设未配对边 | 面几何问题 | 含任一问题的地图 |
|---|---|---|---|---|---|---|---|
| SDHLT 1.2.0 x64 | 205/205 | 67 → 66 | 90 → 89 | 257 → 253 | 1671 → 1664 | 191 → 191 | 109 → 107 |
| HLTools 1.26.0 | 205/205 | 91 → 90 | 174 → 172 | 636 → 633 | 1769 → 1761 | 202 → 202 | 115 → 113 |

**外形与碰撞**　178 张源图字节一致，27 张重分块。将双精度定义点转成精确整数比，逐实体比较消去内部接缝后的有向边界，205 张最终图及 360 份中间输入均无差异。每套工具对世界模型站立碰撞外壳抽查 592040 点，结果与上轮一致。笔刷总数仍为 13048，小笔刷从 603 降至 562，涉及地图由 68 张降至 65 张。减少的 41 个小笔刷中，32 个来自 `mixed-11` 及使用同一切口的 13 张扩展图，不能按独立切口数理解。

**余项和限制**　24 张岩石图和 23 张混合基础图仍有编译器警告。未配对边沿用排除预设 NULL 开口的统计规则，不代表一定存在可见裂缝。尚未证明余项没有其他等形解。未验证所有碰撞位置、真实地图、游戏画面或性能。

**复测记录**　在 `build_qa/carve-default-1213/b` 使用 MSVC 2022 Release 构建。`gams_ui_tests.exe --gtest_filter=BrushCarve.*` 通过 36 项，`--gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。独立选项测试与合成图复测分开。主程序构建成功，Qt 部署仍提示缺少 `.deps/translations/catalogs.json`。本地 `build_qa/carve-ridge-1213` 下以 `run.ps1 final -Tests -All` 执行全量复测，`shape.py final`、`stages.py final` 检查外形。`remaining.csv` 列出余项，`final/comparison.csv` 对比全部 410 组结果，`final/warning-locations.csv` 列出编译器和 GAMS 警告及定位信息。冲突叶节点范围仅供定位。详见本地 `carve-ridge-qa.zip`。

## 2026-12-13 · 连续雕刻的内部隔面和短边

**实测结论**　以上轮关闭两项修复后的 205 份合成 MAP 为基线。原有 118 张问题图中，35 张至少一项检查改善，20 张的非法笔刷或空间冲突减少。`mixed-12`、`thin-07`、`thin-10` 清除了全部检查问题，两套工具及额外检查都通过的地图由 87 张增至 90 张。仍有 115 张需要排查，其中 91 张至少有一套编译器直接报警，24 张只在额外检查中发现问题。逐图逐工具对比，没有新增受影响的地图，表中各项计数均未增加。

**复现与改动**　厚度 2 的薄墙连续开两个 16 边孔，原有测试样例 `thin-10` 留下体积约 5.253 的小块。新增 GoogleTest 在修改前复现了风险数 1 和体积低于 8 的问题。直接延长相邻切面会在另一侧留下体积约 0.067 的碎片，因此还尝试绕两面共有的棱转动内部隔面。最终该图最小块体积约 10.099。对整数坐标的候选，`sameSplitUnion` 将旧块按新分界面分成两半，分别验证两侧约束，再交换新旧结果验证反方向。未能证明时保留原分块。

**其他等形处理**　`improveJoints` 对有短边的分块再试至多 24 次刀具面交换。上轮原有小块重排和清理条件不变。`repartitionCaps` 只处理本次命中、先前雕刻标记完整、未分组的世界固体。五面小块可尝试延长已有侧面。四面尖角若其余三个面与邻块的面记录完全一致，可以尝试去掉隔面。沿用原平面的候选要通过有向边界比较。各方案都要重建网格、比较双精度体积和风险，不单独移动外部顶点。试验中改变后续切口外形、增加编译问题或改变碰撞抽样的方案没有采用。

**全量复测**　重新生成 192 张基础图和 13 张混合扩展图，对全部 205 张图分别直接执行 SDHLT 1.2.0 x64 和 HLTools 1.26.0 的 CSG、BSP、VIS、RAD。410 次构建都从头运行，每阶段单线程。核对命令和 CSG 日志，碰撞均为默认 simple。未启用修复雕刻接缝、兼容碰撞外壳、缩放或精度复编。没有修改编译器或警告阈值。

| 编译器 | 成功构建 | 日志有警告的地图 | 非法笔刷 | 空间冲突 | 非预设未配对边 | 面几何问题 | 含任一问题的地图 |
|---|---|---|---|---|---|---|---|
| SDHLT | 205/205 | 69 → 67 | 92 → 90 | 261 → 257 | 1704 → 1671 | 219 → 191 | 113 → 109 |
| HLTools | 205/205 | 92 → 91 | 176 → 174 | 723 → 636 | 1796 → 1769 | 230 → 202 | 118 → 115 |

**核验**　52 张图改变内部分块，另 1 张 `rocks-12` 字节有变化但各实体的笔刷平面集合不变，其余 152 张字节相同。独立脚本将 MAP 定义点读入双精度后转成精确整数比，逐实体消去反向接缝。205 张最终图和 360 份中间输入未发现外边界差异。笔刷总数 13054 → 13048，小笔刷 666 → 603，涉及地图 73 → 68。每套工具在每图抽测 2888 个站立碰撞点，共 592040 点，结果与上轮一致。出生点和外墙抽测通过。没有退化面或检出的 T 形接缝。含重复顶点的面仍分别为 3 个和 1 个。

**余项与限制**　`thin-21` 两套工具均消除了直接警告，额外检查仍有问题。`tiles-07` 清除了 SDHLT 警告，HLTools 仍报告非法笔刷。24 张连续岩石切割、23 张混合切割和 13 张扩展图仍有编译器警告。HLTools 减少的 87 处空间冲突中，80 处来自 `mixed-11` 及共享其切口的 13 张扩展图。未配对边仍按上轮规则排除预设 NULL 开口，不能据此认定存在可见裂缝。未证明所有剩余问题都没有等形解。未验证真实地图、所有碰撞位置、游戏画面或性能。

**复测记录**　在 `build_qa/carve-default-1213/b` 进行 MSVC 2022 Release 构建。`gams_ui_tests.exe --gtest_filter=BrushCarve.*` 通过 34 项，`--gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。独立选项测试与上述 410 次地图编译分开执行。主程序构建成功，Qt 部署仍提示缺少 `.deps/translations/catalogs.json`。本地 `build_qa/carve-pivot-1213` 下的 `run.ps1 final -Tests -All` 负责批量复测，`shape.py final` 和 `stages.py final` 检查外形。逐图余项见 `remaining.csv`。位置明细 `final/warning-locations.csv` 从完整编译日志和 GAMS 诊断提取。空间范围用于定位冲突叶节点，未必是缺陷的准确位置。前后输入、命令、数据和日志见 `carve-pivot-qa.zip`。

## 2026-12-13 · 雕刻等形分块与双编译器复测

**结论**　保留上轮切口的外形。205 张合成图中，两套工具及额外检查均无问题的地图从 73 张增至 87 张。仍有 118 张存在问题，其中 92 张在至少一套编译器的原始日志中有警告，另 26 张仅在源图或成品检查中发现问题。原先 132 张是这些检查的并集。没有新增受影响的地图。

**复现与处理**　以上一节关闭两项修复后的 205 份输出为基线。带小数坐标的两条圆槽相交时，旧算法留下体积约 7.521 的小尖角，新增交叉槽测试在修改前失败。现在记录产生小块或短边的刀具面，先试邻近顺序，再尝试移动或交换，保留其他刀具面。每个符合条件的固体最多尝试 24 次。复杂切口有多个小块时优先在相邻两刀内调整。对已经切过、各面方向不满足限制的自由形状保留原分块，避免改变后续薄片清理结果。

**边界检查**　新增候选不得删片、增加块数或提高风险计数。体积差上限为原体积与 1 中较大者的 5 × 10⁻¹³ 倍。`sameCarveBoundary` 用原始三点标识平面，在两面交线上用第三个平面或共有顶点标记端点，抵消反向接缝。还用等体积但重叠一半、缺少另一半的测试验证拒绝路径。试验中有候选通过体积检查却改变了外边界，已排除。未改变两项编译选项、阈值或警告级别。

**实测**　使用 MSVC 2022 Release 的 QA 构建，重新生成 192 张基础图和共用 mixed-11 切口的 13 张扩展图。45 张重新分块，160 张字节相同。独立脚本将读入的双精度点转为精确整数比，逐实体核对有向边界。205 份最终 MAP 及 360 份中间输入均无不匹配端点。笔刷总数 13063 → 13054，小笔刷 701 → 666，涉及地图 95 → 73。对每张地图重新执行 CSG、BSP、VIS、RAD，各阶段单线程。核对 410 份命令和日志，碰撞均为 simple，未使用修复雕刻接缝、兼容碰撞外壳、缩放或精度复编。

| 编译器 | 成功构建 | 日志有警告的地图 | 非法笔刷 | 空间冲突 | 非预设未配对边 | 面几何问题 | 含任一问题的地图 |
|---|---|---|---|---|---|---|---|
| SDHLT 1.2.0 x64 | 205/205 | 73 → 69 | 95 → 92 | 262 → 261 | 1714 → 1704 | 225 → 219 | 128 → 113 |
| HLTools 1.26.0 | 205/205 | 95 → 92 | 179 → 176 | 724 → 723 | 1806 → 1796 | 235 → 230 | 132 → 118 |

**余项**　编译器警告分为有边缺少相对面的非法笔刷和 BSP 空间内容冲突。HLTools 按报告中的受影响空间数统计，未把摘要再算一次。24 张连续岩石切割、23 张混合切割和 13 张混合扩展图仍有编译器警告。未配对边沿用上轮预设 NULL 开口排除规则，仅作几何线索。两套工具分别仍有 3 个和 1 个面含重复顶点。逐图对比表中上述问题计数均未增加。每套工具在 205 张图上抽测站立碰撞 592040 点，结果与上轮相同，出生点及四侧外墙抽测通过。未验证所有空间点、真实地图、游戏内效果或性能，也未证明其余分块没有等形解。

**复测记录**　在 `build_qa/carve-default-1213/b` 构建 `gams`、`gams_ui_tests` 和合成生成器。执行 `gams_ui_tests.exe --gtest_filter=BrushCarve.*` 通过 31 项，`--gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。独立选项测试和上述 410 次地图编译分开运行。主程序构建通过，Qt 部署仍提示缺少 `.deps/translations/catalogs.json`。本地 `build_qa/carve-clean-1213` 中的 `batch.py final` 执行整批编译，`shape.py final` 核对边界，`remaining.csv` 列出余项，`final/comparison.csv` 记录每图前后数据，`carve-clean-qa.zip` 包含输入、命令、诊断和日志。

## 2026-12-13 · 关闭两项编译修复后的雕刻复测

**范围**　以 `11b9ea8` 加本轮开始前的本地改动为基线。两轮均直接运行本机 SDHLT 1.2.0 x64 和 HLTools 1.26.0。每套分别跑完 205 份合成地图的 CSG、BSP、VIS、RAD，每阶段 1 线程。核对每条命令和 CSG 日志，碰撞模式均为默认 simple，没有 smallest 或缩放参数，没有调用接缝修复或精度复编。没有改动编译器、用户方案或真实地图。

**复现**　旧算法重新生成的 192 个基础场景和 13 个混合扩展场景与上轮输入逐字节相同。交叉槽留下体积约 1.296 和 1.185 的两块。连续切两次的直角墙留下两块可合并的长方体，编辑过的版本有一块低于阈值但风险提示为零。新增 GoogleTest 分别复现后修复，核对切口覆盖、总量、标记、手工编辑保护及单步撤销。

**处理**　`BrushReshape::carve` 在原切割结果上检查短边、小面和小笔刷。有 2 至 36 个接触面时，额外按面积、深度、三个法向分量的正逆序最多比较 10 个方案，去掉重复顺序。沿用刀具共同平面和原始点，不单独吸附每块的顶点。双精度体积差限于原结果体积与 1 中较大值的一亿分之一。候选不得增加碎块、小笔刷或原有薄片风险，不可通过多删残片取得优势。首次跨块切割还要求合计减少分块。单精度无法精确表示刀具输入点时跳过本轮新增重排与合并。

**合并**　`mergeCarvedPieces` 只考虑本次切到的、未分组且有完整标记的旧世界固体。最多 128 个来源、256 块结果。复用保形合并的平面包含证明，要求分割面严格相反且重合、贴图兼容，跳过无法验证或带额外注释的批次。合并后重新生成标记、重建网格并统计剩余风险。小块体积按默认值 8 检查，不隐藏编译器提示。算法没有改动原先极薄残片的清理条件。

**实测**　两轮各 410 次构建全部完成。新算法重新生成全部输入，47 份 MAP 发生变化，158 份字节不变。205 份源图合计笔刷 13574 → 13063，小笔刷 917 → 701，涉及地图 97 → 95。13 份扩展场景共用同一混合切口，不能当作 13 个独立刀具样本。下表除最后一列外均为数量，非法笔刷按地图、实体和笔刷去重。

| 编译器 | 非法笔刷 | BSP 冲突空间 | 非预设未配对边 | 面几何问题 | 含上述或其他检查问题的地图 |
|---|---|---|---|---|---|
| SDHLT | 154 → 95 | 312 → 262 | 1993 → 1714 | 266 → 225 | 133 → 128 |
| HLTools | 228 → 179 | 855 → 724 | 2074 → 1806 | 273 → 235 | 135 → 132 |

**余项**　两套工具均未检出问题的地图共 73 份。统计包括源小笔刷、编译警告、非预设未配对边、退化面、重复顶点、面偏差与出生点和外墙抽样。两份 NULL 预设开口单独排除。未配对边是几何排查线索，不能直接推断肉眼可见的裂缝。没有新增从无问题变成有问题的地图，但 mixed-01、mixed-04、rocks-01 各多一个小笔刷。SDHLT 和 HLTools 各有 6 和 7 份地图的未配对边增加，分别有 2 和 4 份空间冲突增加。重复顶点面仍分别有 3 和 1 个，无退化面。每套按每图 2888 点抽样站立碰撞，共 592040 点，分别 5 和 8 个结果改变。HLTools 的 corner-03 外墙漏挡点从 1 降到 0。最终抽测的出生点和四侧外墙均符合预期。未验证真实地图、游戏内行走、画面和性能。

**复测**　MSVC 2022 x64 Release，在 `build_qa/carve-default-1213` 下用 `qa.cmake` 增加合成生成器和检查器。运行 `cmake --build build_qa/carve-default-1213/b --config Release --target gams_ui_tests carve_cases carve_stats gams`。设置 GAMS_VIS_TEST_SDHLT、GAMS_EDITOR_QA_ROOT 后，`gams_ui_tests --gtest_filter=BrushCarve.*` 通过 29 项，`gams_ui_tests --gtest_filter=BrushReshape.*:BrushSelection.*:RoadSeam.*:CompileOptions.*` 通过 48 项。部分独立测试验证原有可选修复，和关闭两项的 205 图批次分开。主程序构建成功，Qt 部署仍提示缺少 translations/catalogs.json。批次使用同目录 gen.py、batch.py、audit.py、summary.py 和 deltas.py。逐图数据在 `final/comparison.csv`，碰撞差异在 `final/collision.csv`，原始命令和日志在 baseline、final 下各自的 sd、hl 样例目录。

## 2026-12-13 · 保留原碰撞外壳与首次编译稳定性

**复现**　以上一轮解决空间内容冲突后的成品为碰撞基线，比较加入小笔刷与面偏差复编后的成品。SDHLT 1.2.0 和 HLTools 1.26.0 在 mixed-04 各出现 4 处、mixed-19 各出现 3 处站立外壳差异，均从实心变成可通行。基线和原尺寸编译的碰撞树相同。复编时一并替换碰撞节点、根节点和分割平面造成了变化。

**改动**　仅因小笔刷或面偏差而复编时，保留本次第一轮三个碰撞外壳的节点、根节点和原平面表。复编显示树与面的平面按完整二进制记录重映射。超过 32768 个平面时放弃该候选。首轮报告空间内容冲突的样例仍采用消除冲突后的碰撞树。构建清单可检查 precision_preserved_collision。无需新开关。

**四次首次失败**　旧记录显示 mixed-11 的 VIS 和 thin-15 的 RAD 未进入正式编译，失败点在工具探测。原探测固定限时 5 秒，模拟帮助命令和参数检查延迟 5.3 秒均可复现。将每个探测进程的限时调到 15 秒并区分超时提示，保留实际编译超时与取消行为。cross-17 和 steps-04 失败在完整快照目录改名。Windows 下让 snapshot.json 保持打开 120 毫秒复现了相同错误，历史日志无法确认当时的占用进程或具体系统错误。现只对短暂共享、锁定和拒绝访问错误有限重试同一次目录改名，累计等待上限 1030 毫秒。已有目标不覆盖。持续失败会报告 Windows 错误码。

**实测**　MSVC 2022 x64 Release，7 个并发任务，每份使用独立工作区，调用 GAMS 四阶段构建。每套编译器各 205 份合成样例，首轮全部成功，无需重启任何构建。之前失败的 4 份 SDHLT 样例各自再独立构建 10 次，40/40 首次通过。每套工具有 58 份仅为精度复编，45 份为消除空间冲突复编，102 份无需复编。

| 工具 | 站立外壳抽样数 | 相比碰撞基线的异常点 | 三套碰撞外壳与基线一致 | 首次构建成功 |
|---|---|---|---|---|
| SDHLT | 592040 | 7 → 0 | 205/205 | 205/205 |
| HLTools | 592040 | 7 → 0 | 205/205 | 205/205 |

逐模型比较碰撞根节点、节点链接、引用平面及碰撞节点原始字节。与小笔刷修复版对照，显示面、节点引用平面、网格、VIS 与 RAD 数据均保持一致。未发现新增意外开放边、退化面、面偏差、小笔刷或 BSP 空间内容冲突警告。

**回归与范围**　核心、编译与 QA 121 项通过，3 项需本机 VHLT 等配置跳过，另有 1 项原已禁用的计时测试。界面 109 项通过，含 15 项 Vulkan。Release 主程序构建成功。Qt 部署报告缺少 translations/catalogs.json。未改写真实地图，未启动游戏或服务器。未验证真实地图与长期文件锁。复测记录位于 build_qa/carve-complex-1213/extended/stable。

## 2026-12-13 · 雕刻小笔刷与 BSP 面偏差

**用法**　F9 选 SDHLT 或 HLTools，保留小笔刷阈值 8。同时启用「修复雕刻接缝（实验性）」和「兼容碰撞外壳（CSG smallest）」，完整执行 CSG、BSP、VIS、RAD。两项默认关闭。

**复现**　上一轮的 205 份合成 MAP 中，97 份包含 917 个体积不足 8 的碎块，均有有效雕刻标记。最小约 0.008168 立方单位。上一版在混合切口的 GoogleTest 中仍报告 25 个小笔刷和面偏差。新增断言先失败，修改后通过。

**小笔刷**　源 MAP 仍按真实体积预检。用完整雕刻标记匹配暂存副本。在编译器临时放大的坐标中重新裁剪凸笔刷并测量体积，同时放大默认碰撞外壳。采用高精度结果后恢复地图尺寸。只有编译空间体积达标、复编成功且 BSP 通过面几何检查时，才把相应构建报告项从 WARNING 改为 INFO，保留源行号和两种体积。源文件中的碎块没有删除、合并或变大。非默认阈值、手工笔刷、失效标记和未通过复编检查的碎块沿用原规则。

**面偏差**　对同一个顶点求所有相邻平面的公共位置，按 BSP 实际单精度坐标复核。位移严格小于 0.01 单位，拒绝跨模型共用的顶点、面翻转、重复顶点和退化面。普通校正保持分割树和碰撞不变。若仍有偏差则尝试高精度复编。thin-15 在 8 和 16 倍时仍有问题，42 倍通过。未更改核心 BSP 检查容差。

| 编译器 | 源小笔刷数 | 构建报告小笔刷警告 | 面偏差警告 | 校正顶点 | 成品 BSP 空间冲突 |
|---|---|---|---|---|---|
| SDHLT 1.2.0 | 917 | 917 → 0 | 200 → 0 | 125 | 0 |
| HLTools 1.26.0 | 917 | 917 → 0 | 207 → 0 | 124 | 0 |

**实测**　每套工具各 205 份合成样例。各 102 份无需复编，91 份用 8 倍，9 份用 16 倍，3 份用 42 倍。编译空间最小体积约 10.0854。最终一轮并行运行中，SDHLT 的 cross-17、steps-04 创建快照失败，thin-15 的 RAD 与 mixed-11 的 VIS 报超时。四份逐一重跑均通过，首次异常原因未确认。共核对 410 份最终成品。未发现意外开放边、退化面、重复顶点或光照范围不一致。两份含 NULL 的样例保留预设开口。顶点仍存在浮点舍入，最大垂直偏差约 0.00005323 单位，均在原检查允许的浮点误差内。

**碰撞与限制**　与上一版成品比较，每套各 58 份地图的碰撞树数据变化。每套抽样 205 × 2888 = 592040 个站立碰撞位置，7 个判断变化，mixed-04 有 4 处，mixed-19 有 3 处。每个房间的一个出生位置和四个外墙点均符合预期。复编会重建全图碰撞，建议复查斜坡、墙角和窄道。没有实测真实地图、游戏内行走、渲染质量或性能。

**测试**　MSVC 2022 x64 Release。界面 108 项通过，含 15 项 Vulkan。核心与集成 105 项通过，缺少本地 VHLT 配置跳过 2 项，另有 1 项原已禁用的计时测试。Release 主程序构建成功。Qt 部署报告缺少 translations/catalogs.json，项目自带语言资源已编入。数据见 build_qa/carve-complex-1213/extended/micro/final/results.csv。

## 2026-12-13 · 雕刻 BSP 空间内容冲突复编

**操作**　按 F9，选择 SDHLT 或 HLTools，勾选「兼容碰撞外壳（CSG smallest）」和「修复雕刻接缝（实验性）」，完整执行 CSG、BSP、VIS 和 RAD。两个选项默认关闭。构建日志搜索「BSP 空间冲突」。查看 BSP.precision.log 核对复编结果，原始消息仍在 BSP.stdout.log、BSP.stderr.log 和构建日志中。

**复现和修复**　原 192 个合成样例中 32 个仍有冲突，另有 13 个水体、特殊纹理和固体实体组合样例。先在 GoogleTest 复现。修改分割参数无法消除全部冲突。现在只在检测到冲突且雕刻标记有效时，在独立副本里同时放大几何和三套默认碰撞外壳，降低固定容差的相对影响。根据模型范围和实体位置限制倍率。复编通过后还原尺寸、纹理投影、实体、模型范围和门户坐标，按最终面序更新已有的光照范围文件。重新检查 BSP、新增被固体包住的出生点和表面。保留首轮 BSP、PRT，不改源 MAP。候选不合格就继续报告原冲突，仍按原流程尝试补面。自定义外壳、缩放、禁用碰撞或无有效标记时不进行高精度复编。

**实测**　MSVC 2022 x64 Release。使用 GAMS 构建接口和本机工具，逐份完成四阶段编译并读取最终 BSP。每套工具各编译 205 份合成地图。

| 工具 | 有冲突的地图 | 冲突空间数 | 正常样例误触发复编 | 8 / 16 / 42 倍采用数 |
|---|---|---|---|---|
| SDHLT 1.2.0 | 45 → 0 | 127 → 0 | 0 / 160 | 38 / 6 / 1 |
| HLTools 1.26.0 | 45 → 0 | 130 → 0 | 0 / 160 | 38 / 6 / 1 |

410 份最终结果都有可见性、照明和碰撞数据。逐面核对光照范围，无不一致、意外开放边、零面积面或重复顶点。两份包含 NULL 的样例各保留一个周长 130 单位的矩形开口，边数因切分从 4 变成 6。90 份复编结果的实体文本、模型范围、原点与首轮一致，成品纹理映射在原表中均能找到误差小于 0.00001 的对应项。HLTools 对照组 mixed-17 首次创建快照失败，单独重试后完成，原因未确认。

**边界**　在 45 份复编样例中，对比首轮和成品的站立碰撞外壳，每套工具各 129960 个位置，30 个判断发生变化。每个样例抽查的出生位置和四个外墙点均符合预期。复编会改变全图分割和碰撞，请重点检查坡面、窄道和水边。小笔刷与面偏差警告仍单独保留。没有实测真实地图、游戏内行走、画面或性能。

**回归**　gams_ui_tests 106 项通过，含 15 项 Vulkan 测试。gams_tests 相关筛选 80 项通过，2 项缺少本地 VHLT 配置跳过。Release 主程序构建成功。部署工具缺少 Qt 翻译目录中的 catalogs.json，项目自带语言资源已编入。测试明细见 build_qa/carve-complex-1213/extended/conflicts/results.csv。

## 2026-12-13 · 雕刻 CSG 碰撞外壳与多模型接缝

**使用**　F9 选择 SDHLT 或 HLTools，完整运行 CSG、BSP、VIS 和 RAD。勾选「兼容碰撞外壳（CSG smallest）」处理缺少相邻面的 CSG 警告，勾选「修复雕刻接缝（实验性）」检查显示面。两项独立且默认关闭。第一项改变全图碰撞外壳生成方式。第二项只在本次构建副本处理带有效雕刻标记的固体，保留光照和可见性处理前的 level.before-seams.bsp。没有改写原 MAP 或更换编译器。

**复现**　从上轮 192 份合成 MAP 中单独抽取两套工具报错的 203 个不同笔刷，均有有效雕刻标记。按本机工具输出的实体和笔刷编号去重，单独复现 SDHLT 的 109 个和 HLTools 的 198 个 edge without opposite face 警告。改变面顺序无法解决全部警告。两套工具自带的 legacy、smallest 两种碰撞模式均能生成碰撞且消除这批警告。兼容选项将 -cliptype smallest 写入现有 CSG 参数，沿用验证、历史和方案设置。未屏蔽日志。

**实测**　MSVC 2022 x64 Release。每套工具完成 192 份原样例与 13 份扩展样例的四阶段编译。批量测试在 BSP 后调用同一 C++ 修复实现，另用 GoogleTest 验证桌面开关和 SDHLT 真实构建流程。

| 工具 | 原样例含 CSG 警告 | 原样例未配对边 | 扩展样例通过 | 扩展样例 CSG 警告 |
|---|---|---|---|---|
| SDHLT 1.2.0 | 51 → 0 | 1413 → 0 | 13/13 | 0 |
| HLTools 1.26.0 | 73 → 0 | 1494 → 0 | 13/13 | 0 |

扩展样例覆盖水面穿过雕刻凹槽、SLIME、SKY、CLIP、NULL、func_wall、func_door 及世界和子模型同时修复。按实体类、名称和内联模型编号匹配。保留液面双侧、天空纹理和隐藏面的边界。对切口 T 形交点产生的来回折返边在分配边编号前消去。每套工具的扩展样例均从 588 条未配对边降至 8 条，剩余是两份测试各自预设的四边形 NULL 开口，位置与方向逐边相同。410 份成品均无退化面或重复经过顶点的面。接缝处理前后的分割平面、纹理映射和碰撞节点逐字节一致，叶内容、模型根节点、未参与修复的子模型面和顶点保持一致。

**碰撞抽样**　从原样例 BSP 的站立碰撞外壳读取 19 × 19 × 8 个采样点，横向从 -108 到 108，间距 12。每套工具 554496 个判断。相对默认 simple，legacy 模式两套分别改变 10797、10798 个结果，smallest 分别改变 2981、2990 个结果。选择采样变化较小的 smallest。已检查每个房间的一个出生位置和四个外墙位置，smallest 下均符合预期。该抽样不能证明任意墙角、坡面和窄道的行走结果等同。

**限制**　每套工具仍有 32 份原样例和 13 份扩展样例在 BSP 阶段报告叶内容冲突等警告。未在游戏或真实地图验证。模型无法唯一匹配、特殊面本身缺失或校验不通过时可能跳过修复。旧实体没有有效标记时需要从雕刻前的副本重新雕刻。部署仍有 Qt 自带翻译目录 catalogs.json 缺失提示，项目四种语言资源已编译。

**回归**　界面和雕刻相关 106 项通过，含 26 项雕刻和 15 项 Vulkan。编译、快照及 BSP 相关 80 项通过，另有 2 项需要本机 VHLT，未配置而跳过。

## 2026-12-13 · 复杂雕刻的编译后接缝修复

**做法**　F9 新增「修复雕刻接缝（实验性）」，默认关闭。使用本机 SDHLT 或 HLTools 完整编译。处理点在 BSP 结束、VIS 和 RAD 开始之前。仅处理有完整 GAMS-CARVED 校验标记的普通世界模型，保留 level.before-seams.bsp。切口显示面根据分割平面和空气、固体的交界重建。对极小的旧面增加原始笔刷覆盖检查，避免向远墙延展。地图源文件、分割树和碰撞保持原样。无法完全闭合或校验失败时使用原输出。

**实测**　用上轮 192 份合成 MAP，筛出原 25 例中仍有异常投影的 22 例，包括 14 例岩石、7 例混合切割和 1 例薄墙。SDHLT 1.2.0 x64、HLTools 1.26.0 分别重新运行 CSG、BSP、修复检查、VIS、RAD。读回 BSP 的世界面，按顶点坐标和有向边次数抵消反向边。

| 工具 | 目标样例完成 | 目标未配对边 | 全部完成 | 重建 / 无需修改 | 全部未配对边 |
|---|---|---|---|---|---|
| SDHLT | 22/22 | 730 → 0 | 192/192 | 79 / 113 | 1413 → 0 |
| HLTools | 22/22 | 782 → 0 | 192/192 | 78 / 114 | 1494 → 0 |

独立检查 384 份成品，未发现零面积面或无叶引用的世界面，平面、纹理映射和碰撞节点数据逐字节相同，树的分割与子节点、叶内容和模型根节点不变。44 份目标成品的最大顶点离面距离小于 0.000084 单位。初版在 tiles-21 和 steps-17 产生额外延展，最终两例都已闭合。保留 tiles-21 的远角顶点回归测试。

**估算与复核**　对无法抵消的边做三个轴向投影，每例取最大值。目标样例估算合计从 446.06、509.08 降至 0 平方单位。原地板扫描只选所有顶点均不高于 0.01 的面，仍在 rocks-21 和 rocks-23 报警。两处均有斜面覆盖报警位置，最高点为 0.181。保留原扫描记录，另按房间半高 64 分离地板与天花板，复核 21 个地板样例，按顶点 Y 分段取中线，忽略不足 0.002 单位的行距，两套工具均无未覆盖区间。薄墙只做三维边和结构检查。

**回归**　MSVC 2022 x64 Release。先复现混合雕刻失败，再通过 gams_ui_tests 的 103 项测试，含 24 项雕刻、15 项 Vulkan。gams_tests 中编译和 BSP 检查通过 66 项，另有 2 项因未配置本机 VHLT 跳过。SnapshotBuild 另通过 14 项。已构建 build_release/Release/gams.exe。Qt 部署仍提示本地缺少 .deps/translations/catalogs.json。

**边界**　原 CSG 日志仍有警告，目标样例中 SDHLT 有 18 例，HLTools 有 22 例含 warning 关键词。此项只修复显示面，无法消除源笔刷警告或解决碰撞、泄漏。多材质处可能改变纹理分区与光照。含固体子模型、水体、特殊用途纹理等情况跳过。未使用真实地图、游戏或 HLDS 验证。

## 2026-12-13 · 扁圆柱、跨块切口与短边复测

**范围**　沿用上一轮本地工作区。整数圆柱的相邻边取整后可能共线。增加截面的一格调整，再做凸性检查。雕刻先在刀具副本处理浅折角，补用实际多边形计算共同平面。单面凹槽短边可能在 BSP 阶段消失，比较反序和有限次数的其他切割顺序。原有薄片清理权限保持不变。对已雕刻的旧 MAP 不做自动重切。

**实测**　MSVC 2022 x64 Release。修复前新增的 4 项测试和随后 2 项短边测试均复现问题。最终 84 项通过，包括 22 项雕刻、15 项 Vulkan。两套本机工具 SDHLT 1.2.0、HLTools 1.26.0 各完成 192 个复杂样例及 8 个去重基底的 CSG、BSP、VIS、RAD。上轮无法构造第二把刀具的 mixed-05 已能生成和编译。分轮测试只复用 MAP 字节完全一致的本轮编译结果，最终重新生成的 384 份含基底 MAP 均和受测文件逐字节一致。两套工具分别有 62、84 个复杂样例日志含警告关键词。

**独立复编**　最终用 SDHLT 对 423 个单刀样例逐个重跑 CSG 和 BSP，全部成功。在合成房间内按地板顶点的 Y 坐标分段，检查各段中线的 X 覆盖，忽略不足 0.002 单位的行距。最大未覆盖区间超过 0.01 单位的样例由 15 降至 0，最大值从 0.847 降至 0。42420 由 0.221 降至 0，51021 由 0.847 降至 0。该采样只能衡量这些位置的表面覆盖。

**估算与余项**　沿用上轮 BSP 反向边抵消后按三个轴向估算异常投影、每例取最大值的办法。可比 191 例的合计从 1753.49 降至 898.05、2033.34 降至 955.30 平方单位。原 25 个失败样例各有 22 个仍超过 0.01 平方单位，面积合计从 1180.21 降至 446.06、1421.36 降至 509.08。全部 192 例有 76、77 例超过阈值。与上轮相比有 8、5 例的估算面积增加超过 0.01 平方单位。疑点可能是缺面、重叠或舍入误差。局部回退与坐标详见测试报告。未用真实地图或游戏验证表现和碰撞。Qt 部署提示本地缺少 .deps/translations/catalogs.json。

**复测**　构建 `cmake --build build_qa/sound-cue --config Release --target gams_ui_tests`。设置 GAMS_VIS_TEST_SDHLT 和 GAMS_EDITOR_QA_ROOT 后运行 `gams_ui_tests`。完整过滤条件见 `build_qa/carve-complex-1213/seams/final-ui.log` 首行。合成结果保存在 `build_qa/carve-complex-1213/result8`。运行 `cmake --build build_release --config Release --target gams` 得到本地版本。

## 2026-12-13 · 连续雕刻剩余 25 例 CSG 越界与缺面复测

**复现**　基线为 11b9ea8 上的上一轮本地改动。用相同尺寸、轴向、分段和种子重新生成合成房间。四次岩石切割的新增 GoogleTest 在旧实现上复现世界固体 105 越界。25 个失败样例的 SDHLT 日志共指出 53 个越界碎块。原 MAP 中这些块的实测厚度均小于 0.25 单位。

**处理**　连续雕刻时优先换切割顺序。对上一刀生成且内容校验匹配的世界固体，检查忽略小面后的剩余半空间是否仍有界。限定非轴对齐、非大体积的极薄残片才允许随本次雕刻清理，状态栏显示数量，撤销恢复刀具与原墙。浅折角允许两端一起向刀具内部移动，按原凸体和原顶点到新边的距离复核，避免反复移动造成累计偏差。

**实测**　MSVC 2022 x64 Release。SDHLT 1.2.0 x64 和 HLTools 1.26.0 分别执行 CSG、BSP、VIS、RAD。191 个可生成的复杂结构从 166 个通过增至 191 个通过。之前失败的 14 个四次岩石、7 个混合连续雕刻、3 个薄墙和 1 个交叉槽均恢复。8 个去重基底均正常。另有 mixed-05 在创建第二把刀具时仍因非凸或重合被拦截，未计入 191 例。两套工具各有 69 和 90 个成品含警告关键词。旧 MAP 不会在打开或编译时自动重切。

**缺面与估算**　从 BSP 的世界表面消去反向配对边，在三个投影方向按顶点分段采样，取每例最大的异常投影面积。墙角 corner-17 的封闭三角缺口从 146.65 和 150.51 平方单位降至 0，台阶 steps-17 从 515.60 和 515.84 降至 0.47 和 0.32。可对比的原 166 例中，SDHLT 面积合计从 2975.88 降到 573.28，HLTools 从 2941.24 降到 611.98 平方单位。异常面积大于 0.01 平方单位的数量从 61 和 63 降至 57 和 59。全部 191 例中仍有 79 和 81 例疑点，包含各 22 个恢复编译的样例。投影异常可能来自缺面、重叠或浮点误差。

**余项**　95 个地板场景另作水平覆盖抽样。两套工具分别有 24 和 28 个样例出现超过 1 单位的未覆盖区间，最长均为 rocks-15 的 26.64 单位。这是沿 X 的采样长度，不等于缝隙的垂直宽度。原 73 个可比地板样例中没有检测到区间增长超过 0.01 单位。独立的 423 个单次凹槽用 SDHLT 运行 CSG 和 BSP，全部通过，采样缺口超过 0.01 单位的样例从 19 降至 15，最大仍为 0.847。42420 从 0.088 增至 0.221，出现小幅回退。未验证实际游戏画面、碰撞、真实地图或第三方编辑器。

**回归**　设置 GAMS_VIS_TEST_SDHLT、GAMS_EDITOR_QA_ROOT 后运行 gams_ui_tests，沿用上一轮 6 组过滤条件，通过 66 项，含 15 项雕刻和 15 项 Vulkan。涵盖编译成品覆盖、连续雕刻、原墙和刀具撤销、修改过的结果不自动清理。编译日志与样例放在 build_qa/carve-complex-1213，双工具结果位于 dual 子目录。发布构建成功，Qt 部署仍提示缺少翻译目录，项目自有四份语言 JSON 解析正常。没有发布或推送。

## 2026-12-13 · 连续雕刻、斜坡缺面与贴图方向

在上一轮未提交的浅折角修复上，用同一合成房间覆盖交叉槽、混合三刀、四次岩石、拼接地板、薄墙双孔、墙角、斜坡与台阶。先复现 3 个失败测试，交叉槽 6 个面投影退化、四次岩石产生体积 0.000033 的碎块、16 段球体挖斜坡后地板少 9152 平方单位。另测不可避免的薄片保留、预警和单步撤销。

雕刻按实际接触多边形推迟无关平面，在原始目标上比较有限种顺序，优先减少薄片和小面。单侧凹槽尽量保留原顺序，避免在健康斜坡引入新分割。只为投影退化的新切面重建 Valve 220 贴图轴。编辑器对厚度不到 0.31 单位且最小面面积不到 0.4 平方单位的输出给出预警，保留固体供检查和撤销。阈值来自合成样例，可能漏报或误报。

**实测**　MSVC 2022 x64 Release，基线 11b9ea8 加上当时工作区。设置 GAMS_VIS_TEST_SDHLT 和 GAMS_EDITOR_QA_ROOT，运行 gams_ui_tests 的 BrushCarve、BrushReshape、BrushSelection、RoadSeam、4 项笔画续建、15 项 Vulkan 共 63 项通过。上轮 423 例经 SDHLT CSG、BSP 均通过，19 例地板采样间隙大于 0.01，最大 0.847 单位。27 例出现 Illegal Brush 警告，6 例出现 Ambiguous leafnode 警告。

**复杂结构**　192 例中 mixed-05 创建第二把刀具失败，191 例进入 SDHLT 1.2.0 与 HLTools 1.26.0 各自的 CSG、BSP、VIS、RAD。两套工具均由 113 例完成变为 166 例，原有 8 例光照未完成全部恢复，剩余 25 例在 CSG 失败。8 个去重基底正常。最终调整后重新生成输入，仅重编与上一轮不同的 16 份复杂 MAP，其余逐字节核对相同。斜坡样例 slope-10 原地板和侧面面积分别由 29632、0 恢复至 38784、6336 平方单位。刀具位置与分段未变。

**估算与未验证**　消去 BSP 主模型反向成对边，在三个投影方向分段采样，任一不平衡面积大于 0.01 平方单位记为疑点。原先通过的 113 例中，疑点分别从 30、31 降至 22、22，没有新增疑点样例。全部 166 例中仍有 61、63 例疑点，含新恢复编译的 39、41 例。投影异常不能直接判定肉眼可见的裂缝。未测试反馈者的实际地图、游戏运行、J.A.C.K. 或 Hammer。未改变已雕刻地图或第三方编译器。复查目录为 build_qa/carve-complex-1213/confirmed，最终数据表为 results.csv。

## 2026-12-13 · 不规则固体雕刻后编译缺面

基线 `11b9ea8`。在 `tests/fixtures/room` 的合成房间用 8 边岩石刀具（种子 37，范围 `(-68 -81 -11)` 至 `(75 65 17)`）雕刻地板。原版 CSG 输出包含三角面，BSP 成功退出却缺面。另一个水平 16 边圆柱的上半部延伸平面切出体积仅 0.903 的薄片，CSG 报非法固体。两项新回归均先在旧实现失败。

`BrushReshape::carve` 只在临时刀具上处理极浅折角，沿刀具内部将一个实际共享顶点移到另三个顶点确定的平面。检查候选网格与原凸体的包含关系及顶点位移。遇到薄片时，`subtractBrush` 尝试先用接触目标的面切割，失败则保留原分割。原墙和撤销记录保留。投影统计按绕序处理倒扣面，另检查缺失三角形内的点。

**实测**　MSVC 2022 x64 Release。Windows 界面回归 `gams_ui_tests --gtest_filter=BrushCarve.*:BrushReshape.*:RoadSeam.*:MapEditor.StrokeExtensionKeeps*:MapEditor.StrokeExtensionJoins*:MapEditor.StrokeExtensionCanUse*:MapEditor.StrokeExtensionSplits*:BrushSelection.*:Hardware/BrushRendererTest.*/Vulkan` 通过 59 项，含 8 项雕刻、15 项 Vulkan。SDHLT 1.2.0 和 HLTools 1.26.0 各自跑完 6 个合成样例的 CSG、BSP、VIS、RAD。4 个岩石样例的最大采样缺口由 30.57、30.32、24.20、20.45 单位降至 0。圆柱结果由 14 块降为 10 块，最小体积升至 3849.02，两个工具组均通过。

**扩展实测**　SDHLT 运行 423 个合成凹槽，覆盖圆柱、圆锥、球体、岩石、不同边数、轴向和小数坐标。修复前 9 个 CSG 失败，414 个编译完成。修复后 423 个均完成 CSG 和 BSP。按成品地板面顶点 Y 值分段，在各段中间沿 X 统计覆盖区间的空隙。大于 1 单位的样例由 13 个降为 0，最宽采样缺口由 30.567 降至 0.847。修复后仍有 19 个样例的采样缺口超过 0.01 单位，26 个样例出现 Illegal Brush 警告，6 个出现 Ambiguous leafnode content 警告。此检查只覆盖采样位置，无法证明任意地图无缝。

**未验证**　未取得反馈者的 MAP，未测试 J.A.C.K.、Hammer 或游戏运行效果。未修改编译器。复现输入和输出位于 `build_qa/carve-1213/repro`，投影图与日志在 `build_qa/carve-1213`。本地构建未发布。

## 2026-12-12 · 沿笔画续建操作动画

基于 beta.16，在独立的 QA 工作区通过 Qt 鼠标和键盘事件操作合成山体，记录框选、滚动「当前选择」面板、点击按钮、从外侧端面画开放路径、拖动白点和回车生成。首尾用 Vulkan 渲染同一次生成的三维几何，青色和橙色用来区分原山体与新增段。实际编辑器的选中颜色见操作画面。视频配有本机合成的普通话旁白、操作字幕与鼠标提示。

**实测**　预览和调整期间草稿内容不变。按 Enter 后固体由 64 个增至 272 个，撤销后原始字节一致。未使用真实地图或启动游戏。[MP4](../media/overview/stroke-extension.mp4) 全片解码通过，1920 × 1080、30 帧/秒、1335 帧，时长 44.5 秒。[GIF](../media/overview/stroke-extension.gif) 为无声加速版，768 × 432，171 帧。未改动客户端。

## 2026-12-12 · Windows x64 beta.16

从 `241a3e1` 的 beta.15 升至序号 16。发布声音及天空盒浏览、SPR 预览、边角测距、出生点与传送检测、F5 存点和多语言更新。使用 MSVC 2022、Qt 6、Release 配置在 `build_release` 构建主程序和 MCP，主视口使用 Vulkan。按 beta.15 已发布摘要核验依赖，沿用原有运行库、许可和编译器工具组。[包大小与校验值](../../services/updates/README.md#现有发布流程)

**实测**　在 `build_qa/sound-cue` 运行 38 项核心回归，解压副本通过 116 项桌面测试和 13 项更新测试。桌面测试中另有 1 项原已禁用，未计入通过数。启动、合成地图导入、MCP 及从 beta.15 副本升级均通过。升级后核对 431 个文件和额外的合成 MAP。记录保存在 `build_release/publish-beta16-dec12`。未测试真实地图或启动游戏、HLDS，未构建 x86 新版。

## 2026-12-12 · 出生点与传送检测

在 `241a3e1` 和原有工作区改动上增加只读 MAP 检测。桌面使用当前草稿，F9 使用待编译版本，原有 BSP 原点检查保留。站立盒为 32 × 32 × 72 单位，出生中心在原点上方 1 单位，普通传送中心在目标上方 37 单位。检测静态墙体、地面、顶面、CLIP 和凸固体斜面。传送按目标名称解析，合并共享落点，跳过禁止玩家的入口。桌面可筛选问题并定位实体或第一个阻挡固体。

**实测**　MSVC 2022 x64 Release，`cmake --build build_qa/sound-cue --config Release --target gams_tests gams_ui_tests gams` 和 `cmake --build build_release --config Release --target gams` 成功。两组测试都在 `build_qa/sound-cue/Release` 下运行。

- `gams_tests --gtest_filter=PlayerClearance.*:MapDiagnostics.*:Qa.*Spawn*:CompilerBuild.*Clearance*:CompilerBuild.ReportsMapAndResourceIssuesTogetherBeforeCompiling:CompilerBuild.ActiveFgdIdentifiesBrushlessEntitiesAndKeepsOriginalMapLines` 通过 17 项。贴墙和刚好容纳站立盒的房间通过，侧向嵌入或上下少 1 单位均报警。模拟编译报告两种卡墙风险，移开后重试均消失。
- `gams_ui_tests --gtest_filter=EditorLayoutTest.PlayerClearance*:EditorLayoutTest.ReportFiltersLocatesHidesAndEditsWorldAtomically:EditorLayoutTest.Language*:EditorLayoutTest.HelpMenuAndF1OpenBundledManual:MapEditor.PerspectivePlacesSpawnFeetAndFgdBoundsOnRaisedFloor:MapEditor.MeasureDistance*:Hardware/BrushRendererTest.*Sky*/Vulkan` 通过 11 项，含 Windows 界面与 Vulkan 回归。未保存草稿中 2 个出生点与 2 个传送落点检出 2 个风险，筛选和两种定位未修改草稿内容及修订号。

日志与截图在 `build_qa/sound-cue` 的 `landing-*.log` 和 `player-clearance.png`。构建报告既有 C4458 和 Qt 部署缺少 `.deps/translations/catalogs.json`，应用内翻译与手册测试通过。

**未验证**　仅使用合成数据与模拟编译器。未在真实地图、游戏或 HLDS 中验证。相对传送、移动门、其他玩家、蹲姿和插件行为不在静态预测范围内。

## 2026-12-12 · 测距改用边角与实体外框

本次更新替换上一版测距规则。直接点边或角会锁定实际端点，允许同一固体上取两点。选择内部或已有的两个对象时自动求最短间距。移除中心距离，XYZ 与青线一律取自同一对端点。点实体依次使用 FGD size、模型变换后的外框、编辑器 10 单位标记框。二维虚线显示测量边界。透视拾取排除背面并按深度校正边上的位置。

**实测**　MSVC 2022 x64 Release，沿用下节回归命令。Windows 下 24 项通过（含 Vulkan），另在隔离剪贴板下通过 1 项。两固体最短间距 128，选择两端外角时二维和透视均为 202.386。同一个方块的两边或两角相距 32。两个标记框的最短间距 66.03，指定外角为 94.021，固体至标记框为 33.015。另测非对称 FGD 外框、斜面和透视边线投影。地图内容和修订号未变。

`build_release` 主程序构建成功。日志与截图位于 `build_qa/sound-cue` 的 `edge-regression.log`、`edge-clipboard.log`、`distance-corners.png`、`distance.png`。仅使用合成数据，未验证真实模型和游戏碰撞边界。实体测量框只代表编辑器采用的范围。

## 2026-12-12 · 两个对象之间的地图单位测距

在现有工作区上加入「地图 → 测量距离」和视图右键入口，快捷键 Ctrl+Shift+D。可从已有选区开始，或在二维、三维视图依次点两个对象。测距使用独立的拾取状态，青线连接最近点。右侧列出最短间距、中心间距、三个轴的中心绝对差，最多显示三位小数。选空白处清除，Esc 退出。

**测量规则**　按单个凸固体和点实体的 origin 计算。轴对齐盒取各坐标轴的最近区间，斜面用 GJK 求最近点对，接触、重叠或点在固体内部时读数为 0。固体中心采用包围盒中点。点实体的模型外形和多固体实体的整体外轮廓不在测量范围。

**实测**　MSVC 2022 x64 Release，`build_qa/sound-cue`。合成固体间距 128，点到点 80，固体到点 40。另测三轴间距 3、4、12 得到 13，以及贴合、斜面、内部点、包围盒相交但固体分离。二维和三维点选、先选后量、快捷键、清除与退出均通过。测量前后草稿修订号和 MAP 字节一致。Windows 桌面 23 项通过，含 Vulkan 渲染回归。仅隔离剪贴板用例另在 offscreen 通过。日志为 `measure-regression.log` 和 `measure-clipboard.log`，截图为 `distance.png`。

```powershell
$env:QT_QPA_PLATFORM = 'windows'
build_qa/sound-cue/Release/gams_ui_tests.exe '--gtest_filter=ObjectDistance.*:MapEditor.MeasureDistance*:MapEditor.PointLink*:MapEditor.ClipVisibilityControlsDrawingAndPickingWithoutEditingMap:MapEditor.PerspectivePlacesPointOnlyOnVisibleSurface:BrushSelection.*Marquee*:ComponentTransform.ContextMenu*:SelectionMenu.*:EntityLink.FourViewPickOrderContextMenuKeyboardAndUndo:EditorLayoutTest.Language*:EditorLayoutTest.DockShortcutsAndMessages:EditorLayoutTest.HelpMenuAndF1OpenBundledManual:Hardware/BrushRendererTest.*Sky*/Vulkan'
$env:QT_QPA_PLATFORM = 'offscreen'
build_qa/sound-cue/Release/gams_ui_tests.exe '--gtest_filter=SelectionMenu.CutAndPastePointFromMenuThenOpenItsProperties'
$env:QT_QPA_PLATFORM = 'windows'
```

`build_release` 主程序构建成功。Qt 部署仍提示缺少 translations/catalogs.json，内置词典和 F1 手册回归通过。未使用真实地图，未启动游戏或服务器。

## 2026-12-12 · 天空盒预览改为十字展开图

按参考图把原三列两行预览改成 L、B、R、F 横排，U、D 分别在 R 的上下。预览中顶面逆时针、底面顺时针各转 90°。悬停显示文件名，缺面和损坏提示保留文件名。重置恢复初始选择并清空搜索。没有修改贴图文件、预检或视口。

**实测**　在旧布局运行扩展的 `EditorLayoutTest.SkyBrowserChecksFacesBeforeStagingWorldName`，正方形尺寸和坐标断言失败。改后在默认尺寸、710×620、950×460 三种窗口下通过。合成渐变贴图验证顶面和底面旋转方向，同时验证重置、缺面、损坏、刷新、确认及撤销。沿用下节测试命令，核心 8 项和桌面 23 项均通过。日志在 `build_qa/sound-cue/cross-before.log`、`cross-core.log` 和 `cross-regression.log`。未用真实地图或游戏确认接缝。

**构建**　MSVC 2022 x64 Release 在 `build_qa/sound-cue` 构建。原 `build_release` 实例运行中，保留该实例。备份原 QA 编辑器至 `build_qa/sound-cue/gams-before-sky-cross.exe`，仅更新 `build_qa/editor/Release/gams.exe` 并校验 SHA-256。启动脚本按时间选中新版。

## 2026-12-12 · 地图属性中的天空盒浏览与六面检查

在 `241a3e1` 和原工作区改动上，为 `worldspawn.skyname` 增加「天空盒浏览…」。未指定该字段时显示空行，未选用时不写默认值。按名称筛选后异步解码当前天空，显示六个方向、文件名、目录和可用面数。确认前复查文件，选用后仍需确认地图属性。

**检查规则**　原编译预检已要求同一资源根中的六张 TGA 可解码。现在浏览器和预检共用 `assets::inspectSky`，保持资源优先级和原错误码。浏览器也可查看不完整的一组并区分缺失与读取失败。手填名称仍可编辑，编译时照常预检。

**实测**　MSVC 2022 x64 Release，`build_qa/sound-cue` 核心 8 项、桌面 23 项通过。合成数据逐面删除、逐面截断各 6 次均被拦截，分散在两处的文件不能拼成一套。完整天空通过模拟编译、打包与归档恢复。界面回归覆盖筛选、预览后损坏、修复刷新、取消、提交、撤销和 Vulkan 天空绘制。截图在该构建目录的 `sky-properties.png`、`sky-browser.png` 和 `sky-missing.png`。

```powershell
build_qa/sound-cue/Release/gams_tests.exe '--gtest_filter=*Sky*:AssetIndex.*:CompilerBuild.PreflightAndPackageReferencedGameFiles'
build_qa/sound-cue/Release/gams_ui_tests.exe '--gtest_filter=*Sky*:EditorLayoutTest.ReportFiltersLocatesHidesAndEditsWorldAtomically:EditorLayoutTest.*Properties*:EditorLayoutTest.BrowseButtonsFillIndividualResourceProperties:EditorLayoutTest.SoundBrowserStagesOnlyTheChosenSoundProperty:EditorLayoutTest.Language*:EditorLayoutTest.HelpMenuAndF1OpenBundledManual'
```

`build_release` 主程序构建成功。Qt 部署工具提示缺少翻译目录清单，应用内置词典与手册检查通过。未使用真实地图，未启动游戏或服务器。未验证游戏内显示、六面接缝和方向是否正确。

## 2026-12-12 · SPR 预览按文件头识别，保留尾部诊断

**复现**　旧版选择框按扩展名选择读取器。IDST 模型使用 .spr 后缀时误报 IDSP 或 64 MiB 错误。IDSP v2 已读完所有帧时，文件末尾多两个换行也会导致整份预览失败。新增的两个 AssetBrowser 回归用例在改动前均失败。

**改动**　文件选择框和精灵浏览器共用文件头识别。IDST 仍由 MDL 读取器完整校验，显示模型时停止精灵动画。SPR 预览只在校验全部帧后允许尾部数据，显示字节数，保留完整文件及 SHA-256。严格读取、放置与编译预检保持原有判定。截断、标识不符、版本、调色板、帧边界和大小限制分别给出中文提示。

**实测**　MSVC 2022 x64 Release，`build_qa/sound-cue` 下的 GoogleTest 核心 10 项、桌面 12 项通过，`build_release` 主程序构建成功。测试筛选如下。

```powershell
build_qa/sound-cue/Release/gams_tests.exe '--gtest_filter=Sprite.*:AssetIndex.*:CompilerBuild.PreflightAndPackageReferencedGameFiles'
build_qa/sound-cue/Release/gams_ui_tests.exe '--gtest_filter=AssetBrowser.*:EditorLayoutTest.SingleClickPreviewsModelAndAnimatedSpriteBeforeChoosing:EditorLayoutTest.BrowseButtonsFillIndividualResourceProperties:EditorLayoutTest.SoundBrowserStagesOnlyTheChosenSoundProperty:EditorLayoutTest.EditingAndBrowserPreferencesRestoreWithoutEditingTheNewMap:MdlBrowser.*:Desktop.ToolsMenuOpensIndependentReusableWindows:SoundBrowser.*'
```

**只读复测**　用户指定目录及子目录共 970 个文件。独立精灵浏览器接受数从 895 提升到 970，其中 968 个 SPR 共 8797 帧通过解码，73 个显示尾部提示，2 个 IDST 显示模型。使用 Release 库抽查选择框的普通精灵、2 字节及 194 字节尾部、两个改后缀模型。证据保存在本地 `build_qa/spr-check-1212`，真实资源未加入工程。未启动游戏或服务器，未验证游戏内兼容性。

## 2026-12-12 · 对象属性中的声音浏览器

沿用工作区已有的 WAV 浏览器。对象属性保留「…」直接选文件，声音行下拉菜单及属性栏按钮可打开独立的声音选择器。识别 FGD 的 `sound` 字段和 `ambient_generic.message`，普通文本和数字选项不变。一个实体有多个声音字段时按当前行选用。只在用户确认后回填相对路径，保留原有 `*` 前缀，实体标志不变。取消外层对话框不修改草稿，另存的音频副本独立保留。

**实测**　合成样例发现另存后文件列表刷新可能将选用路径切回原音频。将载入动作改为用户点击或激活文件，目录更新后重新定位已载入的副本。MSVC 2022 Release 在 `build_qa/sound-cue` 构建。原生 Windows 桌面回归 17 项全部通过，新用例额外连续通过 5 次，覆盖原有 WAV 选择框、两个新入口、已有路径预载、损坏文件、循环副本、多个声音字段和两层取消。未启动游戏或 HLDS，未改写真实地图。

```powershell
build_qa/sound-cue/Release/gams_ui_tests.exe '--gtest_filter=EditorLayoutTest.*Propert*:EditorLayoutTest.SingleClickPreviewsModelAndAnimatedSpriteBeforeChoosing:EditorLayoutTest.SparseLightShowsEveryFgdFieldInBothModes:SoundBrowser.*:AssetBrowser.*:Desktop.ToolsMenuOpensIndependentReusableWindows'
build_qa/sound-cue/Release/gams_ui_tests.exe --gtest_filter=EditorLayoutTest.SoundBrowserStagesOnlyTheChosenSoundProperty --gtest_repeat=5
```

## 2026-12-12 · 声音浏览器和 WAV 循环副本

在 `241a3e1` 和工作区已有修改上新增「工具 → 资源与预览 → 声音浏览器」。资源管理器支持按索引哈希打开 WAV。播放、音量、波形和 Cue 帧号使用同一份 PCM 快照。XAudio2 在声音末尾回到设定帧，界面计时器只显示进度。导出副本保留原声音、未知 RIFF 块及其余 Cue。未改动地图或实体。

**依据**　用户指定的 TWHL 实体页直接访问返回 HTTP 403。核对本机 [TWHL Tutorial: ambient_generic](https://twhl.info/wiki/page/Tutorial:_ambient_generic) 正文 SHA-256 `27e61d3f7a7cf6d398d14d7f82c60b8e0991a9ccc093db66de3466b7c54cca97` 中关于声音路径及循环的段落，并参考 [The303 的 GoldSrc 音频指南](https://the303.org/tutorials/gold_audio.htm)。推荐在第 0 帧设置 Cue。项目 CS 中英文 FGD 的标志 32 对应「不可开关」和 Not Toggled，循环时取消勾选。

**实测**　MSVC 2022 x64 Release 在 `build_qa/sound-cue` 构建，`build_release` 主程序构建成功，未启用视口对照构建。仅使用合成数据和模拟编译器。以下 GoogleTest 分别通过 16 项和 5 项。覆盖添加、更新与回读 Cue，多标记保留、无效输入、禁止覆盖、索引变更、菜单和资源入口、静音播放跨越末尾、暂停及隐藏窗口停止。模拟打包后从 ZIP 读出的循环 WAV 与另存副本逐字节相同。

```powershell
build_qa/sound-cue/Release/gams_tests.exe '--gtest_filter=Wave.*:AssetIndex.*:Sprite.*:*Wav*:*Sound*:CompilerBuild.PreflightAndPackageReferencedGameFiles:CompilerBuild.RejectsChangedPackageResourceWithoutPublishingPartialBundle'
build_qa/sound-cue/Release/gams_ui_tests.exe '--gtest_filter=SoundBrowser.*:AssetBrowser.*:Desktop.ToolsMenuOpensIndependentReusableWindows'
```

**未验证**　没有启动游戏或 HLDS，没有测量真实音频的接缝听感或各模组对非零 Cue 的解释。Qt 部署工具提示本地 SDK 缺少 `translations/catalogs.json`，GAMS 自身的界面词条独立嵌入资源。

## 2026-12-12 · 英俄界面与离线手册

基于 `241a3e1` 和工作区已有的 F5 改动。修正俄语保存状态、自动保存单位、修复审阅与历史、笔刷和点实体术语，明确英语取样、NULL 作用范围与存点操作。英俄手册同步说明编号组键位优先级、存点有效期、纹理发光、批量替换、编译设置及游戏测试副本去向。编号组只翻译显示文字，保留地图中的名称。

**实测**　新增 GoogleTest 在原词典上检出每种语言缺 205 条、重复 1 个键。四套词典各补 205 条，其中 161 条来自编译参数面板。每套有效键由 1,901 增至 2,106，源码扫描范围内缺项和重复键均为 0。第一次把语言切换加到框选用例中后，第二个区域少选一块。改用独立合成地图验证语言切换和回读，保留原框选用例及断言。MSVC 2022 Release 下[定向回归](../../build_qa/editor/i18n-regression.xml) 41 项和[桌面启动](../../build_qa/editor/i18n-start.xml) 1 项通过，含 Vulkan 合成场景绘制。Qt 部署工具提示缺少自身的 translations/catalogs.json。已核对主程序内嵌资源，英俄词典和两种语言各八章手册均与工作区文件逐字节一致。

**未验证**　未做全界面多倍率排版检查、母语审校或真实地图与游戏测试。源码扫描不覆盖所有可能的运行时拼接文本。

## 2026-12-12 · F5 自定义出生、存点与自由观看

基于 `241a3e1`。新增 `WalkNavigation` 管理当前文档的出生点、五个存点位和飞行速度。Tab 面板复用地图的 `info_player_*` 坐标，也可输入站立中心和视角。位置使用玩家中心，进入飞行时按当前眼睛高度换算。切回行走前检查实时碰撞体，位置被占用则留在原地。重新开始 F5 时若旧出生点不可用，回退到默认位置并提示。

飞行沿用 100 Hz 步长、按键配置和 Vulkan 视口。暂停行走模拟时不调用机关更新或使用操作。读点清除移动输入、速度、跳跃统计和惯性，保留本轮场景的门、灯及触发进度。关闭或更换文档后清空临时记录。新增五种界面语言的面板文字及内置手册说明。

在原实现上，存点切换与出生面板两项新增测试均失败。使用合成房间复测存读点、飞行穿墙与安全返回、坐标和朝向、暂停、按键冲突、文档切换及原始地图内容。未启动游戏或操作实际地图。

MSVC 2022 Release、Qt 6.8.1、Vulkan 本地验证通过 104 项 GoogleTest 和 `desktop_start`。本机记录在 `build_qa/f5-nav/final.xml`，对应面板截图为 `walk-menu.png`。此项功能尚未发布。

## 2026-12-12 · Windows x64 beta.15

以 `a580d57` 的性能优化为基础，将版本序号升为 15。单独使用 MSVC 2022、Qt 6.8.1、Ninja 和 Release 配置全量编译，关闭独立视口对照构建。沿用已核对摘要的 beta.14 便携包依赖，更新桌面程序、MCP、说明文件，附两份性能报告。随包编译器文件逐一核对无变化。

8 项 WAD 测试、解压副本中的 85 项桌面测试和 13 项更新测试通过。另验证启动、合成地图导入、MCP 初始化及调用。分别用 beta.13 和 beta.14 的原版安装脚本升级临时副本，核对全部 431 个文件和额外的合成 MAP。包摘要和更新渠道见[更新服务记录](../../services/updates/README.md)。本次仅提供 x64 新包。

## 2026-12-12 · 大场景、F5 和资源浏览

在 `8791463` 加上当日 WAD 优化的工作区上复测五处等待。四灯合成场景中，F5 首次绘制从 8117 ms 降至 185 ms。将已有遮挡树用于普通阴影，分割索引以保留笔刷顺序。大实体按原顺序并行构建，轴对齐盒子简化倒角和正交投影。Vulkan 同尺寸光照贴图复用绑定，扩大光追采样批次。模型搜索目录在单轮刷新内复用规范路径。

WAD 分组读取后按输入顺序发布。图库缓存名称宽度，减少重复筛选，在绘制间隙预读后续条目。新增合成回归覆盖同名优先级、筛选和顺序、预读期间重载或换包、模型重新查找、大场景编号、阴影命中顺序、光照贴图更新和光追分批。连续快速翻页仍会等待未缓存的整包读取。详见[对照数据和测试命令](../qa/browse-performance-2026-12-12.md)。

## 2026-12-12 · WAD 批量加载与 Vulkan 纹理缓存

基于 `8791463`。配置页批量添加 WAD 时只在结尾选行，计数沿用完整格式检查并跳过整包哈希。加载快照改用 Windows CNG 加速 SHA256，保留 Qt 后备路径。Vulkan 超过 128 MiB 时按上一帧的墙面和模型绘制记录先释放未使用的贴图。新增合成测试在旧实现中复现了 8 张仍在使用的贴图被全部重新上传，修复后这 8 张均可复用。

**实测**　只读测试 163 个本地 WAD，配置页批量添加中位数从 3465 ms 降到 193 ms，编辑器加载从 3254 ms 降到 433 ms。467 张纹理的合成墙面上，40 帧上传次数从 18680 降至 1480（三轮中位数）。8 项核心测试、53 项桌面测试和主程序启动检查通过。未打开真实地图，未测游戏帧率。[方法、限制和复测命令](../qa/wad-performance-2026-12-12.md)

## 2026-12-12 · Windows x64 便携版 beta.14

基于 `8737c9b` 将发布序号升至 14，在 `build_qa/review1212` 使用 MSVC 2022、Qt 6.8.1、Ninja 和 Release 配置构建。主程序保持 Vulkan，`GAMS_VIEWPORT_LAB=OFF`。核对本地 beta.13 ZIP 摘要后，沿用其运行库和许可文件。新版包含重新链接的主程序与 MCP、中文更新日志、三段操作动图和两份 QA 报告。[发布记录与校验值](../../services/updates/README.md#现有发布流程)

**实测**　解压到独立目录后，主程序启动、合成 JMF、RMF、VMF 导入、MCP 标准输入输出和本地 HTTP 测试通过。新旧版本导入结果逐字节相同。核对包内 429 个文件，其中原有编译工具目录的 27 个文件内容不变。解压副本通过 54 项桌面测试和 13 项更新测试，覆盖 Ctrl+1、Ctrl+0、纹理灯光、Vulkan 读回和更新回退。仅发布 GitHub x64 版本，未发布 x86 或更新独立签名服务，未以真实地图或游戏验证。

## 2026-12-12 · Ctrl+1 单组显示演示

中文首页增加[只显示组 1 的动图](../media/overview/ctrl-1.gif)。用当前 Qt 编辑器截取同一对合成房间的顶视图和透视图，叠加鼠标轨迹和按键提示。原有的多组切换演示仍可查看。

**实测**　在 `EditorLayers` 中增加建组后直接按 Ctrl+1 的回归检查。Ctrl+Shift+1 建组后仍可见 8 个固体和 4 个点实体。Ctrl+1 后只剩 4 个固体和 2 个点实体，Ctrl+0 后恢复为 8 个和 4 个。切换显示没有修改草稿修订号，两个视图恢复后的截图与初始画面逐一相同。GIF 解码为 14 帧，时长 11.52 秒。未使用真实地图。

## 2026-12-12 · Vulkan 视口减少整帧传输

先用 211×133 合成房间确认纯不透明帧多读回了一张深度图。桌面视口现在按后续合成需要请求深度，只有 GPU 绘制模型且调用方请求编号时才读取编号图。仅需颜色时由 `QImage` 接管读回数据，省去逐像素复制。新增空帧、遮挡、读回切换和图像寿命测试，扩展模型点选对照。

**实测**　RTX 5070 上，1280×720 纯不透明流式绘制中位耗时从 3.294 降至 0.907 ms。两个 483×252 合成视口的重绘间隔中位数分别降低约 11% 和 8%，截图一致。中庭点选中位耗时增加 4.45 µs，未确认稳定差异。启动与 103 项定向测试通过。详见[测试条件、P95 与未验证范围](../qa/vulkan-readback-2026-12-12.md)。

## 2026-12-12 · P1 工作区、资源检查与 Vulkan 回归

从 `79bc469` 和已有工作区开始，在 `build_qa/review1212` 独立构建。先用合成数据复现，再修复输出目录含游戏标记仍可写入、MAP 首实体类名冲突、旧编码 WAD 名称尾部丢失、PAK 成员延伸到目录、FGD 拼接不完整和 BSP 数值与叶区数量检查不一致的问题。BSP 的公共检查入口现在负责世界模型叶区上限，避免报告与视口给出不同判断。

**实测**　相同可见集合分散在 2,048 个偏移时，复用上次解码的面集合，排名中位耗时从 21.933 降至 3.170 ms。Vulkan 待上传纹理按下标移除，首帧前反复创建和释放后的待处理数从 258 降到 2。Windows 桌面 CTest 改用原生窗口插件。键盘路线测试隔离桌面鼠标转向，保留单独的转向验证。两套合成场景的前后截图一致。小房间点选 P95 有波动，未验证整体视口提速或长期显存稳定性。

合成测试命令、发现和限制见[中文复审报告](../qa/p1-review-2026-12-12.md)。

## 2026-12-12 · 对象属性中的位置精度

智能模式把 `origin` 的三个分量各自四舍五入到两位小数，省略末尾的零，舍入得到的负零显示为 `0`。只有三个分量都能解析为有限数值时才缩短显示。原始模式、双击编辑和复制均读取原文。

**实测**　在合成地图的灯光实体上复现了反馈中的坐标。打开编辑框并直接确认后，实体坐标和草稿修订号均保持原值。5 项相关界面测试通过，覆盖智能显示、原始模式、整数、混合小数和无效坐标文本。真实地图未测试。[操作动图](../media/overview/origin-display.gif)

## 2026-12-11 · 最近功能的操作动图

中文 README 新增[纹理灯与 F9](../media/overview/texture-light-bounces.gif)和[对象库地形换形](../media/overview/terrain-variations.gif)两段演示。画面取自 `a517bac` 的 Qt 编辑器，使用合成地图、合成纹理和独立对象库。

**实测**　在 Vulkan 主视口给 PANEL 调色和调亮，保存后核对 RAD 文件及 F9 标题中的 4 次反射。在对象库连续换形两次，比较预览图，在顶视图单击后核对新增的 40 块固体，再次选择条目并逐像素核对原形预览。

此次录制只验证编辑器操作；最终烘焙效果和游戏内表现未在录制中验证。

## 2026-12-11 · 在 F9 中确认本次光照反射次数

普通模式在「运行 LIGHT（RAD）」标题旁显示本次反射次数。打开 F9 和从「纹理发光」返回时读取当前地图所用的 RAD 首行。优先使用已保存的次数，其次使用专家参数中的 `-bounce`；两处均未指定时显示「反射次数由编译器决定」。跳过 RAD 时单独显示「本次跳过」，避免与执行 RAD 但反射 0 次混淆。

专家页命令预览和构建代码共用合并已存次数与附加参数的函数。用户可在编译前核对有效参数，原来填写的参数仍保留在编辑框中。

**实测**　在合成房间中，专家参数原为 2 次，从 F9 打开纹理发光并保存 4 次后，标题立即变为「运行 LIGHT（RAD） · 反射 4 次」。再次试调到 8 次并取消，标题仍为 4 次；重新打开 F9 并启动光照编译，本机 SDHLT 确认执行了 4 次。23 项界面测试和单独的快照重播测试通过。[界面与编译器对照](../../build_qa/editor/f9-count-title-native.xml) · [界面测试](../../build_qa/editor/f9-count-title-ui.xml)

## 2026-12-11 · 将纹理发光的反射次数用于 F9

「反射次数（预览和 F9）」与纹理灯定义一起原子保存。RAD 首行注释记录 0～8 的次数，保留原文件的 BOM、换行和其余注释。重新打开会读回已存次数。没有该注释的旧 RAD 继续使用原编译参数，窗口初次预览为 1 次。

完整构建和单独重算光照均从冻结的 RAD 读取次数。已有手写 `-bounce` 时，编译器只接收一个以已存次数为值的开关。历史重播使用原快照。共享同一 RAD 的地图也共享这个次数。

**实测**　在合成房间中，从 F9 窗口进入「纹理发光」并保存 4 次。随后通过 F9 和工作台分别重算光照，两次构建都只传入一组 `-bounce 4`，本机 SDHLT 的运行日志都报告 4 次，且生成的 BSP 含有亮面。合成编译器测试另核对了 0 次、覆盖旧参数和历史快照重播。本次原生编译验证使用 SDHLT。[SDHLT 实测](../../build_qa/editor/f9-bounces-native.xml) · [快照测试](../../build_qa/editor/f9-bounces-snapshot.xml) · [界面测试](../../build_qa/editor/f9-bounces-ui.xml)

## 2026-12-11 · 纹理灯预览可调 0～8 次反射

「预览反射次数」在每次打开纹理发光窗口时默认为 1，设为 0 可单看直射光。改变次数会清除原次数的光照贴图并复用场景的遮挡索引。每个采样点先发出 16 条路径；选多次反射时，每个首次命中点再向 8 个方向继续采样，之后逐段延伸。每次命中都乘上该面的反射颜色，并检查到发光纹理的遮挡。只改灯色或亮度时复用这些贡献。预览深度独立于纹理 RAD 文件和编译参数。

**编译实测**　在合成房间中，隔板挡住低处的灯光，架子底面主要通过天花板和地面的连续反射受光。用本机 SDHLT 分别编译 0、1、2、4、8 次反射，架子底面中心的红色光照样本依次为 0、0、66、69、69；换成蓝灯后，变化转到蓝通道。[对照数据](../../build_qa/rad-preview-depth/comparison.json) · [测试地图](../../tests/fixtures/room/bounce-shelf.map)

**视口实测**　对同一张地图采集 Vulkan 视图的架子底面中心像素。0 次和 1 次均为 RGB (32,32,32)，2 次为 (49,32,32)，4 次和 8 次均为 (50,32,32)。换成蓝灯后颜色通道互换，切回 1 次后恢复原来的灰色。界面测试同时检查保存、取消和重新打开时的预览次数。[测试结果](../../build_qa/editor/bounce-depth-verified.xml)

**估算范围**　编辑器按有限路径采样，每段最远 1024 个地图单位。与 F9 的对照用于核对反射路径和染色趋势。真实大图切换次数的耗时和最终亮度误差未测量。

## 2026-12-11 · 在 3D 视图预览纹理灯的一次漫反射

编辑器的两种光照模式按表面采样。每个采样点沿 16 个固定的余弦加权方向寻找反光面，再检查反光面到纹理灯的可见性。两段各取附近 1024 个地图单位，使用静态固体的包围盒树加速查询。WAD 纹理的平均颜色决定反光颜色，缺失纹理按中性灰估算。间接光和直射光缓存在对应纹理的光照层，拖动颜色、亮度时重新着色。保存后的编辑器光照视图也采用相同算法。

**实测**　封闭合成房间内，白地面位于顶灯和架子下方。在 F9 使用的本机 SDHLT 工具上分别指定零次、一次和默认八次反射。架子底面中心的 BSP 光照样本在红灯下依次为 RGB (0,0,0)、(45,0,0)、(46,0,0)，换成蓝灯后亮度出现在蓝色通道。[合成地图和编译对照脚本](../../build_qa/rad-bounce-shelf/compare.py) · [BSP 样本](../../build_qa/rad-bounce-shelf/comparison.json)

同样的房间几何在 Vulkan 编辑器中，架子底面中心像素随红灯、蓝灯分别变为 RGB (47,32,32)、(32,32,47)。单独把光路的任一段挡住，间接光采样都恢复到基线。12 项光照与界面测试通过。另一次 63 项回归中两项 F5 自动过门用例首次失败，单独重跑均通过。[预览测试](../../build_qa/editor/bounce-final-tests.xml) · [过门复测](../../build_qa/editor/bounce-f5-repeat.xml)

**估算范围**　预览用于判断附近哪些表面会染色。采样方向、纹理反射率、距离范围和反射次数与最终 RAD 有差异。真实地图上的首次计算耗时和逐像素亮度误差未测量。

## 2026-12-11 · 在 3D 视图实时调整纹理发光

纹理发光窗口把已保存的定义与待保存的改动合成内存预览。色盘在拖动过程中发布当前颜色，取消色盘会退回打开色盘前的试调。亮度滑块使用对数刻度，数字框可精确输入。窗口合并连续输入，每次重绘取最新值。保存沿用原有的文件版本检查和原子写入。

调整期间，普通 3D 视图临时显示传统光照，原有的光追视图继续使用光追模式。编辑器为发光纹理分别缓存单位白光对各表面的贡献；同一纹理改变颜色和亮度时，只需用新的 RGB 重新合成已采样的光照。关闭后恢复视图模式，重新从磁盘定义显示光照。F9 仍负责最终烘焙。

**实测**　在 RTX 5070 的 Vulkan 视口中读取合成场景的画面像素，确认拖动亮度、在打开的色盘中从红色调到蓝色，以及取消后恢复原状。另用合成地面核对周围表面的受光变化和光照缓存复用。10 项相关测试全部通过。真实地图上的拖动帧率未测量。[测试结果](../../build_qa/editor/rad-live-tests.xml)

## 2026-12-11 · 从地图表面设置 RAD 纹理灯光

在 3D 选择工具的右键菜单、F7 纹理栏和 F9 普通模式中加入纹理发光设置。右键取实际命中面的纹理，F7 取当前纹理，F9 列出本图使用的纹理和 RAD 中已有的条目。可以连续编辑多张纹理，一次保存。颜色和亮度按纹理名写入，保留其余条目和注释。保存前核对磁盘版本，整份文件原子提交。编辑器光照预览和设置窗口共用 RAD 读取逻辑。

工程指定的 RAD 优先，独立 MAP 和未指定 RAD 的工程按 MAP 文件名查找。F9 冻结当前 RAD 并向光照编译器传入 `-lights input.rad`。仅重算 RAD 时，已验证 BSP 快照允许替换光照定义，继续核对几何等前置输入。教程依据为本机校验过的 TWHL《Texture Lighting》，其中每行用纹理名、RGB 和亮度指定面光源。[教程](https://twhl.info/wiki/page/Tutorial:_Texture_Lighting)

**实测**　在独立 QA 目录使用内置 SDHLT x64 编译合成房间，从同一份 BSP 分别运行亮度 0 和 `GRID 255 96 24 850`。两次 BSP 光照数据均为 4350 字节，RGB 样本均值从 165.06、159.68、148.32 变为 227.92、140.64、78.43。真实地图和游戏内画面未验证。[光照数据对照](../../build_qa/texture-light-native-jhw8upyi/comparison.json)

Windows 标准 Vulkan 版本通过 6 项界面与光照测试和 13 项编译快照测试。F9 用例通过颜色选择器设置 RGB 和亮度，并核对单独重算 RAD 使用的冻结文件。[界面结果](../../build_qa/editor/texture-light-ui.xml) · [编译快照结果](../../build_qa/editor/texture-light-snapshot.xml)

## 2026-12-11 · 在对象库预览自制泥地的不同起伏

对象库按固体的实际形状识别共用水平底面的三角地形。换造型时，从原始条目读取各块顶面的三个角，在相同的平面坐标采样同一组高度变化，并缩放到原来的总高度。每次预览只修改顶面的几何，继续沿用原条目的侧面、底面、逐面材质和实体分组。原有个人库使用相同的读取路径。

预览在后台生成。用户选定后，网格放置使用预览中的那份固体。切换条目或关闭窗口会取消待完成的请求。合成测试覆盖笔画泥地、矩形山体、逐面贴图、接缝、连续换形、重新打开条目和放置后撤销。[对象库回归用例](../../tests/integration/shape_library.cpp)

**实测**　MSVC 2022 Release 标准 Vulkan 构建通过。Windows 上 9 项对象库合成测试通过，连续换形再放置的界面用例另重复 15 次通过。3 项剪贴板回归均在隔离剪贴板环境通过。真实地图与游戏内行走效果未验证。[对象库结果](../../build_qa/editor/library-variation-tests.xml) · [剪贴板结果](../../build_qa/editor/library-variation-clipboard.xml)

## 2026-12-11 · 视口菜单按「3D 视图」分组

视口左上角的选择器、「当前视图类型」和「新建独立视图」共用带 2D 或 3D 前缀的模式名称，三个正交视图之后显示不可选的「3D 视图」标题。布局仍按原有编号保存。四视图交互测试核对三个入口的分组和文字，并从下拉列表逐项切换模式。

## 2026-12-11 · 光追预览复用视口的 Vulkan 设备

把首次切入拆开计时，发现重复创建 Vulkan 逻辑设备耗时最多，三次中位数为 184.5 毫秒。现在普通视口在显卡支持硬件光追时创建一个同时支持绘制和阴影查询的设备，首次切入光追沿用它。每个光照场景仍有独立的几何加速结构、查询缓冲和命令池。设备由视口和场景共同持有，最后一个使用者退出后才释放。无法共用设备时，视口沿用原来的 Vulkan 初始化路径。

新增 Vulkan 回归测试，在同一设备上建立两个光追场景，销毁视口及其中一个场景，再核对另一个场景的天空、遮挡命中和未命中结果。[首帧分段、同图对照与首次转头复测](../qa/viewport-eight-modes-fps.md#光追首帧的耗时分解)

## 2026-12-11 · 合并可见面的首帧阴影查询

光追视口过去会在每个可见面的最后一条阴影射线处等待 GPU。现在按原绘制顺序暂存最多 128 个不透明绘制面，使多个较小光照贴图共用一次 Vulkan 查询，每次最多 2,304 条射线。按面和光源通道写回采样，已缓存的贴图直接复用。每个面保留自己的采样结果，绘制期间缓存淘汰也能取到该面的颜色。新增回归将一次混合请求与逐面 CPU 求交结果对比，覆盖遮挡、空请求、已缓存的面、灯光开关和上一帧样本。[同图首帧与转头实测](../qa/viewport-eight-modes-fps.md#缩短首次切入光追的等待)

## 2026-12-11 · 修复光追预览首次转头的慢帧

对上一版做三次冷启动，首次左右转头经过相同角度时都出现约 100 毫秒的停顿。临时计时捕获到可见模型绘制数从 55 增至 56 时，Vulkan 后端扩容了所有绘制共用的常量缓冲，连带清空 8,391 个材质绑定。现在每页容纳 64 份绘制参数，第一页保留墙面和天空的位置，模型按需使用后续位置和页面。每页的绑定始终引用自己的缓冲。新增回归覆盖可见实例增减、跨两次分页边界、拾取编号和墙面光照。[桌面对照与分段计时](../qa/viewport-eight-modes-fps.md#首次转头的慢帧)

## 2026-12-11 · 减少光追预览的等待

过去，每个面都要为每盏有贡献的灯单独等待一次显卡。现在把同一面上不同灯的阴影射线放进同一批，最多 2,304 条，按原有光源顺序写回各自的灯光通道。透视窗口只保留最近一种光照算法的结果。切换显示模式时检查外部 RAD 的发光定义，再次绘制光照前按草稿、修订号、场景笔刷和算法核对缓存。

**实测**　本机合成大图从普通纹理切回光追的等待由 2.55 秒降至 26 毫秒。回归测试逐点比较 48 × 48 光照贴图的 Vulkan 和 CPU 结果，覆盖天光、可切换聚光灯和点光源。[帧时间、画面对照与验证范围](../qa/viewport-eight-modes-fps.md#光追预览优化后复测)

## 2026-12-11 · 透视视口的八种显示模式

视口左上角、窗口菜单、独立窗口及 Tab 循环共用八种透视模式。原有模式保留已保存的编号。新增光照贴图网格、估算平滑组、传统直射光和带遮挡的光追预览。光照预览读取当前草稿和项目 RAD，复用 F5 的灯光采样逻辑。支持 Vulkan 1.2 和 `VK_KHR_ray_query` 的设备可为静态墙体建立加速结构，按表面批量查询阴影。没有硬件支持时使用 CPU 求交。在开发环境中，glslang 可从 `shadow_query.comp` 重建随源码提供的 SPIR-V。

**实测**　Windows x64、MSVC 2022 Release、本机 RTX 5070。21 项合成测试通过。实际点击下拉框能逐项切换，独立窗口可恢复光追模式。改变纹理比例或光照采样间距会改变网格。硬件查询在遮挡板下得到与 CPU 相同的阴影采样，并正确区分天空与实体顶棚。主程序启动冒烟测试退出码为 0。[GoogleTest 记录](../../build_release/view-modes-qa/verified.xml) · [光照贴图网格截图](../../build_release/view-modes-qa/perspective-7.png)

**估算**　平滑组按同实体的共边关系和 45° 法线夹角推断。照明视图估算直射光与静态阴影，最终游戏光照由 RAD 编译决定。

**未验证**　大型真实地图的帧率、首次建立光追场景的耗时，以及其他显卡上的表现。

## 2026-12-10 · Vulkan 静止视口的点选高亮

在主程序分段测量后，将静止 Vulkan 帧中已完成遮挡和透明合成的点实体编号保留到下一次绘制。点击直接查询所见像素，墙面与面的射线判定沿用原逻辑。转头、F5 和没有点实体的场景继续使用各自原有路径。新增玻璃前后遮挡与视口缩放回归测试，比较整帧编号和单像素拾取结果。[计时方法与复测结果](../qa/vulkan-pick-latency.md)

## 2026-12-10 · Vulkan 接入主程序透视视口

自动选择优先 Vulkan，手动后端设置可保存。Vulkan 复用主视口的墙面批次、模型动画和材质，写出颜色、实体编号和供透明表面合成的倒数深度。三后端共用的 GPU 回归用例覆盖墙面遮挡、纹理镂空、模型编号和静态缓存复用。[主程序交互实测记录](../qa/main-viewport-vulkan.md)

## 2026-12-10 · WAD、透明材质与动态 MDL 的三后端复测

在原合成方柱地图的 QA 副本上加入玻璃和骨骼动画实体，以点选颜色和面编号核对三个后端的画面。六轮桌面测试中，转头帧间隔 P95 为 8.48–8.50 毫秒。Vulkan 在不等待桌面刷新的完整离屏帧测试中耗时最短，正式主视口透明合成与编辑工具的端到端收益仍待验证。[场景、计时结果与复测方法](../qa/viewport-api-rich.md)

## 2026-12-10 · 三种 3D 后端的同画质对照

在独立 QA 窗口中，用 76,800 个三角形的合成 MAP 核对了 Vulkan、OpenGL 和 D3D11 的桌面转头帧间隔与点击到可见高亮的延迟。RTX 5070 上交错运行六轮，每个后端的 288 次点选均通过像素验证。三个后端的转头 P95 均在 8.47–8.48 毫秒之间。正式编辑负载的接入收益仍待验证。[实验条件与逐轮数据](../qa/viewport-api-compare.md)

## 2026-12-07 · 编译副本自动接入工具 WAD

编译任务按 CSG 实际选择的工具组寻找 `sdhlt.wad`，优先查看执行文件所在的工具包，再看共享目录。SDHLT 和 HLTools 会在编译快照中归档该 WAD，并在暂存 MAP 中追加缺少的引用。已有同名 WAD 和原有顺序保留。源 MAP 字节保持原样，历史重跑按快照内容复现自动追加的引用。

**实测**　SDHLT 1.2.0 和 HLTools 1.26.0 对只声明 `grid.wad` 的合成房间分别按 F9 跑完四个阶段。暂存 MAP 的引用为 `grid.wad;sdhlt.wad`，源 MAP 与快照里的 MAP 均保留原始字节。13 项快照和工具 WAD 回归通过。[F9 验证](../../build_qa/automatic-sdhlt-wad-2e0e76c7/f9-results.log) · [回归测试](../../build_qa/automatic-sdhlt-wad-2e0e76c7/regression.log)

## 2026-12-07 · 便携版内置 SDHLT 与 HLTools

Windows 构建可通过 `GAMS_BUNDLED_SDHLT_DIR` 和 `GAMS_BUNDLED_HLTOOLS_DIR` 接入已解压的本机工具包。构建产物和 CMake 安装目录会携带可执行文件、配套资源和随包许可证。编辑器的空目录会按所选工具组查找程序旁的内置版本，完整工具组需能解析 CSG、BSP、VIS、RAD。明确指定目录或阶段程序时沿用该配置。

HLTools 官方示例为 `bsp port` 指定 `sdhlt.wad`，上游 Windows 包没有独立 WAD。便携版从所提供的 SDHLT 包共享该 WAD。与官方仓库核对过的文件为 WAD3，包含 27 张工具纹理，包括 `SOLIDHINT`、`BEVELHINT`、`SPLITFACE`。该文件不覆盖 HLTools 文档中的全部名称。 [HLTools 工具纹理说明](https://github.com/speedrun-16/hltools#tool-textures) · [SDHLT 官方 WAD](https://github.com/seedee/SDHLT/blob/master/tools/sdhlt.wad)

**实测**　用本机已有的 SDHLT 1.2.0 和 HLTools 1.26.0 做便携版测试。两个工具组在执行文件目录留空时都通过 F9 四阶段合成房间编译，且各自从随包路径载入工具 WAD。 [F9 结果](../../build_qa/bundled-compilers-9a3cbe45/f9-results.log)

## 2026-12-07 · VHLT 地形分层编译

岩壁的两条 `Ambiguous leafnode content` 分别位于原始岩壁的 x≈−323 和续建第二个转弯的 x≈285，均出现在 Hull 2。山体的 13 条集中在 x=−32 到 134，横跨原始段末端和续建第一直段。给合成房间补上测试封板后，单编原始山体和单编续建段都没有该警告，合编可复现。对照还覆盖了笔刷顺序、近似轴线坐标量化、碰撞壳算法和只拆结构层。

F9 为 VHLT 的正常 CSG 与 BSP 提供一次性分层选项。在编译副本中，把平底、实心的生成地形沿距底面 4 个单位的高度裁开。底层保留在 worldspawn，上层作为保留碰撞的 `func_detail`，原有外表面平面和贴图映射沿用。真正的地图封口仍由世界几何承担，上部依赖结构封口或 VIS 遮挡时继续用普通编译。快照记录分层前的 MAP 哈希。[VHLT 的细节层说明](https://wiki.svencoop.com/Func_detail) · [TWHL 编译优化教程](https://twhl.info/wiki/page/Tutorial:_Total_Map_Optimisation_Part_3_(wpoly,_clipnodes,_engine_limits,_compile_parameters))

**实测**　同样的两张合成图用 F9 做普通与分层对照。岩壁的 BSP 区域警告从 2 条降到 0，山体从 13 条降到 0。四阶段编译通过，非法固体和漏点均为零。外露面共采样 3,846 处，均找到渲染面。故意保留的 4 单位断口仍生成漏点定位线。按源几何估算玩家碰撞参考高度，分层后最大差值约 0.072 个地图单位；原山体 x≈−292 一处站立碰撞旧版低约 33.5 单位，分层后与参考吻合。未进行游戏内走测。[警告坐标](../../build_qa/stroke-bsp-leaves-f9-f605dc5b/bsp-warning-locations.csv) · [F9 结果](../../build_qa/stroke-bsp-leaves-f9-f605dc5b/f9-results.log) · [BSP 采样](../../build_qa/stroke-bsp-leaves-f9-f605dc5b/measured.log)

## 2026-12-07 · 续建时拆分带折顶的地形笔刷

同一条笔画在岩壁和山体样本上分别触发 10 条、11 条 VHLT `Illegal Brush (edge without opposite face)`。报警编号都属于续建段，关闭碰撞壳生成的诊断对照没有这些警告。将有两片相交斜顶面、四个直立侧面和水平底面的笔刷沿顶面交线垂直拆成两个凸笔刷，可以沿用原来的外表面平面和接头。包含拆分的续建段在非轴对齐接面保留普通纹理，避免 `SOLIDHINT` 改变 BSP 切分后漏掉外露三角面。三角棱柱的地形做法可参阅本机存档的 [TWHL Advanced Terrain Creation](https://twhl.info/wiki/page/Tutorial:_Advanced_Terrain_Creation)。

**实测**　两张合成地图各拆分 53 块续建笔刷。VHLT 的 F9 正常样本均跑完 CSG、BSP、VIS、RAD，`Illegal Brush` 和漏点均为零。与旧版普通纹理 BSP 对照，岩壁 1,108、山体 1,089 个外露面采样点均有渲染面。故意拉开 4 单位的岩壁对照仍生成漏点定位线。HLBSP 仍报岩壁 2 条、山体 13 条 `Ambiguous leafnode content`。21 项相关回归通过。[F9 记录](../../build_qa/stroke-brush-hulls-f9-411c691d/f9-results.log) · [BSP 采样](../../build_qa/stroke-brush-hulls-f9-411c691d/measured.log) · [回归测试](../../build_qa/stroke-brush-hulls-f9-411c691d/regression.log)

**估算**　用源几何和轴对齐碰撞盒计算参考接触高度，续建区每张地图、每个碰撞壳采样 1,141 个位置。修复后最大误差低于 0.072 个地图单位。普通纹理与保留原有 `SOLIDHINT` 的版本在 Hull 1、2、3 的 BSP 碰撞采样一致。未进行游戏内走测。

## 2026-12-07 · 沿笔画续建保留外露面的纹理

重建弯曲截面时，原本埋在地形内部的 `SOLIDHINT` 面可能被选作新外露面的纹理来源。续建先用同一笔刷上朝向最接近的普通纹理。若这一块笔刷没有普通纹理，就从选区或当前纹理取用。在支持 `SOLIDHINT` 的 CSG 与 BSP 组合下，worldspawn 的新面必须由一块相邻实心笔刷完整盖住，才会保留继承的 `SOLIDHINT`。检查使用生成后的面，并沿用顶点对接的覆盖检查。续建还会保留两侧斜率不同的接棱附近的普通纹理，避免 VHLT 分别舍入两侧平面时露出细缝。

**实测**　同一条折线路径续建合成岩壁和山体，VHLT 的 F9 流程编译了八组正常样本。修复后的自动续建在岩壁 1,108 个、山体 1,089 个外露面采样点均找到渲染面，生成的外露 `SOLIDHINT` 面为零。原有 `Illegal Brush` 警告的编号一致，岩壁 10 块、山体 11 块。每组每个碰撞壳采样 2,583 个位置，Hull 1、2、3 的命中高度与普通纹理对照完全一致。Hull 0 岩壁最大变化约 0.025 个地图单位。故意拉开的 4 单位接缝仍生成漏点定位线。未进行游戏内走测。[F9 记录](../../build_qa/solidhint-stroke-f9-8e41a726/f9-results.log) · [BSP 对照](../../build_qa/solidhint-stroke-f9-8e41a726/measured.log)

## 2026-12-07 · 斜坡接头内部使用 SOLIDHINT

当当前 CSG 和 BSP 都支持 SOLIDHINT 时，顶点对接会给移动侧的完全埋住的斜坡接面换纹理。自动处理要求同属 worldspawn、存在反向共面、接面的所有角都落在同一块固定的实心笔刷中。贴图调整和对接几何一同撤销。

实测在同一岩壁和斜坡样本上用 F9 编译两份仅四处纹理不同的 MAP。VHLT 四阶段均通过，BSP 面数从 380 减至 371，站立和蹲伏各 2,247 个碰撞高度采样一致，无漏点。旧 ZHLT 配置对接时没有自动贴纹理。两份都出现 146 号笔刷的反向边配对警告。实验中关闭碰撞壳、换用 legacy 扩张，或将该坡顶折线下的凸体拆成两个三角柱，均不再出现该警告。取整到 0.001 个地图单位仍可复现。未验证游戏内移动。[编译和碰撞记录](../../build_qa/solidhint-dock-f9-eba2c5ab/f9-measured.log) · [警告对照](../../build_qa/solidhint-dock-f9-eba2c5ab/146-results.log)

## 2026-12-07 · 多条顶点接缝先预览再应用

顶点对接收集所有面对选区的连续候选边，分别保留长边、近处短边和断口两侧。固定笔刷之间被相邻实体挡住的拼接面不会列为候选。多候选时画出候选轮廓，选中一段后高亮移动边和固定边，按「应用对接」才写入草稿。Esc 取消时保留当前修订。

实测使用短台遮挡长边、两侧各距 8 单位和固定轮廓中间断开三组样本。每组均列出两条候选。取消保留原始 MAP，确认只应用选中的候选，固定组源记录保持一致，能整次撤销。F9 使用本机 ZHLT，选择长边及选择等距负侧后四阶段通过，均无漏点。断口样本的测试窗置于未选段下方，BSP 仍输出通向该开口的漏点文件。三个样本读回的笔刷均为闭合凸体，预检无非法固体。游戏内渲染未验证。[回归记录](../../build_qa/dock-candidate-f9-c0d84ef3/test.xml)

## 2026-12-07 · 修正沿笔画续建的贴图轴

弯曲截面重建后，原来的贴图轴在某些斜面上会失去一个方向，或变得接近平行。生成续建段时优先保留稳定的投影，必要时按新面自动选择 Valve 220 的 U、V 轴。顶点拖动和对接重建表面时也检查沿用的贴图轴。

实测复用同一段 136 块岩壁，沿原路径增加 84 块，拖开 4 个地图单位后，再对接新旧两段。三份 MAP 的 1,291 个面定义点与上轮一致。F9 在拖开的副本中产生 BSP 漏点文件，对接后无漏点。对接后的 229 块笔刷均可重建闭合凸体，编译预检无非法固体或无效贴图轴，本机 ZHLT 完成 CSG、BSP、快速 VIS 和 RAD。测试流程未重设贴图，也未启动游戏。[F9 回归](../../build_qa/cliff-axes-f9-fed9304e/cliff-f9.xml)

## 2026-12-07 · 生成时核对地形接缝

岩壁和山体沿用共用截面的三角柱生成方式。按最终坐标检查每段四条带的分块数量、每条对角线、带与带之间以及前后两段的公共侧面。闭环追加尾段到首段的检查。缺块或接面四个顶点无法反向一一配对时，预览和生成均返回错误。自由笔画还会拒绝高度太小、计算后顶点与底面重合的岩块。

实测在 S 形岩壁中分别错开一块和删去一块，并在闭环中只拉开首尾接头，校验均返回失败。通过草稿生成入口验证高度塌陷时不会写入部分地形。重新生成整数和小数坐标的 S 形、闭环四组样本，读回 1,896 块、2,599 处接缝。四个合成测试房间均通过本机 ZHLT 的 CSG 和 BSP 漏点检查。独立绘制的两组地形之间的接缝及游戏内渲染未在本次验证范围内。[防错测试](../../build_qa/prevent-terrain-gaps-77cabb3d/terrain.xml) · [读回记录](../../build_qa/prevent-terrain-gaps-77cabb3d/roundtrip.log)

## 2026-12-07 · 岩壁底面与地面齐平

方块工具生成岩壁时，各三角柱的底面统一使用绘制框最低的世界 Z 坐标，随机种子继续控制上方的岩壁轮廓。已有岩壁可选中整组并使用右键菜单的「拉平岩壁底面」。命令取所选岩块的最低点作为共同高度，只沿 Z 轴移动底面顶点，整组校验通过后一次写入草稿。

实测通过 [39 项合成测试](../../build_qa/flat-cliff/tests.xml)及编辑器启动自检。测试覆盖多个随机种子、三个绘制视图、整组拉平与撤销，以及保留山脊和相邻地面。未在用户的原地图上验证编译后的接缝。

## 2026-12-07 · 指定两个组合对接

顶点对接从选区读取变形组和固定组。先选的一组提供待调整的顶点，按 Ctrl 加选的一组提供目标轮廓。取消加选某组时同步移除该组的选择记录。一次框选两个已有组合时，界面显示两组的纹理、数量和首块编号，由用户指定变形方。两个组合之外的固体不参与匹配。

**实测**　Windows x64 合成地图中，以 64 块岩壁为变形组、两块平板为固定组，在两者之间另放一块更近的固体。只选一组、加选第三组时草稿均未改变；移除第三组再对接，岩壁的 9 个位置贴到所选平板，两块平板及中间固体原始字节保持完整。另测了反向选择、框选两组时指定方向或取消、两次框选散块以及整次撤销。31 项相关测试通过，发布目录的桌面程序通过启动检查。[测试记录](../../build_qa/group-dock/tests.xml)

**未验证**　视频所示原始地图未实测。

## 2026-12-07 · 一键自动贴合岩壁顶点行

「顶点对接」现在是即时命令。选中岩壁后点击一次，编辑器从旁边固体中寻找连续轮廓，把岩壁朝向它的上、下沿分别对齐。岩壁原有两点之间遇到目标折点时，在该位置切开受影响的固体。所有局部改动统一验证后写入一次撤销记录。

**实测**　Windows x64 合成场景中，选中 64 块岩壁并点击一次，朝向平板的 9 个位置全部对齐。核对了每块岩壁的顶点、平板原始字节、重复点击和一次撤销。另测了两块道路相接处的转弯与升降、目标仅覆盖岩壁中段、固体实体归属、隐藏和远距离目标。30 项相关回归及编辑器启动检查通过。[测试记录](../../build_qa/auto-vertex-row/tests.xml)

**未验证**　未在附件所示的原始地图上实测。

## 2026-12-07 · 顶点对接

「当前选择」中的「自动接缝」改为「顶点对接」。拖动顶点时在选区外的可见固体上查找角点、边和面，四视图用青色圆圈显示有效吸附位置。透视图按深度还原斜边上的三维落点。共用顶点沿用顶点工具的批量凸体校验和单次撤销。

**实测**　Windows x64 上用 64 块合成岩壁和一块平板复现了视频中的局部对接。检查了共享顶点贴住板边、其余岩块与平板的 MAP 记录保持原样，以及一次撤销恢复原始字节。另用斜坡检查二维角点、斜边、斜面和透视图斜边，覆盖 Esc 取消及松在空处。24 项几何与编辑测试、4 项面板与语言测试通过，编辑器启动检查通过。[几何测试记录](../../build_qa/vertex-dock/tests.xml) · [面板测试记录](../../build_qa/vertex-dock/panel.xml)

**未验证**　附件提供了操作视频和截图，原始 MAP 的对接效果未验证。

## 2026-12-06 · 地图工具栏图标

重绘空心房间、四个几何编辑开关和六个三维显示开关。特殊纹理透明用叠放的玻璃片表示，实体透明度用双色水滴表示。按钮继续沿用原动作、悬停说明和选中状态。

**实测**　Windows x64 原生 Qt 工具栏以 20 × 20 显示图标。用合成房间检查了深色主题截图，图标、工具栏操作、语言资源和两种 GPU 后端的透明度回归共 5 项通过。新版编辑器通过启动检查。[工具栏截图](../../build_qa/editor/tool-icons/map-tool-icons.png)

## 2026-12-06 · 三维编辑视图的特殊纹理透明开关

地图工具栏的「½ 特殊纹理透明」复用编辑器已有的四组辅助纹理分类，按面决定显示效果。开关默认关闭，选择保存到用户的编辑器设置。开启时，辅助面的不透明度减半；静态 GPU 缓存保留普通面，辅助面按相机深度与其他半透明内容合成。

**实测**　在 Windows x64 运行 23 项工具栏和渲染回归，全部通过。合成场景由近到远放置红色 CLIP 面、蓝色 AAATRIGGER 面和绿色墙面。软件、Direct3D 11 和 OpenGL 的采样像素均从红色变为 RGB(128, 63, 63)，关闭开关后恢复红色。测试还核对了连续复用 GPU 缓存、拾取最近的辅助面以及隐藏两组辅助面后露出的绿色墙面。[测试代码](../../tests/integration/walk_gpu.cpp)

**未验证**　本次使用合成地图，未在真实地图上测量开启半透明后的帧率。

## 2026-12-06 · BSP 世界面的疑似 T 形接缝

检查器按模型 0 的面范围查找共面邻面的角点，排除长边的两个端点，用原始 BSP 世界面号与接点坐标标记疑似接缝。两条短边即使使用不同的顶点记录，同一位置也只报一次。达到检查上限时报告会注明结果不完整。[检查器](../../core/bsp_core/bsp.cpp) · [合成 BSP 生成器](../../tests/fixtures/t_junction.h)

**合成 BSP 实测**　三块矩形共面，世界面 0 在 y=0 处有一条从 x=0 到 x=64 的长边，另外两个面分别占相邻的 32 单位。原始报告只提示世界面 0 的接点 (32, 0, 0)。在长边边界插入该中点后，警告清零。另测了斜面、反向平面、非零世界起始面号，以及相接但不共面的情况。[核心测试记录](../../build_qa/t-junction-qa/core.xml) · [桌面及导出报告测试](../../build_qa/t-junction-qa/desktop.xml)

## 2026-12-06 · BSP 面积为零与顶点偏离平面检查

检查器沿有向边读取顶点，逐面判断面积是否为零，并计算顶点到该面引用平面的最大垂距。两种原因可出现在同一条 `bsp.face_geometry` 警告中。每条警告均保留原始 BSP 面号和纹理名，显示在桌面报告并随 HTML、JSON 导出。[核心实现](../../core/bsp_core/bsp.cpp) · [报告生成](../../services/qa/qa.cpp)

**合成 BSP 实测**　三面均声明在 z=0。面 0（GRID）面积为 128，面 1（STRIPE）三点共线，面 2（PANEL）有一个顶点在 z=4。原始报告仅列面 1 面积为零、面 2 最大偏离 4 单位。修正两处顶点后，三面面积均为 128，最大偏离均为 0，警告清零。独立读取两份 BSP 的平面、顶点、有向边和纹理记录，重算结果与导出报告一致。[合成数据](../../tests/fixtures/face_geometry.h) · [核心测试](../../build_qa/face-geometry-qa/core.xml) · [桌面与导出测试](../../build_qa/face-geometry-qa/desktop.xml)

## 2026-12-06 · VIS 视口的最少门户路径

打开 PRT 后可按区域编号选择起点和终点。视口用广度优先搜索记录进入每个区域的门户，只高亮所选路径上的绿色轮廓，显示最少门户数及区域顺序。遇到同样短的路线时，按 PRT 文件中门户的先后顺序选择。终点切回「仅看邻区」恢复单区域查看。[实现](../../apps/desktop/viewport_diagnostics.cpp) · [操作说明](../qa/viewport-lab.md)

**三段地图实测**　本机 SDHLT 对第 6 项的合成 MAP 完成 CSG、BSP、完整 VIS 和 RAD。新 PRT 的端点为 0–2、0–1。MAP 和 BSP 视口均逐扇核对了绿色轮廓：2 → 0 → 1 亮两扇，0 → 1 只亮后一扇，2 → 2 显示零扇。[编译生成的 PRT](../../build_qa/portal-path-qa/chain/room.prt) · [两扇门户截图](../../build_qa/portal-path-qa/native/path-2-1.png)

**孤立区域实测**　合成 PRT 新增区域 3，保留原来的两扇门户。从一条有高亮的路径改选 2 → 3 后显示「无连通路径」，两扇门户的高亮均清除。3 → 3 显示零扇。Windows 原生窗口也通过了同一组文字与像素断言。[孤立区域样例](../../tests/fixtures/viewport_lab/vis-region-isolated.prt) · [无连通路径截图](../../build_qa/portal-path-qa/native/path-2-3.png) · [视口回归记录](../../build_qa/portal-path-qa/bsp.xml)

## 2026-12-06 · F9 定位误放在世界中的 ORIGIN 笔刷

F9 从本次编译的 MAP 读取每个笔刷的所属实体和各面的纹理名。对 `worldspawn` 中全贴 `ORIGIN` 的笔刷，预检用 `map.world_origin_brush` 报出所属实体、笔刷编号和左花括号的行号。测试覆盖带引号及混合大小写的纹理名、混贴笔刷和相似纹理名。[预检](../../services/compiler/map_diagnostics.cpp) · [合成 MAP](../../tests/fixtures/room/world-origin-brush.map)

**合成地图实测**　用本机 HLTools 1.26.0 连续按 F9 编译两次。第一次只在第 54 行的世界笔刷 6 产生此项警告，随后 CSG 拒绝了该笔刷。两份构建的输入快照只相差这一个笔刷。删除后警告清零，CSG、BSP、VIS、RAD 的退出码均为 0。从 BSP 的实体数据读出旋转门 `hinged_door` 的轴心 `40 -28 44`，与门上 ORIGIN 笔刷的中心一致。出生点坐标为 `0 0 48`。[F9 测试记录](../../build_qa/world-origin-qa/f9.xml) · [核心测试记录](../../build_qa/world-origin-qa/core.xml)

## 2026-12-06 · F9 定位几何上未封闭的笔刷

预检按笔刷各面的朝向取内部半空间，逐轴检查其交集是否向正向或负向无限延伸。严格不等式排除空交集和零厚度。确认开放时，`map.open_brush` 记录实体类名、目标名、实体内笔刷编号及起始花括号的 MAP 行号。关闭小笔刷体积检查后仍会检查封闭性。[几何计算](../../core/map_core/brush_mesh.cpp) · [预检](../../services/compiler/map_diagnostics.cpp)

**合成地图实测**　对名为 `brush_check` 的 `func_wall` 连续按 F9 编译两次。完整方块、缺顶方块和封闭三角柱的花括号均配对。第一次只有第 74 行的笔刷 1 触发此项警告，记录在 CSG 命令之前；随后本机 HLTools 1.26.0 的 CSG 返回 1。第二次仅补回顶面，警告清零，CSG、BSP、VIS、RAD 均返回 0。两份编译快照逐行比较只相差该顶面。核心测试另覆盖六个缺面方向、倾斜笔刷、互斥平面、零厚度和极小角度的封口。[合成 MAP](../../tests/fixtures/room/open-brush.map) · [F9 记录](../../build_qa/open-brush-qa/f9.xml) · [核心测试](../../build_qa/open-brush-qa/core.xml)

## 2026-12-06 · F9 检查小体积笔刷

F9 预检读取本次编译的 MAP，对封闭凸笔刷按实际几何计算体积，记录笔刷起始花括号的行号。小于所选阈值的笔刷生成 `map.small_brush` 警告，编译继续。默认阈值为 8 立方单位，F9 可调整，构建清单中保留本次取值。[几何计算](../../core/map_core/brush_mesh.cpp) · [预检](../../services/compiler/map_diagnostics.cpp)

**实测**　合成房间第 54 行是边长 1 的方块，第 63 行是边长 2 的方块，第 72 行是直角三角柱。后两者包围盒体积均为 8，三角柱的实际体积为 4。用 HLTools 连续两次按 F9 编译。阈值为 8 时，第 54、72 行的警告出现在 CSG 启动前；改为 1 后小笔刷警告清零。两次的 CSG、BSP、VIS、RAD 全部成功。19 项核心与编译测试、5 项桌面测试通过。[合成 MAP](../../tests/fixtures/room/small-brush-volumes.map) · [F9 实测记录](../../build_qa/small-brush-qa/desktop.xml) · [核心测试记录](../../build_qa/small-brush-qa/core.xml)

## 2026-12-06 · BSP 光照样式槽与 RAD 溢出提示

BSP 报告按原始面号列出所有用满四个光照样式槽的面，显示纹理名和四个样式编号。检查器复用光照采样范围和纹理引用校验，跳过未烘焙的面及编译中间产物的占位记录。RAD 日志明确报告面的样式过多时，问题列表另外记录原文和日志行号。[合成 BSP](../../tests/fixtures/light_styles.h) · [核心测试](../../tests/unit/qa.cpp)

**实测**　三面合成 BSP 分别使用 1、3、4 个样式，表格只有面 2，纹理为 `GRID`，样式依次为 `0, 32, 7, 63`。另用 SDHLT 编译合成房间三次，各有 16 个面用满四槽。四种样式的详细日志、五种样式的普通日志均未触发溢出提示。五种样式的详细日志明确报告因样式过多损失亮度 `1269.458496`，报告单列一条警告并定位到原文。独立读取三份 BSP 的 Faces 记录，与 JSON 中的所有面号和样式编号逐项相符。[三次编译与日志断言](../../tests/integration/build.cpp) · [实测记录](../../build_qa/light-style-qa/core.xml)

## 2026-12-06 · BSP 报告按候选世界面数排列叶区

检查报告按模型 0 的非实心叶区逐行读取 PVS，使用与「同视点比较 BSP」相同的解码和世界面计数。每行列出 BSP 叶区号、潜在可见叶区数和去重后的候选世界面数。面数相同时按叶区号升序，最多保留 10 行。排名表示 BSP 中的潜在可见性，游戏帧率未测。[核心实现](../../core/bsp_core/visibility.cpp) · [合成 BSP](../../tests/fixtures/leaf_ranking.h)

**合成数据实测**　A 和 B 共用世界面 2，B 还引用一个子模型面。三行 PVS 分别覆盖 AB、ABC、BC。排名依次为 B（叶区 2，可见 3 区、6 面）、C（叶区 3，可见 2 区、5 面）、A（叶区 1，可见 2 区、3 面）。移除 VIS 后报告显示「无法判断」。测试另覆盖压缩行损坏、部分缺行、共用行偏移、最后一字节的填充位、实心叶区和前 10 名的同分顺序。[核心测试](../../tests/unit/qa.cpp) · [桌面报告和导出测试](../../tests/integration/desktop.cpp)

## 2026-12-06 · 编译历史中的 BSP 容量

单选一条历史记录，打开「BSP 容量」即可查看最后报告容量的编译阶段、日志名和各项剩余量。计数项目和字节项目分别取日志中的对应列。排序使用已用量除以上限的结果，能区分日志里同样显示为 `0.1%` 的项目。HLTools 只提供取整后大小时，换算结果标「≈」。[解析器](../../services/compiler/bsp_capacity.cpp) · [桌面测试](../../tests/integration/history_capacity.cpp)

**实测**　用 SDHLT 重新编译第 6 项的三段串联合成地图。RAD 报告 18 项，桌面测试逐行核对降序和剩余量。`clipnodes` 为 30 / 32767 个，剩余 32737 个；`lightdata` 为 4026 / 50331648 字节，剩余 50327622 字节。读取新 BSP 的碰撞节点记录数与光照数据块长度，均与表格一致。切换到没有容量表的合成构建记录后显示「未报告」。[合成地图](../../tests/fixtures/room/vis-region-chain.map) · [测试记录与全部 18 项读数](../../build_qa/bsp-capacity-qa/desktop.xml)

## 2026-12-06 · BSP 报告定位实心叶区内的玩家出生点

BSP 检查器沿世界模型 hull 0 的节点和平面定位出生点原点，复用视口的叶区查询和已有的玩家出生实体类列表。命中内容标记为 −2 的叶区后，检查报告给出实体类名、原始坐标、BSP 叶区编号和判定原因。检查独立于 VIS。测试还覆盖非零根节点、编号非零的实心叶区、水叶区、非玩家实体与无效坐标。[检查器测试](../../tests/unit/qa.cpp) · [桌面编译和检查测试](../../tests/integration/map_editor.cpp)

**实测**　用 HLTools 1.26.0 连续两次按 F9 编译合成房间，两次的 CSG、BSP、VIS 和 RAD 均成功。中央出生点 `0 0 48` 在空气叶区 4，厚墙内的 `info_player_deathmatch` 位于 `80 0 48`，在实心叶区 0，只有后者出现警告。将其移至 `-64 0 48` 后重编，两处都落在空气叶区 4，警告清零。独立读取两份 BSP 的实体、分割平面、节点和叶区记录，与桌面报告及归档的 HTML、JSON 相符。47 项核心测试和 5 项桌面测试通过。[合成地图](../../tests/fixtures/room/spawn-in-solid.map) · [桌面实测记录](../../build_qa/solid-spawn-qa/desktop.xml) · [核心测试记录](../../build_qa/solid-spawn-qa/core.xml)

## 2026-12-06 · F9 实体属性拼写预检

预检对当前游戏 FGD 中已知的实体类检查字段声明，包含继承属性。每个未声明的字段都以警告标出实体类名、可选的目标名和原始 MAP 键所在行。`multi_manager` 使用目标名作为延时输出键，予以豁免。服务测试还用同一份 MAP 切换两份 FGD，核对大小写、空值、未知类以及混合换行的源行号。[服务测试](../../tests/integration/build.cpp)

**实测**　使用 Counter-Strike FGD 和本机 HLTools 编译合成房间。西门 `west_gate` 的 `speeed` 在 CSG 前产生一条属性警告，指向第 66 行。东门第 79 行的 `speed` 以及 `multi_manager` 第 93–95 行的三个延时输出均通过。只在内存草稿里将西门的键改回 `speed` 后重新编译，属性警告清零。两次编译的 CSG、BSP、VIS、RAD 退出码均为 0。[合成 MAP](../../tests/fixtures/room/entity-fields.map) · [桌面实测记录](../../build_qa/entity-field-qa/f9.xml) · [服务测试记录](../../build_qa/entity-field-qa/service.xml)

## 2026-12-06 · 选择 PRT 区域查看直接相连的 VIS 门户

视口读取门户多边形时同时保留文件给出的两个区域编号。载入 PRT 后，可按编号选择区域，查看与它直接相连的绿色轮廓和邻区编号。两扇门户即使通向同一区域也各计一次，邻区编号只列一次。选择「全部区域」或载入另一份 PRT 会恢复总览。筛选适用于 MAP 和 BSP 两种视图。[使用说明](../qa/viewport-lab.md) · [视口回归测试](../../tests/integration/viewport_lab.cpp)

**实测**　本机 SDHLT 1.2.0 x64 完成合成 MAP 的 CSG、BSP、完整 VIS 和 RAD，输出 3 个区域、2 个门户。PRT 记录的端点分别为 0–2、0–1。逐次选择 2、0、1，测试同时核对邻区文字和两个门户各自的绿色边线像素，结果依次为 1、2、1 个。MAP 和 BSP 模式均通过，Windows 原生界面结果一致。视口与面属性回归共 14 项通过。[合成 MAP](../../tests/fixtures/room/vis-region-chain.map) · [编译生成的 PRT](../../tests/fixtures/viewport_lab/vis-region-chain.prt) · [中间区域截图](../../build_qa/vis-region-qa/native/region-0.png) · [回归报告](../../build_qa/vis-region-qa/viewport.xml)

## 2026-12-06 · F9 按当前游戏 FGD 检查实体目标

F9 使用当前游戏的 FGD 和本次构建输入的 MAP 解析实体目标，给未匹配的字段写入可继续编译的警告。单元用例切换同一字段在两个 FGD 中的类型，并覆盖继承字段、自定义名称定义、同名多目标、运行时目标、按类名查找和混合换行。[预检服务](../../services/compiler/map_diagnostics.cpp) · [服务测试](../../tests/integration/build.cpp)

**实测**　用本机 HLTools 编译合成房间。第一次 F9 在 CSG 启动前报告 `trigger_relay` 发送方 `hall_switch` 的 `target` 在第 66 行指向 `west_gtae`。第 72 行引用两个同名的 `west_gate`，第 78 行引用 `!activator`，这两行都通过预检。仅在内存草稿里改正第 66 行后再次 F9，缺失目标警告清零，两次 CSG、BSP、VIS、RAD 的退出码均为 0。[合成 MAP](../../tests/fixtures/room/entity-targets.map) · [F9 实测记录](../../build_qa/entity-target-qa/f9.xml) · [服务测试记录](../../build_qa/entity-target-qa/service.xml)

## 2026-12-06 · 编译历史按纹理比较世界面

选中两次构建后可独立比较整个世界模型的纹理面数。比较窗口沿用同视点比较的 A、B 顺序和清单指纹校验，后台读取两版 BSP，按纹理面数净变化降序排列。核心测试使用不从第 0 面开始的世界模型，检验子模型排除、大小写合并和缺失纹理槽。桌面测试还覆盖无 VIS、纹理出现与消失、无变化，以及归档与清单不一致的情况。[核心测试](../../tests/unit/qa.cpp) · [桌面测试](../../tests/integration/history_visibility.cpp)

**实测**　本机 SDHLT 对合成房间和加了两个带纹理方块的版本分别完成 CSG、BSP、VIS、RAD，八个阶段退出码均为 0。世界面从 16 增至 32。`GAMS_RELAY` 从 16 增至 22，`BRICK_OXIDE` 和 `CAUTION_STRIP` 各从 0 增至 5。分别从两份 BSP 的模型、面和纹理记录独立重算后，三行计数和顺序均与桌面相同。36 项相关核心测试与 5 项桌面测试通过。[合成工程](../../build_qa/gams-history-textures-ounWva/project.gams) · [桌面实测记录](../../build_qa/world-texture-qa/desktop.xml) · [核心测试记录](../../build_qa/world-texture-qa/core.xml)

## 2026-12-06 · BSP 检查报告的光照采样排名

检查器在已有的逐面 Lighting 跨度校验通过后，保留 RGB 采样数最多的十个面。计数含每一种有效光照样式，面号为 BSP 原始下标。同分时保留较小的面号。桌面报告及导出的 HTML、JSON 使用同一份结果。旧报告缺少排名时继续显示原有统计。

回归使用两种合成输入。手工构造的 BSP 有 12 个受光面，包含同分、缺失纹理槽和多种光照样式。另从编辑器打开已编译的合成房间，逐行核对报告表格，并用「保存检查报告」核对导出结果。[计数测试](../../tests/unit/qa.cpp) · [合成房间 BSP](../../tests/fixtures/compiled/room.bsp)

**实测**　合成房间的 16 个面在 Lighting 块中连续存放。按各面实际占用的字节数除以 3 独立核对，面 3、7 各有 225 个 RGB 采样，面 9、11、13、15 各有 135 个，面 1、2、5、6 各有 45 个，纹理均为 `GRID`。手工用例中的两个多样式面分别得到 16 和 12 个采样，其余同分面按原始面号取前八个。35 项检查器相关测试和 2 项桌面测试通过。[检查器测试结果](../../build_qa/top-light-faces-qa/inspection.xml) · [桌面与导出测试结果](../../build_qa/top-light-faces-qa/desktop.xml)

## 2026-12-06 · F9 按当前 FGD 检查空固体实体

F9 将当前游戏加载的 FGD 随构建请求送到预检；磁盘 MAP、草稿和归档输入都走同一条规则。预检从原始 MAP 的字节范围取得类名、目标名和 `classname` 行号，按实体分别报告，每次检查独立使用该次构建的类定义。点实体、未定义的类、世界容器及无法完整解析的实体沿用原来的处理。

[合成封闭房间](../../tests/fixtures/room/empty-solid-entity.map)包含出生点、灯和一扇只有属性的门。界面测试按 F9 编译，再给内存草稿中的门添加笔刷后按 F9 复编。服务测试在同一份带 BOM 和混合换行的 MAP 上切换固体类与点类定义，检查同名实体、无目标名实体和具体行号。

**实测**　Counter-Strike 配置下第一次 F9 显示 `func_door`、`west_gate` 与 MAP 第 65 行，清单的编译阶段列表为空。只在内存草稿中补上一个 Valve 220 笔刷后，再次 F9 通过 HLTools 1.26.0 的 CSG、BSP、VIS 和 RAD，四步退出码均为 0。另一次服务测试将合成 FGD 中的同一个类改为点实体，预检随之放行。[F9 测试报告](../../build_qa/empty-solid-entity-qa/f9-verified.xml) · [构建服务回归报告](../../build_qa/editor/empty-solid-recheck.xml)

## 2026-12-06 · 构建历史的同视点 BSP 对照

构建历史从两个归档目录依次读取 `level.bsp`，核对清单的 SHA-256。普通版与实验视口共用世界节点遍历、VIS 解码和世界面去重逻辑。比较窗口在后台取样；更新观察点或目标点后，会清除上一次的读数。

自动化用两份交换叶区编号的小型 BSP 走构建历史界面，核对同一视点、共享面的去重、目标点、差值及单侧无法判断的情况。要复测真实编译管线，可将 `GAMS_VIS_TEST_SDHLT` 指向已安装的 SDHLT 工具目录，运行 `gams_ui_tests --gtest_filter=HistoryVisibility.*`。测试在 `build_qa` 下构造合成房间，使用完整 VIS 编译两版。设置 `GAMS_KEEP_VIS_SAMPLE=1` 可保留工程和原始编译记录。[测试入口](../../tests/integration/history_visibility.cpp)

**实测**　本机 SDHLT 1.2.0 x64 对封闭测试房间及其加隔墙版本完成四阶段编译。观察点为 `-80 0 48`，目标点为 `80 0 48`。加隔墙后，观察点所在叶区从 8 变为 9，潜在可见叶区从 9 个减到 5 个，候选世界面从 29 个减到 17 个。目标叶区从在 PVS 内变为在 PVS 外。独立读取两份 BSP 的节点、VIS 和 marksurfaces 得到了相同的结果。游戏帧时间未测。

## 2026-12-06 · F9 同图两处贴图轴错误

**测试图**　在封闭房间中，将左墙内侧面的 U 轴设为零，将天花板底面做成凸笔刷的斜面。斜面上的 U 为 `(0, 1, 0)`，V 为 `(-1, 1, 16)`。两者之差恰好是该面的法线方向，所以投到面上后重合。构造斜顶时参考 TWHL 对凸笔刷的说明。[测试地图](../../tests/fixtures/room/two-invalid-texture-axes.map) · [教程](https://twhl.info/wiki/page/Explanation:_Why_brushes_can%27t_be_concave)

**界面实测**　首次 F9 报两条贴图轴错误。双击斜顶条目定位到实体 0、笔刷 1、面 4、第 18 行。双击墙面条目定位到实体 0、笔刷 2、面 1、第 23 行。两次都打开源文本，将唯一高亮行与该面的完整定义逐字核对。[界面测试记录](../../build_qa/two-texture-axes-qa/f9.xml)

**逐项修复实测**　先只把墙面 U 改为 `(0, 1, 0)`。第二次 F9 仍在 CSG 前停下，只剩斜顶一条提示，双击仍定位到第 18 行。再把斜顶 V 改为 `(1, 0, 0)`。第三次 F9 的贴图轴提示归零，本机 HLTools 的 CSG、BSP、VIS、RAD 均成功。两次保存均核对过草稿，只有指定的轴发生变化。[只修墙面的地图](../../build_qa/two-texture-axes-qa/wall-fixed/room.map) · [全部修好的地图](../../build_qa/two-texture-axes-qa/both-fixed/room.map)

## 2026-12-06 · F9 无效贴图轴与单面定位

**坏图实测**　在合成封闭房间左墙的内侧面，把 V 轴从 `(0, 0, -1)` 改为垂直于墙面的 `(1, 0, 0)`。旧版运行本机 HLTools，直到 RAD 才报 `Malformed face (14) normal`。新版在 CSG 前报告 `map.invalid_texture_axes`。界面测试用鼠标双击该条目，定位到实体 0、笔刷 2、面 1，并核对源文本中唯一高亮的行确实是 MAP 第 23 行。[坏图](../../tests/fixtures/room/invalid-texture-axis.map) · [旧版结果](../../build_qa/texture-axis-qa/before/result.json) · [新版结果](../../build_qa/texture-axis-qa/detected/result.json) · [界面测试记录](../../build_qa/texture-axis-qa/locator.xml)

**修复实测**　在定位器里仅改回 V 轴，保存后的草稿与原房间逐行一致。再次执行 F9，编译成功，原错误条目消失。独立构建记录确认 CSG、BSP、VIS、RAD 四步均执行成功。[修复后的地图](../../tests/fixtures/room/room.map) · [构建结果](../../build_qa/texture-axis-qa/repaired/result.json)

**斜面预检实测**　另生成 100 组斜面。每组先将 U 轴加上面法线的整数倍作为 V 轴，使两者在面上的投影重合。随后将 V 的 Z 分量加 1，使投影恢复两个独立方向。100 个错误面全部检出，100 个有效对照面均未报警。[测试输入](../../build_qa/texture-axis-qa/oblique-controls/room.map) · [预检结果](../../build_qa/texture-axis-qa/oblique-controls/result.json)

**覆盖范围**　核心测试另覆盖 Valve 220 的零轴、垂直于面的轴、反向平行轴、有效的镜像、斜切、不同轴长和 Classic 隐式投影。行号取自 MAP 源文件。真实编译复测使用本机 HLTools，未验证其他工具链。[核心测试记录](../../build_qa/texture-axis-qa/core.log)

## 2026-12-06 · F9 重复面与反向重合面

**实测**　用同一封闭房间分别制作两张坏图，每张只新增一个面，选用与原面不同的三个点并改变纹理偏移。旧版的 HLTools CSG 对两张图都报共面错误并只指出新增的面 6。新版在 CSG 前区分朝向，列出冲突的两个面。[原始编译结果](../../build_qa/face-conflicts-qa/before.log) · [新版与修复对照](../../build_qa/face-conflicts-qa/after.log)

重复面测试中，鼠标双击后定位到实体 0 的笔刷 1，面 4、6 对应第 18、20 行。反向重合面定位到实体 0 的笔刷 3，面 1、6 对应第 31、36 行。两次均核对源文本高亮内容，并在定位器内只删除面 6。修复后两张 MAP 均恢复为封闭房间原文，再按 F9 均成功通过 CSG、BSP、VIS、RAD，冲突条目消失。[重复面测试图](../../tests/fixtures/room/duplicate-plane.map) · [反向重合面测试图](../../tests/fixtures/room/opposite-plane.map) · [界面定位记录](../../build_qa/face-conflicts-qa/locator.xml)

**范围**　核心回归覆盖斜面换点、反转点序、非零间距的平行面、轻微倾斜、退化面和不同笔刷的共面情况。坏笔刷无法绘制时，视图十字的位置由面坐标估算，面编号和高亮行取自 MAP 原文。真实编译复测使用本机 HLTools。[核心测试](../../build_qa/face-conflicts-qa/core.log)

## 2026-12-06 · F9 串联斜缝的最终出口

**验证方法**　按 TWHL《How to fix those leaks》中沿点文件核对路线的方法，使用三段直接相接的合成斜缝。三段竖直间距均为 2，沿 X 方向依次上升、下降、上升，接头位于 X=368 和 X=384。外墙在 X=400，Y=64 处开口的 Z 范围为 56 到 58。分别检查界面实际标记、编译状态和问题列表。[测试地图](../../tests/fixtures/room/chained-slits.map) · [教程原文](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks)

**实测**　真实 HLTools 生成点文件。旧版只报告墙外的 `(532, -16, 72)`。在新版 F9 的问题列表上用鼠标双击，地图定位器标记为 `(400, 64, 57)`。仅将中段上方笔刷的下表面降低 2 个单位后，在同一份草稿中再按 F9，CSG、BSP、VIS、RAD 均通过，漏图条目消失。对照图只有这一个面定义有变化。[编译对照](../../build_qa/chained-slit-qa/after.log) · [双击定位记录](../../build_qa/chained-slit-qa/locator.xml)

**估算与范围**　故意引用缺失的 SPR 以阻止 BSP 时，F9 预检也把估算点标在最终出口。封住中段后，仅剩 SPR 缺失错误。接头部分重叠、只碰到边缘、有间隔的情形另有几何回归测试。尚未验证任意不规则接头。[核心测试](../../build_qa/chained-slit-qa/core.log)

## 2026-12-06 · F9 窄斜缝定位与补缝复测

**验证方法**　参考 TWHL《How to fix those leaks》中沿点文件查找出口的方法，核对了本机正文哈希。验收时独立使用测试图的几何尺寸判断标记位置。图中两块斜面沿 X、Y 两轴倾斜，竖直间距为 2 个地图单位。在外墙 X=400、Y=64 处，开口位于 Z=56 与 Z=58 之间。[测试地图](../../tests/fixtures/room/sloped-slit.map) · [教程原文](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks)

**实测**　同一张图在改动前，真实 HLTools 的 BSP 报出墙外标记 `(532, -16, 72)`。改动后，F9 从同次点文件定位到 `(400, 64, 57)`。界面测试激活该条目并读取地图标记，验证坐标在缝内。随后只把上方笔刷的下表面降低 2 个单位，在同一份草稿再按 F9，编译成功，问题列表中的漏图条目消失。另在开缝的中途加一道挡板，预检也不再报告通路。[修复前](../../build_qa/slit-qa/before.log) · [编译对照](../../build_qa/slit-qa/after.log) · [界面测试](../../build_qa/slit-qa/ui.log) · [核心测试](../../build_qa/slit-qa/core.log)

**估算与范围**　让测试图引用一个缺失的 SPR 文件以阻止 BSP 时，预检仍能给出缝内估算点。保持资源缺失并补缝后，只剩资源错误。本次地图验证了两块近似平行斜面之间的单条窄缝。串联多个狭缝以及不同编译器的点文件格式未验证。

## 2026-12-06 · F9 拐弯漏道与点文件定位

**验证方法**　TWHL《How to fix those leaks》说明了如何沿点文件从实体走到外界。按本机阅读索引校验了文章正文 SHA-256（`523027b1…b4cc`）。合成测试图使用两道错开的隔墙、一个斜面和一块伸到墙外的地板。外墙开口占据 X=384 到 400、Y=48 到 80、Z=32 到 80。验收依据是定位点确实落在这个开口内，以及只填上开口后重新编译成功。[测试地图](../../tests/fixtures/room/bent-leak.map) · [教程原文](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks)

**实测**　本机 HLTools 1.26.0 产生的点文件绕过两道隔墙。日志原始标记为 `(532, -16, 72)`。F9 改用点文件穿过外墙的 `(400, 64, 56)` 定位。把通道转到竖直方向，定位点为 `(56, 400, 64)`。两张图各自填洞后，CSG、BSP、VIS、RAD 均通过。另测 F9 问题条目，激活后地图定位器的标记确实在洞口。[七组编译对照](../../build_qa/bent-leak-qa/comparison.log) · [界面测试](../../build_qa/bent-leak-qa/ui.log)

**估算与范围**　用缺失资源阻止 BSP 时，横向通道预检得到 `(400, 64, 60)`，竖向得到 `(60, 400, 64)`，两点都落在已知开口内。封闭横向通道后只报告资源缺失。斜面包围盒可能挡住实际存在的狭缝。多个独立洞口未做穷举验证。

## 2026-12-06 · F9 地图错误检测与漏点定位

F9 现在检查本次编译使用的 MAP，汇总资源缺失、括号或引号缺失、无效笔刷面，并在缺少常见玩家出生点时给出警告。BSP 报告漏图时，问题条目显示工具输出的洞口坐标，可打开地图定位。

**实测**　本机 HLTools 1.26.0 在 9 组合成地图上复测。封闭房间通过，去掉天花板后 BSP 报出洞口 `(0, 0, 128)`。删除出生点后编译成功并显示出生点警告。20 项 F9 与编译窗口测试通过，覆盖从问题条目打开定位和编译失败后阻止启动测试客户端。核心回归通过 68 项。[逐例结果](../../build_qa/map-diagnostics-ce325d6b/matrix.log) · [界面测试](../../build_qa/map-diagnostics-ce325d6b/ui.log) · [核心回归](../../build_qa/map-diagnostics-ce325d6b/core.log)

**估算与未验证范围**　同时删除三份资源和天花板时，预检列出三个缺失文件，并提示从出生点向上疑似漏图。这个方向提示只适用于由轴对齐长方体笔刷组成且有直通开口的地图。复杂形状和拐弯漏道仍需实际运行 BSP。两项依赖 VHLT 分立程序的续编用例未验证，使用本机 HLTools 目录补测时缺少所需的 CSG 程序。

## 2026-12-06 · F9 错误编译复测

本机 HLTools 1.26.0 编译了 9 组合成输入。封闭房间通过。缺少 WAV、SPR、MDL 时预检一次报出三个文件；同时移除天花板时，预检先停止，修复资源之后才运行 BSP 并发现泄漏。仅移除天花板时 BSP 返回 1，问题列表显示阶段失败，原始日志包含泄漏原因和洞口坐标。三个共线点定义的面、缺失贴图及缺少实体右花括号均被报告。没有玩家出生点时编译成功，只出现碰撞相关警告。实体指向不存在的目标时，报告给出警告并允许构建成功。[逐例结果](../../build_qa/compile-errors-a5cfdf4e/matrix.log)

F9 在真实工具下另测了 12 个资源场景，9 个异常场景按预期失败，3 个对照场景成功。新增的模拟 RAD 失败用例打开了「编译成功后启动游戏测试」，确认已生成的中间 BSP 既未发布也未触发客户端启动。7 项模拟编译器异常及流程回归通过。未测试所有编译器版本或运行时玩法问题。[F9 结果](../../build_qa/compile-errors-a5cfdf4e/f9.xml) · [流程回归](../../build_qa/compile-errors-a5cfdf4e/pipeline.xml)

## 2026-12-06 · F9 编译后测试地图

F9 将已确认的游戏客户端、Mod 目录和本次构建关联。构建成功发布后，按清单中的哈希校验测试副本，以 `-game <Mod> +map <测试图名>` 启动客户端。测试图的文件名取自 BSP 内容哈希。资源冲突或进程启动失败时，编译消息显示原因，构建历史保留编译结果。

**实测**　MSVC 2022 x64 Release 构建及编辑器启动检查通过。17 项编译窗口与模拟游戏测试通过。首次配置后，模拟客户端实际打开的 BSP 与本次构建的 SHA-256 一致。回归用例覆盖普通 CSG、取消保存、失败状态、资源冲突与启动失败时的清理。[GoogleTest 结果](../../build_qa/editor/f9-playtest-tests.xml)

**CS 1.6 客户端实测**　2026-12-06 在正式编辑器的 F9 窗口勾选测试，使用本机 HLTools 编译合成房间。首次把中文资源目录 `cstrike_tchinese` 作为模组参数时，客户端启动后退出。修正后，两种中文后缀均可解析到带有 `liblist.gam` 的主模组。保持用户的目录配置，再按 F9，游戏日志在 11:01:05 记录了切换到 `gams_2ad8839b540bbb428694`，游戏窗口显示房间和 HUD。已核对游戏中的 BSP 与本次编译的 SHA-256 相同。18 项相关回归测试通过。[客户端记录](../../build_qa/f9-client-6d670eb4/client-map.json) · [回归结果](../../build_qa/f9-client-6d670eb4/regression.xml)

## 2026-12-05 · 自定义可见组、整条路径和二维底图

四视图「编辑」菜单新增三项入口。自定义可见组支持一个对象加入多个组，隐藏状态同时用于四视图和仅编译可见对象。路径命令沿 `path_corner` 的 `targetname` 和 `target` 查找整条开放或闭合路线，每个命令一次写入草稿历史。顶、正、侧视图各自保存底图，并在网格下方按世界坐标绘制。底图以 PNG 数据嵌入 MAP 草稿注释，保存或移动草稿后无需另配图片文件。

**实测。** MSVC 2022 Release 构建通过，启动器选中的 `build_qa/editor/Release/gams.exe --smoke-test` 返回 0。Qt 离屏合成测试通过 26 项，其中 7 项为新增专项。覆盖交叉组成员、菜单显隐和可见编译输入、移动及删除前序笔刷、重开已分组山脊、12 节点路径复制、反向、拆分、合并、环路、错误引用与撤销。图像测试分别从 PNG 和 BMP 导入，删除源图后重开另存的草稿，检查不同视图中的像素、亮度、缩放、移除和撤销。[本次 GoogleTest 结果](../../build_qa/object-tools/editor-layers-paths.xml)

**未验证。** 真实关卡在游戏中的运行效果。此次验证使用合成数据。

## 2026-12-05 · 不透明模型的显卡绘制与大厅复测

编辑视口把不透明 MDL 提交到笔刷所用的深度缓冲。OpenGL 3.3 和 Direct3D 11 每帧按模型、序列、身体组和皮肤复用该帧的局部姿势顶点，每个实例单独设置变换、选择高亮和实体编号。需要点选时，第二个颜色附件记录可见实体编号。镂空纹素同时跳过颜色、深度和编号写入。透明实体继续在读回深度后合成。

**桌面实测。** RTX 5070，120 Hz，同一张 4,710 笔刷、64 台风扇的合成大厅。JACK 与 GAMS 各交错运行六轮，均关闭编辑器限帧，视口 829 × 360，水平视野 87°，相机在 X = −16 至 64、Y = 0、Z = 64 之间往返。每轮 900 次输入，统计中间 1.0–7.8 秒内屏幕确实换成另一个机位的间隔。正式采样中的像素带均匹配该编辑器已核验的机位，GAMS 所有记录的绘制均为完整视口尺寸。这里测的是未编译 MAP 的编辑视图。

| 编辑器 | 合并可见 FPS | P95 | P99 | 超过 16.67 ms 的间隔 |
| --- | ---: | ---: | ---: | ---: |
| GAMS，OpenGL | 113.93 | 8.57 ms | 25.02 ms | 2.61% |
| JACK | 55.53 | 33.35 ms | 33.46 ms | 52.15% |

单轮 GAMS 为 109.50–116.43 FPS，JACK 为 53.95–56.74 FPS。GAMS 最长可见间隔为 33.23 ms。此前同图的 CPU 模型绘制在默认移动模式下为 24.6 FPS，固定完整视口为 13.9 FPS；这两个数来自前次构建。Direct3D 11 的大厅帧率未测。

**正确性实测。** 41 个机位分别与原有 CPU 模型绘制对照，每个画面为 298,440 像素；单个机位至多有 484 个像素的 RGB 通道差超过 5，至多有 188 个像素的实体编号不同。21 项针对性 GoogleTest 通过，覆盖两个硬件后端的深度、蒙版、点选和高亮，以及模型和精灵的视口操作。

[逐轮帧率](../../build_qa/gpu-fan-mxaf2cng/gpu-fps.csv) · [逐帧间隔](../../build_qa/gpu-fan-mxaf2cng/visible-intervals.csv) · [逐机位画面对照](../../build_qa/gpu-fan-mxaf2cng/image-check.csv) · [回归测试](../../build_qa/gpu-fan-mxaf2cng/render-regression.xml)

## 2026-12-05 · 本地 REMEC 工具与手动 FGD

- 官方 REMEC v17 Windows x64 发布包解压到本地 `tools/remec/v17/`。GAMS 用户可手动追加 UTF-8 版实体定义，并在 CSG 前用 REMEC 处理地图副本。[目录及使用说明](../../tools/remec/README.md)
- 实测 GAMS 的 FGD 读取器可以合并 Counter-Strike 定义与全部 13 个 REMEC 类。一份合成 MAP 中的延迟传送成功展开为五个底层实体。地图实机行为未验证。

## 2026-12-05 · 对象库首次预览在后台载入

读取形态、核对内容指纹、解析 MAP 和生成缩略图均在后台执行。每个窗口只处理一个预览任务，并保留最新待选条目。切换选择或关窗会请求取消旧任务。拆分固体和绘制缩略图时可在两个固体之间停止。解析后的固体共享原片段，放置时仍使用各自的面、纹理与原始字节范围。双击载入中的条目会等该项就绪后进入放置，切换到其他条目会清除这次双击。

**实测**　MSVC 2022 x64 Release 使用与上次相同的合成方块及 224 × 192 缩略图，独立运行五次，取中位数。首次选中 128 块时，选择处理耗时 0.286 ms，缩略图在 36.133 ms 后就绪。512 块分别为 0.274 ms、141.639 ms。此前同步处理分别占用界面线程 37.20 ms、145.46 ms。512 块首次载入期间，界面的 5 ms 定时器触发 29 次。再次选中 512 块时，缩略图在 1.361 ms 后就绪。[逐次计时](../../build_qa/shape-preview-async-azz2zdj3/timings.txt)

**回归**　49 项离屏合成测试通过，其中 7 项对象库测试在 Windows 原生窗口上再次通过。覆盖待处理状态下关闭再打开、连续切换与双击、损坏或替换文件、开放固体拒绝、放置与撤销。编辑器通过启动检查。真实地图库和 x86 界面性能未验证。[离屏回归](../../build_qa/editor/shape-async-ui.xml) · [原生窗口回归](../../build_qa/editor/shape-async-native.xml)

## 2026-12-05 · BSP 读取、跨图粘贴、编译诊断与对象库预览

BSP Inspector、预览及其 WAD 输入按文件实际大小分配缓冲。点实体、单固体及选区的粘贴沿用目标草稿的 UTF-8 编码状态。编译输出按通道处理回车及跨块的 CRLF，并保留原始日志。对象库在一次打开期间以文件内容的 SHA256 或内置预设编号查找已解析形态和缩略图。最近使用的条目共享 2 MiB 缓存计费额度，按序列化片段和缩略图像素计费，解析后的几何及 Qt 对象另占内存。超额条目仍可预览和放置。

**实测**　同一个 7,676 字节的合成 BSP 在 x64 与 WoW64 的 x86 读取程序中均使用 8,174 字节的预览缓冲容量。x64 修改前为 536,870,894 字节。两个架构均通过 Inspector 读取。64 位编辑器通过离屏启动检查。

**实测**　MSVC 2022 x64 Release 通过 54 项核心和编译测试、22 项桌面合成测试。覆盖旧编码草稿继续粘贴、UTF-8 目标草稿拒绝无效字节且可撤销先前操作、回车后的错误定位及原始通道日志、同大小对象文件替换和损坏条目。面板测试在独立临时目录中通过实际按钮保存、重新打开、放置和撤销。[核心回归](../../build_qa/editor/optimize-four-core.xml) · [桌面回归](../../build_qa/editor/optimize-four-ui.xml)

**实测**　同一 x64 离屏预览程序独立运行五次。128 个合成方块首次选中和再次选中的中位数分别为 37.20 和 0.54 ms，512 个分别为 145.46 和 1.27 ms。上次审查同样样本再次选中分别耗时 35 和 140 ms。首次生成仍在界面线程执行。

**验证范围**　上述容量来自 QByteArray。进程峰值内存、真实地图及游戏内表现未验证。

## 2026-12-05 · 对象库分类

浏览和保存共用「地形」「车辆」「建筑」「家具」「未分类」及用户命名的分类。内置地形与用户保存的地形在同一列表显示。保存后选中对应分类中的新形态。各分类用独立子目录保存，预设分类使用稳定标识，切换语言仍能读到同一批形态。旧版根目录中的文件按「未分类」读取，无需搬移。

**实测**　MSVC 2022 x64 Release 启动检查通过。合成地图在 Qt 离屏模式通过 12 项相关测试，Windows 原生模式通过 4 项对象库测试，覆盖从面板选择「家具」、输入新分类、自动定位新条目、重新打开后按分类放置、跨分类同名与旧版文件读取。真实地图及游戏内效果未验证。[Windows 界面](../../build_qa/editor/shape-categories-windows.png) · [Windows 测试](../../build_qa/editor/shape-categories-windows.xml) · [离屏测试](../../build_qa/editor/shape-categories-offscreen.xml)

## 2026-12-05 · 固体形态对象库

右侧「新建对象」增加对象库。内置六种固定地形，使用现有固体生成器构造，再用编辑器的软件渲染器显示缩略图。个人形态将选区保存为独立的 MAP 片段，每个名称对应一个本机文件。保存时先写临时文件，再发布到新名称。再次放置时沿用固体选区的预览、投影转换、重建分组及整次撤销流程。

**实测**　MSVC 2022 x64 Release 通过启动检查。Qt 离屏模式通过 11 项合成测试，Windows 原生窗口另通过 3 项对象库测试。覆盖六种地形放置与撤销、跨草稿保留纹理和实体属性、同名保护、损坏条目，以及从右侧面板保存选区、重新打开、取消预览和放置副本。真实地图与游戏内效果未验证。[Windows 界面](../../build_qa/editor/shape-library-windows.png) · [离屏测试](../../build_qa/editor/shape-library-tests.xml) · [Windows 测试](../../build_qa/editor/shape-library-windows.xml)

## 2026-12-04 · beta.8 便携包与 x86 连续打开地图

在 x86 进程中连续打开合成小地图时，文件读取会先尝试按 128 MiB 上限分配缓冲。改为按文件实际字节数读取，并检查读取期间文件是否变长或缩短。相同的 28 项导入、预览、退出确认及反馈表单测试在修复后的 x86 便携环境中全部通过。x86 实测环境为 64 位 Windows 上的 WoW64。

两个便携包均从完整解压目录验证启动、合成 RMF 导入和 MCP 握手。x64 的地图导入器和 MCP 服务加载随包提供的同一份 .NET 运行库，同版 ZIP 节省 33,206,924 字节。

## 2026-12-04 · 外部关闭时优先显示退出确认

Windows 主窗口收到关闭消息时，使用当前最前面的模态对话框作为退出确认框的父窗口。用户取消后可继续编辑原对话框；确认退出后依次结束嵌套对话框，再关闭工作区。

**实测**　在合成地图的对象属性窗口打开期间，向主窗口发送 WM_CLOSE 和 SC_CLOSE，确认框的 Windows 所有者为对象属性窗口。取消后保留输入和草稿版本，放弃更改后关闭工作区。嵌套对话框和多地图取消退出也已验证，Windows 与无窗口模式各通过 5 项相关测试。[Windows 测试报告](../../build_qa/editor/foreground-close-windows.xml)

## 2026-12-03 · 撤回本机 3D 自由画笔试用

恢复在二维视图绘制和编辑笔画、在透视图查看实体预览的交互。Windows Release 使用合成草稿实测，透视图左键拖动再按 Enter，草稿内容保持一致。二维山脊加点、删点、调高、撤销和重新编辑等共 28 项相关测试通过。[测试报告](../../build_qa/editor/rollback-freehand3d-tests.xml)

## 2026-12-03 · 纹理浏览器添加图片

彩色图片导入从图案生成器移到纹理浏览器。「添加图片…」先列出输入、尺寸、颜色及命名限制，再显示选中图片的实际输出尺寸。确认后生成单纹理 WAD 并定位到新条目。「视图」菜单的导入命令也使用同一窗口。

**实测**　Windows Release 的合成图片从 803 × 300 转成 512 × 192，WAD 回读保留了红色和透明区。超限输入被拒绝，取消导入与撤销添加均保持草稿一致。12 项浏览器、图片和图案测试、1 项 WAD 测试以及手册测试通过。[导入测试报告](../../build_qa/editor/browser-import-tests.xml)

**已有问题**　7 项表面属性测试中有 1 项选面截图比较失败，同一断言在改动前的本地构建也失败。游戏内效果未验证。[表面与手册测试报告](../../build_qa/editor/browser-import-surface-tests.xml)

## 2026-12-03 · 彩色 PNG 照片牌

「文字 / PNG 图案」新增「彩色 PNG（原图贴面）」。用图片宽高确定板面比例，用写入 WAD 后的纹理尺寸对齐板面四角。生成时按图片内容命名纹理，相同图片可以复用已有纹理包。

**实测**　Windows Release 通过 4 项图案和图片导入测试，以及 1 项 WAD 颜色与透明像素回读测试。合成数据覆盖 Classic 与 Valve 220 的三个绘制平面、整图贴面、撤销、MAP 副本重开和 WAD 复用。[图案测试报告](../../build_qa/editor/color-picture-tests.xml)

**未验证**　游戏内的显示效果。

## 2026-12-03 · 地图编译器图标

用内置 ImageGen 将同一道工业风入口画成两半：左侧显示笔刷线框，右侧显示贴图与烘焙灯光。

**实测**　Windows Release 启动测试通过。逐张核对了程序内嵌的 9 种尺寸与新 ICO 的图像内容。16 像素下能辨出冷暖两侧和中央门洞，细线与警示条纹较难分辨。

**未验证**　已固定快捷方式的图标缓存刷新效果。

## 2026-12-03 · GAMS 桌面图标

用内置 ImageGen 将地图走廊画成橙色立体 G。Qt 窗口从内嵌 PNG 加载图标，Windows 从程序文件的 ICO 资源读取图标。

**实测**　在 Windows Release 构建中逐张比对了程序内嵌的 9 张图标与 ICO 源文件，尺寸从 16 到 256 像素，内容全部一致。已查看 16 像素图样。桌面启动测试通过，窗口成功加载了 16 像素图标。

**未验证**　Windows 任务栏固定快捷方式的图标缓存刷新效果。

## 2026-12-03 · 沿笔画续建的三维预览卡顿

录像显示选中 128 块山体后已出现 208 个新固体的预览，随后用户在确认前转动透视视角。旧版每次重绘都对投影面做两次二维轮廓合并。新版直接填充投影，使用生成预览时去重的边线显示形状；转动视角无需重新求轮廓。

**实测**　Windows Release 在同一条合成弯道上用 128 块山体预览 212 块续建固体。右键左右转动透视视角，记录 16 次视口重绘的中位耗时，旧版为 246.60 ms，修复后为 8.27 ms。靠近山体后一次重绘为 14.69 ms。24 项相关测试通过，覆盖预览可见、确认和撤销。[修复前测量](../../build_qa/stroke-lag/before.xml) · [修复后测量及回归](../../build_qa/stroke-lag/final-windows.xml)

**未验证**　录像原草稿的帧耗时和实际显示帧率。

## 2026-12-03 · 从选中固体沿笔画续建

顶视图按落笔位置和起笔方向寻找选区外侧的竖直支撑面，收集该平面上的端面分块。新截面沿开放笔画移动，在转角处共用同一排顶点。带地形标记的固体从选区沿纵深取样山脊高度；普通固体延伸端面截形。预览和确认共用同一份 MAP 笔刷数据，确认时检查文档及版本，一次追加至原实体。

**参考与验证范围**　已核对本机 TWHL《Advanced Terrain Creation》原文与 reading.json 的 SHA-256。“Triangular Prisms” 一节说明了如何用分块笔刷构成地形。用户截图显示选择了 128 个固体，红线从顶视图的右端向外弯曲。路径端面的查找和拼接由本项目实现，测试使用独立合成草稿。[教程原文](https://twhl.info/wiki/page/Tutorial:_Advanced_Terrain_Creation)

**实测**　MSVC 2022 Release 构建通过。4 项续建测试分别在 Windows 和 Qt 离屏环境通过，覆盖单个实体固体反向延伸、128 块山体的接缝顶点与平底、继续续画、过期提交、取消和整段撤销，以及远离原点的大尺寸山体。另一次离屏回归共通过 28 项。Windows 界面样例从 128 块山体的右端画出折线，预览生成 92 块新固体。[界面预览](../../build_qa/editor/stroke-extension-windows/selected-mountain-path.png) · [Windows 测试](../../build_qa/editor/stroke-extension-windows/results.xml) · [回归结果](../../build_qa/editor/stroke-extension-regression/results.xml)

**未验证**　游戏内行走与碰撞。

## 2026-12-03 · 框选山体使用水平底面

框选「山体」时，每个三角柱的底面都落在绘制框的最低 Z 高度。随机起伏仍参与原有的山峰和坡面计算，预览与生成的 MAP 使用同一组顶点。

**教程参考**　TWHL《Advanced Terrain Creation》的 “Triangular Prisms” 一节说明了如何沿对角线切分笔刷、排列网格并移动顶点。本机原文经 reading.json 的 SHA-256 核对。统一底面的高度取自本次绘制框。[教程原文](https://twhl.info/wiki/page/Tutorial:_Advanced_Terrain_Creation)

**地图核对**　从编辑器把当前未命名草稿另存为独立副本，读取 192 个相连的山体笔刷。原有底面在 Z = 0 至 360 之间，平底副本全部为 Z = 0。逐块比对了所有坡面、纹理参数和水平坐标，最高点均为 Z = 1200。在编辑器中重新打开副本，前视图和侧视图都可见水平底边。

**合成测试**　MSVC 2022 Release 构建成功。Qt 离屏模式通过 9 项地形相关测试，覆盖随机造型、负高度底面、预览换样、生成和撤销。[GoogleTest 结果](../../build_qa/jack-workspace/flat-mountain-tests.xml)

**未验证**　游戏内碰撞。

## 2026-12-03 · 双击已生成的山脊继续编辑

笔画山体和岩壁以版本化 MAP 注释保存控制点、逐点高度、绘制平面、种子、地形参数和纹理设置。双击二维视图中的固体或透视图中的表面可重新打开原笔画。预览期间隐藏原地形，Esc 恢复原图；Enter 或右键在原位置一次替换整组，草稿撤销可恢复修改前的完整字节。旧版无笔画记录、分块不完整或实际笔刷与记录不符时保留原固体。

**实测**　MSVC Release 下，Windows 与 Qt 离屏模式各通过 24 项合成测试。通过编辑器画笔生成山体，二维双击后调高并取消，另存 MAP、重新打开后通过透视视图双击，核对原有三个控制点、峰高 80 和宽度 36。将峰高改为 112，验证预览撤销、原位应用及整次撤销。核心测试在相邻的开放山体、闭合岩壁和独立方块中改变岩壁分段数，核对材质、投影和相邻固体，覆盖旧版本号失效、LF/CRLF、旧式几何与单块被移动的情况。[实际界面](../../build_qa/editor/ridge-reopen-windows/reopened-ridge.png) · [Windows 测试](../../build_qa/editor/ridge-reopen-windows/results.xml) · [离屏测试](../../build_qa/editor/ridge-reopen-offscreen/results.xml)

**未验证**　第三方编辑器改写 MAP 后的往返以及游戏内表现。

## 2026-12-03 · 山脊预览逐步撤销

山体和岩壁预览使用独立的撤销记录，沿用编辑器的历史步数设置。每一步保存笔画、控制点高度、当前选点、形状参数和种子。拖动期间每次移动都更新预览，松手记录一步。单纯点选不会增加步数。撤销后做新修改会舍弃旧的重做分支，Enter 生成或 Esc 取消会清空该笔预览历史。

**实测**　Windows 与 Qt 离屏模式各通过 19 项合成测试。界面测试实际按 Ctrl+Z 和 Ctrl+Y，核对删除手动及自动高度控制点后的恢复、闭环删点、平面及立面的多次移动合为一步、撤销插点、重做分支、切换山体岩壁、线宽与造型恢复。测试逐步对比透视预览和选点数值，并检查生成后的草稿撤销及取消新预览后的草稿重做。[Windows 测试](../../build_qa/editor/ridge-undo-windows/results.xml) · [离屏测试](../../build_qa/editor/ridge-undo-offscreen/results.xml)

**未验证**　真实地图及游戏内表现。

## 2026-12-03 · 用 Delete 删除山脊控制点

在视图中选中预览控制点后，Delete 从笔画和对应高度列表中删除同一项。相邻控制点按原有顺序连接，闭环保留首尾连接。删除和插入共用地形验证流程，重接失败时保留原预览和选点。开放路径保留至少两个点，闭合路径至少三个。预览视图优先处理 Delete，按 Enter 确认前，删点只改预览。

**实测**　Windows 与 Qt 离屏各通过 17 项合成测试。测试从侧视图选点，分别删除开放山脊中点和闭合岩壁首点，在新连线的中点加点核对邻点高度插值，再删除开放路径端点并验证最小点数。另测了内弯过尖时保留选点、生成后的峰高和整条地形的撤销。[Windows 测试](../../build_qa/editor/ridge-delete-windows/results.xml) · [离屏测试](../../build_qa/editor/ridge-delete-offscreen/results.xml)

**未验证**　删点后地形的游戏内碰撞。

## 2026-12-03 · 双击山脊插入控制点

山体和岩壁预览在画线视图显示连接控制点的虚线。双击命中最近的一段后，将新点插入对应位置并选中；闭环末段的新点排在原末点之后。两端均为自动高度时新点也取自动高度，已有手动高度的段按两端实际峰高插值。插入先验证整条地形，再更新预览。

**实测**　Windows 与 Qt 离屏模式各通过 16 项合成测试。界面测试分别在开放山脊中段和闭合岩壁的首尾接缝双击，复测了重复双击、点在虚线外、邻点高度、侧视图拖高、Enter 生成后读回峰高和整笔撤销。[界面截图](../../build_qa/editor/ridge-insert-windows/inserted-ridge-peak.png) · [Windows 测试](../../build_qa/editor/ridge-insert-windows/results.xml) · [离屏测试](../../build_qa/editor/ridge-insert-offscreen/results.xml)

**未验证**　加点后生成地形的游戏内碰撞。

## 2026-12-03 · 在侧视图拖动地形脊顶

路径地形在另外两个正交视图显示脊顶手柄。预览从最终截面取得与原控制点对应的顶点，包含平滑后的转角和岩壁偏向一侧的崖顶。拖动从按下位置计算高度差，沿绘制平面法向调高，沿用当前网格吸附。按下或横向移过手柄时，自动高度保持原值。选中的手柄在重叠处优先响应。

**实测**　MSVC Release 在 Windows 和 Qt 离屏模式各通过 15 项相关测试。使用合成笔画在两个立面分别拖动山体和岩壁，核对拖动中数值、三维预览、顶视图控制点位置、草稿读回高度及整笔撤销。三个绘制平面的几何测试覆盖开放、闭合、自动和手动高度，逐点比对手柄与顶面顶点。[界面截图](../../build_qa/editor/crest-drag-windows/ridge-elevation-drag.png) · [Windows 测试](../../build_qa/editor/crest-drag-windows/results.xml) · [离屏测试](../../build_qa/editor/crest-drag-offscreen/results.xml)

**未验证**　这次拖动生成的地形在游戏内的碰撞表现。

## 2026-12-03 · 逐点调整笔画地形的高度

在笔画生成前选择山体或岩壁，点选路径上的控制点可设置相对底面的峰高。侧视和前视预览绘制地形外轮廓，能看到位于地形内部的峰顶。手动高度保存在笔画预览中，生成后随凸笔刷的顶点写入草稿。下方《Terrain》教程提供三角切分和移动顶点的制图背景，控制点高度插值与接缝由本项目实现。

**实测**　Windows 和 Qt 离屏模式各通过 13 项合成测试。三个绘图平面的山体和岩壁均核对了 32、160、16 的控制点、段内插值和草稿读回的最高点。闭环单独核对首尾峰高及末段中点，圆角路径核对圆角中点高度。界面测试覆盖选点、两点分别设高、切换形状、拖点、恢复自动、预览、生成和撤销。[实际界面](../../build_qa/jack-workspace/point-heights-windows/ridge-point-heights.png) · [Windows 测试](../../build_qa/jack-workspace/point-heights-windows/results.xml) · [离屏测试](../../build_qa/jack-workspace/point-heights-offscreen/results.xml)

**未验证**　此次逐点调高生成物的原生 BSP 编译和游戏内碰撞。

## 2026-12-03 · 沿自由笔画生成山体与岩壁

在「自由画线」松手后切换对象为「山体」或「岩壁」会保留笔迹、控制点和造型种子。宽度沿线展开，高度沿当前绘图平面的法向量取值。每个拐角有共用横截面，按长度分配额外采样点；两个相邻截面之间的地形分为四带，各自拆成三角柱。开放山脊向两端降低，闭合山脊绕圈相接。点击「换个造型」才会在同一笔画上更换种子。

参考 TWHL《Terrain》本机原文中的对角切分与调顶点段落（SHA-256 `72af26662b020bbfd30baadf09cf902a62221052eed0426aa69c6ec88a795cbb`）。路径截面和两种高度曲线由本项目生成器计算。[教程](https://twhl.info/wiki/page/Tutorial:_Terrain)

实测使用 MSVC 2022 Release。11 项相关测试在 Windows 和离屏 Qt 均通过。三种绘制平面均核对了开放弯道、闭环留孔、实际网格化后的五面凸笔刷、地形高度及撤销。界面测试在同一条笔迹上切换山体和岩壁，验证预览、提交及取消。现有矩形地形和自由画线的合成 F9 流程使用模拟编译器通过。本次未验证路径地形的原生 BSP 编译和游戏内碰撞。[预览对照](../../build_qa/editor/stroke-terrain-windows/mountain-cliff.png) · [Windows 测试](../../build_qa/editor/stroke-terrain-windows.xml) · [离屏测试](../../build_qa/editor/stroke-terrain-offscreen.xml)

## 2026-12-03 · 打开地图时恢复上次的源文件夹

原先 Ctrl+O 每次都从游戏配置读取地图目录。从其他文件夹成功打开地图后，现在会把所选源文件的父目录写入用户设置。实体面板共用这条记录。取消选择、导入失败和新建空白地图都会保留原记录。记录中的目录已移走时，沿用原有的游戏配置和工程目录回退顺序。

实测使用 Windows Release 和合成地图，通过 10 项地图导入及多窗口测试。新增用例从配置目录打开另一个目录中的 ENT，将写入磁盘的设置复制到新配置，再创建窗口，检查打开框能回到 ENT 源目录，并验证取消、导入失败和目录移走时的行为。文件选择操作使用 Qt 对话框。未手动复测 Windows 原生对话框。[测试结果](../../build_qa/jack-workspace/map-directory-tests.xml)

## 2026-12-02 · 大面积天空面穿过地板的条纹

录像中，带阴影纹理的透视窗口在转向特定角度时交替显示天空色和地面色，消息栏报告 Direct3D 11。只读打开 `arte_dela.map`，在相机位置（−1000，1700，−3750）、偏航 303.57°、俯仰 −7.26° 复现同类条纹。这个角度取自测试扫描，录像没有提供精确相机参数。

在复现视角逐条比较射线交点，测试区域中央的射线先遇到高度 −4628 的地板。单独保留该地板和地图边界组的底部天空固体，仍能复现条纹。大面穿过相机近裁面后，部分顶点投影到屏幕外很远，单精度计算三角形内像素位置时发生舍入误差，导致天空深度有时超过地板。

屏幕坐标和三角形插值权重改用双精度。480 × 228 的实图复测中，取地板内部 240 × 18 像素的同一区域，原版有 1337 个像素显示天空色；修改后软件绘制和 Direct3D 11 合成的 4320 个像素都显示地板色。[前后图像](../../build_qa/arte-stripes/comparison.png) · [射线交点](../../build_qa/arte-stripes/ray-depth.txt)

合成场景只放两块相隔 3564 单位的水平面，验证前面的地板可以完全挡住后面的天空。Windows Release 下软件绘制、Direct3D 11 和 OpenGL 的遮挡检查均通过。本轮相关测试共通过 70 项，3 项需要外部编译资源的 F9 用例跳过。[回归结果](../../build_qa/arte-stripes/regression.xml)

## 2026-12-02 · 大地图四视图转向

两段录像的标题栏都是 `arte_drift.map`。在录像的第 1 至 15 秒内，对透视窗口内部取样，419 对相邻帧中，平均灰度差超过 2（满量程 255）的有 GAMS 137 对、J.A.C.K. 384 对。两次操作的路线和停顿不同，这个数字只描述录像中可见的画面变化。GAMS 的消息栏显示当时使用软件绘制。[录像取样](../../build_qa/arte-navigation/recording.json)

旧版开启动态天空后，整个透视窗口都用软件绘制。现在普通不透明面由显卡绘制，天空、透明物体和选面标记按深度合成。使用静态墙面缓存时，透明度随时间变化的固体每帧单独处理。相机转动时，位置和比例未变的二维窗口可复用地图底图，继续更新相机朝向。编辑、缩放和改变网格位置都会重新绘制底图。

**实测。** Windows 原生 Qt 窗口，RTX 5070，透视窗口 823 × 357。只读打开录像用图及用户另给的 MAP，打开动态天空、实体透明度、相机标记和静态墙面缓存。用相机工具连续发送 40 次左右转动，逐次等待 Qt 处理本轮绘制。表中单位为毫秒。新版独立运行两轮。

| MAP | 旧版中位数 | 新版中位数（两轮） | 旧版第 95 百分位 | 新版第 95 百分位（两轮） |
| --- | ---: | ---: | ---: | ---: |
| arte_drift.map | 108.9 | 17.8 / 17.9 | 112.6 | 19.7 / 19.4 |
| arte_dela.map | 80.9 | 4.1 / 4.2 | 83.5 | 4.7 / 4.6 |

旧版在录像用图上每次转向仅三个二维视图的绘制就平均用了 66 毫秒。两张图的基线日志都报告软件绘制，新版两轮均报告 Direct3D 11。测量范围是输入到 Qt 绘制结束，未测显示器呈现时间或 J.A.C.K. 的程序内帧率。[录像用图基线](../../build_qa/arte-navigation/before-arte_drift.json) · [新版第一轮](../../build_qa/arte-navigation/final-arte_drift-1.json) · [第二轮](../../build_qa/arte-navigation/final-arte_drift-2.json) · [另给 MAP 基线](../../build_qa/arte-navigation/before-arte_dela.json) · [新版第一轮](../../build_qa/arte-navigation/final-arte_dela-1.json) · [第二轮](../../build_qa/arte-navigation/final-arte_dela-2.json)

另外用 120 次输入在出生点附近水平转约 360°。新版在录像用图上的中位数为 6.2 毫秒，第 95 百分位为 18.0 毫秒，最慢一次为 28.0 毫秒。在另给的 MAP 上分别为 6.5、24.8、25.9 毫秒。Windows 下相关界面和渲染测试通过 71 项，包括 Direct3D 11 和 OpenGL 的天空遮挡、透明度和静态缓存用例。3 项需要外部编译资源的 F9 用例跳过。[录像用图转身](../../build_qa/arte-navigation/sweep-arte_drift.json) · [另给 MAP 转身](../../build_qa/arte-navigation/sweep-arte_dela.json) · [回归测试](../../build_qa/arte-navigation/final-regression.xml)

## 2026-12-02 · 移除手动软件绘制选项

「扩展 → 3D 渲染器」移除了「软件绘制」。原先保存的该选项会在打开编辑器时迁移为「自动选择」，早期关闭过显卡加速的配置也默认使用自动模式。显卡不可用时仍能以软件绘制显示地图。

Windows 和离屏 Qt 的菜单测试均通过，覆盖两种旧配置、菜单选中状态、静态墙面缓存开关可用性，以及手动选择 OpenGL 后重新打开窗口。[Windows 测试](../../build_qa/jack-workspace/renderer-menu-windows.xml) · [离屏测试](../../build_qa/jack-workspace/renderer-menu-offscreen.xml)

## 2026-12-02 · 右键确认固体预览

用固体工具拖出虚线框或画完自由线后，在任一地图视图单击右键即可创建。右键松开时沿用回车的确认函数和现有的点击距离判断。

实测使用合成草稿。Windows 和离屏 Qt 各通过 3 项界面测试，覆盖跨视图调整方块尺寸后右键创建、右键拖出再移回起点、三维视图右键生成自由画线、回车创建及撤销恢复原草稿。[Windows 测试](../../build_qa/editor/right-click-windows.xml) · [离屏测试](../../build_qa/editor/right-click-tests.xml)

## 2026-12-02 · 双固体之间的可调 S 弯

截图中的两个红色固体沿 Y 方向分开，原算法按固体长宽比偏好窄端面，青色预览因此绕向左侧。双选现在默认沿两个相向的竖直面生成 S 弯。幅度以地图单位表示，起始值按间距和接面宽度估算。手调幅度改变中段的两次反向偏移，曲线在两端与选中的接面法向相切。转弯方向可镜像弯道。面板亦提供单块直连与原有圆弧。编译副本使用当前预览的笔刷。

实测采用两块宽 118、深 58、高 90 的合成固体，在 XY 中错开 12 个单位。幅度 0、16、32 以及反向 32 均保持首尾接面的四个顶点；12 段弯道的每个内部接面也分别匹配四个公共顶点。界面测试实际调整幅度、重新选择固体并核对预览。Windows Qt 与离屏 Qt 各通过 4 项相关测试，另覆盖单固体圆环和原圆弧的 F9 模拟编译。未验证截图原 MAP、原生 BSP 编译和游戏内碰撞。[幅度对照](../../build_qa/editor/connector-windows/s-bend-widths.png) · [界面截图](../../build_qa/editor/connector-windows/s-bend-panel.png) · [Windows 结果](../../build_qa/editor/connector-windows.xml) · [离屏结果](../../build_qa/editor/connector-offscreen.xml)

教程参考为 TWHL《Curved Architecture Part 3》中相邻固体平整接合的说明，已按本机索引核对正文 SHA-256 `080dee4c8c37f07d29ff003b74973725195da0842989f851202570dc76be01ae`。S 弯的形状与偏移量以本次合成几何测量为准。[教程](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)

## 2026-12-02 · 文字和黑白 PNG 生成静态笔刷

「绘制方块 → 基本几何 → 对象」增加「文字 / PNG 图案」。点击二维视图确定平面和中心，弹窗内可选字体、文件、填充或沿轮廓成墙，并调整高度、厚度、墙宽和精度。预览用生成器返回的实际笔刷绘制。为减少碎块，生成器在挤出前合并共享整边且合并后仍为凸形的部分。确认后整组写入当前草稿并选中。

实测使用 MSVC 2022 Release。10 项相关 GoogleTest 在 Windows 和离屏 Qt 均通过。合成透明 PNG 覆盖三种平面上的孔洞、孔中独立区域、左右上下方向，以及填充和沿轮廓成墙的区别。界面实际输入 GAMS、读取临时 PNG、调整参数、确认生成，并用一次撤销恢复原始草稿字节。Windows 样例中，微软雅黑 UI 的 GAMS 以高度 128、厚度 16 生成 68 块；预览计数与提交后的笔刷计数相等。更换字体或精度会改变块数。本轮没有验证真实地图、原生 BSP 编译或游戏内碰撞。[Windows 测试](../../build_qa/editor/pattern-windows.xml) · [离屏测试](../../build_qa/editor/pattern-offscreen.xml) · [文字实际生成效果](../../build_qa/editor/pattern-windows/text-in-editor.png) · [PNG 轮廓墙](../../build_qa/editor/pattern-windows/pattern-png.png)

## 2026-12-02 · 自由画线的开放弯墙分段

截图显示一段开放的 C 形墙，弯道中有多条斜线。核对旧版生成器后，用 12 个中心点重画相似轮廓，保留宽度 16，在改动前后运行同一个用例。旧版输出 22 个三角柱，新版沿墙宽方向设置接缝，11 段生成 11 个凸四边形柱。测试检查每段底面的凸性、中心线中点、相邻段共享的两个顶点，以及底面总面积与线宽乘路径长度的差值（容差 0.000001）。这里的数量来自合成样本，截图未提供原始 MAP。

教程参考为 TWHL《Curved Architecture Part 3》手工制作拱形分段的段落。本机原文按 reading.json 校验 SHA-256，摘要为 `080dee4c8c37f07d29ff003b74973725195da0842989f851202570dc76be01ae`。手工拼接拱段给出了沿弯道分段的参考。程序仍用实际笔迹算出两侧顶点，遇到取整后凹陷、截面折返或轮廓相交时沿用原有分解路径。[教程](https://twhl.info/wiki/page/Tutorial:_Curved_Architecture_Part_3)

实测使用 MSVC 2022 Release。8 项相关测试在 Windows Qt 和离屏 Qt 均通过，包含交叉、折返、闭合留孔、修点和合成地图的 F9 模拟编译。真实地图、游戏内碰撞和帧率未验证。[实测对照图](../../build_qa/editor/freehand-structure-after/comparison.png) · [Windows 结果](../../build_qa/editor/freehand-structure-after.xml) · [离屏结果](../../build_qa/editor/freehand-structure-offscreen.xml)

## 2026-12-02 · 自由画线的闭合墙、修点和平滑

桌面工具默认沿线成墙，笔尖离开起点后再进入 10 像素范围时点亮闭合标记。松手保留简化后的控制点，同一笔可切换成实心轮廓。调整控制点、线宽、平滑或挤出厚度后，预览与 Enter 提交共用同一份几何参数。控制点按网格生成轮廓，缓弯的插值保留网格以内的细节，整数坐标模式仍会取整。透视预览给表面着淡色，用亮线勾出投影外形与端面轮廓。凸块之间共用的切分边默认隐藏。

实测使用 MSVC 2022 Release、Qt 6 和合成地图。7 项相关 GoogleTest 在 Windows 窗口平台和离屏平台均通过。覆盖三个平面的空心和填充、拖动控制点、平滑回调至 0%、切分线开关、确认、取消和撤销。合成 F9 流程使用模拟编译器完成四个阶段。真实地图的帧率和游戏内碰撞未验证。[Windows 测试](../../build_qa/editor/freehand-edit-windows.xml) · [离屏测试](../../build_qa/editor/freehand-edit.xml) · [松手后的环形墙](../../build_qa/editor/freehand-edit-windows-shots/freehand-editable-ring.png)

## 2026-12-02 · 岩石的柱状轮廓修正

截图中的绘制框为 X 303、Y 90、Z 186，分段 12。上一版的侧视图有一排棱线贯穿两个端面。新岩石从整个三维表面取样，按种子改变各处半径，将坐标映射进绘制框，再以凸包生成单个笔刷。增加分段时继续向取样稀疏的位置添加点。旧岩石的几何标记继续使用原来的识别和调边数逻辑。

实测 17 项相关测试通过。默认网格覆盖 256 个种子。截图尺寸覆盖 64 个种子、三个绘制方向和两种坐标模式。另用本机 ZHLT 在合成房间运行 F9 四阶段编译，在 BSP 中逐点找到了测试岩石的所有预期外壳顶点，误差小于半个地图单位。未测试游戏内碰撞。

## 2026-12-02 · 大平面随机岩石

反馈录像中的岩石由一圈顶点连接两个尖点。J.A.C.K. 截图可见宽平面和倾斜的切口。据此调整编辑器的岩石生成：将大小不同的端面错开，在相对的角做斜切，生成一个凸笔刷。三维着色预览绘制岩面及朝向相机的棱边。二维视图保留完整线框。已有 rock 标记的岩石继续使用对应的旧几何调边数。

实测使用合成地图和本机 ZHLT。覆盖默认 64 单位绘制框的 256 个种子、三种绘制方向、整数与小数坐标、岩石重开再改边数、换样预览及 F9 四阶段编译。三种六边岩石样例由编辑器渲染器从已序列化的笔刷生成。未验证游戏内碰撞，也未与 J.A.C.K. 的 MAP 顶点逐点对比。

## 2026-12-02 · 随机山体、岩壁和岩石

每个新绘制框获得一个种子。「换个造型」更换当前种子，移动绘制框、调整尺寸和确认沿用同一造型。山体和岩壁的三角柱共享上下边缘的顶点。岩石以凸环连接偏心的上下顶点，MAP 注释保留种子以支持重开后调边数。

实测：MSVC Release 构建成功，12 项相关 GoogleTest 通过。32 个种子覆盖上下表面变化、边界和可重复生成。界面测试覆盖三种形状的换样、取消、创建与撤销。在合成房间中用本机 ZHLT 从 F9 完成四阶段编译，并从 BSP 回读山脊和崖顶高度。未验证游戏内行走或碰撞。

## 2026-12-02 · 自由画线回环与交叉

反馈录像约第 23 秒，XZ 视图的开放笔画绕出小环、穿过先前的线段并向右延伸。界面显示「线条相交或折返，请重新画一笔」，线宽为 16，绘制厚度为 64。

保留简单墙体和凹轮廓原有的生成路径。中心线自交、接头过尖或墙边重叠时，改为求整个笔画的填充区域。开放线用平端、削角连接，并用非零环绕规则合并覆盖；闭合交叉轮廓用奇偶规则区分内外。区域三角化复用 Qt Gui 的 qTriangulate，私有头仅由 MAP 核心的实现依赖。共用几何供预览和确认使用。

实测使用 MSVC 2022 Release。按录像近似构建了一条合成 XZ 笔画，在线宽 16、厚度 64 下检查两端、交叉处与孔中心，并对整段折返核对覆盖面积。界面测试在 XZ 视图用鼠标绘制、按 Enter 生成，并从 F9 完成本机 ZHLT 四阶段编译。五项用例在 Windows 窗口平台和离屏平台均通过。未测试用户的原地图和游戏内碰撞。[Windows 测试](../../build_qa/jack-workspace/freehand-loop-native.xml) · [生成效果](../../build_qa/jack-workspace/loop-previews/freehand-loop.png)

## 2026-12-02 · 按住左键时显示自由画线预览

反馈中的复现路径是开启默认的拖动显示选项后按住左键画线。旧逻辑仅重绘活动视图，笔迹缓存没有跟随鼠标更新，固体边线也只在松开后计算。现在绘图视图直接画采样笔迹，合并连续移动后用最新笔画计算四视图的墙体或闭合轮廓。松开立即核对最终位置，取消时停止待处理的刷新。

实测使用 Windows Qt 和离屏 Qt。回归用例在左键仍按住时读取四视图像素，核对笔尖、墙宽两侧、转弯和闭合轮廓，并覆盖两种拖动显示设置、交叉笔迹和取消时的延迟刷新。合成地图的 F9 四阶段编译通过。实际地图的交互帧率未测。[测试结果](../../build_qa/editor/freehand-live-qa.xml) · [按住左键时的截图](../../build_qa/editor/live-preview/freehand-held.png)

## 2026-12-02 · 自由画线生成墙体和填充轮廓

固体工具从正交视图采集一笔，松开后简化采样并按当前网格设置对齐。开放线按线宽展开，闭合笔画直接挤出，凹轮廓分解为凸笔刷。预览和写入 MAP 共用几何函数。确认时沿用当前材质、贴图轴和草稿撤销流程。

实测使用 MSVC 2022 Release、Qt 和合成地图。界面用例实际按住鼠标画线，取消、改线宽和厚度、确认闭合 L 形、撤销及重做。已用本机 ZHLT 完成 CSG、BSP、VIS、RAD 四阶段，源 MAP 文件逐字节一致。几何用例检查了三个绘图平面上的转角墙、墙外空间和交叉轮廓拒绝。真实地图和游戏内碰撞未验证。[测试记录](../../build_qa/jack-workspace/freehand-qa.xml)

## 2026-12-02 · 岩壁、山体及工具选项

删除 Map2Curve 菜单、配置页、外置程序入口及普通 F9 的模板开关。历史重跑仍走归档快照；原生弯道使用当前选区。新增「岩壁」和「山体」，从绘制工具选择预设并拖出外框即可预览，Enter 生成整组笔刷。

几何参考 TWHL《Advanced Terrain Creation》的 Triangular Prisms 段，在本机核对正文 SHA-256 为 c071c04035d84f8cc07e8d521f8a3e33293a66b56d0d6ab767fea47d0835e59a。教程中的凸三棱柱用于拼接可变坡面。预设的崖面、坡脚和山脊由 GAMS 计算。[教程原文](https://twhl.info/wiki/page/Tutorial:_Advanced_Terrain_Creation)

实测使用 MSVC 2022 Release 和临时合成房间。六段山体与八段岩壁共生成 112 个闭合凸笔刷，使用本机 ZHLT 完成 CSG、BSP、VIS、RAD，并从 BSP 顶点核对了山峰和崖顶高度。界面用例验证了预览、取消、确认和撤销，以及带有旧模板配置时从选区生成弯道的 F9 流程。游戏内碰撞和真实地图性能未验证。[测试记录](../../build_qa/editor/terrain-qa.xml)

## 2026-12-02 · 从当前选择预览弯道

右侧「当前选择」按固体数量显示操作。单选从长轴端面扫出整圈，双选匹配竖直端面并沿路径衔接。预览使用从生成笔刷重新解析的边线。F9 将同一批笔刷加入当前构建副本的 worldspawn。修改源固体后对应预览失效，切换地图会清空预览。

实测使用 MSVC 2022 Release 和合成地图。Qt 界面测试通过点击和 Ctrl 加选切换按钮，更改环形半径、方向和段数，清除预览后连接两个平行固体；本机 ZHLT 四阶段编译成功，从 BSP 顶点表核对了 U 形弯道中点的内外顶角，原 MAP 和草稿逐字节一致。独立几何测试核对了左右整圈的起止截面和范围。两项新增测试和九项已有 Map2Curve 界面测试均通过。游戏内走动与碰撞未验证。[新增测试结果](../../build_qa/editor/selection-curve-f9.xml) · [回归结果](../../build_qa/editor/selection-curve-regression.xml) · [界面截图](../../build_qa/editor/selection-curve-panel.png)

## 2026-12-02 · F9 弯道方向

「工具 → Map2Curve」可选择左转或右转。左转的弯心在模板 Y 最大一侧，右转在 Y 最小一侧，保留起始截面和初始切线。纹理轴按对应方向旋转。构建清单记录方向，续编比较方向，历史重跑支持缺少方向字段的旧记录。

实测使用 MSVC 2022 Release。合成房间从 F9 调用本机 ZHLT，分别以 45°、90°、180° 和 67.25° 左转和右转。八次均从 BSP 的顶点表核对了起始截面和终点的内外顶角，原图、草稿、模板逐字节一致。在编译副本中另测了左右转 270° 和 360° 的每段端面，以及切换方向后的续编检查和旧清单重跑。游戏内通行与渲染未验证。[F9 实测](../../build_qa/editor/curve-direction-f9.xml) · [核心测试](../../build_qa/editor/curve-direction-core.xml)

## 2026-12-02 · F9 弯道角度

「工具 → Map2Curve」提供 45°、90°、180° 和自定义角度。分段数作用于整段弧，界面随角度调整分段下限，使每个凸笔刷所占的圆心角小于 180°。编译设置和构建清单保存角度；缺少角度字段的历史记录按原来的 90° 采样顺序重跑。

实测使用 MSVC 2022 Release，在合成房间的工具页分别选择三个预设、输入 67.25°，从 F9 调用本机 ZHLT 3.4 SSE2。四次均完成 CSG、BSP、VIS、RAD，并从实际 BSP 顶点表核对弯道两端的内外顶角。对比编译前后的原图、草稿和模板，字节均一致。核心测试另核对 270° 和 360° 的分段截面、无效角度拦截、续编设置变化和旧清单重跑。游戏内画面与通行未验证。[F9 测试](../../build_qa/editor/curve-angle-f9.xml) · [几何与兼容测试](../../build_qa/editor/curve-angle-core.xml)

## 2026-12-02 · F9 内置 Map2Curve 水平弯道

内置服务将 Map2Curve 的等角圆弧采样适配成 90° 水平转弯。模板由沿 X 轴的直笔刷组成。生成器和编辑器使用同一套平面裁切代码，保留截面、高度和逐面纹理。启用后先在独立构建目录合并世界笔刷，再运行 Map2Prop 和 CSG。清单记录参数、模板哈希、生成片段哈希和合并后的 MAP 哈希。正常 CSG 每次重新读取模板；历史重跑校验并使用该次的模板归档。

实测使用 MSVC 2022 Release。在合成房间的 F9 工具选项里选择内半径 48、分段 6，本机 ZHLT 3.4 SSE2 完成四阶段，从 BSP 顶点表读回弯道两端的四个顶角。原图、内存草稿、模板逐字节一致。核心用例另覆盖相邻段接缝、复合截面、与 Map2Prop 串联、禁用、非法输入、续编参数变化、删除原模板后重跑及损坏模板归档。核心套件 215 项通过、3 项外部环境用例跳过，6 项定向界面测试通过。游戏内通行和渲染未验证。[核心测试](../../build_qa/editor/map2curve-all-core.xml) · [F9 实测](../../build_qa/editor/map2curve-f9.xml)

## 2026-12-01 · 对象属性的 Yaw 使用整度

右侧 Yaw 输入框使用零位小数。读取合成地图的 `12.5 15.25 34.75` 时显示 `15°`，直接确认后原始字节和草稿版本保持一致。将 Yaw 改成 `90°` 并确认后，角度字段为 `12.5 90 34.75`，可撤销。没有角度字段的玩家起点显示 `0°`，直接确认会保留隐式默认值。

实测通过 MSVC 2022 Release 构建。两个对象属性用例在 Windows 原生和离屏模式各通过一次。[原生测试](../../build_qa/editor-mcp/yaw-integer-windows.xml) · [离屏测试](../../build_qa/editor-mcp/yaw-integer-offscreen.xml)

## 2026-12-01 · 编辑器用户设置重开恢复

沿菜单、工具栏、面板和设置对话框检查了控件的初始值、读取位置和用户修改入口。F2 的渲染、导航、自动保存及游戏配置，工具栏的吸附、纹理锁定及三维网格，F9 的编译方案原有保存逻辑。本次补齐以下入口。

| 位置 | 恢复的选择 |
| --- | --- |
| 地图编辑器 | 当前工具、几何体形状、边数、厚度、裁剪侧、当前纹理、点实体和固体实体类别、忽略组合、四类辅助固体的显示筛选 |
| 表面工具和实体工作台 | 面操作模式、遮罩、多面整体对齐、纹理组、实体类别筛选与分组、实体报告的类型、隐藏项和精确匹配 |
| 操作对话框 | 成功执行的组件变换、特殊粘贴、掏空参数。取消或校验失败时保留上次成功的值 |
| 资源和教程 | 纹理浏览器缩放、动画、只看已用纹理及 WAD 选择，WAD 预览的纹理层、缩放和镂空，模型骨骼与边界，精灵调色板与帧率，资源列表模式，教程栏目与原文开关 |
| 编译和设置 | 工作台 MAP 来源、阶段、输出类型，F9 普通或专家模式，F2 上次查看的页签、已载入 WAD 列表和高级工具组的展开状态 |
| 主窗口 | 正常关闭最后一个地图窗口时保存大小、位置、四视图与独立窗口布局、工具栏、面板、状态栏及全屏状态。退出时的布局和手动保存的默认布局各自存储 |

界面偏好沿用当前用户的 GAMS/CompilerStudio 配置。资源相关选项按名称或文件路径恢复，打开的资源集缺少该项时使用当前可用项。选中的地图对象、警戒线范围、单次命令和共享授权随各自的操作处理。编译线程、超时、工具路径等由各控件单独写入，以保留其他窗口刚修改的值。

**实测**　使用 MSVC 2022 编译 Release 并通过启动检查。Windows 原生界面 8 项专项测试通过，包含临时用户配置、两个进程先后启动、恢复面板布局、单独载入手动布局、两个窗口修改不同编译参数、无效配置回退和对话框取消。使用空草稿和合成数据。[专项测试记录](../../build_qa/editor-mcp/preferences-native-final.xml)

**扩展回归**　离屏界面回归 185 项，180 项通过。模型与精灵撤销后的画面对比、雕刻工具选中、主题切换后的日志文本对比这 3 项失败，均用修改前的程序复现。2 项依赖已安装教程原图库的测试跳过。另跑的 4 项组件变换测试全部通过。[界面回归](../../build_qa/editor-mcp/preferences-regression-final.xml) · [旧版对照](../../build_qa/editor-mcp/preferences-baseline.xml) · [组件变换](../../build_qa/editor-mcp/preferences-component-final.xml)

## 2026-12-01 · 记住网格和二维显示偏好

工具栏下拉框、加减按钮、方括号快捷键和 F2 共用已有的用户设置 `editor/grid/size`。档位改变时保存，新窗口启动时读取，首次使用仍为 16。二维网格线和实体名开关也按用户保存。已打开的旧窗口进入 F2 时会读到最近保存的网格大小。

**实测**　在临时配置中选择 512、关闭二维网格线和实体名，在另一窗口打开 F2、更改后取消。重开窗口仍为 512，两个开关均关闭。再减小一档，重开为 256。5 项设置与快捷键相关测试在 Windows 原生和离屏模式各通过一次，Release 程序启动检查通过。[Windows 测试记录](../../build_qa/editor-mcp/grid-preferences-windows.xml) · [离屏测试记录](../../build_qa/editor-mcp/grid-preferences-offscreen.xml)

**扩展回归**　109 项中 105 项通过。1 项模型与精灵属性撤销后的画面对比失败，修改前的测试程序也复现了同一断言。另有 3 项需要本机地图编译工具或 FGD，已跳过。[回归记录](../../build_qa/editor-mcp/grid-preferences-regression.xml)

## 2026-11-30 · Direct3D 11 与渲染器选择

普通透视窗口和 F5 共用「扩展 → 3D 渲染器」。Windows 自动模式按 Direct3D 11 硬件设备、OpenGL 3.3、软件绘制的顺序尝试，以实际创建资源和完成绘制为准。自动模式不测速度。手动指定的后端失败时，同一帧转为软件绘制。切换选项会释放原设备、清空旧画面并重新探测，偏好随用户保存。消息窗口显示两种视图实际使用的后端。

Windows SDK 的 fxc 在构建时编译 HLSL。Direct3D 11 使用硬件功能级别 11_0，复用与 OpenGL 相同的顶点、纹理坐标、面分组和静态墙面缓存策略。颜色和深度复制到可读纹理后，按驱动给出的行跨度交给编辑器合成。两条路径都以深度表示观察距离的倒数，模型遮挡和网格线宽使用相同尺度。[设备创建](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-d3d11createdevice) · [资源复制](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-copyresource)

**实测**　在 RTX 5070 上，从菜单切换自动、Direct3D 11、OpenGL 和软件。在合成房间中连续右键转头各 60 次，并进入 F5 核对实际后端。自动选中 Direct3D 11。测试程序额外模拟单个与两个硬件后端绘制失败，确认普通窗口和 F5 均按顺序回退。22 项相关测试通过，覆盖颜色与深度方向、遮罩纹理、光照更新、两种网格、缓存失效、选面、旧配置迁移和菜单持久化。发布版启动检查通过。[原始记录](../../build_qa/d3d11-view/)

**耗时**　在 819 × 358 透视窗口用 1024 个合成固体、开启静态缓存，每种后端测三轮，每轮 60 次右键转头。从输入到本轮绘制结束的中位数，Direct3D 11 三轮为 0.77–0.78 毫秒，OpenGL 为 0.63–0.68 毫秒。对应 P95 分别为 1.09–1.30 和 1.01–1.11 毫秒。两者的静态顶点数据均为 2,211,840 字节。

**未验证**　其他显卡、真实驱动故障、用户地图及显示器端到端呈现延迟。

## 2026-11-30 · 静态墙面缓存试验

参考 wootguy/bspguy 将已准备好的面分组并用顶点缓冲反复绘制的做法。GAMS 使用自己的 MAP/RMF 草稿和 Qt OpenGL 3.3 渲染器实现。普通透视窗口首次准备墙面时，将世界坐标、纹理坐标等一次上传到同一个顶点缓冲。转头时更新相机变换和远裁剪距离，显卡处理投影、裁剪和背面剔除。按原始面顺序绘制，沿用深度回读及实体合成。上游项目采用 Unlicense。[bspguy 绘制实现](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/src/editor/viewport/BspRenderer_draw.cpp) · [上游许可证](https://github.com/wootguy/bspguy/blob/91dd3c93a5f82ee627ec2a2876fecd4e8c1973ef/LICENSE)

试验菜单默认关闭。几何、贴图资源、绘制模式或显示分组改变时，重新检查缓存。逐面编辑预览、需要高亮的固体或面、启用透明效果的特殊固体、动画墙面纹理以及 F5 使用原有路径。每个视口的静态顶点缓冲预算为 16 MiB，超过时使用逐帧提交。材质库按 RGBA 展开超过 128 MiB 也会跳过静态上传。总显存还包括纹理、颜色、深度缓冲及驱动分配。

**实测**　Windows、RTX 5070、MSVC Release、819 × 358 原生透视窗口。两个版本使用同一可执行文件，切换菜单开关。小房间有 6 个固体，另一张合成地图为 32 × 32 共 1024 个固体，共用一份测试 WAD。每种条件四轮，每轮连续发送 60 次右键转头。每轮均绘制 60 张新图。时间从鼠标事件到本轮绘制结束，表内为四轮结果范围。缓存大小是驱动返回的顶点缓冲字节数。

| 合成地图 | 关闭缓存中位数 | 开启缓存中位数 | 关闭缓存 P95 | 开启缓存 P95 | 首次缓存帧绘制 | 顶点缓冲 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 小房间 | 1.15–1.19 ms | 1.15–1.18 ms | 1.48–1.59 ms | 1.50–1.72 ms | 1.38–1.87 ms | 12,960 B |
| 1024 个固体 | 2.92–3.18 ms | 1.14–1.19 ms | 3.64–5.10 ms | 1.46–1.59 ms | 8.24–9.37 ms | 2,211,840 B |

首次缓存帧在已初始化的视口中测量。程序启动、地图解析及显示器呈现延迟不在该计时内。核显、真实大图和大量动态模型的效果未验证，未估算最低整机显存。[逐轮数据和合成测试程序](../../build_qa/bspguy-static-view/)

## 2026-11-30 · 普通透视窗口连续转头

不透明墙面的世界网格、UV 网格在 OpenGL 着色器中按原有线宽和远距离隐去规则绘制，选面标记和透明物体继续使用软件合成。显卡按编辑器图像的行序绘制，颜色和深度读取到最终缓冲区，省去两次整图翻转复制。

**实测**　在 Windows 原生后端用 MSVC Release 版打开合成房间。四视图中的透视窗口为 819 × 358。点选一个面、缩放二维窗口后，向透视窗口发送 28 次右键拖动。每种设置测四轮，新旧版本交替运行。表中为四轮各自的中位数范围和 P95 范围，单位是毫秒，计时从鼠标事件到本轮窗口绘制完成。

| 普通透视窗口 | 旧版中位数 | 新版中位数 | 旧版 P95 | 新版 P95 |
| --- | ---: | ---: | ---: | ---: |
| 关闭两种网格 | 2.64–2.89 | 2.51–2.68 | 3.34–3.70 | 2.96–3.68 |
| 同时打开世界和 UV 网格 | 12.35–12.92 | 4.29–4.52 | 13.59–13.99 | 4.90–5.43 |

每轮均生成 28 张新图。开双网格时，旧版全部走软件路径，新版全部走显卡路径。4 项原生显卡测试和 10 项离屏编辑回归通过，覆盖两种网格单开、同开和关闭、两个镜头朝向、深度遮挡、模型选取和右键导航。[合成地图](../../tests/fixtures/room/room.map) · [逐轮结果与测试日志](../../build_qa/perspective-grid-turn/)

**未验证**　用户实际地图上的卡顿、显示器呈现延迟和 J.A.C.K. 同机对照。

## 2026-11-30 · 透视窗口与 F5 共用显卡加速

退役 Xash3D 配置、BSP 查找和外部启动分支。扩展菜单中的「3D 显卡加速」默认开启，桌面 OpenGL 3.3 在编辑器进程内绘制不透明固体。相机投影、裁剪、纹理坐标和预览光照来自原有编辑场景，显卡与软件绘制通过颜色和深度缓冲合成。选中的面继续使用原有标记和遮罩绘制，点实体仍有逐像素选取缓冲。线框、动态天空和编辑网格使用原有绘制方式，初始化或绘制失败时同帧切回软件。

**实测**　在 RTX 5070 上只读打开 `1930te.rmf`，普通 F5 两轮平均约 63 FPS，节能约 24 FPS。817 × 353 透视窗口的连续右键转动中位耗时由约 12 ms 降至约 6 ms。测量条件、慢帧、缺失文件及未验证范围见[实测记录](../qa/native-walk-preview.md)。

## 2026-11-30 · 全分辨率三维视图

逐行限制三角形实际需要检查的横向范围，边缘保留浮点误差余量，并在范围内执行原有的覆盖与深度测试。大三角形最多分四段在不同 CPU 核心绘制，下一三角形等待本次写入完成，保留透明混合与深度顺序。颜色和选取缓冲各自使用实际行跨度。投影在近、远裁剪平面以内的固体面会直接绘制。此实现沿用编辑器的软件渲染器。

**实测**　在 Ryzen 5 5600X 上读入原始 `1930te.rmf` 和随图资源。出生点附近，900 × 600 分辨率、带阴影纹理、四个固定朝向。新旧渲染函数在同一进程中交替绘制，每组预热两次后各测 17 帧。关闭纹理过滤时单帧中位耗时从 51.3、89.1、227.7、35.9 毫秒降到 26.5、56.4、84.2、15.7 毫秒。开启过滤时从 148.5、235.7、368.6、130.7 毫秒降到 87.5、150.9、167.5、60.8 毫秒。八组颜色图和逐像素点实体选取缓冲一致。该测试测量渲染耗时，未测显示器呈现帧率，也未定位先前截图中的断纹。[原始数据](../../build_qa/1930te-fullres-3d/spans.csv)

Windows 原生四视图以 817 × 353 透视窗口复测。二维缩放后立即连续右键转动 28 次，将二维细节补画延后到镜头停下，转动期间只重画透视窗口。从输入到本轮绘制结束的中位耗时为 11.7 毫秒，第 95 百分位为 26.1 毫秒。相关回归通过 65 项，另有 3 个外部编译用例跳过。[窗口实测](../../build_qa/1930te-fullres-3d/windows-final.json) · [回归记录](../../build_qa/1930te-fullres-3d/regression-final.log)

## 2026-11-30 · 纹理撤销与重做

旧版在只有未应用的纹理预览时按 Ctrl+Z，纹理和偏移都停留在修改后的值。已经应用的面可以在草稿中撤销，但面板丢失了选面，显示成绘制用的纹理。现在面板输入框、视图和撤销命令共用同一顺序，优先撤销待应用的预览；修改预览后会清除旧的预览重做记录。草稿撤销或重做后，仅在原固体的各面几何和顺序仍匹配时恢复选面。

**实测**　合成地图检查了纹理名、偏移、草稿字节以及三维图像在预览和应用前后的一致性。在本机导入 `1930te.rmf` 的独立草稿中，将一个面的 `hl2_364` 改为 `black` 并改变偏移，验证了两种状态的撤销、重做以及选面保留。此次首次引用另一份 WAD，撤销贴图后又撤销一次，草稿全部字节恢复到起始状态。测试未保存原图。[界面回归日志](../../build_qa/texture-undo-qa/final.log) · [实图记录](../../build_qa/texture-undo-qa/1930te.log)

## 2026-11-30 · 大地图四视图交互

二维导航按共享中心实际变化的坐标轴刷新相关投影。模型的静止姿态及真实顶点边界按实例复用，小模型线框按视窗、比例、颜色和设备像素比缓存，重载模型或切换投影会清理相应缓存。二维导航期间复用线框、简化三个像素以内的未选固体并避让重叠名称，停止 150 毫秒后补画。三维后台动画在二维连续导航期间让出绘制时间。三维编辑视图的完整帧超过 25 毫秒时，移动镜头期间以最高 480 × 360 绘制，停止后恢复用户设置的分辨率与抗锯齿。贴图工具只为涉及表面预览或面标记的固体保留视野外绘制。

**实测**　在本机用 Release 版读取原始 `1930te.rmf`，保留二维模型、实体名及纹理，四视图打开面工具。测试程序每次投递一次鼠标输入并等到 Qt 处理本轮绘制，平移、滚轮缩放、右键转动各 28 次。离屏对照的中位耗时分别从 461.7、451.9、107.5 毫秒降至 20.7、31.9、17.6 毫秒。另在 Windows 原生窗口复测新版，三项中位耗时为 23.2、35.4、16.2 毫秒，第 95 百分位为 24.9、38.4、17.8 毫秒。[基线](../../build_qa/1930te-edit-mx2yf24m/before.json) · [离屏复测](../../build_qa/1930te-edit-mx2yf24m/final-offscreen.json) · [原生窗口复测](../../build_qa/1930te-edit-mx2yf24m/final-windows.json)

这些读数覆盖编辑器输入处理和绘制。显示器实际呈现帧率、其他地图和机器上的耗时未验证。测试前后原始 RMF 的 SHA-256 相同。

## 2026-11-29 · 应用主题与编译日志

- 在「工具 → 配置 GAMS… → 常规 → 外观」提供跟随系统、浅色和深色。点「应用」或「确定」时将主题写入当前用户的 `appearance/theme`，启动时读取。
- 三处日志使用 Qt 的应用配色显示纯文本。Windows Vista 控件样式会覆盖深色调色板，深色时改用 Qt Fusion 样式，切回浅色时恢复默认样式。[Qt 6.8.1 样式实现](https://github.com/qt/qtbase/blob/v6.8.1/src/plugins/styles/modernwindows/qwindowsvistastyle.cpp#L4418-L4427)
- 实测 Windows 10 原生主题切换、三处日志的前景和背景、取消修改及重新创建主窗口时读取设置。启动检查、六项离屏设置与编译桌面测试、核心与模拟编译流程测试均通过。完整离屏桌面回归通过 334 项、跳过 4 项，模型预览、裁切菜单及表面面板的 3 项失败在旧版也可复现。
- Windows 10 实机补测。GAMS 设为「跟随系统」并保持同一进程和日志页，在 Windows 个性化设置里从深色切到浅色，再切回深色。GAMS 的标题栏、菜单、编译日志页和消息窗口均随两次切换变色。日志页显示空白时的提示文字，测试期间未运行编译。Windows 配色已恢复到原先的深色。Windows 11 的显示效果未验证。

## 2026-11-28 · F5 起跳速度与跳跃距离

原有水平速度读数下方增加两项。物理模拟接受地面起跳时记录水平速度，读数取整。空中每步按起跳点到角色当前位置的 XY 直线距离更新，首次落地时锁定到接触点，显示一位小数。空中按跳跃键和自然下落都不会开始新记录。重新进入 F5 后清空上次成绩。

**实测**　12 项合成回归和桌面启动检查通过。直线助跑用例的起跳速度为 250 u/s，到首次落地的水平距离为 181.25 u，同一物理步结束时角色已移动 182.5 u。另已验证原地跳、空中变向、落地后继续行走和重进预览。未做性能估算或真实地图测试。[测试日志](../../build_qa/editor/walk-jump-readout.log)

## 2026-11-28 · F5 行走预览速度显示

行走视图左上角在坐标下方显示当前水平速度。每次处理完移动后，用碰撞处理后的 X、Y 速度计算读数，四舍五入到整数，单位为地图单位/秒（u/s）。进入预览时从 0 开始，退出后隐藏。

**实测**　10 项合成回归和桌面启动检查通过。合成房间中最大速度设为 240，直行和斜行均显示 240，慢走显示 120，蹲走显示 80，停止和原地起跳显示 0。已验证退出后隐藏、再次进入归零。未做性能估算或真实地图测试。[测试日志](../../build_qa/editor/walk-speed-readout.log)

## 2026-11-28 · F5 蹲伏

按住可配置的蹲伏键（默认 Ctrl）缩小身体并降低视点。沿用站姿 40 单位高、眼高 36 的预览尺寸，蹲姿为 24 单位高、眼高 20，两种姿势都宽 24 单位。地面转换保持脚底位置，空中转换保持身体中心。松键后每个移动步检查站姿的空间。墙面、坡面、触发区和平移或旋转门均使用当前姿势。旧配置已占用 Ctrl 时优先用 C 蹲伏，若 C 也已占用则取一个空闲键。

**实测**　57 项合成回归通过。角色以蹲姿穿过净高 26 单位的通道，在通道内松键后保持低视点，离开后自动站起。测试覆盖空中收腿、从高处触发区下方经过、按键重绑和旧绑定迁移。发布目录的 MSVC Release 程序通过启动检查。未对比 CS 实机手感，未做性能估算。[测试日志](../../build_qa/editor/crouch-tests.log)

## 2026-11-28 · F5 空中加速

桌面行走预览现在保留水平速度。地面移动沿用所选最大速度和半速慢走。空中沿输入方向增加速度，仅对该方向的分量使用 30 地图单位/秒的上限。F5 以固定 10 毫秒步长处理移动。设置页提供 10AA、100AA 两档，旧配置默认使用 10AA。

**实测**　53 项合成回归和桌面启动检查通过。以 250 向前助跑，起跳时输入纯侧移，第一个移动步的侧向速度在 10AA 下为 25，在 100AA 下为 30。两档均保留向前的惯性。测试也覆盖空中反向、落地、设置保存与取消。固定步长暴露了横向滑门的三角函数舍入误差，修正后紧贴门板也能正常开门。真实 CS 客户端的手感未对比，未做性能估算。[测试日志](../../build_qa/editor/air-acceleration-tests.log)

## 2026-11-28 · F5 行走预览的最大速度

「F2 → 3D视图 → F5 行走预览」新增最大速度选项。六档从 210 至 260 地图单位/秒，间隔 10。首次使用、旧配置缺少该项或配置值无效时采用 250。普通移动按所选速度计算，慢走沿用半速。斜向移动先归一化，速度与直行相同。

**实测**　MSVC 2022 Release 构建和桌面启动检查通过。52 项合成回归通过，覆盖六档速度各模拟一秒的水平距离、慢走半速、设置保存与取消、旧配置、坡道和门的碰撞。未验证真实游戏手感，未做性能估算。[测试日志](../../build_qa/editor/walk-speed-tests.log)

## 2026-11-28 · F5 行走预览的鼠标转向与改键

F5 默认捕获鼠标，移动鼠标即可转头。行走方向跟随视线，按住 Shift 可将水平速度从每秒 180 个地图单位降到 90。F2 的「3D视图」页可调整前后左右、跳跃、慢走和使用七个动作，也可恢复默认按键或切回按住右键转向。按键冲突会在写入设置前提示。预览退出或失焦时释放光标并清空移动输入。

**实测**　MSVC 2022 Release 构建和桌面启动检查通过。Qt 离屏测试在合成房间内通过设置窗口将前进改为方向键，核对重复键、保存、取消、旧键失效、无按键转头以及 Esc 释放光标。合成轨迹验证慢走时水平距离减半，竖直位移保持一致。[行走回归日志](../../build_qa/editor/walk-controls-tests.log)

**未验证**　真实地图与 CS 客户端的移动手感。这里沿用编辑器的跳跃和碰撞模型。未做性能估算。

## 2026-11-27 · 视图角标、边手柄与多固体裁切

对照 15:50 的 J.A.C.K. 录像，在固定和独立视图的左上角接入七种已有视图模式。顶点工具支持顶点与边中点、手柄多选和网格框选。二维切线可调整任一端点，透视预览使用相机近、远裁剪。裁切与顶点拖动沿用凸固体重建；多块结果在同一草稿版本上预览并提交一次，按原顺序重排固体编号，保留所属实体。[操作说明](../editor-workspace.md#顶点边和多固体裁切)


实测在 Windows 的 MSVC Release 构建完成。82 项编辑器回归通过。原生 Qt 窗口用鼠标在角标选单切换七种视图，拖边、调整切线起点、把两块墙切成三块并一步撤销。合成 MAP 覆盖经典与 Valve 220、跨实体编号、舍弃侧空实体、共享边及整次回滚。默认启动程序冒烟检查通过。真实地图、游戏内效果与大型地图性能未验证。[原生截图](../../build_qa/editor/mesh-clip-native.png) · [回归结果](../../build_qa/editor/mesh-regression.xml)

## 2026-11-27 · 表面特性与多面贴图

四视图的面工具支持 Ctrl+单击加选、Shift+单击打开表面特性。新增可单独隐藏的红色选面遮罩、旋转、重置、固体和面投影、边缘对齐、居中以及用 WAD 原始尺寸铺满。同向面勾选「视为一体」时先统一投影，再计算公共范围，原先偏移或比例不同的相邻墙也可接成一张图。草稿按版本一次提交多个面的坐标，按名称替换可跨越 worldspawn 与固体实体。[操作说明](../editor-workspace.md#表面特性)

实测使用 MSVC 2022 Release、Windows Qt 窗口及合成 MAP/WAD。测试从视口选择两面，验证隐藏遮罩、应用后取消、整图替换和两次独立撤销；坐标测试比较经典与 Valve 220 的边界、接缝和旋转结果，并检查过期版本和无效参数都会取消整次修改。[桌面回归](../../build_qa/editor/surface-regression.xml) · [核心回归](../../build_qa/editor/surface-core.xml) · [原生窗口](../../build_qa/editor/surface-properties.png)

经典 MAP 的单一旋转角不能精确记录部分斜面的两条投影轴，窗口会说明该限制。未验证真实地图、游戏内显示及大图性能。

## 2026-11-27 · 按住 W 顶着双向旋转门通行

复现时，第 3 秒两路输入已经接通，门进入开启状态，但初始旋转方向指向玩家，碰撞检查连续拒绝门板移动。第 4 秒的门角度仍为 0°。修复后，竖直轴双向门在关闭位置起转时检查玩家是否紧贴门板，按最近接触点的运动方向决定往哪边开。开门和回转沿用同一个方向做扫掠碰撞。单向标志取值 16。[Half-Life SDK 门标志](https://github.com/ValveSoftware/halflife/blob/master/dlls/doors.h)

Windows 原生 F5 窗口连续两次通过。进图后只按住 W，第 2 秒一路接通时玩家停在门前，第 3 秒两路接通后开门并穿过。合成房间的逐步测试覆盖从门两侧接近、反向设置、单向限制，以及通行途中玩家与门板的碰撞。实测范围为编辑器预览，真实游戏内行为未验证。[回归用例](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · 两个管理器接入同一个 multisource

Ctrl+K 可把 `multisource` 设为管理器的定时输出目标。F5 在信号到期时按发出这条输出的管理器 ID 切换输入。即使 A 启动了 B，B 的输出也属于 B 自己。按钮、触发区和管理器共用同一套输入判断，只有全部接通才触发门。

合成地图用进图延迟 2 秒启动 A，A 随即接通第一路并启动 B，B 等待 1 秒后接通第二路。测试核对门板在第 3 秒前的位置和碰撞、同一管理器的重复输出、重新进入 F5 后的输入状态，以及 Ctrl+K 连接与撤销。[操作说明](../editor-workspace.md) · [连接测试](../../tests/integration/entity_link.cpp) · [行走测试](../../tests/integration/walk_entities.cpp)

Windows 原生窗口实测：从出生点等门转开后，用行走键穿过门洞成功。另一次从进图起持续顶着门板前进的原生窗口测试超时。独立 Release 构建的 4 个回归测试组全部通过。真实游戏内行为未验证。

## 2026-11-27 · 两个 multi_manager 直接连接

Ctrl+K 可将另一个管理器设为定时输出目标。延迟写在来源管理器上，目标管理器保留已有输出。F5 按输出到期的时刻启动目标管理器，零延迟直连也经过预览事件队列。已有的逐分支回路检查同样适用于直连。

Windows 合成地图实测中，进图触发器在第 2 秒启动 A 并打开滑动门，A 在第 3 秒启动 B，B 的两扇旋转门在第 3、4 秒开始转动。F5 窗口里只用行走键就能穿过三个门洞。测试还覆盖 Ctrl+K 取消与撤销、读取保存后的 MAP、退出后重新计时和两个管理器零延迟互连。真实游戏内效果未验证。[操作说明](../editor-workspace.md) · [连接测试](../../tests/integration/entity_link.cpp) · [计时与通行测试](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · 中继启动第二个管理器

Ctrl+K 可以从点实体 `trigger_relay` 连到点实体 `multi_manager`。F5 在中继延迟到期时启动目标管理器，其各条输出从此刻分别计时。中继以零延迟启动管理器时也由预览队列在当前时刻派送。若某一分支绕回已触发过的管理器，F5 在该处停止这一分支；其他输出和新的独立触发仍可执行。

Windows 合成地图测试核对了第 2、3、4 秒的三扇门板位置及碰撞，实际 F5 窗口全程只用行走键穿过三个门洞。测试还覆盖重新读取 MAP、提前退出后重新计时、Ctrl+K 连接与撤销、回接同一管理器。真实游戏内行为未验证。[操作说明](../editor-workspace.md) · [连接测试](../../tests/integration/entity_link.cpp) · [行走测试](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · 管理器触发中继

Ctrl+K 支持从 `multi_manager` 向 `trigger_relay` 添加定时输出。对话框填写管理器启动到触发中继的间隔。中继自身的 `target` 和 `delay` 保留在中继上。F5 在管理器输出到期时激活中继，从这一刻开始计算中继延迟，沿用按钮触发中继时的单次触发标志和门板碰撞逻辑。

Windows 合成地图实测通过。进图延迟 2 秒时，管理器立即触发滑动门和中继，中继再等 1 秒启动旋转门。另测管理器等 0.25 秒再触发中继、中继等 0.75 秒，两次均在第 3 秒开始旋转。测试核对了 Ctrl+K 命名、取消和撤销，重新读取 MAP 后的时序，以及等待中退出重进。F5 窗口测试全程只用行走键穿过两道门。真实游戏内效果未验证。[操作说明](../editor-workspace.md) · [连接测试](../../tests/integration/entity_link.cpp) · [计时与行走测试](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · 进图延迟启动 multi_manager

Ctrl+K 支持将 `trigger_auto` 连接到 `multi_manager`。F5 在进图延迟到期时启动管理器，沿用按钮触发管理器的处理逻辑。各门的延迟以管理器收到信号的预览时刻为起点。到期事件在分派前出队，因此管理器在同一帧内新安排的开门动作也能按时执行。退出预览会清除本轮剩余事件。[操作说明](../editor-workspace.md) · [连接测试](../../tests/integration/entity_link.cpp) · [计时与行走测试](../../tests/integration/walk_entities.cpp)

Windows 原生窗口首次试走时，渲染较慢的一帧只推进了最多 50 毫秒，导致开门等待变长。现在会把经过的时间拆成最长 50 毫秒的物理步，一次最多追赶 1 秒。合成房间连续两次通过 F5 自动试走，逐帧验证了第 2 秒与第 3 秒的门板位置、通行碰撞、两级延迟在同一帧内到期及重进预览后清空旧事件。真实游戏内行为未验证。

## 2026-11-27 · 载入布局后的 F11 和新建窗口后的 Shift+Z

在全屏时保存布局，退出全屏再载入，程序会回到全屏，但第一次按 F11 无法退出。另一条复现路径是关闭全部独立窗口，打开「窗口」菜单，再新建一个视图。Shift+Z 此时仍然禁用。现在全屏菜单项跟随主窗口的实际状态，视图操作也在活动窗口或布局切换时更新。[修复前的测试记录](../../build_qa/editor/window-state-repro.xml)

另外检查了四视图与独立窗口之间切换、在新主窗口中恢复保存的布局，以及关闭一个窗口后用 Ctrl+F6 逐个切换剩余视图。测试核对了焦点、窗口位置和活动视图的投影类型。

**实测**　Windows 的 MSVC 2022 Release 构建中，112 项桌面测试、74 项核心与编译测试完成最终回归，全部通过，应用启动检查通过。4 项新增窗口用例另连续运行 5 轮，全部通过。[桌面测试](../../build_qa/editor/window-state-ui.xml) · [核心与编译测试](../../build_qa/editor/window-state-core-final.xml) · [窗口重复测试](../../build_qa/editor/window-state-repeat.log)

**待定位**　首轮核心回归中，快照测试有一次未观察到 CSG 阶段开始的日志。现已调整断言顺序，构建失败时会先输出诊断报告和构建日志。该用例单独连跑 20 次均通过，首轮失败的原因尚未确定。[首轮记录](../../build_qa/editor/window-state-core.xml) · [快照重复测试](../../build_qa/editor/window-snapshot-check.log)

**未验证**　界面测试使用合成地图和 Qt 离屏窗口。尚未在多显示器、混合 DPI 的真实桌面上复核窗口操作。

## 2026-11-27 · 切换地图、投影和试走时的鼠标操作

合成房间复现了三组问题。放置实体时按住左键再按 Ctrl+N，松手会把实体放到新图；同一草稿中先撤销再松手，还会丢掉刚恢复的重做机会。另两组用例复现了切换投影或退出 F5 后的一次意外放置，以及在 F5 中按 Delete、撤销或重做直接修改草稿。修复前的测试保存了草稿版本、内容差异和各命令的失败记录。[复现记录](../../build_qa/editor/transition-repro.xml)

地图或草稿版本发生变化时，工作区取消还在进行的鼠标操作。改变视图类型和进出 F5 同样会结束旧操作。行走期间，菜单、工具栏和对象面板会暂停对应的编辑命令；退出后原选区仍可使用。测试也检查了正常放置、撤销、重做和删除在返回编辑后仍然生效。

**实测**　Windows、MSVC 2022 Release。108 项桌面测试、74 项核心与编译流程测试和应用启动检查通过。三项新增用例另外连续运行五轮，全部通过。[桌面结果](../../build_qa/editor/transition-ui.xml) · [核心与编译结果](../../build_qa/editor/transition-core.xml) · [重复运行记录](../../build_qa/editor/transition-repeat.log)

**未验证**　此次使用合成地图和 Qt 离屏窗口。真实地图和多显示器上的原生鼠标操作尚未实测。

## 2026-11-27 · J.A.C.K. 操作回归

在合成房间按住左键，从方块切到实体工具后松手，草稿意外多了一个实体。实体工具按下时将焦点移到输入框，也能复现。现在切换工具、移出焦点或按 Esc 会结束未完成的放置，下一次正常点击仍然有效。F5 行走期间暂停制图工具快捷键，Shift+S 可以后退，退出时保留原工具。放大镜只在二维视图接管右键缩小，三维窗口仍可右键拖动转向。[输入复现记录](../../build_qa/editor/jack-qa-repro.xml) · [三维转向复现记录](../../build_qa/editor/jack-qa-camera-repro.xml)

另外修正了实体属性双击用例。切换页面后先处理布局事件，再双击实体行的可见部分，校验弹出的属性窗口、字段修改和源文件哈希。

**实测**　Windows、MSVC 2022 Release 构建。105 项桌面测试、74 项核心与编译流程测试以及应用启动检查通过。三项新增用例另连续运行五轮，全部通过。[桌面测试](../../build_qa/editor/jack-qa-final.xml) · [核心与编译测试](../../build_qa/editor/jack-qa-core.xml) · [重复运行记录](../../build_qa/editor/jack-qa-repeat.log)

**未验证**　此次界面测试使用 Qt 离屏窗口和合成数据。真实地图、多显示器及混合 DPI 环境下的原生鼠标操作尚未实测。

## 2026-11-27 · 按 J.A.C.K. 习惯操作地图视图

二维视图支持空格加左键平移、放大镜左右键缩放，以及加减键缩放。鼠标指向的地图位置在缩放前后保持一致。Tab 和 Shift+Tab 循环切换当前窗口的投影或透视绘制方式。工具快捷键绑定到地图视图，属性输入框仍可输入大写字母和方括号。方括号改为调整网格，原先的旋转操作改用 Ctrl+R 和 Ctrl+Shift+R。编辑菜单增加清除选择和按源 MAP 编号定位固体，用于查找编译日志指出的位置。[操作说明](../editor-workspace.md) · [J.A.C.K. 官方手册](https://jack.hlfx.ru/pub/VDKManual.pdf)

**实测**　Windows、MSVC 2022 Release、Qt 离屏窗口，69 项相关测试和应用启动检查通过。使用合成房间核对了鼠标定点缩放、绘制工具下空格平移、输入框保留键入字符、独立视图的标题跟随 Tab 切换，以及输入错误编号后重新定位。看图和定位前后草稿版本一致。[测试记录](../../build_qa/editor/operations-ui.xml)

**未验证**　真实项目编译日志与对应 MAP 快照的人工核对，以及在原版 J.A.C.K. 中逐项对照操作手感。

## 2026-11-27 · J.A.C.K. 工作区排版

以 Qt 分隔器实现联动四视图，以 QMdiArea 实现应用内独立视图。窗口可以更换投影、最大化、平铺和层叠，同一草稿可打开多个同方向的视图。对象、纹理、辅助固体筛选和编译消息使用停靠面板。窗口菜单和视图工具栏可以保存、载入本机默认布局。F5 临时使用透视视图，退出时恢复原窗口组合。[布局操作](../editor-workspace.md) · [J.A.C.K. 官方手册](https://jack.hlfx.ru/pub/VDKManual.pdf)

**实测**　在 Windows 上完成 MSVC 2022 Release 构建。Qt 离屏测试使用合成房间，覆盖分隔线拖动、四格均分、最大化与还原、七种视图、独立窗口排列和 F5 返回原缩放。关闭并重新创建主窗口后，已保存的排布恢复。切换布局前后，草稿版本和 MAP 内容一致。3 项布局测试、88 项桌面回归、23 项核心与编译回归及应用启动检查通过。[四视图截图](../../build_qa/editor/layout-temp/four-views.png) · [独立窗口截图](../../build_qa/editor/layout-temp/independent-views.png)

**未验证**　多显示器及混合 DPI 环境中的原生窗口拖放。

## 2026-11-27 · 从构建历史恢复 F9 设置

在 Build History 单选记录可以打开编译选项对话框，载入当次可见性和光照设置，包括跳过的阶段。优先读取记录的阶段计划；早期清单通过已完成的四个阶段和质量参数还原。当本机同名方案已变更时，保留历史数值，并用「自定义」显示。保存沿用 Shift+F9 的设置流程。[使用说明](../../services/compiler/README.md)

**实测**　MSVC 2022 Release 构建成功，33 项核心和 6 项桌面回归通过。本机 VHLT、SDHLT 对合成房间完成三次 F9。先建立「只看结构」记录，再打开工程，用快速 VIS 和额外光照编译。选回第一条记录后，取消保留原设置，保存后再次按 F9 只执行 CSG、BSP。第三次构建使用第二次的草稿快照，生成可读取的 2,384 字节 BSP，源 MAP 哈希一致。[四阶段构建](../../build_qa/editor/reuse-quality-temp/compile-options-QjaPcL/build_qa/5b9e3ef0-bbf5-44e7-94d5-b52c7a3a0a85/manifest.json) · [复用设置后的构建](../../build_qa/editor/reuse-quality-temp/compile-options-QjaPcL/build_qa/9eb29275-c3ad-4aeb-a23b-f8211677637e/manifest.json)

**未验证**　真实地图上的游戏内可见性与光照效果。

## 2026-11-27 · 比较 F9 方案和阶段耗时

F9 在提交后台任务时核对当前 VIS、RAD 与所选方案，并把当时的名称写进该次清单。构建服务以单调时钟记录总用时和每个阶段的执行用时。历史页从清单读取名称和时间，因此以后改动本机方案也能回查原记录。选择两条历史可并排查看差异。[操作说明](../../services/compiler/README.md)

**实测**　MSVC 2022 Release 构建成功。33 项核心回归、5 项桌面回归通过，覆盖成功、失败、取消、超时、旧清单显示和两次 F9 并排比较。另用本机 VHLT 和 SDHLT 重跑同一合成房间，「只看结构」总用时 360 ms，自命名的快速 VIS 加额外光照方案总用时 791 ms，其中 VIS 为 26 ms，RAD 为 74 ms。两次均生成 BSP，源 MAP 哈希一致。[几何构建清单](../../build_qa/editor/compile-history-temp/compile-options-clZwcM/build_qa/4e6b257a-d3cd-44dc-a3c1-a5740d35fd9c/manifest.json) · [四阶段清单](../../build_qa/editor/compile-history-temp/compile-options-clZwcM/build_qa/015d15a1-6753-43f3-aedc-beb728f44028/manifest.json)

**未验证**　真实地图的编译时间及不同机器间的性能差异。

## 2026-11-27 · F9 编译方案

参考 J.A.C.K. 的 Run Map 工作流，在 Shift+F9 加入三种内置方案，以及用户自命名的 VIS、RAD 组合。方案随当前用户保存，手动调整后可以另存。点「取消」会丢弃本次新增、移除和切换。旧设置按已有 VIS、RAD 选项打开。[编译方案说明](../../services/compiler/README.md) · [J.A.C.K. 手册](https://jack.hlfx.ru/pub/VDKManual.pdf)

**实测**　MSVC 2022 Release 构建成功，33 项核心与编译流程测试、4 项桌面回归通过。另用本机 VHLT、SDHLT 重跑 F9 测试。「只看结构」在合成房间生成 2,384 字节 BSP。重开窗口后选回自命名方案，VIS 收到 `-fast`，RAD 收到 `-extra`，生成 6,740 字节 BSP。两次编译后均核对了源 MAP 哈希。[几何构建清单](../../build_qa/editor/compile-options-TTluuy/build_qa/44e1f3d5-2645-45cf-abbb-49c7d3b056f0/manifest.json) · [自命名方案构建清单](../../build_qa/editor/compile-options-TTluuy/build_qa/f2736fd8-7f30-4d2e-80b4-4f2c73c6d614/manifest.json)

**验证范围**　本次使用合成房间，真实地图的编译耗时、游戏内光照和可见性效果未验证。

## 2026-11-27 · trigger_auto 进图自动开门

四视图沿用点实体到门的 Ctrl+K 连接，新增「设置进图延迟」并保存到 `delay`。创建 F5 行走会话时，每个已指定目标且未设全局条件的 `trigger_auto` 都把一次开门信号加入该会话的计时队列。到期时按目标名找到门，使用与按钮开门相同的绘制和碰撞逻辑。提前退出会释放队列。[操作说明](../editor-workspace.md) · [Valve SDK 自动触发器](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp)

**实测**　在 Windows 编辑器的合成房间中，右键设置进图延迟并用 Ctrl+K 连接到门，分别撤销后恢复原草稿。按 F5 后没有使用按钮或触发区，玩家能依次在两种测试房间中穿过滑动门和旋转门。逐帧检查覆盖 2 秒到期前后的几何和碰撞、零延迟、小数延迟、关门后不重复触发及新会话重新计时。真实游戏内行为未验证。[连接测试](../../tests/integration/entity_link.cpp) · [F5 行走测试](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · trigger_counter 按次数开门

Ctrl+K 支持从按钮或触发区连接到计数器，再连接到门。「设置触发次数」将正整数写入 MAP 的 `count` 字段，已有字段复用原 ID，修改前核对文档与版本。F5 为每个计数器保存本轮触发次数，达到设定值时发出一次开门信号。门的运动、碰撞与已设置的输出延迟复用现有逻辑。退出预览会清除计数。[操作说明](../editor-workspace.md) · [Valve SDK 计数器](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp)

**实测**　Windows 编辑器里分别用滑动门和旋转门验证前两次按 E 后仍挡路，第三次后可以穿过。键盘自动重复事件不会追加计数。合成 MAP 重新载入后的测试覆盖 1、2、3、5 次门槛、关门后不再触发、重新进入预览后重置，以及重复触发区按进入次数计数。右键修改次数可独立撤销。真实游戏内行为未验证。[连接和属性测试](../../tests/integration/entity_link.cpp) · [F5 行走测试](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · multisource 双按钮开门

点实体工具和 Ctrl+K 支持 `multisource`。每次进入 F5 都从草稿收集控制器及其输入，按来源实体 ID 记录接通状态。一次 E 切换一路输入，最后一路接通时才激活门，碰撞沿用门板的当前姿态。状态栏显示已接通数和总数，离开预览即释放这轮状态。[操作说明](../editor-workspace.md) · [Valve SDK 输入登记与判定](https://github.com/ValveSoftware/halflife/blob/master/dlls/buttons.cpp)

**实测**　Windows 原生窗口中用右键和 Ctrl+K 连好两只按钮和一扇门，逐段撤销后恢复原始 MAP。F5 行走测试在第一只按钮接通后被门挡住，第二只按钮接通后分别穿过滑动门和旋转门。重新解析合成 MAP 的测试覆盖倒序按键、重复按键、由多块固体组成的按钮和预览重置。真实游戏内行为未验证。[连接测试](../../tests/integration/entity_link.cpp) · [行走测试](../../tests/integration/walk_entities.cpp)

## 2026-11-27 · 一次触发多扇门

连接工具支持把按钮或触发区连到 `multi_manager`。从管理器点选门时弹出该门的延迟，确认后回到管理器以便继续加门。草稿按 GoldSrc 的目标名称键保存各条输出。F5 在一次激活时把各门的到期时刻加入已有的预览计时队列，滑动门和旋转门使用原有运动和碰撞。按 Esc 结束本轮计时。[操作说明](../editor-workspace.md) · [连接测试](../../tests/integration/entity_link.cpp) · [预览测试](../../tests/integration/walk_entities.cpp) · [Valve SDK 多目标定时](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp)

**实测**　Windows 编辑器的合成房间中，按钮和触发区均能让滑动门先打开、旋转门后打开，玩家可以依次穿过两道门。连接测试覆盖重新设置单门延迟、取消输入、独立撤销和输出数量上限。使用保存格式的 MAP 字节重新载入后，逐帧检查两扇门的启动时间及碰撞。真实游戏内行为未验证。

## 2026-11-27 · 中继延迟开门

Ctrl+K 支持以点实体 `trigger_relay` 接收固体按钮或触发区的信号，第一段提交后继续选中中继，可直接点门连接第二段。每段各用一次草稿历史记录。F5 按当前草稿的名字匹配这两段连接，按预览时间记录每次信号的到期时刻。到期后沿用滑动门和旋转门的运动及碰撞。退出行走预览会同时丢弃待处理信号和单次触发标记。[连接测试](../../tests/integration/entity_link.cpp) · [行走测试](../../tests/integration/walk_entities.cpp) · [Valve SDK 延迟触发](https://github.com/ValveSoftware/halflife/blob/master/dlls/subs.cpp)

**实测**　Windows 编辑器在合成房间中通过右键和 Ctrl+K 建立两段连接，逐段撤销后恢复原草稿。F5 中以按钮和触发区分别经中继打开两类门并穿过门洞。逐帧测试覆盖 0 秒、小数秒、同一中继连续两次触发、只触发一次和重进预览清除计时。真实游戏内行为未验证。

## 2026-11-27 · F5 旋转门

固体绑定菜单和 Ctrl+K 支持 `func_door_rotating`。F5 用同一门实体的 ORIGIN 固体中心或 `origin` 坐标作为铰链，按设定角度同步旋转所有门板。每帧从关门姿态重算顶点、碰撞面、包围盒和纹理坐标轴。移动前检查玩家与整段旋转弧的碰撞，多块门板同时更新。门的属性及编辑历史只在草稿编辑时改动。[Valve SDK 旋转门](https://github.com/ValveSoftware/halflife/blob/master/dlls/doors.cpp)

**实测**　Windows 窗口中分别用 E 和触发区打开双块旋转门并穿过门洞。合成几何测试覆盖偏心门轴、X/Y/Z 轴、反转、半开时的碰撞、快速开关门时的玩家阻挡及纹理定位。真实游戏中的行为未验证。[预览测试](../../tests/integration/walk_entities.cpp) · [操作说明](../editor-workspace.md)

## 2026-11-27 · F5 试开滑动门

每次进入行走预览时，编辑器从当前草稿读取按钮和触发区的 `target`，按 `targetname` 找到对应的 `func_door`。渲染和行走碰撞使用同一份临时几何。门板按实体整体移动，纹理随门板移动。触发区通过玩家与凸固体的重叠检测激活。退出预览会释放临时状态，保留草稿和撤销历史。

合成房间测试在 Windows 编辑器窗口中分别按 E 和走进触发区，从出生点穿过原本封住通道的双块门。几何测试另覆盖遮挡、未连接的按钮、触发器重复进入和门的移动距离，以及升降门关门时遇到玩家会重新打开。新增 5 项测试通过，完整回归共 305 项 GoogleTest 通过，1 项旧 Godot 窗口测试跳过。真实游戏内行为未验证。[操作说明](../editor-workspace.md) · [预览回归测试](../../tests/integration/walk_entities.cpp) · [Valve SDK 滑动门](https://github.com/ValveSoftware/halflife/blob/master/dlls/doors.cpp)

## 2026-11-27 · 连接实体

四视图右键「连接实体」与 Ctrl+K 共用点选顺序，支持固体按钮、固体触发器和点触发器。新增实体类别可从固体绑定菜单或点实体工具创建。连接写入当前草稿版本，检测重名和重复字段，复用门已有的名字和字段 ID，整次操作只提交一次历史。[操作说明](../editor-workspace.md) · [界面与草稿测试](../../tests/integration/entity_link.cpp) · [Valve SDK 按钮](https://github.com/ValveSoftware/halflife/blob/master/dlls/buttons.cpp) · [Valve SDK 触发器](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp)

## 2026-11-27 · 多固体绑定与分离

将单固体转换扩展为选区事务，按原始顺序搬移固体源码、清理空实体并验证结果。四视图右键和右侧转换按钮共用该命令。转换后的选区跟随新的实体和固体索引，共同实体的属性可直接打开。一次撤销能恢复原始 MAP 字节、实体和字段 ID。[操作说明](../editor-workspace.md) · [草稿与编译测试](../../tests/integration/map_editor.cpp) · [窗口测试](../../tests/integration/brush_stamp.cpp)

## 2026-11-27 · 固体雕刻

右键「雕刻」和 Ctrl+Shift+C 共用单固体选择命令。先按包围盒筛出候选，再按刀具各面的内半空间逐步分割剩余部分，只输出外侧的闭合凸块。原墙面记录按字节复用，新增面使用刀具平面和原墙纹理。所有目标和刀具共享一次草稿提交，整次撤销恢复原始字节和实体身份。[操作说明](../editor-workspace.md) · [几何、行走与界面测试](../../tests/integration/brush_carve.cpp)

## 2026-11-27 · 数值变换组件

四视图和编辑菜单共用 Ctrl+M。一次变换读取同一选区的外框中心，按世界轴缩放、绕 X/Y/Z 旋转、平移。平面法线和纹理梯度使用逆转置变换，奇数轴负缩放会修正平面绕序。完整选中的固体实体同步变换显式 origin。所有固体先校验几何，再将几何和实体原点作为一次草稿历史提交。[操作说明](../editor-workspace.md) · [几何与窗口测试](../../tests/integration/brush_selection.cpp)

## 2026-11-27 · 选区对齐与镜像

在四视图右键增加九种轴向对齐和三种镜像。对齐按操作前的选区边界计算每个独立对象的位移，组合使用共同的边界。镜像围绕整个选区中心反射平面点和纹理轴，同时交换两个平面点，以保留固体内外方向。所有改动先验证闭合，再写入同一个草稿历史版本。[操作说明](../editor-workspace.md) · [选区回归用例](../../tests/integration/brush_selection.cpp)

## 2026-11-27 · 特殊粘贴

四视图的右键和编辑菜单共用 Ctrl+Shift+V 命令。剪贴板以原几何为基准累积三轴旋转和世界坐标位移，每份独立映射组合编号，全部副本通过几何和大小校验后共用一次草稿提交。经典投影从实际写出的平面选取纹理基轴，避免对角面在读回后换轴。[使用说明](../editor-workspace.md) · [测试](../../tests/integration/special_paste.cpp)

## 2026-11-27 · 多固体剪贴板

四视图右键菜单和快捷键支持整组选区的复制、剪切、粘贴、删除及向右复制。剪贴板携带独立 MAP 片段，按原实体保留所选几何，贴入时按目标地图投影转换纹理，每份副本重建组合编号。一次操作只提交一个草稿版本。[使用说明](../editor-workspace.md) · [回归用例](../../tests/integration/brush_clipboard.cpp)

## 2026-11-26 · 固体多选与组合

选择工具支持在网格框选、Ctrl 增减选择、组合与取消组合。每个组合使用一个 UUID，成员的 MAP 源码注释记录该 UUID。整组选区在同一坐标系内计算位移和纹理投影，以一次草稿提交完成。几何越界、纹理旋转无法表示或源几何过期时会放弃整次操作。[操作说明](../editor-workspace.md)

## 2026-11-26 · 四视图对象右键菜单

四个视图共享当前选择和编辑命令。按住右键移动到系统拖动距离后进入转向，松开时不弹菜单。点实体剪贴板保留原始 MAP 片段，放置时只替换 origin 的值，沿用草稿的实体 ID 分配与撤销记录。[操作说明](../editor-workspace.md)

## 2026-11-26 · 四视图纹理图库

四视图加入 WAD 缩略图、按包和名称筛选、已用面计数及整块换材质。全分辨率渲染缓存改为按草稿用到的纹理加载，图库和视图共享同一套同名解析顺序。整块应用仅替换面上的名称字节，并以一个草稿版本提交。[纹理模块](../../core/wad_core/README.md) · [工作台实测](../editor-workspace.md)

## 2026-11-26 · 从凸固体制作空心房间

在「当前选择」面板和「编辑」菜单接入墙体生成工具，支持向内掏空或向外加壳、调整墙厚和在四视图预览。每个切面平移固定距离，依次从剩余体积切出一块墙，整组结果沿用同一个撤销记录。F9 集成用例由一个实心方块重新生成整个测试房间的外壳。[操作和实测](../editor-workspace.md)

## 2026-11-26 · 四视图的形状、尺寸与表面工具

对照 J.A.C.K. 工作区增加轴向尺寸和拖拽手柄、基本几何类别、单面纹理和贴花拾取，以及成组写入的路径点。右侧支持在世界几何和固体实体之间转换，顶部复用已有复制、粘贴和旋转命令。几何及实体共用 MAP 草稿与撤销历史。[操作与验收](../editor-workspace.md)

## 2026-11-26 · F9 可见性与光照选项

参照 J.A.C.K. 的普通编译工作流，加入可保存的 VIS、RAD 选择和阶段顺序预览。F9 根据选项构建当前草稿，跳过的阶段不探测工具。快速 VIS 参数纳入能力检查、清单和单阶段续编匹配。[编译模块说明](../../services/compiler/README.md) · [编辑工作台记录](../editor-workspace.md)

## 2026-11-26 · 固体复制、网格粘贴和旋转

四视图支持单个凸固体的复制和 90° 旋转。系统剪贴板可跨地图传递 MAP 固体，预览、提交与撤销共用草稿编辑流程。经典 MAP 与 Valve 220 的纹理变换共用渲染器的投影基向量。[工作台操作与测试记录](../editor-workspace.md)

## 2026-11-26 · 裁切、顶点和斜坡试走

四视图新增裁切预览和顶点手柄。提交的 MAP 平面直接供撤销、保存、编译及 F5 使用。行走预览按玩家碰撞体与坡面的接触高度上坡和下坡。[操作与验证记录](../editor-workspace.md)

## 2026-11-26 · 四视图编辑器

切换主入口，新增网格编辑、MAP 平面网格生成、纹理预览、行走预览与当前草稿的 F9 编译。AI 建议以可关闭的侧栏接入。编译器增加按 VIS、RAD 选取本机工具的配置和阶段来源记录。实测与适用范围见[编辑器验证记录](../editor-workspace.md)。

## GAMS-P5.9

先复核 P5.8：源码/配置指纹 0 项变化，完整 CTest 4/4（35.73 秒），230 项 GoogleTest 通过、1 项 Godot 跳过。检查 Git 状态和 diff；全部源码仍未跟踪，保留现有文件和历史证据，修改前副本在 `build_qa/p59/baseline`，没有提交或覆盖真实地图。

接入点实体组合的可选本机模型候选。PointPlan 生成有界、最小字段约束上下文并固定前缀/文档版本，LocalRun 复用回环传输且保留原 Broker 范围；模型只返回绑定 contextHash 的实体列表。主机继续完成命名占用、字段类型、局部链接、候选 Inspector、不可变 Diff、明确确认及原子提交/回查。桌面增加请求预览、独立共享授权、取消和失败提示，默认手填不变。名称正则改用绝对首尾锚点，拒绝末尾换行，并有回归断言。

独立 `build_qa/p59` 首轮配置和完整构建成功。核心专项 16/16，原生组合专项 10/10；最终 CTest 4/4（38.32 秒），GoogleTest 243 项通过、1 项 Godot 跳过（核心 162、桌面 81 通过）。新增 13 项：PointModel 6、LocalPointPlan 4、PointModelDesktop 3。24 个合成样例哈希不变；新代码无编译警告，既有 MDL C4310 保留。请求与审阅截图已核对。README、AI 模块说明、启动脚本和验收证据已更新。实际模型生成质量、服务兼容性、资源、碰撞和玩法尚未验证；本轮网络测试只用临时本机模拟端点。[验收报告](../P5.9-report.md)

## GAMS-P5.8

先复核 P5.7：源码/配置指纹 0 项变化，完整 CTest 4/4（35.69 秒），217 项 GoogleTest 通过、1 项 Godot 跳过。开发前检查 Git 状态与工作区/暂存 diff；未跟踪源码与历史构建保留，修改前副本位于 `build_qa/p58/baseline`，没有创建提交。

按 P5 组合生成路线先实现离线可信基础：MapDraft 新增 previewPoints/createPoints，在临时副本上验证 1–8 个实体后只发布一个事务。PointPlan 绑定文档、revision、哈希与有效期，主机命名、占用检查（含旧未匹配引用）、局部链接、FGD 类型/Inspector、不可变 Diff、明确确认和实际提交后回查。桌面提供逐行输入、预览/确认、返回新实体选区和一次 Undo/Redo。既有模型 Broker 权限不扩大，本阶段无模型调用、自然语言生成或 brush 操作。

应用/界面/桌面测试首轮构建成功；核心测试中一处初始化列表重载歧义与 Latin-1 字符转换警告已修正并重建。审查补充临时预览的原始字段 ID 映射及撤销重建后的差异列表断言，重建 MAP 库和应用/测试。核心专项 28/28、原生专项 3/3，最终完整 CTest 4/4（35.80 秒）；GoogleTest 230 项通过、1 项 Godot 跳过，新增 13 项。24 个合成样例哈希不变；既有 MDL C4310 保留。原生预览和回查截图已核对。README、MAP Core/AI 模块说明及启动脚本已更新。[验收报告](../P5.8-report.md)

## GAMS-P5.7

先复核 P5.6：源码/配置指纹 0 项变化，完整 CTest 4/4（35.74 秒），206 项 GoogleTest 通过、1 项 Godot 跳过。开发前检查 Git 状态与工作区/暂存 diff，全部未跟踪源码原样保留，修改前副本保存于 `build_qa/p57/baseline`，没有创建提交。

新增 repair_history 模块：成功提交后产生只读记录，包含字段差异、目标诊断、来源、警告确认和实际回查摘要；单字段修复补充提交后回查。当前文档会话保留最近 32 条，Undo 不改写，重新打开文档清空。RepairHistoryDialog 提供字段表、当时结果、完整 JSON、当前草稿对照和显式新文件导出；不记录完整请求、capability 或无关字段。导出前草稿变化须重新核对，已有文件不覆盖。记录哈希不是签名，不开放导入或重放。

首轮构建与核心专项 48/48、原生新旧回归 50/50 通过。截图检查后增补易读字段对照与当时结果页；重建最终 UI/应用/测试后专项 10/10 通过。最终完整 CTest 4/4（35.67 秒），GoogleTest 217 项通过、1 项 Godot 跳过，新增 11 项并扩展已有批量闭环。24 个样例哈希不变；新代码无警告，既有 MDL C4310 保留。真实模型与玩法仍未验证。[验收报告](../P5.7-report.md)

## GAMS-P5.6

先复核 P5.5：与验收源码指纹相比 0 项变化，完整 CTest 4/4 通过（34.75 秒），191 项 GoogleTest 通过、1 项 Godot 跳过。开发前检查 Git 状态与工作区/暂存 diff；源码仍全部未跟踪，修改前副本保存于 `build_qa/p56/baseline`，没有创建提交，保留既有文件与历史构建。

新增规范化 repairBatchContext、精确字段覆盖协议和 Broker 批量目标绑定。同字段多诊断只生成一个候选值，所有原规则均须消失；任何 map.propose 入口都服从绑定范围。LocalRun 增加 RepairBatch，沿用独立授权、回环 HTTP 与失败撤权。桌面增加多选修复入口和逐字段候选表，审阅后一个事务提交。commitReviewed 对真实新 revision 再运行 Inspector，显示新哈希、原目标状态及资产过期；回查不隐式回滚。应用后窗口保留结果，关闭仍报告已应用，确保父编辑器刷新并提供整批 Undo。

首轮 Release 构建成功，核心专项 40/40、原生新旧回归 47/47、完整 CTest 4/4（35.67 秒）通过。GoogleTest 206 项通过、1 项 Godot 跳过；新增 15 项。24 个合成样例哈希不变。新代码无编译警告，既有 MDL C4310 保留。审阅和回查窗口截图已核对。启动脚本、README 和模块协议已更新；真实模型效果仍未验证。[验收报告](../P5.6-report.md)

## GAMS-P5.5

先按用户要求复核 P5.4：与其验收源码指纹相比 0 项变化，重新运行完整 CTest 4/4 通过（33.88 秒）。之后开始单诊断修复提案。Git 仍全部未跟踪，开发前检查工作区/暂存 diff，原文件保存于 `build_qa/p55/baseline`，复核证据保留于 `build_qa/p55/verification`，没有提交或覆盖历史版本。

新增 proposeRepair 可信控制器和 Broker 单字段目标绑定；模型只给候选值/理由及诊断引用，实体/字段/expected/revision 由主机构造。任何提案入口都须服从目标范围，候选必须让同一字段的原 rule 不再出现，且不引入新 ERROR。原始 finding、上下文指纹和判定范围纳入 Diff 摘要。LocalRun 新增 RepairFinding 模式，沿用单独共享确认与传输限制。解释窗口打开独立修复审阅，默认手填，确认剩余警告后才应用，返回 Entity Studio 刷新并支持 Undo。

首轮 Release 构建、核心专项 32/32、原生新旧功能 40/40 通过。随后收紧旧 revision/过期会话的手填失败提示，阻止无意义的原会话重试；重建受影响 UI 与应用/测试后，原生修复专项 6/6 通过。完整回归 4/4，GoogleTest 191 项通过、1 项 Godot 跳过；24 个合成样例哈希不变。新代码无编译警告，既有 MDL C4310 保留。未指定真实模型服务，因此真实模型效果仍未验证。[验收报告](../P5.5-report.md)

## GAMS-P5.4

在用户要求继续下一阶段后实现诊断解释与人工排查建议。未指定真实模型服务，因此保留服务兼容性/生成质量为未验证项。开发前检查 Git 状态、工作区及暂存 diff；修改前副本保存于 `build_qa/p54/baseline`，保留所有未跟踪文件和历史版本，没有创建提交。

新增 explanation 纯函数：离线中文规则说明、选中诊断及对应字段的最小上下文、与版本/规则/资源指纹关联的 evidenceHash，以及模型输出的完整引用覆盖验证。所有模型说明标为 ai_hypothesis，不能提供严重度、位置或写入操作。LocalRun 增加只读 ExplainFindings 模式，复用 P5.3 的授权、回环传输、失败撤权和预算。Inspector 新增解释窗口，保留原始诊断和双击字段定位；草稿已变时拒绝旧定位。模型故障或选区超出模型预算时，离线规则说明仍可使用。

首轮编译成功，核心专项 25/25、原生专项及旧功能回归 34/34 通过。检查中补充“超过模型共享预算但 Inspector 可分析”的离线说明降级路径及测试，重新编译后原生新功能专项 8/8、完整 CTest 4/4 通过。GoogleTest 178 项通过、1 项 Godot 按范围跳过；24 个合成样例哈希不变。新代码无编译警告，既有 MDL 测试 C4310 保留。原生窗口截图已核对。未调用真实模型、启动游戏/HLDS/Godot 或改写真实地图。[验收报告](../P5.4-report.md)

## GAMS-P5.3

按 P5.2 后续范围实现显式配置的本机 HTTP 模型适配器。开发前检查 Git 状态、工作区和暂存 diff，源码仍全部未跟踪；修改前副本保存于 `build_qa/p53/baseline`，保留所有历史版本，不创建提交。新增 LocalRun 的纯预览、逐次授权、字面回环地址校验、NoProxy/拒绝重定向、有界响应、超时/取消和失败撤权。模型返回受限 JSON，由可信主机补入会话信息后交给 Broker 重新检查；服务、模型和请求指纹纳入提案摘要。Qt 新增 provider 选择、任务、完整请求预览和共享确认，沿用审阅、警告确认、Undo。没有配置持久化或后台模型发现。

新增 10 项 LocalProvider 和 3 项 LocalDesktop 集成测试，用合成数据与本机随机端口 HTTP 假服务实测。首轮 Release 编译及原生专项 26/26 通过；全项目 CTest 4/4，GoogleTest 164 项通过、1 项 Godot 按范围跳过，24 个样例文件哈希不变。既有 MDL 测试 C4310 警告仍在，新代码无编译警告。窗口截图已人工核对。未连接真实模型、启动游戏/HLDS/Godot、改写真实地图或更换编译器。[验收报告](../P5.3-report.md)

## GAMS-P5.2

按 P5.1 后续计划扩展选区引用、资源和本地诊断查询。开发前检查 Git 状态与差异，原文件副本保存在 `build_qa/p52/baseline`；保留用户已有未跟踪文件和历史构建。新增只读 `gams_inspector`，绑定 MAP/revision、有效 FGD 语义和裁剪后资产指纹，隐藏选区外实体身份与资产路径。Asset Manager 向当前工程草稿提供已完成索引；无证据、旧哈希与历史索引不冒充当前验证。Broker 增加三项只读工具，候选草稿再次检查类型和静态关系，新增类型错误拒绝，警告需可信界面明确确认。Inspector 可双击定位稳定字段，提案前后诊断纳入审阅摘要。首轮构建修正了新增参数与布局变量重名、测试夹具括号及一处局部变量遮蔽；修正后专项与完整回归通过。只使用合成数据，未启动游戏、HLDS、Godot 或外部模型。[验收记录](../P5.2-report.md)

## GAMS-P5.1

在用户要求继续下一阶段后，按 P5 路线图先交付离线 Map Tools 与提案审阅。检查 Git 状态与差异；仓库仍无已跟踪源码基线，修改前副本保存在 `build_qa/p51/baseline`，保留原文件和 P4.3 构建。新增选区凭据、版本与预算检查、不可变主机 Diff、明确确认后单事务提交；MapDraft 增加不发布状态的 preview。固定 Python 模拟助手经有界标准输入/输出查询实体，退出、取消和超时不提交。Qt 审阅窗口接入 Entity Studio，沿用 Undo 与显式另存。外部模型、第三方 provider 和网络出口未接入。本轮仅使用合成数据，未启动游戏、HLDS 或 Godot。[验收记录](../P5.1-report.md)

## GAMS-P4.2

新增 WAD3 只读纹理浏览页，并接入 Project Explorer。BSP 预览复用 WAD 目录与 mip 范围校验。每个目录项按来源和序号独立显示，图像保留调色板索引。以原创纹理、Valve SDK 编译样本、同名冲突和损坏目录测试显示与重载。[验收记录](../P4.2-report.md)

## GAMS-P4.1

新增 mdl_core 及桌面 Model Browser，从同一份只读解码结果展示几何、纹理、骨架和动画。用原创风扇检验逐帧转动，用本机 Half-Life SDK 编译独立的三角形比对位置量化。另测分体模型、索引透明、损坏输入、目录切换以及实际窗口像素。[实现与验收证据](../P4.1-report.md)

## GAMS-P3.3

引入可重复采集的 CS 1.6 移动参考轨迹，校准体力、站蹲、台阶和高速起跳。在只读场景上从 BSP 空间分区重建三维 SOLID 边界，并用相同的 Hull 做视线探针。源码版本、误差和实际地图结果见 [P3.3 验收报告](../P3.3-report.md)。

## GAMS-P2.4

Compiler Studio 接受工程磁盘 MAP、当前工程的 Entity Studio revision 和已验证的历史快照。Build History 提供单项追溯、双项比较及冻结 MAP 的只读视图。采集目录完整后独占发布，以单独工作副本运行编译器。构建、重试、失败与取消各自保存证据。保留 P2.3 保存流程，未保存草稿崩溃恢复单列为[开放验收项](p2-backlog.md)。本轮结果见 [P2.4 验收报告](../P2.4-report.md)。

## GAMS-P2.3

Entity Studio 新增按字段身份审阅差异、事务级 Undo/Redo 和显式另存新 MAP。Windows 发布路径在同一文件句柄上核对暂存 SHA256 并执行独占重命名，复用现有游戏目录识别规则。回归包含源文件外部变更、竞争发布、临时文件校验失败后重试和 Qt 文件选择器工作流。见 [P2.3 验收报告](../P2.3-report.md)。

## GAMS-P2.2

MAP Entity Studio 接入桌面标签和 Project Explorer。MAP Core 新增带 revision 的内存事务、稳定实体/键值身份和提交快照回调，属性表、批量编辑和点实体模板共用草稿入口。FGD 解析、继承和引用索引提供字段说明及双向定位。合成回归覆盖未知扩展、注释、传统编码、长字段、重复键及万实体场景，测试 XML 和复现步骤见 [P2.2 验收报告](../P2.2-report.md)。

## GAMS-P2.1

为 gams_map 增加拥有原始字节的 MapDocument 与只读文件/内存入口。核心索引使用字节区间，保留有序键值、brush 和面，识别经典及 Valve 220 贴图投影。复用既有 MAP 文件读取上限；未知或损坏内容提供区域状态与诊断。合成往返、解析边界与历史回归结果见 [P2.1 验收报告](../P2.1-report.md)。

## GAMS-P1.6

在 v30 边界检查后的原有实体遍历中保留有序键值与名称索引，完整验证成功后对同一输入缓冲计算 SHA256。QA v1 增加可选实体数据。独立检查、编译结果及新历史报告共用只读浏览器，旧历史报告保留原有查看方式。加入引用、多目标、预算和桌面警告定位回归。实验范围与证据见 [P1.6 验收](../P1.6-report.md)。

## GAMS-P1.5

核对本地 P1 源码归档与目录，初始文件一致。单独构建并复跑基线。新增 ZHLT 版本识别、统一 hltools 子命令、逐组参数探测及拒绝原因展示。用真实二进制完成七个安装目录的合成房间验收。扩展实体、clipnode、纹理及跨 style 光照检查。原 32 项核心测试全部保留，新增 10 项测试。如需复核未执行项与原始证据，见 [P1.5 报告](../P1.5-report.md)。

## GAMS-P1
1. 已检查空目录并在用户确认的根目录初始化 main。无初始提交或用户修改。
2. 建立最小桌面入口。MSVC 19.44、Windows SDK 10.0.26100、Qt 6.8.1 和 GoogleTest 1.15.2 已完成首轮 Release 构建。桌面事件循环启动与退出测试通过。
3. 通过合成三角面 BSP 测试 15 个 lump、截断、负数、整数边界、纹理记录和跨 lump 引用。
4. QA 层通过 JSON 文件回读、HTML 转义以及空世界和损坏输入的失败分级测试。

5. 项目、MAP 元数据与路径隔离模块测试通过。project.gams 使用独占创建，MAP、WAD 和 RAD 的 SHA256 从实际文件计算。
6. 编译器探测测试通过，分别检查版本横幅、阶段参数和未配置状态。引入四阶段模拟程序。
7. 端到端模拟流水线通过。已复现并断言超时、取消、崩溃、非零退出、返回零时的错误日志、哈希变化和中间件被篡改。
8. 主窗口集成测试通过。实际操作项目服务与窗口控件，验证构建历史、BSP Inspector、损坏文件和错误行跳转。

9. 增加可重开的合成房间工程和原创 WAD3。实际运行 Valve SDK 时发现 vis v1.3 拒绝帮助里列出的 -level。修正适配器，加入无源文件的参数接受性探测和回归测试。
10. 完成模拟与真实 SDK 验收，验证双通道原始日志、Win32 原生窗口、JSON Schema、BSP 指纹以及最终测试 XML。具体计数见 docs/P1-report.md。

## arte_drift 实图补测

SDHLT 1.2.0 x64 的产物暴露零样式面假阳性，保留首轮失败清单，修正空采样区间处理与测试，在新目录完成同参数整链复测。详见 [实图验收](../qa/P1.5-real-maps.md)。

## 2026-11-27 配置窗口的本地功能

将五页配置中的现有操作接入 Qt 设置、地图视图和模拟编译入口。新增本地恢复 MAP、源文件备份、配置档案和多 FGD 加载。预览纹理可来自地图旁或项目资源目录中的 PAK。恢复副本按源路径分目录，使用锁、临时文件和独占命名。Windows 回归发现备份临时文件关闭后仍保留句柄，已改用独占新建的普通文件，写完关闭再校验和发布。

验收使用合成房间和资源。详见[本地配置说明](../editor-workspace.md)。

### 2026-11-27 五页配置复查

复查了打开工程、自动恢复布局、跨视图拖动、重复应用设置、暂时找不到 FGD 和恢复文件被移动等情形。工程载入完成后重新按该工程的资源目录查找 PAK。自动恢复按当前窗口模式显示，手动载入仍能还原保存的布局。二维相机标记跟随实际移动的三维视图。二维框选、网格吸附和顶点的方向键移动使用当前选区，三维拖动高亮独立于几何位移。剪切移动保留原对象名，后续克隆才按配置改名。自动保存保留运行中的计时器，并在上次恢复文件消失后补存草稿。配置中的 FGD 缺失时保留路径，可恢复文件后重试。

实测使用 MSVC Release 和合成地图。146 项桌面回归（含 6 项专项检查）、49 项核心与模拟编译测试、1 项桌面启动检查均通过。未验证实体数位笔、真实地图或外部编译器。详见[桌面结果](../../build_qa/editor/settings-audit-desktop.xml)和[核心结果](../../build_qa/editor/settings-audit-core.xml)。

### 2026-11-27 J.A.C.K. 实体报告、地图属性、操作统计及四视图

本次按项目负责人确认开放草稿编辑。实体报告读取当前 MAP 和 FGD，使用稳定的实体 ID 定位、隐藏、打开属性或删除。删除点实体与固体实体共用边界校验和撤销历史。属性窗口以打开时的文档 ID 和版本检查整批修改。操作统计从成功的编辑和副本保存入口计数。模型路径在 MAP 目录及已配置的工程资源根目录内解析，多个实体共用同一个 MDL，绘制时使用模型姿势、材质和深度缓冲。用户明确要求移除 Steam 云，本地自动保存和备份仍在杂项页。

Windows 原生放大镜回归的失败来自测试在系统投递移动事件前读取了坐标标签。测试现在先送达带有窗口坐标的移动事件，再检查鼠标锚点、点击缩放和键盘缩放。四视图的 XZ 和 YZ 中文标签已与录像对齐。原程序运行时锁住了默认构建的可执行文件，因此在独立的 `build_qa/jack-workspace` 完成 MSVC 2022 x64 Release 构建。启动脚本选择此构建与默认编辑器构建中较新的版本。

**实测**　合成数据通过 25 项 Windows 原生布局与配置测试。在 Qt 缩放系数 1.5 和 2 下各重复三项布局、报告及配置对话框测试。离屏桌面回归通过 164 项，跳过旧 Godot 窗口测试一项；核心与模拟编译回归通过 100 项。桌面程序启动检查正常退出。[原生回归](../../build_qa/jack-workspace/native.xml) · [桌面回归](../../build_qa/jack-workspace/ui.xml) · [核心回归](../../build_qa/jack-workspace/core.xml) · [200% 四视图截图](../../build_qa/jack-workspace/scale-2/four-views.png)

**未验证**　真实地图、大量模型同时显示的性能、在不同 DPI 的实体显示器之间拖动窗口。本轮没有性能估算。

### 2026-11-27 J.A.C.K. 顶部工具栏和相机

对照 QQ20261127-16413.mp4 中悬停时的状态栏文案，将文件、布局、几何编辑、纹理锁定及三维显示命令接入顶栏。凸合并按照同一实体内选中的几何建立凸包，按一次草稿版本提交；临时隐藏在其他固体删除后重新匹配剩余几何。警戒线按相交范围筛选视图。透视视图按深度绘制世界网格、UV 网格、工具面和透明实体。天空读取本地 skyname 六面 TGA，也支持 RLE 编码。F4 以递增文件名发布新副本。编译按钮沿用已有 F9 工作流。动画开关同时控制序列纹理及透明实体的 1–13 号亮度／透明度特效。编号取自 [Valve SDK 的渲染枚举](https://github.com/ValveSoftware/halflife/blob/master/common/const.h#L634-L649)，编辑器独立计算预览节奏。

**实测**　MSVC 2022 x64 Release。在合成地图上通过 26 项 Windows 原生窗口与几何测试、170 项桌面回归和 100 项核心与模拟编译测试。150% 缩放下重跑顶栏、警戒线和隐藏定位三项测试，全部通过。窗口检查覆盖切换网格前后像素、相机重定位、合并撤销、隐藏后删除其他固体、六面天空图、顶点合并开关和重复导出。[原生窗口](../../build_qa/jack-workspace/toolbar-native.xml) · [桌面回归](../../build_qa/jack-workspace/toolbar-desktop.xml) · [核心回归](../../build_qa/jack-workspace/toolbar-core.xml) · [150% 缩放](../../build_qa/jack-workspace/toolbar-scale150.xml) · [四视图截图](../../build_qa/jack-workspace/classic-command-bar.png)

**未验证**　真实地图、游戏客户端内的天空和透明混合效果、大地图帧率。本次未做性能估算。
### 2026-11-27 配置窗口五页排版复核

对照用户提供的五张 J.A.C.K. 截图，调整常规页选项缩进、2D 页网格输入框、3D 页限帧输入框、游戏配置的双列表单和杂项页自动保存设置。自动保存间隔和保留份数使用相同宽度，下方的数量说明跟随输入框对齐。三个底部按钮使用一致宽度，小窗口可以单独滚动当前页。

**实测**　在 Windows 上分别以 Qt 100%、150%、200% 缩放打开五页，检查默认窗口及缩至最多 430 × 380 逻辑像素时的底部按钮顺序和完整边界。三轮均通过。使用合成数据的六项配置回归及 Release 启动测试均通过。[五页截图](../../build_qa/editor/layout-reaudit/windows-1/) · [配置回归结果](../../build_qa/editor/layout-reaudit/after/result.xml)

**未验证**　跨不同 DPI 的实体显示器拖动窗口时的动态缩放。

### 2026-11-27 Counter-Strike 人质救援图编译实测

使用独立的测试设置，在 Windows 配置窗口选中 Counter-Strike，加载本机 Half-Life SDK 的 `halflife-cs.fgd` 与 VHLT。测试从合成房间准备 Valve 220 MAP，经 F9 执行 CSG、BSP、VIS、RAD。CSG 使用 `-nowadtextures` 把测试纹理打入 BSP。

**实测**　四阶段均以 0 退出。重新读取 10,036 字节的 BSP30，CT、T 出生点及人质各一个，救援区引用子模型 `*1`。成品有可见性数据、22 个受光面和一张内嵌纹理。编译 QA 报告只有两条信息项。[测试工程](../../build_qa/cs-profile-check/cs-rescue-SOQxwK/project.gams) · [测试结果](../../build_qa/cs-profile-check/result.xml)

**发现的限制**　编辑器现有「绑定到实体」列表没有 `func_hostage_rescue`。本次在测试 MAP 中预置该区域，验证配置和编译链。游戏客户端中的救援判定与回合胜负未验证。

复测用例为 `MapEditor.CounterStrikeHostageProfileCompilesWithLocalVhlt`。环境变量 `GAMS_RUN_MAP_VHLT` 指向已有工具目录，`GAMS_CS_FGD` 指向 CS FGD；如需保留合成工程，设置 `GAMS_EDITOR_QA_ROOT` 为项目内已有的测试输出目录。

### 2026-11-27 CS 灯光预运行与 F9 编译对照

同一张合成图设六个隔间，通过桌面 F5 行走和 F9 标准四阶段编译，检查点光源、聚光灯、SKY 天窗与环境光、RAD 灯板纹理、闪烁灯及可切换的命名灯。每一组仅把对应光源输出置零，保持实体位置、刷体和纹理不变。灯板使用同一份 WAD，只改变 RAD 定义。

**实测**　Qt 离屏窗口抓取六组 742 × 613 同机位 F5 图像，逐像素相同。在闪烁灯前静止观察和在按钮 38 单位内按 E 后，两组各隔 100 毫秒取 20 帧，画面均无变化。七次 F9 调用本机 VHLT，每次 CSG、BSP、VIS、RAD 均以 0 退出。逐面读回 BSP30 光照样本：聚光灯绿色通道中心 188，向侧方 80 单位为 11；灯板下方 RGB 从关闭时的 (4,4,4) 变为 (21,148,169)。闪烁灯的第 10 号光照层和命名灯的第 32 号光照层都有有效样本。命名灯与按钮在成品内保有同一目标名。

[测试工程](../../build_qa/light-check/on/project.gams) · [成品 BSP](../../build_qa/light-check/on/cs_light_lab.bsp) · [F5 截图与 BSP 地面采样对照](../../build_qa/light-check/lighting-comparison.png) · [逐项测量](../../build_qa/light-check/measurements.json)

**未验证**　CS 客户端内的最终观感、闪烁周期与开关状态切换。本次未做性能估算。

### 2026-11-27 修复 F5 中灯光和按钮没有视觉效果

F5 现在根据当前 MAP 和当前工程的 RAD 定义为固体表面估算彩色直射光，检查静态遮挡与天空面，缓存各表面的光照采样。聚光灯按目标或角度计算锥形范围，发光纹理使用发光面的面积和朝向。每次进入预览重新读取 RAD。灯光样式随预览时间更新；按钮向同名灯发送切换信号，退出预览后清除模拟状态。

**实测**　MSVC 2022 Release 构建与启动测试通过。40 项行走预览测试和 1 项地图编译回归通过，包括新增的天空遮挡、RAD 发光、聚光锥、初始关闭和闪烁灯控制断言。在上一轮的六隔间合成图中重跑 Qt 离屏 F5，通过同机位截图排除顶部坐标文字后，六组都观测到表面照明差异。原地按两次 E，第一次画面变暗，第二次画面逐像素恢复。F9 用本机 VHLT 重编，四阶段均以 0 退出；比较六个隔间各九个地面光照样本，RGB 全部一致。[F5 对照图](../../build_qa/light-check/fixed/f5-lights.png) · [图像和 BSP 采样](../../build_qa/light-check/fixed/results.json) · [41 项回归](../../build_qa/light-check/fixed/walk-tests.xml)

**估算范围**　F5 近似直射光与静态遮挡，最终间接反弹光和光照贴图由 RAD 编译生成。**未验证**　大型真实地图的帧率和游戏客户端最终观感。

### 2026-11-27 JACK 特殊纹理与 ZHLT 实体的 F5 表现

**实测**　按参考截图加载 Downloads 下的 zhlt.fgd 与 JACK 自带的 cs_5201_models.fgd。两份文件合并为 156 个实体类，其中 zhlt.fgd 的 12 个均可读取。解析器产生 10 条诊断。用 49 个合成场景从 F5 正常入口比较固定机位的截图和按 W 后的位置。19 种 zhlt.wad 材质贴在普通世界墙上均可见且挡住站立玩家。AAATRIGGER 用在 trigger_multiple 时，画面与无墙对照相同，玩家可穿过。已有触发开门、旋转门 ORIGIN 和 SKY 回归共 5 项通过。

逐类改变 12 个 ZHLT 实体的代表性参数，所测 F5 场景未出现图像差异。4 次 VHLT 四阶段编译均成功，在 BSP 同一地面位置测到 info_texlights 和 light_surface 的光照变化；同一测试环境下，项目 RAD 的纹理光在 F5 有可测差异。[逐项报告与复测工程](../../build_qa/fgd-special-check/report.md) · [截图](../../build_qa/fgd-special-check/textures-f5.png) · [导入诊断](../../build_qa/fgd-special-check/import.json)

**未验证**　客户端最终效果、蹲姿与怪物 hull、其余实体的编译后表现和逐字段参数组合。本次未做性能估算。

### 2026-11-27 地图资源目录、图片纹理与编译交付

地图的「视图」菜单新增资源管理器与图片导入入口。资源管理器可把指定目录里的声音、模型、精灵和纹理包用于当前地图。图片导入生成单纹理 WAD3 并更新草稿。F9 增加默认开启的纹理交付选项，结果记入构建日志和清单。

**实测**　在合成封闭房间内，将一幅 64 × 32 的蓝黄方格 PNG 贴到地板，从 F9 使用本机 VHLT 运行 CSG、BSP、VIS、RAD。独立读取成品 BSP 后，GAMS_TILE 的 2048 个像素与原 PNG 逐个一致，GRID 和 GAMS_TILE 都有四级内嵌纹理。另一项测试复用保留外部纹理的 CSG 结果，确认随地图生成的 WAD 与快照字节相同。资源管理器测试从外部目录选中 WAD 和 WAV，检查了草稿中的 WAD 声明、环境声音实体及声音相对路径。透明纹理测试逐级解码 WAD，核对透明像素和颜色。[测试工程](../../build_qa/image-texture-qa/image-room-zagqRA/project.gams) · [成品 BSP](../../build_qa/image-texture-qa/image-room-zagqRA/room.bsp)

**回归结果**　181 项核心测试、245 项桌面测试通过。桌面测试覆盖 PNG、JPEG、BMP 导入、保存后重新打开地图并从磁盘编译，以及首次打开工程时从配置目录的 PAK 读取 WAD。发布版启动测试通过。另有 2 项可选桌面测试未运行，分别需要单独配置 CS FGD 和 Godot。

**未验证**　游戏客户端的声音播放和最终画面。测试使用合成地图，未做运行性能估算。

### 分体模型与错误资源的 F9 测试

2026-11-27，使用 VHLT v3.4 VL34，在同一个编辑器窗口通过 F9 编译十份合成房间。模型使用合成几何及拆分的贴图文件，SPR 与有效 WAD 来自测试夹具。格式错误样本为普通文本保存到对应扩展名。测试检查资源浏览器能否打开文件、资源索引状态、各阶段结果和成品 BSP 的实体字段。

| 输入 | 资源检查 | F9 实测 |
| --- | --- | --- |
| 主模型和同目录的 T.mdl 齐全 | 读取到一个身体部件和三张贴图 | 四阶段完成 |
| 缺少 T.mdl | 主模型可读，有几何、零贴图，伴随文件显示 Missing | 四阶段完成 |
| T.mdl 格式错误 | 打开主模型失败，主模型引用显示 Invalid | 四阶段完成 |
| 主 MDL 格式错误 | 模型浏览器拒绝文件，引用显示 Invalid | 四阶段完成 |
| 实体将纯贴图 T.mdl 当主模型 | 索引显示 Resolved，文件中有贴图、零身体部件 | 四阶段完成，BSP 保留指向 T.mdl 的引用 |
| 引用格式错误的 SPR | 精灵浏览器拒绝文件，引用显示 Invalid | 四阶段完成，BSP 保留 SPR 路径 |
| 目录里有未引用的坏 WAD 和 SPR | 地图继续使用有效 WAD 和 SPR | 四阶段完成 |
| 地图声明额外的坏 WAD，墙面所需纹理都在好 WAD 里 | WAD 浏览器拒绝这组文件 | CSG 报错，退出码 1 |
| 地图所用的 WAD 格式错误 | WAD 浏览器拒绝文件，GRID 显示 Missing | CSG 报错，退出码 1 |
| 在同一窗口重新打开有效工程 | 模型、贴图和精灵仍可读取 | 四阶段完成 |

八次成功构建的 BSP 均保留预期的模型、精灵相对路径。两次失败均未生成 BSP。23 项相关测试通过。[界面与模型测试日志](../../build_qa/resource-errors/verified.log) · [格式与资源索引测试日志](../../build_qa/resource-errors/formats.log) · [额外坏 WAD 的 CSG 日志](../../build_qa/resource-errors/asset-check-Oftemo/extra_declared_bad_wad/build_qa/85747325-951e-4985-93ca-a4ada9b7d79c/build.log)

**未验证**　游戏客户端实际渲染、其他编译器版本及其他文件损坏方式。本次未做性能估算。

### 分体模型、SPR 和 WAD 的跨编译器复测

修复后的资源管理器在放置资源前读取选中的文件。F9、磁盘地图和历史快照的编译入口共用资源检查。在本次地图快照中定位实体的模型和精灵引用，按配置顺序检验文件及模型配套文件，并验证输入快照内声明的 WAD。资源错误会写入编译消息和 QA 报告，随后结束本次构建。

**实测**　2026-11-27 使用同一组合成房间及资源。每套工具在修复前通过兼容性测试入口跑 10 次，在修复后通过桌面 F9 再跑 10 次。两个阶段的 MAP 和资源字节已比较。成功的 F9 构建均完成 CSG、BSP、VIS、RAD，并从 BSP 读回了预期的实体引用。

| 本机工具组 | 修复前 | 修复后 | F9 构建记录 |
| --- | --- | --- | --- |
| SDHLT 1.2.0 x64 | 8 成功，2 次 CSG 失败 | 3 成功，7 次启动前拦截 | [有效地图](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/pair/build_qa/42d45f14-9d7e-4f28-8c32-9f4dbfa261f8/build.log) |
| VHLT v3.4 VL34 | 8 成功，2 次 CSG 失败 | 3 成功，7 次启动前拦截 | [有效地图](../../build_qa/resource-preflight/fixed-6bf95946/VHLT/asset-check-qufkIw/pair/build_qa/5c505a1a-2420-4af5-bf8e-27991e0b3a1c/build.log) |
| ZHLT 3.4 SSE2 V2.0 | 8 成功，2 次 CSG 失败 | 3 成功，7 次启动前拦截 | [有效地图](../../build_qa/resource-preflight/fixed-6bf95946/ZHLT34/asset-check-fXYYcE/pair/build_qa/3ea879c5-8038-4cae-b027-bb8507e4c5aa/build.log) |
| ZHLT 2.5.3 Custom Build 1.7 | 8 成功，2 次 CSG 失败 | 3 成功，7 次启动前拦截 | [有效地图](../../build_qa/resource-preflight/fixed-6bf95946/ZHLT253/asset-check-AVFVEq/pair/build_qa/3269dcd4-7403-4062-b4f7-a435be6c792a/build.log) |
| Valve SDK（qcsg 2.8） | 8 成功，2 次 CSG 失败 | 3 成功，7 次启动前拦截 | [有效地图](../../build_qa/resource-preflight/fixed-6bf95946/ValveSDK/asset-check-bFOdcf/pair/build_qa/c6b51320-5df9-45c6-9f03-58755fc160c3/build.log) |

五套工具的结果一致。正确的主模型与贴图配对、目录中另有未引用坏文件，以及出错后重新打开有效工程，三种场景均成功。其余七种场景均在启动外部工具前给出具体错误。SDHLT 的七份构建日志可直接核对。[缺少配套贴图](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/missing_T/build_qa/d3d36e1d-351b-472f-8135-69dcdd30641a/build.log) · [损坏的配套贴图](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/bad_T/build_qa/6997ba80-2d10-4c0b-9fe8-b0f34172f764/build.log) · [坏主模型](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/bad_main/build_qa/f7fa8122-e2ca-4ea4-8bc8-e7d2dee69c2f/build.log) · [将纯贴图用作主模型](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/T_as_main/build_qa/7551b4c0-a9c8-4254-be62-490fe785c5e3/build.log) · [坏精灵](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/bad_spr/build_qa/4579d5a9-c013-4862-aff2-46ec2fde2dab/build.log) · [多声明的坏 WAD](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/extra_declared_bad_wad/build_qa/d6bf5173-8a59-4bb3-900a-70a97fa1dcb5/build.log) · [墙面所用的坏 WAD](../../build_qa/resource-preflight/fixed-6bf95946/SDHLT/asset-check-IpXTOs/used_bad_wad/build_qa/4ea28819-bc8e-4428-9f86-b26d5cb16bcd/build.log)

修复前的 50 份结果以及修复后每次 F9 的阶段、成品纹理交付方式和日志路径均保存在测试工作区。[原工具行为](../../build_qa/resource-preflight/native-ad93309a/results.json) · [修复后逐项结果](../../build_qa/resource-preflight/fixed-6bf95946/results.json)

182 项核心回归和 246 项桌面回归通过，另有 2 项依赖 CS FGD 或 Godot 的可选测试跳过。发布版通过启动测试。[核心回归日志](../../build_qa/resource-preflight/core.log) · [桌面回归日志](../../build_qa/resource-preflight/ui.log)

**未验证**　真实玩家模型和游戏客户端的画面。测试使用工程已有的合成模型、地图和本机编译器，未做性能估算。

## 2026-11-28 · F5 行走预览的 CS 1.6 移动校准

Qt 编辑器在每个 10 ms 移动步内计算地面摩擦、反向急停、方向加速、分步重力和跳跃体力。空中侧移使用 30 u/s 的方向投影上限，继续支持 10AA 和 100AA。六档最大速度、改键和三项 HUD 读数沿用现有设置。Shift 的输入倍率为 0.52。[ReGameDLL_CS 移动源码](https://github.com/rehlds/ReGameDLL_CS/blob/1f16a7f25c14225931f8df1abc51f68d18ded839/regamedll/pm_shared/pm_shared.cpp) · [客户端慢走输入](https://github.com/Velaron/cs16-client/blob/472a9c1e09/cl_dll/input.cpp)

出生点和物理位置使用身体中心。站姿盒为 32 × 32 × 72 u，蹲姿盒为 32 × 32 × 36 u，相机单独计算蹲伏时的眼高。玩家碰撞沿移动线段扫过展开后的凸刷面和棱边平面，比较滑行与抬高 18 u 的两条路径。移动门使用当前姿态的刷体和玩家盒。

**实测**　将十组原版 CS 1.6 游戏 DLL 的 100 Hz 记录共 1,900 帧输入同一套 F5 移动代码。逐帧对比三维位置、速度、着地、蹲姿、眼高和体力。最大位置误差约 0.000122 u，最大速度误差约 0.000137 u/s，着地和蹲姿标记每帧一致。另用合成 MAP 检查反向急停、18 和 19 u 台阶的通行边界、斜撞薄墙、头顶净空和移动门。[参考数据说明](../../tests/reference/README.md) · [桌面回归用例](../../tests/integration/walk_entities.cpp)

桌面回归通过 299 项，4 项依赖外部环境的测试跳过，编辑器启动测试通过。[桌面回归日志](../../build_qa/editor/f5-pm-ui.log)

**未验证**　真实地图编译成 BSP 后的逐面碰撞差异，以及水中、梯子和服务器插件修改后的移动规则。上述误差来自合成场景的实测。

## 2026-11-28 · F5 行走预览的鼠标绑定

八个行走动作共用同一份输入列表。在配置窗口中可以选鼠标左键、右键、中键、两个侧键、滚轮向上和滚轮向下。原有键盘配置、默认按键和重复绑定检查继续使用原设置。右键绑定动作后，在「按住右键转向」模式下仍可拖动转向。

鼠标按钮区分按下和松开。竖直滚轮按刻度触发短按，高分辨率滚轮的分段输入累加到一格后触发。F5 每个物理步读取短按，退出预览或视图失焦时清除输入。滚轮跳跃沿用现有的着地判定。

**实测**　通过 Qt 配置窗口保存并重新读取滚轮跳跃；在合成地图的 F5 视图分别用滚轮向上、向下起跳，落地后可再次起跳。测试覆盖半格输入、横向滚动、空中滚动和五个按钮的按住与松开。[测试日志](../../build_qa/editor/f5-mouse-bindings.log)

**未验证**　不同品牌鼠标及其驱动对侧键和高分辨率滚轮的物理事件上报。

## 2026-11-28 · F5 行走预览多键绑定

「F2 → 3D视图 → F5 行走预览」支持为每个动作勾选多个键盘键、鼠标键和滚轮方向，也可取消全部勾选。跳跃默认绑定空格、滚轮向上和滚轮向下。旧单键配置保留原绑定，并将尚未分配的默认跳跃键加入跳跃。保存后的多键配置按选择原样读取。

移动和蹲伏按动作汇总所有已按下的输入，松开其中一个时，另一个仍然有效。滚轮产生短按，跳跃继续使用 CS 的单次按压和着地判断。

**实测**　在同一次合成地图 F5 会话中分别用空格、滚轮向上、滚轮向下起跳；同时按下两个蹲伏输入后依次松开。配置窗口测试覆盖多选、重复绑定提示、保存、重新打开与取消。配置迁移测试覆盖占用滚轮的旧绑定、保存单个绑定和空绑定。[测试用例](../../tests/integration/editor_layout.cpp)

**未验证**　使用真实游戏客户端和不同型号的实体鼠标重复上述操作。

## 2026-11-28 · F5 滚轮短蹲小跳

默认将空格和滚轮向上分给跳跃，将 Ctrl 和滚轮向下分给蹲伏。升级时，上一版默认的跳跃和蹲伏组合自动切换为这套绑定。新版本记录绑定格式版本，因此之后手动改回的组合会按用户选择保存。

F5 把滚轮短蹲送进正常的蹲伏逻辑。连续滚动会在相邻短按之间发出松开命令；同时按住 Ctrl 时，蹲伏持续到松键。经典 PM_UnDuck 路径会在地面提前松蹲时尝试上移 18 个单位，并检查头顶空间。[ReGameDLL_CS 源码](https://github.com/rehlds/ReGameDLL_CS/blob/1f16a7f25c14225931f8df1abc51f68d18ded839/regamedll/pm_shared/pm_shared.cpp#L1925-L1989)

**实测**　19 项相关测试和编辑器启动测试通过。合成地图 F5 测试在同一次预览中验证了单格和连续向下滚动、按住 Ctrl 时向下滚动，以及空格和滚轮向上的普通跳跃。固定 10 ms 的物理测试测得平地短蹲松开后一帧玩家中心从 36.03125 u 升至 53.99125 u，头顶空间不足时保持原高度。[测试日志](../../build_qa/editor/f5-scroll-duck.log)

**未验证**　不同实体鼠标的滚轮手感和真实服务器插件对小跳的限制。

## 2026-11-29 · 桌面语言与离线手册

在 F2 的「常规 → 外观」保存语言，下次启动时，主窗口和 F1 手册使用同一选择。简体中文沿用现有手册，英语版包含相同的八个章节。两套手册和英文界面词条都打入程序资源。编译工具组和内置方案用固定标识保存，用户自建方案保留原名。

**实测**　MSVC 2022 Release 构建和桌面启动测试通过。7 项定向测试通过，覆盖语言设置的取消与保存、未知语言回退、英文菜单、两套手册、章节链接、搜索定位以及编译方案同名的兼容情况。另对照检查了中英文手册的章节文件、相对链接和界面译文中的占位符。[定向测试结果](../../build_qa/editor/language-focused.xml)

**回归结果**　68 项桌面、布局和编译选项测试中有 67 项通过。模型与精灵文件选择测试在撤销后的视图像素比较处失败。用本次修改前已有的 jack-workspace 测试程序单跑，也在相同的比较处失败。[回归日志](../../build_qa/editor/language-qa.log)

**未验证**　未逐屏人工检查不同显示缩放比例下的英文排版。底层诊断、外部工具输出和用户输入保留各自的原文。

## 2026-11-29 · 五种语言即时切换

桌面界面和 F1 手册新增俄语、日语、韩语。F2 设置中的语言选择立即生效，「应用」或「确定」会保存选择，「取消」恢复上一次保存的语言。切换时更新当前窗口和各章正文，重新计算控件布局、文字换行和手册搜索结果。报告表头随界面语言显示，诊断证据沿用原文。

**实测**　MSVC 2022 Release 构建通过。9 项界面测试、3 项报告测试和桌面启动测试通过。自动检查了每种语言的八章手册、章节间的相对链接，以及四套翻译词典的 1,538 个键、参数和文件筛选格式。用合成草稿连续切换语言后，当前页面、草稿版本、未保存内容、手册章节和输入文字均保留。Windows 原生界面在 150% 缩放下也通过了切换和换行测试。[界面结果](../../build_qa/editor/live-languages.xml) · [报告结果](../../build_qa/editor/live-report.xml) · [缩放结果](../../build_qa/editor/live-native150.xml)

**运行入口**　构建时原编辑器可执行文件被占用，新版已构建到 `build_qa/jack-workspace/Release`。项目根目录的 `Start-GAMS.cmd` 会选择最新构建。

**未验证**　俄、日、韩译文尚未经过母语使用者逐条审校。

## 2026-12-01 · 主编译器配套纹理与实体定义

SDHLT 自动选择 `sdhlt.wad` 和 `sdhlt.fgd`，其他主工具组自动选择 `zhlt.wad` 和 `zhlt.fgd`。设置预览、应用、托管工具组切换和启动恢复共用同一查找规则。每个文件优先取工具包内的副本，缺少时到共享目录查找同名文件。

**实测**　MSVC 2022 Release 构建通过。9 项合成测试通过，覆盖全部六种工具组、工具包与共享目录同时存在或缺少配套文件、取消与应用、双向切换、重开编辑器、保留手动 FGD 以及按地图声明归档 WAD。[测试结果](../../build_qa/editor/compiler-resource-pairs.xml)

**未验证**　正式编译器构建真实地图。

## 2026-12-01 · 对象属性显示完整 FGD 字段

对象属性读取当前实体类及其基类的字段，并按键名匹配地图中已有的值。两种显示模式都列出全部字段；智能模式显示 FGD 标签和枚举选项名称。未填写的字段显示默认值或留空。更换实体类时会刷新默认字段，保留已有属性和窗口中的修改。

**实测**　6 项对象属性界面测试和 6 项 FGD 解析测试通过，其中 5 项界面测试也在 Windows 原生窗口复测。使用仅含 `classname` 和 `origin` 的合成灯实体，逐项核对内置 Counter-Strike FGD 的直接和继承字段。验证了默认亮度、默认标志位、大小写键名、换类、取消、确认及撤销。仅打开属性并确认，草稿修订号和 MAP 字节均保持原值。[界面测试](../../build_qa/editor/fgd-object-properties.xml) · [解析测试](../../build_qa/editor/fgd-catalog-properties.xml) · [原生截图](../../build_qa/editor/fgd-properties-preview/light-fgd-properties.png)

**运行入口**　原编辑器运行期间，新版构建在 `build_qa/jack-workspace/Release`。根目录的 `Start-GAMS.cmd` 自动选择最新构建。

**未验证**　未使用真实地图验证游戏内表现。

## 2026-12-01 · 点实体紫色方格

透视图和三个正交视图用深浅两种紫色画出默认点实体标记。透视图按方格实际覆盖的像素拾取，选中时描出红边。模型和精灵沿用各自的绘制路径。

**实测**　MSVC 2022 Release 构建和启动测试通过。4 项合成测试通过，覆盖灯实体在四视图中的格纹、四种透视绘制模式、方格边角拾取、模型及精灵。已核对 Windows 编辑器截图。[四视图截图](../../build_qa/editor/point-marker-preview/purple-point-marker.png) · [测试结果](../../build_qa/editor/purple-point-tests.xml)

**未验证**　未运行游戏或编译真实地图。

## 2026-12-01 · 点实体的三维紫色立方体

透视视图在点实体原点绘制边长 10 个地图单位的立方体。可见面使用三种紫色，选中时沿立体棱边描红。方块与场景共用深度缓冲和屏幕拾取，二维视图沿用中心方格。模型与精灵使用各自的渲染路径。

**实测**　MSVC 2022 Release 构建及启动测试通过。4 项合成测试通过，覆盖正视和斜视投影、四种透视绘制模式、点击侧面选中、墙体遮挡、远裁切平面穿过方块以及模型和精灵回归。已查看 Windows 原生四视图截图。[截图](../../build_qa/jack-workspace/cube-preview/purple-point-cube.png) · [测试](../../build_qa/jack-workspace/purple-cube-tests.xml)

**未验证**　未使用真实地图或启动游戏。

## 2026-12-01 · 可选的 Counter-Strike、SDHLT 和 ZHLT 简体中文 FGD

Counter-Strike 游戏配置新增 FGD 版本选择，默认原版。应用后，简体中文游戏 FGD 与原版共用精灵和模型目录，自定义 FGD 在列表中的顺序保留。编译器仍读取实际安装目录的定义，匹配到的类、字段和选项使用本地化文字。新版工具中独有的字段、选项和默认值按工具包原义读取。原始实体键和值可在对象属性中关闭「智能」后查看。

**实测**　与 Counter-Strike 0.8.0.0、VHLT v34 和 SDHLT v1.3.1 原始定义逐项对照。三份文件各有 1,656、125 和 136 处显示文字（含重复项），覆盖 120、12 和 14 种可放置实体。屏蔽显示文字后对比源文本，验证其余定义相同。MSVC 2022 Release 构建及启动测试通过。9 项桌面合成测试均通过，涵盖整套 CS 定义的继承和数据值、实际版本特有的编译器字段、选项和默认值、取消、应用、重开、恢复原版，以及中文界面查看实体后保留 MAP 字节。[测试结果](../../build_qa/fgd-zh/tests.xml) · [中文灯光属性截图](../../build_qa/fgd-zh/light-chinese-fgd.png)

**未验证**　未测试其他地图编辑器对 UTF-8 中文 FGD 的显示。三份文件保留上游注释及署名。

## 2026-12-01 · 二维视图显示机位与观看点

XY、XZ 和 YZ 视图将当前透视相机的机位画为蓝圈，观看点画为橙色十字，用虚线连接两者。视图外的位置用边缘箭头标明。相机工具拖动的终点设置观看距离，透视转向后观看点绕机位转动。定位所选物体时，观看点落在选择中心。普通工具沿用「2D视图 → 绘制相机」设置，新配置默认开启；使用相机工具时始终显示。

**实测**　MSVC 2022 Release 构建、启动测试和 4 项合成界面测试通过。分别在三个投影中拖放，按像素核对起点与终点，验证透视转向、开关、独立窗口相机、网格重绘和草稿修订号。已核对 Windows 实际截图。[截图](../../build_qa/editor/camera-guide/camera-and-look-point.png) · [测试结果](../../build_qa/editor/camera-guide/tests.xml)

**未验证**　未在真实地图或游戏中测试。

## 2026-12-01 发布 Windows x64 beta.5

**实测**　发布序号从公网的 3 提升到 5，覆盖本地 beta.4。服务器已签名发布，公网回读的 ZIP 为 104,397,349 字节，SHA-256 为 `10f3c21160feef63f1f441377bbd92de1489247f54d665949d900530d986c887`。客户端测试使用旧版更新模块，在临时配置中自动弹出提示并下载了同一摘要的 ZIP。重复自动检查保持安静，手动检查可重新打开。软件发布前后两组编译器公告相同。[公网校验](../../build_release/update-beta5/public-verification.log) · [客户端验证](../../build_release/update-beta5/client-final.log)

**实测**　解压并逐项核对了便携包的 580 个文件，检查了程序启动、合成 RMF 导入和 MCP 初始化。9 项更新模块测试和 4 项发布入口测试通过。受限 SSH 公钥实际完成本次上传，服务器拒绝了普通 shell 命令。[便携包验证](../../build_release/update-beta5/package.log) · [更新测试](../../build_release/update-beta5/updates.xml)

**未验证**　没有采集用户设备的更新接收或安装情况。

## 2026-12-03 · 移除桌面 AI 助手和教程目录

编辑器从「扩展 → MCP 服务」打开独立设置窗口。桌面版移除了模型登录、聊天、AI 建议、教程阅读器及下载入口，实体工作台仍支持本地诊断、手动修复和点实体组合。教程检索数据单独链接到 MCP，继续支持现有客户端的 read_tutorials 请求。「帮助」菜单通过系统默认浏览器打开 The303 和 TWHL。

**实测**　MSVC 2022 Release 在 build_qa/jack-workspace 构建成功。14 项专项界面测试通过，覆盖两个帮助链接的完整网址、MCP 服务窗口重开、HTTP 连接、手动编辑、多语言手册和切换地图时取消尚未完成的鼠标操作。stdio 测试用合成地图验证了地图检查、预览测速和教程查询。

**回归结果**　完整测试中的笔刷切割、笔刷粘贴坐标和表面纹理预览三项仍失败。在同一环境分别运行改动前后的可执行文件，复现了相同的三项失败。[专项界面测试](../../build_qa/jack-workspace/remove-assistant-ui.xml) · [旧版对照](../../build_qa/jack-workspace/editor-editor-comparison.xml) · [新版对照](../../build_qa/jack-workspace/jack-workspace-editor-comparison.xml)

**未验证**　链接测试在 Qt 将网址交给浏览器时截获请求，未检查外站页面加载。

## 2026-12-03 · 四视图地图子窗口

地图默认铺满编辑区。点击菜单栏右上角的还原按钮，四个视图一起进入带标题栏的子窗口。标题栏和边框支持移动、缩放和重新最大化。最小化或关闭子窗口后，可从「窗口 → 最大化 / 还原地图窗口」找回当前草稿。保存布局会记住还原时的位置和大小。

**实测**　MSVC 2022 Release 构建成功。四项合成地图测试在 Windows 窗口和 Qt 离屏模式下均通过。实测点击原生还原按钮、双击标题栏、保存与恢复布局，并检查四个视图、侧栏和消息栏的位置。切换地图后保留未保存标记，Ctrl+W 仍能分离实体。[Windows 测试](../../build_qa/editor/map-inner-window/windows/native.xml) · [最大化截图](../../build_qa/editor/map-inner-window/windows/map-window-maximized.png) · [还原截图](../../build_qa/editor/map-inner-window/windows/map-window-restored.png)

**回归结果**　桌面启动和 MCP stdio 通过。桌面工作流的 405 项测试中，391 项通过，11 项跳过，3 项失败。失败项与上一条开发记录相同，涉及笔刷切割、粘贴坐标和表面纹理预览。[回归结果](../../build_qa/editor/map-inner-window/regression.xml)

**未验证**　未使用真实地图或游戏验证。

## 2026-12-03 · 同一主窗口打开多张地图

Ctrl+N、Ctrl+O 和实体工作台的打开按钮都在同一编辑区创建地图子窗口。多选文件会逐张打开，重复选择已打开的文件会切换到原来的窗口。点击子窗口标题栏或在「窗口 → 已打开的地图」选择文件，菜单、工具栏和属性面板会跟随当前地图。关闭最后一张地图后留下一张空白地图，主窗口继续运行。

**实测**　在 Windows 原生 Qt 窗口中用合成地图验证了 Ctrl+N、Ctrl+O 多选、点击标题栏切换、重复打开定位、撤销、保存副本，以及 F9 的模拟编译快照。对导出文件和快照分别比较了当前地图与另一张地图的 SHA-256。关闭单张地图和退出整个程序时也验证了取消后保留草稿。[Windows 测试](../../build_qa/jack-workspace/map-workspace/windows/tests.xml) · [两张地图同窗截图](../../build_qa/jack-workspace/map-workspace/windows/two-map-windows.png)

**回归结果**　桌面启动与 MCP stdio 测试通过。406 项桌面测试中，392 项通过、11 项跳过，笔刷切割、粘贴坐标与表面纹理预览三项仍为此前已记录的失败。[回归结果](../../build_qa/jack-workspace/map-workspace/regression.xml)

**未验证**　未用真实地图、游戏或真实编译器测试。

## 2026-12-03 · 缺失纹理预览

带纹理的地图视图、表面特性和当前纹理缩略图用同一张 32 × 32 图像表示缺失纹理。左上和右下为品红色，另外两格为黑色，每格 16 × 16。编辑器沿用原面的纹理名和 UV 坐标。占位图只用于显示，补上原 WAD 后会重新读取真实像素和尺寸。

**实测**　Windows Release 构建成功。7 项材质与表面测试通过，逐像素核对了占位图的四个象限、三维视图中的重复贴图、缺失动画帧和加载 WAD 后的恢复。另有 2 项 Direct3D 11 和 OpenGL 缓存回归测试通过。[表面面板截图](../../build_qa/jack-workspace/missing-texture/surface-panel.png) · [材质测试](../../build_qa/jack-workspace/missing-texture/native.xml) · [渲染缓存测试](../../build_qa/jack-workspace/missing-texture/gpu.xml)

**回归结果**　桌面启动与 MCP stdio 测试通过。修复了恢复最小化地图窗口时偶尔停在普通大小的问题，两项窗口测试连续三轮通过。完整桌面测试 394 项通过、11 项跳过，另有此前记录的笔刷切割、粘贴坐标和表面纹理预览三项失败。[回归结果](../../build_qa/jack-workspace/missing-texture/regression.xml)

**未验证**　未使用真实地图或游戏验证。


## 2026-12-04 编译问题定位

底部消息、编译工作台问题列表和历史阶段日志共用定位入口。日志记录的 MAP 哈希用于核对打开的草稿。经过几何生成器处理的构建以最终编译输入为准。用原有的 Ctrl+Shift+G 可以查从 0 开始的实体和固体编号，也可以粘贴坐标。在地图视图中 Ctrl+V 优先粘贴已复制的地图对象，剪贴板中只有坐标或一行报错时会定位。

单独显示使用临时视图，退出时恢复原有可见性。坐标查询按到包围盒的距离显示最多 12 个候选，用户选定后才可删除。没有网格的固体仍保留源实体及固体编号、行号和原文。能读到部分面的坐标时，会明确标记为估算。缺少可信边界时可以查看原文，编辑器会拒绝替换或删除。

**实测**　Windows Release 构建通过。6 项定位相关测试覆盖了双击日志、地图视图 Ctrl+V、手动定位、隐藏固体、坏固体源文本修复、删除与逐字节撤销；旧编号与当前草稿不匹配时不会误选。桌面启动与 MCP stdio 两项冒烟测试通过。[Windows 定位测试](../../build_qa/editor/compiler-location/native.xml) · [坏固体定位截图](../../build_qa/editor/compiler-location/compiler-error-broken-brush.png)

**回归**　桌面套件 398 项通过、11 项跳过。笔刷切割、对象粘贴位置与表面纹理预览三项失败，与本次修改前记录的失败用例一致。[桌面回归结果](../../build_qa/editor/compiler-location/regression.xml)

**未验证**　未使用真实地图或运行游戏。仅有坐标时，候选距离根据包围盒计算，无法确认哪个固体引发错误。


## 2026-12-04 框选贴图、实体组合与对象属性

从选择工具切到纹理应用模式时，四视图中的固体选区展开为全部面。合成用例用二维框选两个方块，确认 12 个面一起应用并可一次撤销。仅仅切换工具再返回会保留原有的逐面选择。关闭面遮罩后，GPU 继续绘制所选面的纹理，深度测试后的坐标标记单独叠加。用例逐像素检查切换选面后，先前暂存的纹理预览仍然一致。

多块固体绑定为实体时，共用一个新的组合编号。组合记录、归属、面参数、撤销和重做在同一次草稿修改中处理。合成山体转成 func_wall 后，仍能重新打开山脊、调整高度并保持组合。对象属性的智能模式读取当前实体类继承的 FGD choices，列表显示选项名称，确认时写入原始 MAP 值。原有自定义值也可以保留。

二维选择按轮廓或中心叉命中。笔刷切割的回归用例现在点击可见边，验证多选时切割禁用、单选时切割生效以及撤销还原。粘贴用例复现了选中固体后属性区增高导致视图中心偏移，实测原来顶视图高度从 288 变为 314 像素。属性区现在可以独立滚动，用例同时核对视图尺寸和粘贴后的世界坐标。

**实测**　9 项专项测试通过。另在 Windows 原生界面运行 18 项交互及 Direct3D 11、OpenGL 测试，全部通过。[专项结果](../../build_qa/editor/brush-workflow/focused-final.log) · [原生界面和渲染结果](../../build_qa/editor/brush-workflow/native.xml)

**完整回归**　重新运行当前配置全部五组 CTest，五组通过，零失败。桌面用例 403 项通过、11 项跳过，核心与编译流水线 209 项通过、3 项跳过。山脊删除用例先缩小立面视图，让 84 单位高的控制点可见，再核对删除、相邻高度及撤销。验证使用合成地图，未在真实地图上操作。[完整测试结果](../../build_qa/editor/brush-workflow/full-final.xml)

## 2026-12-04 桌面测试跳过项复核

**实测**　从上次完整回归日志取出原先跳过的 11 项，在 Windows 原生桌面重新运行。6 项硬件 OpenGL、3 项使用本机 VHLT 的 F9 合成地图编译以及 1 项在线更新窗口检查通过。人质救援用例从 Half-Life 配置切换到 Counter-Strike，核对游戏 FGD，再检查四个编译阶段和生成的 BSP 中的实体、光照、可见性与嵌入纹理。用例原先会重复选择已激活的配置，并将工具链附带的 FGD 一起计入游戏 FGD。在线更新窗口有一次在 45 秒内未出现，重跑同一组后通过。[11 项最终结果](../../build_qa/editor/skipped-desktop-20261204/recheck-final.xml) · [更新窗口超时记录](../../build_qa/editor/skipped-desktop-20261204/recheck.xml)

**未验证**　本机未找到 Godot 可执行文件，独立 Godot 预览窗口用例跳过。

## 2026-12-04 属性值下拉与固体生成等待

「对象属性」按每一行的 FGD 定义创建选项框。「渲染特效」和「渲染模式」在各自的值单元格内展开。对话框保留自定义 MAP 值，选择标签后将对应的原始值暂存到该行，确认时应用。

生成基本几何、自由画线、山脊、图案以及转换固体归属时，工作线程从当前草稿的独立副本计算修改和可绘制的几何。界面在等待时继续处理绘制与定时事件，较慢的计算显示操作名和取消按钮。提交校验文档与版本，复用算好的几何。模型和精灵在一次刷新中复用同一引用的查找结果，下一次刷新可以发现后来补齐的文件。

**实测**　在 Windows 原生窗口用鼠标展开值单元格、选中 Additive，分别确认和取消。含 8,000 块固体的合成地图中，生成一块固体用时 256 ms，把 8,001 块一起转成实体用时 348 ms。两项操作提交前均处理了界面定时事件。另验证了取消转换保留草稿、撤销还原原文，以及过期草稿无法提交。3,000 个实体引用同一模型，六个合成资源目录中重复查找的单次刷新，从文件缺失时的 3,584 ms、文件存在时的 4,156 ms，分别降至 5 ms、14 ms。[专项结果](../../build_qa/editor/props-response/focused.xml) · [模型查找改动前](../../build_qa/editor/props-response/before.xml)

**未验证**　反馈用户的原图、机器及其具体等待时长。

**回归**　完整桌面测试共 418 项。首次 CTest 在并行构建期间达到 180 秒上限。直接重跑完整桌面程序耗时 171.6 秒，407 项通过、11 项因环境跳过。再用 Windows 原生窗口和本机 VHLT 补测这 11 项，10 项通过，剩余 1 项缺少 Godot。签名更新源、核心与编译流水线、MCP stdio 均通过。启动脚本选中的新版 Release 程序也通过启动检查。[完整桌面测试](../../build_qa/editor/props-response/desktop-final.xml) · [原生补测](../../build_qa/editor/props-response/native-extra.xml) · [核心与 MCP 回归](../../build_qa/editor/props-response/core.xml)

## 2026-12-04 当前纹理下拉列表

表面特性的「当前纹理」使用 22 × 22 逻辑像素的图标。打开时先按当前文档的使用记录排列，再从第一行显示，保留正在编辑的纹理名和所选 WAD。下方大图使用原有预览尺寸。

**实测**　Windows 原生界面 19 项材质与表面测试通过。回归用例将当前项放在列表末尾，限制弹出高度以产生滚动条，检查顶部行、图标尺寸、实际行高与当前值。另从新便携包的独立解压目录完成原生窗口启动检查。[纹理测试结果](../../build_qa/editor/texture-dropdown/native.xml)

## 2026-12-04 实体标志三列显示

「对象属性 → 标志」的低 24 位按三列、每列八项显示。FGD 已命名的位使用游戏标签，未命名的位保留空框，悬停可查看位值。较高的已用位、FGD 定义的高位和组合选项列在下方。确认时按勾选结果写入草稿。对于原先没有 spawnflags 的实体，勾选再取消同一位会保留原文。

**实测**　Windows 原生窗口 6 项对象属性测试通过。覆盖列的位置和顺序、FGD 默认值、无 FGD 名称的空框、已设置的第 32 位，以及确认、取消和撤销。便携包通过完整性检查和解压后的启动检查。[实际界面](../../build_qa/editor/entity-flags/entity-flags.png) · [测试结果](../../build_qa/editor/entity-flags/native.xml)

## 2026-12-04 F9 专家模式命令表

按 J.A.C.K. 运行地图窗口排列命令属性、命令列表及右侧操作按钮。输入开关或插入地图变量时，选中行立即更新。取消勾选可跳过阶段，删除后可通过「新建」加回。命令顺序、参数和移出的阶段随自建方案保存。地图输入由工具适配器在参数末尾传入一次。

**实测**　MSVC 2022 Release 构建通过。16 项窗口和流程测试、11 项编译器适配测试通过，使用临时配置和合成数据。覆盖插入与替换参数、删除和恢复命令、保存和取消、VIS/LIGHT 排序，以及从 F9 配置传到合成工具的参数。[实际窗口](../../build_qa/editor/jack-command-list/command-parameters.png) · [界面测试](../../build_qa/editor/jack-command-list/ui.xml) · [适配器测试](../../build_qa/editor/jack-command-list/adapter.xml)

**未验证**　真实地图、实际 GoldSrc 编译器和游戏启动。

### 0.1.0-beta.7 软件更新发布

GitHub 分发包提供 Windows x86 与 x64。x86 从 Qt Base 6.8.1 原版源码使用 MSVC 2022 构建，CPU 基线为 i386 架构加 SSE2。地图导入器和 MCP HTTP 辅助程序使用 .NET 8 的 win-x86 自包含运行时。x86 客户端会提示从项目发布页获取更新；现有软件更新清单指向 x64。

**实测**　Windows 10 22H2 x64（19045），Ryzen 5 5600X、32 GB 内存。x86 包内 542 个 EXE/DLL 的 PE 机器类型均为 i386；完整解压后在 WoW64 启动窗口、导入合成 RMF 并验证 MCP 初始化。9 项 x86 更新测试和 13 项编译选项测试通过。x64 使用已发布的 beta.7 原包，空窗口启动抽样峰值约 279 MiB。[x86 打包验证](../../build_release/beta7-x86/package.log) · [x86 窗口测试](../../build_release/beta7-x86/editor.xml)

**估算与未验证**　小地图参考配置为双核、4 GB 系统内存。尚未在低配设备或原生 32 位 Windows 验证最低配置。

2026-12-04 将上述桌面版本以序号 7 发布到现有更新服务。实测从便携包完整解压后的 Windows 原生启动、合成 RMF 导入和 MCP 初始化，9 项更新测试通过。从公开入口按客户端内置公钥验证签名，再完整下载 ZIP，长度和 SHA-256 均与本地发布包一致。用户实际安装数量未验证。[打包结果](../../build_release/update-beta7/package.log) · [更新测试](../../build_release/update-beta7/updates.xml) · [公网校验](../../build_release/update-beta7/public-verification-direct.log)

移除了地图工具栏的「保形合并」命令及其操作统计项。工具栏回归用例检查该动作已移除，并用两个相邻固体验证普通凸合并和撤销。


## 2026-12-06 · GoldSrc 3D 对照测试版

通过独立 CMake 选项 `GAMS_VIEWPORT_LAB` 启用实验入口，沿用 GAMS 的视口投影、刷体数据、实体索引和表面属性编辑器。检查编译后世界模型时，从 BSP v30 的节点定位当前叶子，解码 VIS 并对 marksurfaces 去重。源码为项目内独立实现。

**实测**　MSVC 2022 x64 Release。SDHLT 对合成房间完成四阶段编译，生成 15 个门户。示例初始机位位于叶子 6，PVS 包含 7 个叶子和 29 个候选世界面。13 项专项及表面回归测试通过，其中 4 项在 Windows 原生 Qt 平台再次通过。解压包的编辑器与合成示例入口均通过启动检查。

**未验证**　真实地图、大图交互帧时和 CS 客户端 FPS。本次只运行合成样例。使用方法见 [3D 对照测试版](../qa/viewport-lab.md)。

## 2026-12-08 · 3D 视图数值输入

剪裁距离、模型渲染距离、相机 FOV、鼠标灵敏度、前进速度和加速时间都可用键盘输入，也可拖动滑块。输入框与滑块使用相同的取值范围并实时同步。编辑暂存在配置窗口，点「应用」或「确定」时写入原有设置项。

**实测**　MSVC 2022 Release 构建的 5 项配置测试在 Windows 原生 Qt 和离屏环境各通过一次。专项用例覆盖六项数值的键盘输入、滑块同步、距离下限和上限、应用、取消和重新打开，以及 FOV 的角度符号和保存。新版桌面程序通过启动检查。[Windows 测试结果](../../build_qa/editor/configuration-numeric-input-windows.xml) · [离屏测试结果](../../build_qa/editor/configuration-numeric-input-offscreen.xml)

**未验证**　真实地图中的视图效果。

## 2026-12-08 · 3D 窗口直绘与按需点选

普通透视窗口和 F5 的 OpenGL 路径使用 Qt 窗口的 OpenGL 上下文。显卡把不透明墙面、动态天空、模型和实体方块画到帧缓冲，再把颜色复制到窗口帧缓冲。导航直接请求这个窗口重绘。点击时从最近一帧的编号附件读取鼠标下的一个像素。精灵、半透明几何和选面标记等涉及软件合成时，使用原有的颜色和深度合成路径，点击时按上一帧的视角和动画时间单独计算目标像素。显式选择 Direct3D 11 也保留混合绘制。静态墙面缓存默认开启，已保存的开关继续生效。

**实测**　Windows 原生 Qt、MSVC 2022 x64 Release、RTX 5070、OpenGL。生成 24 × 24 个方柱，用同一个 MAP 和编辑器的取景命令固定相机。视口为 483 × 252，关闭限帧和纹理动画。每组启动两次，每次先预热 30 帧，再连续测三轮，每轮强制重绘 240 帧。六次启动按表中顺序跑一遍，再倒序跑一遍。下表取六轮单帧平均耗时的中位数，用其倒数计算应用重绘 FPS。新版每轮均收到 240 次窗口画布绘制事件，并确认采用显卡直绘。[逐轮数据](../../build_qa/direct-view/release-samples.csv)

| 固定机位的绘制方式 | 毫秒／帧 | 应用重绘 FPS | 六轮 FPS 范围 |
| --- | ---: | ---: | ---: |
| 改前 OpenGL，默认关闭静态缓存 | 1.603 | 624 | 616–631 |
| 新版 OpenGL 直绘，关闭静态缓存 | 1.557 | 642 | 616–655 |
| 新版 OpenGL 直绘，开启静态缓存 | 0.537 | 1,863 | 1,523–1,915 |

只启用直绘时，改前改后的取样图逐像素一致。开启缓存后，在 121,716 个像素中有 11 个颜色不同。这个场景的大部分提速来自重复使用墙面顶点。31 项 Windows 原生测试通过，覆盖显卡编号、前后遮挡、点选透明孔洞、天空、切换视口和渲染器。离屏平台通过 22 项，跳过的 9 项均已在原生平台通过。新版通过原生与离屏启动检查。[改前画面](../../build_qa/direct-view/release-before.png) · [新版画面](../../build_qa/direct-view/release-cached.png) · [原生测试](../../build_qa/direct-view/final-windows.xml)

**复现**　用 `python tests/fixtures/viewport_grid.py build_qa/viewport-grid.map` 生成样例，将其绝对路径写入环境变量 `GAMS_SYNTHETIC_VIEW_BENCHMARK`，在 Windows 原生 Qt 平台运行 `gams_ui_tests --gtest_filter=EditorLayoutTest.FixedCameraViewportBenchmark`。`GAMS_BENCH_STATIC` 设为 0 或 1 可分别复测两种新版配置。样例 SHA-256 为 `7ecb9912d23fdb545f95ad9834c8875e9b929f8d63be220437d2fc62e59e82cc`。[样例生成器](../../tests/fixtures/viewport_grid.py)

**未验证**　上述吞吐量未测显示器实际呈现频率，未与 bspguy 在同机位对跑，也未测真实 `arte_drift` 地图或游戏内帧率。

## 2026-12-10 · 实体特效颜色调色板

对象属性的 `rendercolor` 行新增色块按钮。调色板从当前 RGB 值起步，提供预设色、颜色预览以及 RGB 和十六进制输入。原值可直接编辑，色块随数值更新。选色后将三个 0–255 的整数暂存到该行，对象属性确认后才应用到地图草稿。

**实测**　MSVC 2022 x64 Release 构建成功。11 项界面测试在 Windows 原生 Qt 和离屏模式各通过一次。专项用例使用合成 `cycler` 实体，检查 FGD 默认色、手动输入、色块同步、两层取消、确认和撤销。对象属性和调色板的原生窗口均已截图。[对象属性](../../build_qa/editor/rendercolor-screens/rendercolor-property.png) · [调色板](../../build_qa/editor/rendercolor-screens/rendercolor-palette.png) · [原生测试](../../build_qa/editor/rendercolor-windows.xml) · [离屏测试](../../build_qa/editor/rendercolor-offscreen.xml)

**未验证**　真实地图与游戏内渲染效果。

## 2026-12-10 · 简化特效颜色调色板

调色板改为紧凑窗口，保留选色区、色相条、预览色块和十六进制输入。选色区支持鼠标和方向键，十六进制输入接受带或不带 `#` 的六位色值。RGB 数字继续在原属性行中编辑。

**实测**　MSVC 2022 x64 Release 构建及启动检查通过。11 项界面测试在 Windows 原生 Qt 和离屏模式各通过一次。合成 `cycler` 用例覆盖鼠标选色、键盘微调、十六进制输入及非法值、手动 RGB 编辑、确认、取消和撤销。[新版调色板](../../build_qa/editor/rendercolor-compact-screens/rendercolor-palette.png) · [原生测试](../../build_qa/editor/rendercolor-compact-windows.xml) · [离屏测试](../../build_qa/editor/rendercolor-compact-offscreen.xml)

**未验证**　真实地图与游戏内渲染效果。

## 2026-12-10 · 调色板改用 RGB 输入

调色板下方并排显示 R、G、B 三个整数输入框，每项范围为 0–255。修改数值会同步色区位置、色相条和预览色块，图形选色也会回填三个输入框。预览和输入使用同一组 8 位颜色值。

**实测**　MSVC 2022 x64 Release 构建及独立可执行文件启动检查通过。11 项界面测试在 Windows 原生 Qt 和离屏模式各通过一次。合成 `cycler` 用例覆盖 RGB 键盘输入、图形选色、预览同步、草稿确认、取消和撤销。[RGB 调色板](../../build_qa/editor/rendercolor-rgb-screens/rendercolor-palette.png) · [原生测试](../../build_qa/editor/rendercolor-rgb-windows.xml) · [离屏测试](../../build_qa/editor/rendercolor-rgb-offscreen.xml)

已用标准 `gams` 目标重新构建主程序。运行 `Start-GAMS.cmd --smoke-test` 时，实际启动 `build_qa/editor/Release/gams.exe`，进程退出码为 0。主程序包含 R、G、B 三个输入控件。[主程序构建日志](../../build_qa/editor/rendercolor-rgb-main-build.log)

**未验证**　真实地图与游戏内渲染效果。

## 2026-12-10 · 修复首次拖动色相条时的 RGB 更新

纯黑没有可见的色相。从纯黑拖动色相条时，调色板会立即选中该色相的鲜色，并同步 RGB 数字和预览。由灰色开始时保留原亮度，由已有颜色开始时保留亮度和饱和度。

**实测**　合成 `cycler` 用例从 `0 0 0` 打开调色板，模拟按下并拖动滑块，确认松开鼠标前 RGB 和预览已经更新。11 项界面测试在 Windows 原生 Qt 和离屏模式各通过一次。MSVC 2022 Release 主程序通过 `Start-GAMS.cmd --smoke-test` 启动检查。[原生测试](../../build_qa/editor/rendercolor-first-drag-windows.xml) · [离屏测试](../../build_qa/editor/rendercolor-first-drag-offscreen.xml)

**未验证**　真实地图与游戏内渲染效果。

## 2026-12-10 · 色相条点击即定位

左键按下色相条时，滑块立即定位到点击处，RGB 和预览色块同步更新。也可以继续拖动滑块调整颜色。

**实测**　用合成 `cycler` 验证了点击色相条中央和两端、松开鼠标前 RGB 与预览同步，以及滑块拖动。11 项界面测试在 Windows 原生 Qt 和离屏模式各通过一次。MSVC 2022 Release 主程序通过 `Start-GAMS.cmd --smoke-test` 启动检查。[原生测试](../../build_qa/editor/rendercolor-hue-click-windows.xml) · [离屏测试](../../build_qa/editor/rendercolor-hue-click-offscreen.xml)

**未验证**　真实地图与游戏内渲染效果。

## 2026-12-10 · 传送目的地标记与朝向

`info_teleport_destination` 在对象编辑视图中显示为绿色小方块。箭头用 `angles` 的俯仰和偏航计算，在透视图中参与墙面遮挡，在二维视图中沿对应平面投影。选中时方块沿用红色轮廓。缺少 `angles` 时读取 `angle`，两项都缺失时箭头指向正 X。

**实测**　用合成 MAP 验证了简体中文 FGD 下的四视图标记、修改角度后的箭头、墙面遮挡和透视点选。Windows 原生运行通过 10 项测试，含 OpenGL 直绘和 Direct3D 11 回归。离屏通过 8 项，跳过的 2 项 OpenGL 测试已在原生环境通过。MSVC 2022 Release 主程序通过 `Start-GAMS.cmd --smoke-test`。[四视图截图](../../build_qa/editor/teleport-marker-screens/teleport-destination-marker.png) · [原生测试](../../build_qa/editor/teleport-marker-windows.xml) · [离屏测试](../../build_qa/editor/teleport-marker-offscreen.xml)

**未验证**　真实地图和游戏内传送表现。

## 2026-12-10 · 统一碰撞和显示开关的中文用词

简体中文 Counter-Strike FGD 把 `zhlt_noclip` 显示为「可穿过」。该字段和 `zhlt_invisible` 的开关标签使用「是」「否」。18 处字段定义的键名、默认值和选项原值保持一致。

**实测**　合成 `func_wall` 的属性窗口显示新标签，选择「是」仍写入原值 `1`，撤销可以恢复原稿。Windows 原生和离屏模式各通过 7 项相关测试。主程序通过 `Start-GAMS.cmd --smoke-test`。[对象属性截图](../../build_qa/editor/chinese-wall-switches-screens/chinese-wall-switches.png) · [原生测试](../../build_qa/editor/chinese-wall-switches-windows.xml) · [离屏测试](../../build_qa/editor/chinese-wall-switches-offscreen.xml)

「估算编译时间」的 `estimate` 开关也使用「是」「否」，原值仍为 `1` 和空值。内置中文资源中保留人质动画第 59、60 项的「点头」「摇头」。

**实测**　从内置 FGD 读取并核对了两项开关选项和两个动画名称。Windows 原生和离屏模式各通过 8 项相关测试，更新后的主程序通过 `Start-GAMS.cmd --smoke-test`。[原生测试](../../build_qa/editor/chinese-switch-labels-windows.xml) · [离屏测试](../../build_qa/editor/chinese-switch-labels-offscreen.xml)

检查了内置 Counter-Strike、SDHLT、ZHLT 三份简体中文 FGD。将「新关卡单元」「给予远跳模块」「详细编译日志」「自动检测 WAD」「彩色 RAD 调试光照」的二元开关统一为「是」「否」。保留原动画名称和模式、类型选项。

**实测**　逐项对比了 172 处下拉选项定义的原值与默认值，并核对所有动画序列。Windows 原生和离屏模式各通过 8 项相关测试，主程序通过 `Start-GAMS.cmd --smoke-test`。[原生测试](../../build_qa/editor/chinese-binary-switches-windows.xml) · [离屏测试](../../build_qa/editor/chinese-binary-switches-offscreen.xml)

## 2026-12-10 · 按 FGD 显示实体朝向

当前 FGD 为实体类声明 `angles` 或 `angle`（含继承字段）时，透视图和有对应方向投影的二维视图会画出箭头。传送目的地始终用绿色小方块表示，符合条件时持续显示箭头。其他实体在选中时显示，每个固体实体从其可见固体的包围盒中心画一支箭头。方向优先读取实体的角度值，缺失时读取 FGD 默认值。支持旧式 `angle` 中的 `-1` 向上和 `-2` 向下。

**实测**　用合成 MAP 和 FGD 覆盖继承、默认值、旧式角度、未声明角度字段、以及切换 FGD 后的箭头刷新。合成 `func_door` 在侧视图和透视图中显示向下的箭头，取消选择后消失。MSVC 2022 x64 Release 构建完成。Windows 原生通过 11 项相关界面测试，离屏通过 10 项，跳过的 OpenGL 用例已在原生环境通过。新版主程序通过 `Start-GAMS.cmd --smoke-test`。[透视图截图](../../build_qa/editor/fgd-direction-screens/fgd-selected-door-perspective.png) · [原生测试](../../build_qa/editor/fgd-direction-windows.xml) · [离屏测试](../../build_qa/editor/fgd-direction-offscreen.xml)

推送前，将朝向改动应用到 GitHub `main` 的源码并单独构建。Windows 原生和离屏模式各通过 12 项相关测试，主程序通过启动检查。[原生测试](../../build_qa/fgd-direction-publish/windows.xml) · [离屏测试](../../build_qa/fgd-direction-publish/offscreen.xml)

**未验证**　真实地图中的显示效果。

## 2026-12-10 · 关闭最后一张地图

菜单栏右上角的小叉关闭当前地图。原先关闭最后一张会立即补建一张未命名地图，每点一次编号就增加。现在保存最后一张的视图布局，释放地图窗口，由主窗口保留空白工作区和「文件」菜单。

**实测**　在 Windows 原生 Qt 窗口里三次点击最大化地图的小叉，每次都确认地图数归零、子窗口按钮消失、主窗口仍在。两次从空白工作区继续操作，分别用 Ctrl+N 新建，以及用 Ctrl+O 先取消再打开合成地图。另验证了多地图切换和未保存草稿的关闭提示。7 项相关界面测试及 Release 主程序启动检查通过。[界面测试结果](../../build_qa/editor/map-window-close-tests.xml)

**未验证**　真实地图。

## 2026-12-10 · 主程序 3D 视口固定使用 Vulkan

普通透视窗口和 F5 共用 Vulkan。主程序忽略旧版渲染器偏好，扩展菜单移除渲染器切换项。OpenGL 画布和 Windows 的 D3D11 墙面渲染器仅在启用 `GAMS_VIEWPORT_LAB` 的对照版中编译。Vulkan 初始化或绘制失败时，由 CPU 绘制当前视口。

**实测**　在 Windows 原生 Qt 窗口打开合成房间，分别写入五种旧设置。每次普通透视窗口和 F5 都报告 Vulkan 与 NVIDIA GeForce RTX 5070。14 项相关测试及 Release 主程序启动检查通过。用无 Vulkan 入口的库模拟加载失败，两个视图都报告软件绘制。主程序 EXE 的直接 DLL 导入表已核对。[原生测试及绘制设备](../../build_qa/editor/vulkan-only-native.xml) · [加载失败测试](../../build_qa/editor/vulkan-only-no-loader.xml) · [主程序导入表](../../build_qa/editor/vulkan-only-imports.txt)

**未验证**　本次未载入真实地图，也未重新测量帧率。

## 2026-12-11 · 3D 选区旋转与聚光灯朝向

透视视图在按 R 或选择右键旋转命令后才接收轴环操作。鼠标使用系统拖动阈值，键入角度和拖环共用同一个选区和支点。预览保存在视口内，确认时点实体一次写入方向字段，固体复用组件变换和纹理锁。切换选区、草稿、工具或视图时丢弃待确认的旋转。聚光灯瞄准复用视口表面拾取，保留已有目标绑定。

**验证范围**　Windows 原生 Qt、MSVC 2022 Release、合成 MAP。覆盖三轴拖动、轻触、Esc、输入角度、多选支点、聚光灯瞄准与撤销。测试记录包含主视口实际使用的 Vulkan 设备。[合成地图界面测试结果](../../build_qa/editor/3d-rotation-tests.xml)

**未验证**　真实地图和游戏内表现。

## 2026-12-11 · 绿色目标连线

工具栏「显示实体目标连线」在透视、顶视、正视和侧视窗口显示亮绿色实线。透视窗口先按相机的近、远裁剪面裁切线段，再把每个连线像素与当前场景的深度比较。三维线框模式单独记录表面的遮挡深度。二维窗口直接投影完整连线。

**实测**　在合成地图中用 `trigger_relay` 指向 `info_target`，依次关闭、开启、关闭链环按钮，检查四个视图中连线中段的绿色像素以及草稿修订号。Windows 原生 Qt 下三项相关测试通过，主视口报告 Vulkan。[四视图截图](../../build_qa/editor/target-links-qa/green-target-links.png) · [测试结果](../../build_qa/editor/target-links-qa/results.xml)

**遮挡验证**　合成墙体分别遮住整条连线、连线中段，以及斜穿墙面的后半段。测试读取画面像素，覆盖 Vulkan 纹理与光照模式和三维线框模式。[遮挡测试记录](../../build_qa/editor/target-link-depth-qa/results.xml)

**未验证**　真实地图。

## 2026-12-11 · 移动视角时保持纹理清晰

原先一次完整绘制超过 25 毫秒后，编辑器会在移动镜头时把画面限制在 480 × 360 以内，并暂停 2×2 超采样。现在转头、前进和后退沿用静止时的分辨率与超采样设置。节能模式仍按同一较低分辨率绘制。鼠标选面也使用当前采样尺寸。

**实测**　在 Windows 原生 Qt 视口使用 RTX 5070 和 Vulkan，给合成房间贴上带细线的 `GAMS_RELAY` 面板纹理。在一次绘制中加入 45 毫秒延迟，然后靠近、后退或右键转头，比对移动后第一张视口截图与同一机位停留 220 毫秒后的截图。三种动作分别搭配节能和抗锯齿的四种开关组合。修复前 12 组中有 9 组画面不同，修复后 12 组全部逐像素一致。关闭节能和抗锯齿时，720 × 400 视口靠近墙面后，旧版有 39,573 个像素在停下时改变。新版移动帧与旧版静止帧相差 0 个像素。[旧版移动截图](../../build_qa/motion-clarity/before/moving.png) · [新版移动截图](../../build_qa/motion-clarity/after/moving.png) · [20 项回归结果](../../build_qa/motion-clarity/after.xml)

**未验证**　录像中原地图的实际帧率和其他显卡上的表现。

## 2026-12-11 · 光照预览的透明面并行合成

Vulkan 画完不透明表面后，编辑器按深度合成透明面。在传统光照与光追预览中，每批透明三角形现在保留所用面的光照采样数据，最多持有 128 张光照贴图。后续查询替换缓存时，当前批次仍能读取原来的采样。绘制线程各自处理独立的行，沿用原有的像素计算与透明面顺序。遇到需要立即绘制的精灵或模型，先完成已排队的三角形。

**实测**　合成地图比较逐面绘制与分行并行绘制，覆盖有光照和无光照的重叠透明面，并核对最终颜色与点实体拾取编号。22 项相关回归通过。在 `arte_drift.map` 副本的固定路线中，传统光照模式三种动作的帧率均超过原先临时降分辨率时的水平。[回归记录](../../build_qa/arte-motion-opt/regressions.xml) · [同路线帧率与清晰度](../qa/jack-viewport-fluidity.md#带光照的透明表面绘制优化)

## 2026-12-11 · 完整读取原版 drift.mdl

Studio MDL 读取器的累计纹理预算从 16,000,000 调整到 16,777,216 个索引像素，恰好容纳 64 张 512 × 512 的贴图。原包和 QA 副本中的模型 SHA-256 相同。发布版使用的读取器解出了全部 64 张贴图及 4,272 个三角形，模型浏览器也成功打开了同一哈希的文件。合成用例覆盖恰好达到上限、超出一个像素两种情况，MDL 读取及浏览器回归共九项通过。[模型检查记录](../../build_qa/arte-ray-full-2000/model.log) · [测试结果](../../build_qa/arte-ray-full-2000/mdl-tests.xml)

## 2026-12-11 · 转头时保留可见的模型表面

旧的透视绘制先检查模型原点的相机深度。大型模型的原点越过近裁剪面时，尚在视野内的三角形也会消失。现在模型显示距离仍按实体原点计算，距离范围内的模型按三角形裁剪。软件绘制与 Vulkan 使用相同的可见性规则。

固定姿势的不透明模型现在可以跨帧复用本地坐标顶点及材质批次。每个视口为这部分数据保留最多 16 MiB。Vulkan 顶点缓冲仍可容纳时，只上传有变化的尾段。扩容时完整上传。相机矩阵、选中色和拾取编号仍逐次提交。动画姿势继续逐帧计算，纹理缓存清理或过滤变化时同步丢弃对应几何。合成用例覆盖原点在相机背后的可见模型、静止与动画姿势切换、远裁剪、软件绘制和 Vulkan，相关 19 项回归通过。[回归记录](../../build_qa/arte-ray-turn/regressions.xml)

## 2026-12-12 · F5 行走帧间隔和 FPS 显示

F5 按玩家身体从起点到终点扫过的范围筛选碰撞物体，候选笔刷继续使用原有的平面检测。进出行走时复用当前 Vulkan 绘制器和已上传的纹理，每帧只处理新排队的纹理上传。关闭限帧时，根据下一次 10 毫秒移动步进的到期时间唤醒预览。开启限帧或节能模式时，继续按设置安排绘制。右上角每半秒统计成功生成的新画面，重复显示上一帧不会增加计数。

**碰撞实测**　在合成地板和薄墙外增加 4,096 个笔刷，重复同一段往返、跳跃路线。1,200 步的计算耗时由 146.9–147.5 毫秒降到 11.2–12.1 毫秒，逐步核对的位置完全相同。该计时只包含移动模拟。[优化前](../../build_qa/f5-motion-fps/collision-before-1.xml) · [优化后](../../build_qa/f5-motion-fps/collision-after-1.xml)

**行走实测**　在 Windows、RTX 5070、Vulkan 的 Release 构建上，将合成房间与 576 个网格笔刷合成一张 582 笔刷地图，加载测试用 `grid.wad`。关闭限帧，从出生点行走，每 320 毫秒切换 W/S，每轮持续 3.8 秒。略过最初 400 毫秒，统计玩家位置有变化的视口绘制间隔。新旧版本各测三轮。

| 指标 | 修改前 | 修改后 |
| --- | --- | --- |
| 行走时的平均 FPS | 62.49–62.51 | 100.00–100.01 |
| 帧间隔 P95 | 16.37–16.96 毫秒 | 10.88–10.98 毫秒 |
| 从按 F5 到处理完首轮窗口事件 | 241–317 毫秒 | 6.8–7.6 毫秒 |

右上角读数为 100 FPS。88 项相关回归通过，包括限帧 10 FPS、静止读数归零、重新进入、移动轨迹、门和 Vulkan 画面。实测覆盖编辑器生成画面的时间。真实地图、其他显卡和显示器实际呈现时间尚未验证。[旧版采样](../../build_qa/f5-motion-fps/textured-before.log) · [新版采样](../../build_qa/f5-motion-fps/textured-after.log) · [FPS 截图](../../build_qa/f5-motion-fps/textured-after.png) · [回归记录](../../build_qa/f5-motion-fps/final-tests.xml)

## 2026-12-12 · 编号分组与区域编辑

四个编号复用 MAP 草稿中的可见组成员记录。二维框选收集固体、实体笔刷和原点落在框内的点实体。Ctrl+Shift+数字新建或追加，Ctrl+数字选回并临时只显示该组，Ctrl+0 恢复先前的显示设置。切组不增加草稿修订。选择刚创建的组外对象时，会退出隔离，便于直接指定它的编号。勾选「仅编译可见对象」时沿用当前视图的过滤条件。F5 行走仍载入完整的预览场景。

**实测**　在 Windows 原生 Qt 界面框选两个合成房间，核对墙体、门与点实体的成员记录、跨组切换、追加后撤销、重新读取 MAP 以及原有隐藏设置。组 4 使用独立的窗口快捷键测试，覆盖空编号时均分四视图、建组后按键调组，以及只显示点实体时进入和退出 F5。39 项相关回归通过，包含 Vulkan 视口。演示 GIF 使用实际顶视图与透视图的截图。真实项目地图上的操作尚未验证。[回归记录](../../build_qa/numbered-group-demo/regression.xml) · [操作动图](../media/overview/numbered-groups.gif)

## 2026-12-12 · CS 平移门的默认选项

内置 CS 中英文 FGD 为 Door 基类的六个声音及语音字段增加了数值选项 `0` 并设为默认。平移门另外为纹理光照样式、可穿过和光照标志定义了默认选项 `0`。九个字段都保留了旧空串的标签，智能属性将空串与同名的默认选项显示成一项。

**实测**　在合成房间内生成平移门，分别读取省略的属性、明确写入的 `0` 和旧空串。检查九个下拉框、六个数值字段和点击确定后的 MAP 字节。包含墙体属性、中英文 FGD 一致性与自定义选项在内的五项回归通过。真实地图和游戏内效果未验证。[测试记录](../../build_release/door-defaults-tests.xml)

## 2026-12-12 · 其他 CS 实体的数字下拉项

逐项核对内置 CS 中英文 FGD，每种语言各有 144 处下拉字段声明。其中 108 处原以空串作为默认零号选项，现显式使用 `0`。另有 11 处原有非零默认值，保留该默认值并补全零号选项。平移门重新继承公共光照和碰撞字段，墙体、旋转门及其他继承实体共用相同定义。

**实测**　12 项定向回归通过。全目录检查覆盖中英文继承后的字段、零号标签和旧空值。合成地图的属性窗口测试覆盖墙体、平移门、灯光，以及人质动画在字段省略和明确为空时的不同显示。真实地图与游戏内效果未验证。[回归记录](../../build_release/cs-choice-defaults-tests.xml)
