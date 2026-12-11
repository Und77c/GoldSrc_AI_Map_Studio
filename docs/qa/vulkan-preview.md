# Vulkan GPU 3D 浏览测试

在 Windows x64 双击 `gams-vulkan-preview.exe`。程序启动时显示内置合成场景。点「打开 MAP / BSP…」可读取 GoldSrc `.map` 或 `.bsp` v30。打开新地图成功后会按几何范围重置机位。程序只读取地图文件，可另行启动 GAMS 编辑同一张地图。

| 操作 | 效果 |
| --- | --- |
| 在视口内按住右键拖动 | 环绕当前相机焦点 |
| 按住中键拖动 | 平移 |
| 滚轮 | 前后缩放 |
| WASD、Q/E | 平移相机与焦点。Q 下降、E 上升。Shift 加快移动 |
| 重置机位 | 从地图范围外查看全图。封闭地图可用滚轮和移动键进入内部 |
| 运行 5 秒帧率测试 | 预热约半秒后自动环绕，显示平均 FPS、P95 帧间隔、视口像素尺寸和采样数 |

MAP 使用 GAMS 的凸笔刷网格化，纹理名决定调试色。BSP 读取世界模型。两者使用 32 单位网格和深度测试。面三角化在 CPU 上完成，地图载入后一次性上传到 Vulkan 设备本地顶点缓冲区。旋转和缩放时更新相机矩阵。顶点缓冲区最多容纳 100 万个三角形。

本版显示几何调试色。WAD 纹理、烘焙光照、BSP 子模型、MDL、透明材质、碰撞和 PVS 裁剪仍待实现。帧率统计取渲染循环的帧间隔，会受窗口状态、交换链和负载影响。P95 表示 95% 的采样帧间隔不超过该数值。GPU 单独耗时、实际屏幕刷新率和游戏 FPS 需要各自测量。

## 从源码构建

需要启用 Vulkan 的 Qt 6.8+、MSVC 2022、CMake、Ninja 和 Vulkan SDK 的头文件与 glslang。在 VS 2022 x64 Developer PowerShell 中设置 `$qt` 为 Qt 路径。SDK 提供 `VULKAN_SDK` 时，CMake 会查找对应的 Include 和 Bin 目录。也可分别通过 `GAMS_VULKAN_INCLUDE_DIR` 和 `GAMS_GLSLANG` 指定现有头文件目录与编译器。

```powershell
cmake -S . -B build_qa/vulkan -G Ninja -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_PREFIX_PATH=$qt" -DGAMS_VULKAN_PREVIEW=ON -DBUILD_TESTING=OFF
cmake --build build_qa/vulkan --target gams_vulkan_preview
$env:Path = "$qt/bin;$env:Path"
& .\build_qa\vulkan\apps\vulkan_preview\gams-vulkan-preview.exe
```

Qt 管理 Vulkan 实例、呈现设备和交换链。几何上传和图形管线由 GAMS 创建。着色器在构建时编译为 SPIR-V 并嵌入程序。运行使用显卡驱动提供的 Vulkan Runtime。[Qt QVulkanWindow](https://doc.qt.io/qt-6/qvulkanwindow.html)

## 验证方法

启用 `BUILD_TESTING=ON` 并提供 `GAMS_GTEST_SOURCE` 或已安装的 GoogleTest。构建 `gams_vulkan_mesh_tests` 后执行 `ctest --test-dir build_qa/vulkan -R vulkan_preview_mesh --output-on-failure`，覆盖合成几何边界、MAP 读取、带反向边的 BSP 世界面和输入错误。

在可显示桌面窗口的会话中，运行 `gams-vulkan-preview.exe --smoke-capture capture.png [合成地图.map 或 .bsp]`。退出码 0 表示读回的交换链图像包含几何且 PNG 保存成功。加上 `--measure` 可同时保存 `capture.png.txt` 帧率结果。此路径需要设备支持交换链图像回读。

## 本机实测

2026-12-08，Windows 10 x64，RTX 5070，NVIDIA 576.88 驱动。使用 MSVC 2022、Qt 6.8.1、Vulkan-Headers 1.3.296 和 glslang 16.7.0 构建 Release。4 项 GoogleTest 通过。内置场景、合成房间 MAP 和从同一房间编译出的 BSP v30 均成功读回含几何的画面。便携目录独立启动验证通过，测试前后样例 MAP、BSP 和压力地图的 SHA-256 一致。

| 合成数据 | 三角形数 | 视口像素 | 平均 FPS | P95 帧间隔 |
| --- | ---: | ---: | ---: | ---: |
| 内置场景 | 120 | 1102 × 673 | 466.5 | 2.99 ms |
| `samples/grid-stress.map`，80 × 80 个不同高度的方柱 | 76,800 | 1102 × 671 | 470.7 | 2.98 ms |

表中为各场景的一次渲染循环采样。合成房间使用 `samples/room.map` 和 `samples/room.bsp`。大型真实地图、其他显卡、GAMS 的 Direct3D 11 与 OpenGL 同场景对比均未验证。

2026-12-10 使用独立 QA 窗口补测了 Vulkan、OpenGL 和 D3D11 在同一张合成地图上的桌面帧间隔与点选高亮延迟。[三后端对照报告](viewport-api-compare.md)
