# 3D 光追选项的硬件检查

2026-12-18，Windows x64，RTX 5070，MSVC 2022，Qt 6 Widgets，Release。基线为 `604fb60` 加工作区原有修改。仅使用合成房间和测试生成的几何。测试版在 `build_qa/ray-gate/gams.exe`，未打包发布。

## 实测

[修改前的测试](results/ray-gate/before.log)显示，关闭 GPU 渲染后两个菜单和视口列表仍允许选择光追。最终版本共执行 36 次测试，包含在不同环境重复的用例。

| 条件 | 结果 | 核对内容 |
| --- | --- | --- |
| [RTX 5070 默认设备](results/ray-gate/gpu-final.xml) | 24/24 | 实际使用 Vulkan，硬件查询为 true，光追可选。「消息」显示 Vulkan 硬件光追。测试还覆盖阴影、传统光照、F5、设备共享和独立视口创建失败。 |
| [可用 Vulkan，无法共享光追设备](results/ray-gate/raster-final.xml) | 6/6 | 视口和 F5 仍显示 Vulkan 与 RTX 5070，硬件查询为 false。 |
| [无可用适配器](results/ray-gate/no-device-final.xml) | 6/6 | 普通视口使用软件绘制，硬件查询为 false。 |

测试检查三个入口的启用状态、Tab 和 Shift+Tab、已保存的四视图与独立窗口、恢复渲染器，以及没有设备时不会生成 CPU 光追贴图。另在主视口取得设备后让新窗口使用不存在的适配器，验证自动切回传统预览、显示提示并禁用光追。

## 复现

在 VS 2022 x64 开发命令行中把项目的 `.deps/bin` 加入 PATH，使用项目已有依赖。构建输出见[最后一次编译摘要](results/ray-gate/final-build-summary.txt)。原有同名局部变量警告仍在。

```bat
cmake -S . -B build_qa/ray-gate -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=F:/GoldSrc_AI_Map_Studio/.deps -DGAMS_GTEST_SOURCE=F:/GoldSrc_AI_Map_Studio/.deps/googletest-1.15.2 -DGAMS_QSB=F:/GoldSrc_AI_Map_Studio/build_qa/view-api-compare-1210/tools/bin/qsb.exe -DGAMS_VULKAN_HEADERS=F:/GoldSrc_AI_Map_Studio/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include -DBUILD_TESTING=ON
cmake --build build_qa/ray-gate --target gams gams_ui_tests -j 9
cd build_qa\ray-gate
set QT_QPA_PLATFORM=windows
gams_ui_tests.exe --gtest_filter=EditorLayoutTest.RayPreviewRequiresHardwareAcrossMenusShortcutsAndSavedLayouts:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.ClassicAndIndependentViewsKeepTheirOwnActivePane:BrushReshape.ViewBadgeEdgeHandleAndClipTwoBrushesFromTop:WalkEntities.HardwareOnlyPreviewNeverSubstitutesSoftwareOrAnotherDevice:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings:WalkEntities.*Shadow*:WalkEntities.*Ray*:WalkEntities.*Lighting*:WalkEntities.DensePanel*:*BrushRendererTest.RayScenes*:TextureLights.LiveViewport*:EditorLayoutTest.IndependentRayPreviewReturnsToTraditionalIfDeviceCreationFails --gtest_output=xml:gpu-final.xml
```

另两组分别在独立测试进程中执行，设置环境变量后使用以下筛选器。Qt 测试插件在 `.deps/plugins`。每次测试使用独立临时设置目录。

```bat
gams_ui_tests.exe --gtest_filter=EditorLayoutTest.RayPreviewRequiresHardwareAcrossMenusShortcutsAndSavedLayouts:EditorLayoutTest.FourViewsSplitMaximizeRenderAndReturnFromWalking:EditorLayoutTest.ClassicAndIndependentViewsKeepTheirOwnActivePane:BrushReshape.ViewBadgeEdgeHandleAndClipTwoBrushesFromTop:WalkEntities.HardwareOnlyPreviewNeverSubstitutesSoftwareOrAnotherDevice:EditorLayoutTest.MainViewportIgnoresLegacyRendererSettings
```

- 普通 Vulkan 可用但光追不可用时，测试将经验证签名的系统 `vulkan-1.dll` 复制为测试目录下的 `temp/qt-loader.dll`，仅为该进程指定 `QT_VULKAN_LIB` 为副本的绝对路径。Qt 与光追模块使用不同加载器，现有设备共享保护拒绝共享。系统文件未修改。
- 无适配器时使用 `QT_VK_PHYSICAL_DEVICE_INDEX=99`。

## 其他尝试和限制

初测 [23 项通过](results/ray-gate/vulkan.xml)。首次把 `VK_DRIVER_FILES` 和 `VK_ICD_FILENAMES` 指向不存在的清单时仍检测到硬件，[一次普通模式 0 点击超时](results/ray-gate/unavailable.xml)，[同环境单独复测通过](results/ray-gate/retry.xml)。指定不存在的 Qt 加载器[仍得到硬件查询 true](results/ray-gate/no-vulkan.xml)。这两种尝试均不作为无光追证据。后用实际加载器副本和无效适配器分别得到 false，并在最终版本重测。

没有使用实体无光追显卡，没有模拟查询已提交后驱动中途崩溃。主程序当前没有 OpenGL 渲染入口，未做 OpenGL 对照。未测性能变化，未跑完整测试套件。

## 清理

保留测试版、运行依赖、测试程序、[测试日志和结果](results/ray-gate/)及构建配置。清理限于本轮独立目录的编译中间件、临时加载器和已有报告副本的日志。

按清单核对实际路径后，删除 393 个文件，按文件长度合计 527,481,303 字节（503.05 MiB）。未计入编译期间重建的对象文件。清单中的文件均已移除，引用的结果可读。
