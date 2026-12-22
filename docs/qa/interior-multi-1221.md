# 多结构内部纹理替换专项 · 2026-12-21

当前工作区 56a1d5b 加已有改动，Windows x64，MSVC 2022、C++20、Qt 6.8.1、Ninja Release、GoogleTest，Windows 窗口模式，缩放 1。只测合成草稿，未修改程序。已有 10 项全部通过。新增 11 项有 9 项通过、2 项偏离严格几何预期。[首轮结果](../../build_qa/interior-multi-1221/results.log)和[两轮复测](../../build_qa/interior-multi-1221/repeat.log)均保留。

## 实测错漏

- 误换 2 面。两个 32 单位高的方块，X 范围分别为 [-32,0] 与 [0.0005,32]，Y、Z 均为 [0,32]。读取生成的几何确认空隙为 0.0005，按有空隙就保留的标准应换 0 面。预览提示完全贴合 2 面，应用后这两面都变成 NULL。空隙换为 0.002 时正确保留。[covered 的贴合容差](../../apps/desktop/interior_texture.cpp#L21)为 0.001，极小间隙被当成接触。
- 漏换 1 面。大块 X 为 [-64,0]，Y 为 [0,520]，Z 为 [0,32]。另一侧 65 块沿 Y 各占 8 单位，X 为 [0,64]。大面面积 16640，覆盖面积也为 16640。应换 194 面，实际替换 193 面，大面仍是 STONE。改为 64 块并同步缩短大面，191 面全对。[covered](../../apps/desktop/interior_texture.cpp#L40) 在需要拼接判断且候选邻块超过 64 时保守跳过，属于已设复杂度限制，和整批选中数量不同。

两个边界及两个对照各测 3 次，结果一致。预览和实际写入一致，撤销后草稿字节均恢复。界面预览不会单独提示这两种情况。

## 其余多选实测

模拟顶视图点击及 Ctrl 多选，通过助手菜单动作把内部纹理替换成 NULL。长方体样例不重叠，独立计算同实体内被选普通块的接触矩形面积之和。山体按接缝两侧多边形顶点配对。逐面核对新草稿的纹理、顶点、贴图轴和偏移，检查预览不写入以及撤销恢复。

| 场景 | 应换面 | 实换面 | 误换 / 漏换 |
|---|---:|---:|---:|
| 连续三组只选前两组 | 6 | 6 | 0 / 0 |
| 5 块散选，含空隙和边接触 | 4 | 4 | 0 / 0 |
| 普通固体和两个 func_wall 同选 | 6 | 6 | 0 / 0 |
| CLIP 与普通块相邻并有空隙 | 4 | 4 | 0 / 0 |
| 两组带孔结构，共 172 块、1032 面 | 604 | 604 | 0 / 0 |
| 两座山体，共 128 块、640 面 | 336 | 336 | 0 / 0 |
| 四角均贴合但中心留孔 | 24 | 24 | 0 / 0 |

[不同实体](../../apps/desktop/interior_texture.cpp#L77)之间的接触面按规则保留，两个 func_wall 各自内部的接缝均正确替换。未选组未改动。未测真实地图、游戏、地图编译后效果、所有斜面精度及 2048 块上限。未做性能估算或全量回归。

## 复现

[测试源码](../../build_qa/interior-multi-1221/multi.cpp)通过[独立 CMake 配置](../../build_qa/interior-multi-1221/extra.cmake)加入测试目标。项目根目录用 PowerShell 运行[复现脚本](../../build_qa/interior-multi-1221/repro.ps1)，脚本包含编译环境与完整 CMake 命令。[配置日志](../../build_qa/interior-multi-1221/config.log)和[构建步骤](../../build_qa/interior-multi-1221/steps.log)已保留。测试失败退出码 1 对应上面两项。

```powershell
& ./build_qa/interior-multi-1221/repro.ps1
# 在同一开发环境执行的筛选命令
$b='build_qa/interior-multi-1221'
& "$b/gams_ui_tests.exe" '--gtest_filter=MultiJoint.*:InteriorTextureTest.*:InteriorSelection.*' '--gtest_color=no'
& "$b/gams_ui_tests.exe" '--gtest_filter=MultiJoint.Tiles*:MultiJoint.*Gap' '--gtest_repeat=2' '--gtest_color=no'
```

## 清理核验

[本轮清单](../../build_qa/interior-multi-1221/generated.csv)中的 483 个文件已逐项确认不存在，含编译中间文件、测试执行文件、临时依赖副本和缓存，按文件长度合计 642,483,018 字节。[清理记录](../../build_qa/interior-multi-1221/cleanup.log)已保存。保留测试源码、复现脚本、配置和证据，原有程序及其依赖不变。
