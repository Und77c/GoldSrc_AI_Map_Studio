# WAD 批量加载和 Vulkan 纹理压力测试

## 实测范围

Windows x64、MSVC 2022、Qt 6.8.1、Release、Ninja，使用 `build_qa/review1212`，关闭 `GAMS_VIEWPORT_LAB`。设备报告为 Vulkan · NVIDIA GeForce RTX 5070。以 `8791463` 加计数接口和相同测试场景为基线。前后各重复三轮，表中为各轮统计量的中位数。计时没有清空操作系统文件缓存。

仅递归读取用户指定目录中的 WAD，共 163 个文件、621731569 字节，其中根目录 161 个，子目录 2 个。按路径排序后交给配置页和编辑器。两者均统计到 19325 个可预览条目，包含跨包同名项。未扫描地图内嵌纹理、模型皮肤或独立图片，未启动游戏，未修改资源或用户配置。

| 操作 | 优化前三轮（ms） | 优化后三轮（ms） | 中位数变化（ms） |
| --- | --- | --- | --- |
| 配置页添加整批文件并统计数量 | 3337 / 3477 / 3465 | 189 / 201 / 193 | 3465 → 193 |
| 编辑器建立纹理目录并校验快照 | 3150 / 3254 / 3374 | 432 / 459 / 433 | 3254 → 433 |
| 生成前 96 张缩略图 | 64 / 66 / 67 | 14 / 12 / 13 | 66 → 13 |

计时从准备好路径列表之后开始。配置页在测试中启用显示逻辑，未在桌面上绘制。编辑器保留原有的 256 MiB 文件快照预算和默认 64 MiB 全尺寸图像预算。加载统计不含全部图像解码。

### 读取提示

前后均有 161 个包可读、7 条提示。以下两包无法按 WAD3 打开，其他五包仍能读取合格条目。

| 文件 | 受影响内容 | 读取结果 |
| --- | --- | --- |
| `excelds.wad` | 整包 | WAD3 目录范围无效 |
| `vlv_ramassis.wad` | 整包 | 文件头不是 WAD3 |
| `bkz_goldbhop.wad` | `Goldfre` | 256 色调色板缺失或无效 |
| `de_survivor.wad` | `HINT` | 条目范围无效 |
| `dm_desetcomplex.wad` | `{po_freecsla` | 条目范围无效 |
| `p3a.wad` | `allstars` | 256 色调色板缺失或无效 |
| `timecounter_spr1n.wad` | `sp_timerby_` | 256 色调色板缺失或无效 |

## Vulkan 合成墙面

按目录顺序从同名优先项中选取至少 65536 像素的纹理，直到展开为 ARGB32 后累计达到 140 MiB。本次选中 467 张，共 147057664 字节。测试直接将全尺寸图像传给绘制器，绕过编辑器解码上限，专门触发 128 MiB 跨帧纹理预算。原实现每帧清空缓存，优化后优先释放上一帧没有参与绘制的纹理，仍超限时继续释放到预算以内。

固定相机在原点朝向 X 正方向，墙面位于 X=256，标记位于 X=100。分辨率 640 × 640，分别测绘制、绘制并读取中心实体编号。每轮每种模式先预热 3 帧再测 40 帧。每次从调用绘制到取得结果计时，点选模式还包括读取像素编号。P95 取每轮排序后的第 38 个样本。

| 指标 | 优化前 | 优化后 |
| --- | ---: | ---: |
| 绘制耗时中位数 | 112.95 ms | 6.07 ms |
| 绘制耗时 P95 | 185.99 ms | 14.59 ms |
| 绘制并取编号中位数 | 108.96 ms | 6.14 ms |
| 绘制并取编号 P95 | 146.31 ms | 14.43 ms |
| 每 40 帧纹理上传次数，两个模式相同 | 18680 | 1480 |

各轮优化后上传 1400、1640、1480 次。缓存同一优先级内的淘汰顺序会影响数量。每帧图像都与该轮首帧相同，前后图像 SHA256 均为 `e667aba9ebefd022243659ce88a8f15436e90d6e8f7c6939ef92b060c1162224`，点选中心始终得到编号 8。

**未验证**　计时不含窗口刷新、鼠标事件排队或显示器延迟。未测冷盘启动、实际地图漫游、驱动显存峰值或其他显卡。超限场景仍有重复上传，不能据此推算普通地图的帧率。

## 复测

在项目根目录的 MSVC 2022 开发环境中运行。使用已配置的 Release 构建，主程序启动、8 项核心测试和 53 项桌面测试通过。

```powershell
$build = 'build_qa/review1212'
$env:PATH = "$PWD/.deps/bin;$env:PATH"
$env:TEMP = $env:TMP = (New-Item -ItemType Directory -Force build_qa/wad-perf).FullName
$env:QT_HASH_SEED = '0'
cmake --build $build --target gams gams_tests gams_ui_tests
& "$build/gams_tests.exe" --gtest_filter=Wad.*
& "$build/gams_ui_tests.exe" '--gtest_filter=WadBrowser.*:EditorMaterials.*:TextureLights.*:SurfaceProperties.*:VulkanLifetime.*:VulkanReadback.*:Hardware/BrushRendererTest.*:PointPicking.*'
ctest --test-dir $build -R '^desktop_start$' --output-on-failure
```

本地资源测试默认禁用。仅在明确指定可读 WAD 目录后单独运行。大图不足 140 MiB 时会报告加载数据并跳过绘制压力测试。

```powershell
$env:GAMS_QA_WAD_DIR = Read-Host '本次授权读取的 WAD 目录'
& "$build/gams_ui_tests.exe" --gtest_also_run_disabled_tests --gtest_filter=WadPerformance.* --gtest_repeat=3
```
