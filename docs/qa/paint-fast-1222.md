# Vulkan 线框实时纹理预览与大地图批量替换

2026-12-22，基于 `3c8c9b9` 和工作区已有改动。仅构建 [Windows x64 测试版（已清理）](refine-1224.md#archive-paint-fast-1222)。对照[上一轮相同场景](replace-pressure-1222.md)和[原始统计](../../build_qa/replace-pressure-1222/summary.txt)。

## 复现和修复

- [修复前的两项失败](../../build_qa/paint-fast-1222/red.log)分别显示线框遇到表面预览就拒绝 Vulkan，以及等长纹理替换也会重新生成几何快照。[绘制入口](../../apps/desktop/editor_render.cpp)现在沿用已有线段，按预览状态绘制选面遮罩。角点和方向箭头由 CPU 叠加。预览改变工具纹理隐藏状态时更新边线，连线遮挡深度不跨预览复用。
- 第一次优化通过了[原有 25 组压力用例](../../build_qa/paint-fast-1222/first-pass/summary.txt)。随后增加预览时载入新图片的检查，发现单个盒子在预览和取消时各[多上传了 576 字节几何](../../build_qa/paint-fast-1222/cache-red.log)。[线框缓存](../../apps/desktop/walk_gpu.cpp)现在只在预览期间、线框几何仍共享时忽略临时图片表变化。该用例最终两处上传均为 0 字节，贴图模式仍验证图片。这里测量的是静态几何，不含选面遮罩。
- [表面面板](../../apps/desktop/surface_dialog.cpp)复用纹理解码、尺寸和校验结果，减少大选区复制及重复排序。[批量写入](../../core/map_core/document.cpp)按原文件顺序改名，等长时共享几何，长度变化时更新字节位置。重复、乱序、投影参数变化等情况沿用通用路径。测试对照了混合格式、带引号、长短交错、未选面、键值穿插的完整解析结果。

## 最终构建实测

表中单位为毫秒，含 Qt 重绘。每组 3 次的取中位数，单次测量只作本机参考。预览和「替换…」是两条独立操作路径，不应相加。

| 操作 | 面数 | 每版次数 | 优化前 | 优化后 |
| --- | ---: | ---: | ---: | ---: |
| [线框实时预览](../../build_qa/paint-fast-1222/preview-wire.log) | 78,534 | 1 | 470.67 | 78.10 |
| [线框实时预览](../../build_qa/paint-fast-1222/preview-big.log) | 235,602 | 1 | 1,368.29 | 232.65 |
| 线框替换选区 | 78,534 | 3 | 301.43 | 158.50 |
| 线框替换选区 | 157,068 | 3 | 593.85 | 303.97 |
| 线框替换选区 | 235,602 | 3 | 985.29 | 441.21 |
| 线框替换选区 | 392,670 | 1 | 1,497.66 | 710.54 |
| [线框替换选区](../../build_qa/paint-fast-1222/limit.log) | 600,000 | 1 | 2,349.74 | 1,111.02 |
| 实色替换选区 | 78,534 | 3 | 305.92 | 151.13 |

线框预览两组由软件绘制变为 Vulkan。直接在面板应用纹理的耗时另计，分别从 322.08 和 950.56 毫秒降到 185.33 和 528.06 毫秒。

10 万个固体时，全选拖框用时 41.24 毫秒，进入面工具用时 675.58 毫秒。点击「替换…」对话框的确定按钮后，同步回调 671.80 毫秒，其中匹配准备 128.10 毫秒、写入回调 146.01 毫秒、恢复选区及其他刷新 397.70 毫秒。处理待绘制事件另用约 439 毫秒。极大选区仍有明显等待。

最终共 26 组、101 次提交、303 次内容核验，全部通过。[60 万面实时预览](../../build_qa/paint-fast-1222/preview-limit.log)仍为 Vulkan，单次 602.03 毫秒，点应用另用 1,385.44 毫秒，进程工作集峰值 3,143.5 MiB。该组无旧版预览对照。

[连续 72 轮](../../build_qa/paint-fast-1222/endurance.log)在同一选区交替替换，每轮撤销和重做。替换含重绘中位数从 343.72 降至 200.85 毫秒，P95 从 472.80 降至 210.94 毫秒。重做后工作集第 64、68、72 轮分别为 2,157.6、2,192.9、2,194.4 MiB。详见[分步测量](../../build_qa/paint-fast-1222/steps.csv)和[汇总](../../build_qa/paint-fast-1222/summary.txt)。

## 测试条件和复现

Windows x64、Ryzen 5 5600X、RTX 5070、Qt 6.8.1、MSVC 2022、C++20、Ninja Release、GoogleTest 1.15.2，开启 GAMS_QA_TRACE。窗口 1916 × 1040，3D 视口 658 × 372，启用大缓存，关闭限帧和直接呈现。使用临时配置、Valve 220 合成 MAP、项目 workshop.wad 样例。顶视图发送鼠标拖框事件选中全部固体，进入纹理应用模式并核对面数。通过真实面板改名或打开「替换…」对话框，将 GAMS_RELAY 改为 BRICK_OXIDE，混合组保留 CAUTION_STRIP。每轮验证修订号、替换、撤销、重做时的全部草稿字节和场景面数，检查输入文件未被写回。

从项目根目录使用 VS 2022 x64 开发者 PowerShell。[配置及压力复现脚本](../../build_qa/paint-fast-1222/reproduce.ps1)在新目录中加载[专项 CMake 目标](../../build_qa/paint-fast-1222/pressure.cmake)和[测试源码](../../build_qa/paint-fast-1222/pressure.cpp)。[场景清单](../../build_qa/paint-fast-1222/cases.csv)的首列对应同名日志，随后是固体数、视图、轮数、混合材质、整图范围、直接应用和额外计时。视图 4、5、6 依次为线框、实色和纹理。实际按清单前 25 项运行，最后单独追加 60 万面预览。

```powershell
$b = 'build_qa/paint-fast-1222'
# 以下是本轮命令记录。编译中间文件、独立测试程序已列入清理清单。
cmake --build $b -j 8 --target gams_ui_tests gams_replace_pressure gams
$filter = (Get-Content "$b/verified-tests.log" -First 1) -replace '^Note: Google Test filter = ', ''
& "$b/gams_ui_tests.exe" "--gtest_filter=$filter"
# 压测脚本按清单设置 QA_COUNT、QA_MODE 等环境变量后逐项运行
& "$b/gams_replace_pressure.exe" --gtest_filter=TexturePressure.FullMarquee
& "$b/gams.exe" --smoke-test
# 在新目录复现全套专项压力场景
& ./build_qa/paint-fast-1222/reproduce.ps1
# 只复算本次测量数据
python -B ./build_qa/paint-fast-1222/analysis.py
```

[最终构建日志](../../build_qa/paint-fast-1222/verified-build.log)和[21 项 GoogleTest](../../build_qa/paint-fast-1222/verified-tests.log)均通过。包含旧 OpenGL 设置、切换线框与纹理视图、Vulkan 遮罩和箭头、隐藏工具纹理、连线遮挡、框选、混合贴图、撤销与重做。未运行全量回归。

计时从控件操作开始，直到 Qt 处理待绘制事件结束。若没有触发视口绘制则主动刷新一次。预览一次填入完整名称。未测逐字输入、显示器延迟、长期内存泄漏、真实地图、存盘重开、其他硬件或 x86。几何拖动和光照预览不在本次修改范围。未启动游戏，也未触碰真实地图。

## 交付

[启动检查](../../build_qa/paint-fast-1222/smoke.log)使用临时设置并限制 PATH 只含 Windows 系统目录。未发现 OpenGL 模块。临时 MAP 和 WAD 随测试退出移除。保留运行文件、专项源码、命令、原始日志与数据，[清理清单](../../build_qa/paint-fast-1222/cleanup.csv)只包含本轮生成的独立测试程序、编译中间文件和可重建缓存。

清理前后启动检查均返回 0。删除 492 个文件，按文件长度合计 658,387,849 字节，约 627.89 MiB，清单剩余 0 项。仅提供本地测试版，未打包或发布。
