# 3D 对照测试版

解压 Windows x64 测试包后，双击 `Start-Viewport-Test.cmd` 打开合成房间。直接运行 `gams-viewport-test.exe` 可使用自己的工程，在编辑器工具栏或「窗口」菜单打开「3D 对照测试」。测试版以单独的 INI 配置运行。

| 测试操作 | 可观察结果 |
| --- | --- |
| 在视口右键拖动，按 WASD 或 Q/E 移动，点「存机位」并命名。切换到 BSP，移动后点「回到机位」 | 眼睛坐标、偏航、俯仰和水平 FOV 都回到保存值。同一份 MAP 下次打开仍可选此机位 |
| 在示例初始视角单击中央。重复单击或从右侧选另一个候选 | 列表按深度列出点实体及前后刷体。选中面的虚线轮廓可透过前景显示 |
| 选择一个刷面，检查纹理名、有效 U/V 向量和偏移，再点「在编辑器打开选中面的属性」 | 编辑器在对应机位打开同一面的属性面板。可用现有对齐、旋转、贴合、多选与撤销操作验证修改 |
| 双击右侧缺失 `missing_demo_exit` 的记录 | 视口回到 MAP 并定位到 `trigger_relay`，右侧属性表选中 `target` 行 |
| 切换到「BSP 世界 / PVS」，分别开关门户与泄漏线 | 青色线框显示候选世界面，绿色是 PRT 门户，红色是点文件路径。左上显示当前叶子和去重面数 |
| 打开 PRT 后，在「PRT 起点区域」输入编号并按 Enter，或用上下箭头选择 | 绿色轮廓仅保留直接接到该区域的门户，旁边显示门户数及去重后的邻区编号。选回「全部区域」恢复总览 |
| 再选择「终点区域」 | 绿色轮廓只保留一条最短连通路径上的门户，旁边显示最少门户数和依次经过的区域。相同起终点显示 0 扇，无法到达时显示「无连通路径」。终点选回「仅看邻区」即可查看起点邻区 |

「打开 BSP / PRT / 泄漏线」可单独替换每类文件。替换 BSP 保留机位和已载入的叠加文件，请从同一次编译选择对应的 PRT。两个 BSP 可依次从同一机位查看。当前版的点实体拾取使用原点附近的小标记，刷体按凸体射线命中排序。BSP 显示范围是世界模型，缺少有效 VIS 或进入实心叶子时会提示原因并显示全图世界线框。候选面数用于检查可见性，不代表游戏的 wpoly 或 FPS。

## 样例与复现

[三区域合成 MAP](../../tests/fixtures/room/vis-region-chain.map) 可使用同目录的 `grid.wad` 编译。打开这张图，再在「3D 对照测试」载入[配套 PRT](../../tests/fixtures/viewport_lab/vis-region-chain.prt)。PRT 内的连接顺序是 2 — 0 — 1。选中 0 时应显示两个门户，邻区为 1、2。选中 1 或 2 时各显示一个门户，邻区均为 0。编号取自 PRT 的两端记录，独立于 BSP 视口左上角的相机叶子号。

选择 2 到 1，应沿 2 → 0 → 1 高亮两扇门户。0 到 1 高亮一扇，2 到自身高亮零扇。载入[含孤立区域 3 的合成 PRT](../../tests/fixtures/viewport_lab/vis-region-isolated.prt)，选 2 到 3 应显示「无连通路径」。路径按 PRT 连接关系计算，拐弯的路线也可以连通。

示例在合成封闭房间内放置两个前后重叠的刷体，其中一个带斜面，另有一个故意缺失目标的点实体。房间由本机 SDHLT 依次执行 CSG、BSP、完整 VIS 和 RAD。随包的 `room.prt` 为编译产物；`example.pts` 是手工定义的折线，用于验证叠加显示。

在项目下的独立 `build_qa` 目录中配置 CMake，启用 `GAMS_VIEWPORT_LAB=ON` 和 `BUILD_TESTING=ON`，构建 Release 的 `gams` 与 `gams_ui_tests`。要重建示例，运行 `python tests/fixtures/viewport_lab/make_demo.py <已有的SDHLT工具目录> <新的样例目录>`。将生成的 `project.gams`、`grid.wad`、`room.map`、`room.bsp`、`room.prt` 和 `example.pts` 放在 EXE 旁的 `viewport-demo` 目录。

GoogleTest 过滤器为 `ViewportLab.*:SurfaceProperties.*`。将 `GAMS_VIEWPORT_TEST_SAMPLE` 指向生成的示例目录，可验证编辑器工具栏、实际 BSP/PRT 加载、拾取与返回面属性。测试覆盖数值头和 PRT1、带 detail-leaf 表的门户文件、三坐标点序列、分段 LIN、可见性游程异常、机位持久化，以及斜面与多面纹理回归。大型实图的交互性能和 CS 客户端帧率仍待实机验证。
