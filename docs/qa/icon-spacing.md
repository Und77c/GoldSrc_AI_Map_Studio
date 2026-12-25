# MAP 3D 图标和 SPR 重叠回归

> 历史测试。内置图标和错位显示已在 Beta 23 发布前移除。[发布验证](beta23.md)

2026-12-20。以 `8d95164` 加工作区现有改动为起点，82 个已修改文件、57 个未跟踪项，暂存区为空。仅在 `build_qa/icon-spacing` 构建 Windows x64 测试版。环境为 MSVC 2022、C++20、Qt 6.8.1、CMake Ninja Release、GoogleTest 1.15.2、Windows QPA 和 RTX 5070 Vulkan。

## 合成场景与阶段对照

480 × 280 视口中，两个 `env_sprite` 和一盏灯位于同一点，音源和目标点仅偏移一个单位。另外放置一枚单独播放的 SPR 和远处的摄像机。SPR 使用仓库合成样例 `tests/fixtures/spr/beacon.spr`。用 ID 图统计可命中的不同实体，再逐个检查图标中心的单像素点选。

从项目根目录运行 `& build_qa/icon-spacing/build.cmd`，设置 `GAMS_ICON_SHOTS` 为该构建目录，用 `gams_ui_tests.exe --gtest_filter=ViewPerformance.*BuiltInIcons*` 测试两次。首次在图标已加粗放大、渲染器尚未应用避让时构建。第二次在接入避让后构建。

| 阶段 | 实测 | 截图 |
|---|---|---|
| [仅放大](../../build_qa/icon-spacing/initial.log) | [2 通过，2 失败](../../build_qa/icon-spacing/baseline.log)。只能命中 4 个实体。另一个 2,048 点场景中心误选 993。 | [放大后仍重叠](../../build_qa/icon-spacing/before.png) |
| [加入避让](../../build_qa/icon-spacing/spacing.log) | [4 项通过](../../build_qa/icon-spacing/spacing-test.log)。7 个实体均有独立像素。密集场景中心命中 1057。 | [分开显示](../../build_qa/icon-spacing/stack.png) |

未测试真实地图、游戏、HLDS、x86 和其他显卡，未做帧率比较或发布。中间阶段不是旧版本性能基准。

## 最终验证

在项目根目录运行以下命令。[构建脚本](../../build_qa/icon-spacing/build.cmd) 指定本机的 Qt、Vulkan 头文件、qsb 及 GoogleTest 路径。[测试脚本](../../build_qa/icon-spacing/test.ps1) 包含完整的过滤条件和合成样例路径。复测时可用新的日志名替换 `final`。

```powershell
& build_qa/icon-spacing/build.cmd
& build_qa/icon-spacing/test.ps1 final
```

- 加入超出容量时的选择优先级后，[构建](../../build_qa/icon-spacing/focus.log) 和 [47 项测试](../../build_qa/icon-spacing/focus-test.log) 通过。80 个同位置实体放在 240 × 160 视口内，未选择时中心命中 1，在其他视图选中编号 80 的情形下中心命中 80。此处通过向绘制和点选传入选中编号来模拟选择。
- 改为红白高亮外圈后，[最终构建](../../build_qa/icon-spacing/finalbuild.log) 成功。[最终测试](../../build_qa/icon-spacing/final.log) 共 5 组 47 项，全部通过，无跳过，耗时 21.069 秒。实测使用 Vulkan，旧版 OpenGL 设置不改变渲染器，目录内未发现 OpenGL 模块。保留 [x64 测试版（已清理）](refine-1224.md#archive-icon-spacing)。
- [图例](../../build_qa/icon-spacing/gallery.png) 和 [选中效果](../../build_qa/icon-spacing/selected.png) 来自 Vulkan 实际绘制。远处图标宽度至少 25 个有效像素。选中前后中心 17 × 17 区域不变。转换到第 0.3 秒时，单独的 SPR 画面改变，重叠区的图标不跳动。[同位置连线](../../build_qa/icon-spacing/stack-link.png) 指向右侧的 SPR，[视口截图](../../build_qa/icon-spacing/cameraView.png) 显示来线和去线。
- 2,048 个合成实体的批量与逐个绘制画面一致，重复绘制没有新增纹理上传。拥挤时只在两圈范围内安排图标，空间不足时省略部分标记，保留当前选中项。此项没有断言 2,048 个图标能同时显示。
- 覆盖 MAP 图标开关、目标连线、二维名称缩放、传送标记、遮挡、点选、F5 和 BSP 的相关用例。未运行全量测试。已有变量遮蔽和有符号比较编译警告仍在。

## 清理

修改点选函数参数后，为避免本机 Ninja 遗漏头文件变动，按 [重新编译清单](../../build_qa/icon-spacing/recompile.csv) 核对并重建 4 个调用方的对象文件。它们已重新生成，清理统计仅计最终删除的文件。保留当前测试版、依赖、日志和截图。

编译服务自然退出后，按 [本轮清单](../../build_qa/icon-spacing/manifest.csv) 检查路径、占用及重解析点，逐个清除 [457 个中间文件](../../build_qa/icon-spacing/cleanup.csv)，按文件长度共释放 541,282,555 字节（516.21 MiB）。复查清理清单，剩余 0 个。
