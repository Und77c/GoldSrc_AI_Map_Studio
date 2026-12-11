# Vulkan、OpenGL 与 D3D11 的主视口接入评估

后续实验在同一张方柱地图上加入 WAD、半透明玻璃、骨骼动画 MDL 和选中高亮，沿用相同的视口、转头轨迹和桌面采样方式。[复杂负载复测](viewport-api-rich.md)

2026-12-10，在 RTX 5070 上用相同画质跑同一张合成地图。建议保留独立 Vulkan 预览器，暂缓以改善转头和点选为目标的主视口接入。三个后端的桌面转头帧间隔都接近本机约 120 Hz 的刷新周期。Vulkan 与另两者的点选高亮 P95 相差不到 0.1 毫秒，六轮测试中的快慢顺序也有变化。

## 实测结果

单位均为毫秒。表格合并六轮的逐次样本计算 P95，括号内为各轮单独计算的 P95 范围。P95 表示至少 95% 的样本用时不超过该值。

| 后端 | 转头时桌面帧间隔 P95 | 点击到桌面高亮中位数 | 点击到桌面高亮 P95 | 有效转头帧间隔 | 已验证点击 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Vulkan | 8.48（8.45–8.49） | 5.10 | 8.81（8.03–9.13） | 2,864 | 288 |
| OpenGL 3.3 | 8.48（8.46–8.51） | 5.26 | 8.88（8.22–8.98） | 2,863 | 288 |
| Direct3D 11 | 8.47（8.45–8.52） | 5.09 | 8.87（8.24–9.02） | 2,865 | 288 |

三者转头帧间隔中位数均为 8.33 毫秒。从左键事件分发到应用提交高亮帧返回，P95 分别为 Vulkan 0.41、OpenGL 0.87、D3D11 0.43 毫秒。OpenGL 在应用内多花的时间，在这台机器的桌面高亮结果中只体现为很小的差距。[逐轮结果](../../build_qa/view-api-compare-1210/measured/rounds.csv) · [逐次样本](../../build_qa/view-api-compare-1210/measured/observations.csv)

## 实验条件

- Windows 10 专业版 19045，Ryzen 5 5600X，GeForce RTX 5070，驱动 576.88。MSVC 2022 x64 Release，Qt 6.8.1。三个后端共用独立 QA 窗口、相机、MAP 网格和着色器源码，依次在同一块显卡上运行。[Qt QRhi](https://doc.qt.io/qt-6.8/qrhi.html)
- 合成 `grid-stress.map` 含 80 × 80 根不同高度的方柱，38,400 个面，76,800 个三角形。地图 SHA-256 为 `fa0245ccf5b6a72de97bc0bbdd2b501502027ba42c3bbeb2ea9987f83201ef9a`。物理视口 960 × 540，60° 垂直视野，静态网格一次上传，不透明调试色、32 单位网格、深度测试、单采样。三者使用相同呈现设置。[着色器](../../build_qa/view-api-compare-1210/view.frag)
- 六轮覆盖三种后端的全部运行顺序。每轮预热后，以每秒 240 次的固定节拍，分 960 步在 4 秒内原地转一圈。独立线程比较桌面中穿过场景的一行像素，按 `LastPresentTime` 计算相邻变化画面的时间差，排除重复画面。各轮测量段内的桌面采集均未报告合并帧。[Windows 桌面更新时间戳](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/ns-dxgi1_2-dxgi_outdupl_frame_info)
- 点选时相机静止。交替点击相同的 8 个面，每轮预热 8 次，再记录 48 次。每次从分发合成 Qt 左键事件开始计时，经过单像素 GPU 深度拾取、读回面编号、重绘高亮，直到 Windows 桌面中被点像素首次变成高亮色。864 次点击均通过桌面像素验证，各后端在每个坐标都选中相同面编号。[点选与绘制代码](../../build_qa/view-api-compare-1210/bench.cpp) · [桌面采集代码](../../build_qa/view-api-compare-1210/desktop_capture.h)
- 逐轮核对初始画面与高亮画面。每张对照图至少 99.96% 的像素与 Vulkan 参考图的 RGB 各通道误差均不超过 2 级（满量程 255）。合成 MAP/BSP 网格的 4 项 GoogleTest 通过。[Vulkan 高亮截屏](../../build_qa/view-api-compare-1210/measured/r1-vulkan-highlight.png) · [OpenGL 高亮截屏](../../build_qa/view-api-compare-1210/measured/r1-gl-highlight.png) · [D3D11 高亮截屏](../../build_qa/view-api-compare-1210/measured/r1-d3d11-highlight.png)

## 适用范围

这次实测回答的是这台机器上静态几何转头、点选时能看到多大差别。专用 QA 程序给三个后端提供了相同的拾取和高亮实现。正式主视口中的 WAD 贴图、透明材质、动态 MDL、编辑叠加层和数据更新，其他硬件，以及物理鼠标到面板发光的延迟均未验证。报告中的耗时均来自采样，未估算正式接入后的加速幅度。[现有主视口能力](../../README.md) · [本机复测方法](../../build_qa/view-api-compare-1210/README.md)
