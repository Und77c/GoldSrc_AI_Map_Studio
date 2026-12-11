# GoldSrc AI Map Studio
本阶段为 GAMS-P1。先检查 Git 状态与 diff。保留用户已有文件和改动。
使用 C++20、Qt 6 Widgets、CMake、MSVC 2022 和 GoogleTest。每个模块需要测试、README 更新与开发记录。
仅在项目下独立 build_qa 或 build_release 工作区中编译。默认仅测试合成数据。不得改写或安装真实地图、启动游戏或 HLDS、下载或替换 GoldSrc 编译器、导入第三方编译器源码。
P1 不包含地图编辑、AI 调用和 Godot 预览器。报告必须区分实测、估算与未验证。

本地及发布主程序的 3D 地图视口和 F5 漫游只使用 Vulkan 作为 GPU 后端，主视口测试使用 Vulkan。OpenGL 和 D3D11 仅在独立的视口对照构建中保留。

为用户设计或优化地图方案时，先按需求检索 resources/tutorials/catalog.json 的制图主题，用 resources/tutorials/reading.json 的 URL 和哈希找到本机教程原文，阅读相关段落后再拟定做法。将教程经验与当前地图的实际证据分别说明，注明所用文章和验证方法。原文缓存位置和离线复现方法见 services/tutorials/README.md。

测试地图遇到严重掉帧时，按 [arte_drift 的 HINT 与 VIS 排查方法](docs/qa/hint-vis.md) 检查掉帧视点。若潜在可见集包含本应被遮挡的高开销区域，在测试副本中尝试局部遮挡或 HINT 切分，并比较同一视点改动前后的结果。
