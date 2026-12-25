# MAP 3D 内置实体图标回归

> 历史测试。内置图标和错位显示已在 Beta 23 发布前移除。[发布验证](beta23.md)

2026-12-20，在提交 `8d95164` 的现有工作区上测试。开始时有 82 个已修改文件、55 个未跟踪项，暂存区为空。仅在 `build_qa/entity-icons` 构建 [x64 测试版（已清理）](refine-1224.md#archive-entity-icons)。未打包或发布。

## 图例

![Vulkan 实测图例](../../build_qa/entity-icons/gallery.png)

从左到右，每行五种。该测试版共有 35 类实体，相同用途的实体共用图案。

| 行 | 第一列 | 第二列 | 第三列 | 第四列 | 第五列 |
|---|---|---|---|---|---|
| 1 | 点光源 | 聚光灯 | 环境光 | 扬声器 | 声场 |
| 2 | 出生点 | 路径节点 | 目标点 | 触发中继 | 摄像机 |
| 3 | 光束 | 火花 | 消息 | 爆炸 | 脚本 |
| 4 | 计时器 | 多目标控制 | 精灵占位 | 烟雾 | 震动 |

![选中中间实体后的来线和去线](../../build_qa/entity-icons/cameraView.png)

蓝色箭头指向选中实体，金色箭头指向它的目标。相邻图标在屏幕上重叠、边缘之间没有空隙时，省略这一段连线。

## 环境与复现

Windows x64，MSVC 2022、C++20、Qt 6.8.1、CMake Ninja Release、GoogleTest 1.15.2、Windows QPA、NVIDIA GeForce RTX 5070。仅使用合成数据。由项目根目录运行以下本机命令。复测时将 `final` 换成新日志名以保留原记录。

```powershell
& build_qa/entity-icons/build.cmd
& build_qa/entity-icons/test.ps1 final
```

[构建命令](../../build_qa/entity-icons/build.cmd) 指定本地 Qt、qsb、Vulkan 头文件和 GoogleTest 路径。[测试脚本](../../build_qa/entity-icons/test.ps1) 记录完整过滤条件和截图路径。首次构建时图标实现尚未完成，[链接失败](../../build_qa/entity-icons/initial.log)。补齐实现后 [重新构建](../../build_qa/entity-icons/build2.log) 和 [首轮图标测试](../../build_qa/entity-icons/first.log) 通过。[中间回归](../../build_qa/entity-icons/regress.log) 通过 41 项，缺少可选样例路径跳过 1 项。随后指定现有合成样例目录 `GAMS_TURBINE=build_qa/round12/turbine`，调整连线端点并扩充回归。

## 实测

- [最终构建](../../build_qa/entity-icons/finalbuild.log) 成功。[最终日志](../../build_qa/entity-icons/final.log) 共 5 组 45 项通过，0 跳过，耗时 21.261 秒。旧 OpenGL 设置下仍使用 Vulkan，涵盖 MAP、F5 和 BSP 回归。
- 无外部图标文件时生成不同图案。测试覆盖已加载模型和效果精灵优先、传送箭头、深度遮挡、点选、图标中心不被连线覆盖。切换 F2 设置保留当前选择和二维显示。关闭图标继续验证原紫色方块。
- 640 × 360 合成场景交替放置 2,048 个灯光和音源，使用两条时间轴。批量绘制与逐个绘制图像一致，重复绘制纹理上传次数没有增加，中心点选命中编号 1057。

## 未验证

没有测量帧率提升，没有运行全量测试、真实地图、游戏、HLDS、其他 GPU 或 x86 构建。图标仅用于 MAP 非线框 3D 视图。

## 清理

保留当前测试程序、运行依赖、脚本、日志和截图。按本轮构建清单核对实际路径、文件大小、占用及重解析点后逐个清理可重建的中间文件。

编译服务自然退出后，依据 [文件清单](../../build_qa/entity-icons/manifest.csv) 删除 [457 个中间文件](../../build_qa/entity-icons/cleanup.csv)，合计 540,719,767 字节。另清理 [上轮已解除占用的 11 个缓存文件](../../build_qa/links/cache-cleanup.csv)，合计 2,242,352 字节。逐项核查均已移除，按文件长度共释放 517.81 MiB。保留目录中未发现 OpenGL 模块。
