# 大选区拖动、移动和复制

## 第五轮 · 全选 585,728 个固体，松手后调整视角

2026-12-18。Windows、Qt 6、MSVC 2022 Release、RTX 5070。每轮新开 1440×900 四视图窗口，验证实际渲染器为 Vulkan。Valve 220 合成 MAP 有 208 列、176 行、16 层，原文件 353,560,972 字节。全图取景、顶视图框选全图、向右拖动 12 步、松手，再按右方向键，最后执行 Ctrl+D 或 Shift 拖动复制。原始记录见[第五轮计时](../../benchmarks/brush_selection/million.csv)。

### 实测

第四轮测试版能打开这张图，Ctrl+D 超出上限，修订号没有增加。先调整读写容量、历史预算和面数组分配，再测原刷新路径。对照版的 Ctrl+D、Shift 拖动各测 1 轮，优化后各测 3 轮。表中前三项取 Ctrl+D 组，最后一项取 Shift 组。单位毫秒，新版列出中位数 / P95。样本数为 3 时 P95 即最大值。

| 操作 | 对照界面更新 | 新版界面更新 | 新版最长回调间隔 | 新版返回 | 新版完成 |
|---|---:|---:|---:|---:|---:|
| 松手移动 | 9.00 | 1.96 / 2.35 | 15.21 / 15.94 | 1.96 / 2.00 | 4097.73 / 4155.12 |
| 右方向键 | 9.42 | 2.17 / 2.41 | 13.02 / 21.97 | 2.89 / 3.35 | 4011.23 / 4117.59 |
| Ctrl+D | 14.24 | 2.66 / 3.13 | 14.71 / 16.79 | 2.57 / 3.17 | 6140.52 / 6343.21 |
| Shift 松手复制 | 10.64 | 2.90 / 2.99 | 14.63 / 14.65 | 2.49 / 2.50 | 6238.52 / 6506.79 |

- 返回时间含鼠标或键盘事件与随后一次 Qt 事件处理。最长回调间隔从事件返回之后开始记录，使用 10 毫秒 Qt 计时器，覆盖最终刷新。该值包含轮询和系统调度，不能当作显示器实际帧间隔。
- 界面更新时间取日志中的 `selection publish_us`，包括换入网格缓存、刷新场景、更新选区及安排旧数据释放，不含后台渲染和之后的屏幕呈现。完成时间从操作开始计到后台任务结束并处理刷新。等待时可看到目标外框，其他编辑仍需等结果提交。
- 框选全图、按下选区、拖动一步分别为 1515.27 / 1573.29、28.65 / 31.62、1.58 / 2.23 毫秒。普通拖动共 36 步，Shift 复制开始时的单步拖动中位数为 18.86 毫秒。框选全图仍会触发同步绘制。

### 松手后再改变视图

| 操作 | 返回 | 最长回调间隔 | 界面更新 | 完成 |
|---|---:|---:|---:|---:|
| 对照版，松手时调整 | 1706.53 | 863.59 | 7.64 | 5542.91 |
| 本版，松手时调整 | 20.57 | 14.17 | 3.02 | 3904.08 |
| 本版，后台已经开始绘图时调整 | 2.11 | 26.25 | 1.98 | 5590.36 |

各测 1 次。相机移到 (-4200, -4100, 3200)，偏航 45°、俯仰 -26°、水平视野 80°，窗口改为 1680×1000。前两行在释放事件后立即改视角，返回时间包括这两个调整。第三行在几何计算完成、第一次后台绘图开始后调整，调整不计入返回时间。

本版在生成几何后才读取视角和窗口大小。图像生成期间再改变视图时，允许追加一次后台重绘，无需重做 MAP 编辑。测试断言依次完成一次几何计算和两次绘图，修订只增加一次。移动、微调、复制后各对四个视图逐像素比较，12 次均与当前视角的完整重绘一致。持续调整导致补画也过期时仍可能触发同步重绘。

### 容量、正确性和边界

Vulkan 两种复制各 3 轮全部完成。Ctrl+D 保存的临时副本为 719,498,125 字节，Shift 拖动复制为 726,517,389 字节。逐个检查全选移动量、方向键微调、复制偏移及尺寸，检查保存重读后的 1,171,456 个固体和全文件 SHA-256。撤销复制、重做和连续撤销还原初始字节均通过。

单个 MAP 上限调整到 768 MiB，提交时保留的旧 MAP 原文预算为 1,152 MiB。实体、字段、诊断和少于四面的固体仍合计限 262,144 项。计入其他固体后限 1,310,720 项，加上面后总计限 8,388,608 项。复制出的 1,171,456 个六面体连同其面占 8,200,192 项。完整解析、追加和分块合并都验证超限拒绝。以约 700 毫秒间隔采样测试进程的 Windows 峰值工作集计数器，常规 6 轮的观测峰值约 14.8 GiB，包含另存和重读。该值不含独立显存，也不代表最低内存需求。详见[内存记录](../../benchmarks/brush_selection/million_memory.csv)。

Qt offscreen 隔离剪贴板单测 1 轮，使用软件回退。Ctrl+C 用时 376.12 毫秒、进入粘贴 3835.25 毫秒、第一步预览 1215.83 毫秒，均发生在放置前。点击放置返回 0.90 毫秒，界面更新 3.07 毫秒，最长回调间隔 11.27 毫秒，完成 5794.88 毫秒。

额外用 36,608 个固体测试连续微调、微调期间排队复制、Esc 取消、Shift 复制像素对照及后台操作期间换图。换图后确认新文档字节、场景和顶视图未被旧任务覆盖。上述检查均通过。回归通过 58 项单元测试、64 项离屏界面测试、15 项原生窗口测试。离屏跳过的 4 项 Vulkan 测试在原生组中补测。

本轮只验证合成 MAP 编辑，未修改编译器上限、编译压力图或启动游戏。未验证混合实体大场景、直接呈现、低内存设备和真实地图。当前主视口实现 Vulkan 和软件回退，没有 OpenGL 切换路径。

### 复测

生成器只新建文件。下面是原生窗口主测试，使用已有的合成测试 WAD。常规回归沿用第二轮的过滤器，Vulkan 组增加 `ViewPerformance.IncrementalEditsMatchColdBuild`。

```powershell
$bin = "$PWD/build_qa/mass1217/bin"
$env:TEMP = $env:TMP = "$PWD/build_qa/mass1217"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_FORCE_STDERR_LOGGING = "1"
$env:GAMS_LOAD_TRACE = "1"
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_585728.map"
if (!(Test-Path -LiteralPath $env:GAMS_BRUSH_GRID)) {
    python -B tools/performance/brush_stress.py 585728 --wad build_qa/editor/Release/compiler-toolsets/shared/sdhlt.wad
}
function Invoke-SelectionStress {
    & "$bin/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGrid*
}
$env:GAMS_BRUSH_LATE_VIEW = $env:GAMS_BRUSH_PIXELS = "1"
Invoke-SelectionStress
$env:GAMS_BRUSH_LATE_VIEW = $env:GAMS_BRUSH_PIXELS = $null
$env:GAMS_BRUSH_REPOSE = "1"
Invoke-SelectionStress
$env:GAMS_BRUSH_REPOSE = $null
foreach ($round in 1..3) {
    Invoke-SelectionStress
    $env:GAMS_BRUSH_SHIFT = "1"
    try { Invoke-SelectionStress } finally { $env:GAMS_BRUSH_SHIFT = $null }
}
$env:GAMS_LOAD_TRACE = $null
```

## 第四轮 · 全选 292,864 个固体，检查松手后的画面刷新

2026-12-18，Windows、MSVC 2022 Release、Qt 6、RTX 5070。四视图窗口 1440×900，原生窗口每次核实实际渲染器为 Vulkan。合成 Valve 220 MAP 使用 208 列、176 行、8 层共 292,864 个六面体，源文件 173,540,748 字节。每次在独立进程全图取景，从顶视框选全图，拖动 12 步，松手后按右方向键，再执行 Ctrl+D 或 Shift 拖动复制。

### 实测

第三轮测试版在这张图上连续三次 Ctrl+D 都失败了。为比较成功复制时的停顿，先只放宽 MAP 容量限制，保留原刷新代码，再用同一配置和操作测试新版。表中“优化前”指仅放宽容量的版本。前三项取 Ctrl+D 组，最后一项取单独的 Shift 组。每项 3 轮，拖动共 36 步。每格为中位数 / P95，单位毫秒。P95 取排序后第 ⌈0.95n⌉ 个样本，3 个样本时即最大值。见[逐次数据](../../benchmarks/brush_selection/max.csv)。

| 292,864 个固体 | 优化前最长间隔 | 本版最长间隔 | 本版返回 | 优化前完成 | 本版完成 |
|---|---:|---:|---:|---:|---:|
| 松手移动 | 381.25 / 384.00 | 11.36 / 11.42 | 1.57 / 1.88 | 1972.31 / 2074.35 | 1841.95 / 1850.68 |
| 右方向键 | 371.68 / 389.71 | 18.61 / 19.90 | 2.06 / 2.13 | 2047.54 / 2057.28 | 1917.05 / 1919.01 |
| Ctrl+D | 763.18 / 797.36 | 19.16 / 21.40 | 2.32 / 2.47 | 3252.63 / 3259.74 | 3064.26 / 3090.14 |
| Shift 拖动松手复制 | 765.33 / 893.41 | 19.10 / 21.50 | 1.87 / 2.09 | 3310.89 / 3585.93 | 3066.98 / 3074.50 |

- “最长间隔”取事件返回后至刷新完成之间，10 毫秒 Qt 计时器相邻回调的最大间隔，包含最后一次处理事件。它反映界面线程是否长时间无法处理消息。没有测量显示器呈现延迟。
- “返回”从鼠标释放或按键开始，计到处理完第一轮 Qt 事件。“完成”从相同起点计到后台结果提交并完成刷新，包含轮询时间。两项不能相加。等待期间保留目标外框，可取消或排队，其他编辑仍需等待。
- 框选全图、按下选区和拖动一步分别为 540.46 / 543.17、13.60 / 14.02 和 1.47 / 1.92 毫秒。Shift 拖动一步为 9.48 / 9.54 毫秒。框选全图仍涉及同步绘制。
- 对照 146,432 个固体，3 轮 Vulkan 松手移动最长间隔中位数由 171.31 降到 17.68 毫秒，Ctrl+D 由 295.79 降到 18.65 毫秒。移动完成时间由 1016.59 降至 976.71 毫秒，Ctrl+D 完成时间由 1516.30 增至 1569.79 毫秒。

### 刷新和数据检查

后台读取图层、统计纹理和选区范围，生成二维投影、线框图和选中标记。在静态世界场景中，独立的 Vulkan 设备同时绘制新的三维图。界面只采用与当前文档、视角、显示设置及纹理匹配的结果。原场景的固体和网格缓存移到后台释放。发生失配时回到常规绘制，可能再次出现停顿。

另对 Ctrl+D 组做了两轮逐像素对照。每轮在移动、方向键微调、复制之后分别提取四个视图，与相同草稿和视角强制完整重绘的结果比对。24 次比对均一致。保持原视角时，日志确认三次均采用后台 Vulkan 画面，界面线程更新场景及选区用时分别为 7.71、7.01、7.49 毫秒。第二轮松手后立即改相机位置、角度和窗口大小，移动时拒绝旧画面并重新绘制。该轮包含改变视角和窗口的事件处理用时 763.47 毫秒，随后最长回调间隔为 390.05 毫秒。

两种复制各 3 轮全部通过。Ctrl+D 和 Shift 拖动分别得到 353,269,517 和 356,779,149 字节的临时副本。逐个核对移动量、复制偏移与尺寸，重读后检查 585,728 个固体及全文件 SHA-256，撤销复制、重做和连续撤销恢复初始字节均通过。

连续四次向右微调、微调期间按 Ctrl+D、Esc 取消复制各测 1 轮，全部通过。回归运行 58 项单元测试、64 项离屏界面测试与 14 项原生 Vulkan 测试。离屏跳过的 4 项 Vulkan 功能由原生组补测。

**软件绘制与剪贴板**　Qt offscreen 隔离剪贴板，依次执行 Ctrl+C、Ctrl+V、12 步预览和点击放置。每种实现各测 1 次。放置后最长回调间隔从 1217.81 毫秒降到 330.84 毫秒，再把旧预览的 MAP 和固体数据移至后台释放，降到 17.95 毫秒。最后一版放置返回 0.79 毫秒，完整提交 3230.39 毫秒。放置前的等待仍很明显，复制用时 169.66 毫秒、进入粘贴 1953.41 毫秒、第一步预览 617.93 毫秒。另开一次像素对照，放置时界面线程更新场景和选区从 333.81 降到 7.59 毫秒，四个视图在三次操作后均与完整重绘一致。

表中三轮 Vulkan 数据采集后，继续优化了软件回退和粘贴预览释放。最终测试版另跑 Ctrl+D 和 Shift 各 1 轮，最长间隔分别为 36.27 和 18.92 毫秒，完整提交分别为 3006.68 和 3161.00 毫秒。这两次移动的最长间隔分别为 11.38 和 11.70 毫秒。Shift 组追加的四视图像素比对也通过。以上补测与表中三轮分开记录。

复制到 585,728 个六面体，仅固体和面就占 4,100,096 项。MAP 文件和历史原文字节预算分别为 512 MiB。实体、字段、诊断和少于四面的固体仍合计限 262,144 项，计入其他固体后限 655,360 项，加上面后总计限 4,194,304 项。完整解析、追加和分块合并的超限测试均要求拒绝操作。原文字节预算不包含解析结构、暂存场景和显存。

### 范围和复测

结果只覆盖合成 MAP。没有编译这张图、启动游戏或测试真实地图。编辑器容量与编译器限制相互独立。未验证低内存设备、混合实体大选区、直接呈现和系统剪贴板的表现。该构建的主视口提供 Vulkan 和软件回退，没有 OpenGL 切换路径。

在项目根目录执行第三轮的复测命令，将其中的 `146432` 改成 `292864`。在 Windows 组中可加以下检查，单独运行，不并入性能样本。

```powershell
$env:GAMS_LOAD_TRACE = "1"
$env:GAMS_BRUSH_PIXELS = "1"
Invoke-SelectionStress
$env:GAMS_BRUSH_REPOSE = "1"
Invoke-SelectionStress
$env:GAMS_LOAD_TRACE = $env:GAMS_BRUSH_PIXELS = $env:GAMS_BRUSH_REPOSE = $null
```

## 第三轮 · 全选 146,432 个固体

2026-12-18。沿用同一生成器，208 列、176 行、4 层，源文件 86,166,412 字节。Windows、MSVC 2022 Release、Qt 6、RTX 5070，1440×900 四视图，窗口报告实际使用 Vulkan。基线为第二轮测试版。每个进程先全图取景，顶视框选全图，向右拖动 12 步并松手，右移一格，再执行 Ctrl+D 或 Shift 拖动复制。

### 实测

表内为中位数 / P95，单位毫秒。每项 3 轮，拖动为 36 步。P95 取排序后第 ⌈0.95n⌉ 个样本。原始记录见[第三轮计时](../../benchmarks/brush_selection/giant.csv)。

| 146,432 个固体 | 上版完成 | 本版事件返回 | 本版最长回调间隔 | 本版完成 |
|---|---:|---:|---:|---:|
| 框选全图 | 342.47 / 346.86 | — | — | 267.49 / 268.08 |
| 按下选区 | 9.74 / 10.54 | — | — | 7.14 / 7.23 |
| 拖动一步 | 13.80 / 15.00 | — | — | 1.43 / 2.11 |
| 松手移动 | 1102.22 / 1130.35 | 1.67 / 1.72 | 171.31 / 171.82 | 1016.59 / 1026.97 |
| 右方向键 | 1108.59 / 1129.52 | 1.89 / 1.97 | 185.89 / 191.15 | 1028.26 / 1061.31 |
| Ctrl+D | 426.32 / 433.96，均失败 | 1.70 / 2.51 | 295.79 / 298.91 | 1516.30 / 1565.56 |
| Shift 拖动松手复制 | 未测 | 1.47 / 1.56 | 298.36 / 301.03 | 1536.70 / 1592.66 |

上版 Ctrl+D 一列是报错前的耗时。本版两种复制各成功 3 次，共 6 次。临时副本分别为 175,426,765 和 177,181,581 字节。每轮检查所有原件的移动量和副本的位置、大小，保存后重读核对固体数量与 SHA-256。撤销、重做和连续撤销还原原始字节均通过。开发中另有一次窗口手势中断，未完成移动，该次不计入最终版三轮测量。

复测 73,216 个固体的 3 轮 Vulkan 操作。拖动一步中位数从 7.64 降到 1.43 毫秒，松手移动完成时间从 569.27 降到 519.89 毫秒，Ctrl+D 从 844.04 降到 827.82 毫秒。新版松手和 Ctrl+D 返回中位数为 1.38 和 1.57 毫秒，最长回调间隔中位数为 88.70 和 174.44 毫秒。

146,432 个固体另测连续四次右移、右移后立即按 Ctrl+D、Esc 取消复制，各 1 轮均通过。Qt offscreen 隔离剪贴板单测 1 轮，软件绘制。复制耗时 68.50 毫秒，进入粘贴 949.26 毫秒，点击放置返回 0.82 毫秒，最长回调间隔 591.88 毫秒，完成 1,956.35 毫秒。这个流程仍有明显等待。

回归通过 58 项单元测试、64 项离屏界面测试和 14 项原生 Vulkan 测试。离屏跳过的 4 项在原生组中补测。新增 Vulkan 对照用例在跨块选区中比较并行与串行画面的每个像素。

### 计时口径

- 拖动一步含鼠标移动事件和 Qt 事件处理。松手返回含释放事件和随后的一次事件处理。返回时目标外框仍可见，草稿尚未提交。
- 完成时间从同一起点计到后台任务提交、刷新选区并处理延后绘制。包含测试轮询开销，与返回时间不能相加。这里未测显示器实际呈现时间。
- 在返回后启动 10 毫秒计时器，记录每轮到完成为止最长的回调间隔，包含最后一次事件处理。这个数字可以反映最后刷新时的停顿，不等于鼠标响应时间或 GPU 帧间隔。上版没有单独测此项。

### 行为与范围

平移和整组复制使用独立草稿。手势结束后，后台生成 MAP 和场景，主线程保留外框。Esc 取消，方向键输入合并到下一次移动，允许排队一条复制或另存快捷键。其他编辑暂缓。完成时核对文档和版本，成功才提交。缩放和中键平移可以在等待时使用。仅有一个实体时，绘制方向提示直接检查这个实体。大场景可分开处理二维重画和三维上传，Vulkan 动态几何按块并行准备并保持原绘制顺序。

复制到 292,864 个六面体，仅固体和面就有 2,050,048 项。读写上限调为 256 MiB，撤销历史原文字节预算随之增加。实体、字段、诊断和少于四面的固体合计仍限 262,144 项。计入至少四面的固体后上限 327,680 项，计入面后总上限 2,097,152 项。文件过大、跨块节点超限或几何无效都会拒绝提交。解析结构、视口和历史快照还会额外占用内存。未测低内存设备或长时间连续操作。

本轮只测合成 MAP 编辑。没有改写用户地图，没有尝试将 292,864 个固体送入编译器，也没有启动游戏。编辑容量与编译器上限分别计算。未验证真实地图、混合实体大选区和系统剪贴板耗时。当前主视口仅实现 Vulkan 和软件回退，未测 OpenGL 切换。

### 复测命令

在项目根目录运行。另用第二轮的回归命令验证读写、选区、几何、BSP 转换和 Vulkan。

```powershell
$bin = "$PWD/build_qa/mass1217/bin"
$env:TEMP = $env:TMP = "$PWD/build_qa/mass1217"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_146432.map"
if (!(Test-Path $env:GAMS_BRUSH_GRID)) {
    python -B tools/performance/brush_stress.py 146432 --wad build_qa/editor/Release/compiler-toolsets/shared/sdhlt.wad
}
$env:QT_QPA_PLATFORM = "windows"
function Invoke-SelectionStress {
    & "$bin/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGrid*
}
1..3 | ForEach-Object { Invoke-SelectionStress }
$env:GAMS_BRUSH_SHIFT = "1"
1..3 | ForEach-Object { Invoke-SelectionStress }
$env:GAMS_BRUSH_SHIFT = $null
foreach ($mode in "REPEAT","CANCEL","CHAIN") {
    Set-Item "Env:GAMS_BRUSH_$mode" "1"
    try { Invoke-SelectionStress } finally { Remove-Item "Env:GAMS_BRUSH_$mode" }
}
$env:QT_QPA_PLATFORM = "offscreen"
Invoke-SelectionStress
```

## 第二轮 · 全选 73,216 个固体

2026-12-17。以上一轮测试版为基线。同一台 RTX 5070、Windows、Qt 6、MSVC 2022 Release、1440×900 四视图，全图取景后从顶视框选整图。每轮独立进程，先拖动 12 步，松手，按右方向键，再触发 Ctrl+D 命令。另起进程测 Shift 拖动复制，单独计松手到 Qt 事件处理结束的时间。Windows 每轮检查实际渲染器包含 Vulkan。时间包含事件处理和触发的刷新，未测显示器帧间隔。每项 3 轮，拖动为 36 步，单位毫秒，列出中位数和 P95。仅 3 个样本时 P95 即最大值。

| 操作 | 36,608 上版 | 36,608 本版 | 73,216 上版 | 73,216 本版 |
|---|---:|---:|---:|---:|
| 框选全图 | 109.34 / 110.94 | 107.53 / 107.77 | 163.27 / 164.27 | 162.94 / 164.45 |
| 按下选区 | 2.23 / 2.27 | 1.99 / 2.41 | 4.84 / 5.23 | 4.35 / 4.97 |
| 拖动一步 | 19.17 / 67.57 | 4.60 / 5.15 | 90.62 / 96.52 | 7.64 / 8.58 |
| 松手移动 | 1008.73 / 1067.00 | 455.86 / 467.93 | 1950.81 / 1959.83 | 569.27 / 572.51 |
| 右方向键 | 946.62 / 1073.47 | 406.97 / 414.33 | 1921.15 / 1988.16 | 552.94 / 565.37 |
| Ctrl+D | 1351.84 / 1391.66 | 494.35 / 509.57 | 1719.94 / 1798.61，均失败 | 844.04 / 845.08 |
| Shift 拖动松手复制 | 未单独计松手 | 483.21 / 492.01 | 未测 | 838.38 / 841.94 |

73,216 个固体的 Ctrl+D 和 Shift 拖动分别通过 3 轮，均得到 146,432 个固体。另测进度框取消复制，原字节与版本号均未变。上版 73,216 的 Ctrl+D 计时为报错前耗时，其中一轮打开了加载跟踪。框选与按下耗时变化很小。

另用 Qt offscreen 隔离系统剪贴板，采用软件绘制。上版测 1 轮，本版测 3 轮。73,216 个固体的复制命令从 654.43 降到 32.94 毫秒，进入粘贴从 543.51 降到 473.39 毫秒。移动预览中位数从 146.52 降到 0.79 毫秒，首次重画仍偏慢，本版 P95 为 162.42 毫秒。上版点击放置失败，本版 3 次都成功，耗时中位数 972.22 毫秒，P95 为 994.65 毫秒。详见[本轮逐次计时](../../benchmarks/brush_selection/large.csv)。

### 验证范围

测试逐个核对全部原件的移动量、全部副本的位置和大小。另存临时 MAP，重读核对 SHA-256 和固体数，撤销、重做，再连续撤销回初始字节。单测另查带引号材质、分组、注释、尾部点实体、贴图锁定开关、小数位移、超范围撤回和 32 边形。未测用户原图、Windows 系统剪贴板、长期内存占用和 146,432 个固体的编译。当前构建只提供 Vulkan 和软件回退，无 OpenGL 切换可测。

### 处理方法

- 旧版每次鼠标移动都重绘三维场景，关闭进度框又可能重绘两次。现在只移动外框，场景未变时复用图像，视角与内容变化时重新绘制。软件绘制的大选区粘贴也会复用未选中原件的二维线框图。
- 全选世界固体做 Valve 220 平移或复制时，按源顺序分块写入，检查各块的语法、每个固体是否闭合以及是否越界。合并时调整字节偏移，重读后续实体。裁切每个面时复用两个临时数组。常规编辑和混合选区仍走通用路径。
- 复制后的 146,432 个六面体仅固体和面就需要 1,025,024 个节点。计入面后的总预算从 524,288 提至 1,048,576，非面节点仍限 262,144，文件仍限 128 MiB。与编译器的固体数限制相互独立。

### 复测

按文末命令生成合成图后，在项目根目录执行。下列命令只测试编辑器。

```powershell
$bin = "$PWD/build_qa/mass1217/bin"
$env:TEMP = $env:TMP = "$PWD/build_qa/mass1217"
$env:QT_PLUGIN_PATH = "$PWD/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
foreach ($n in 73216,36608) {
    $env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_$n.map"
    foreach ($shift in $null,"1") {
        $env:GAMS_BRUSH_SHIFT = $shift
        1..3 | ForEach-Object { & "$bin/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGrid* }
    }
}
$env:GAMS_BRUSH_SHIFT = $null
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_73216.map"
$env:GAMS_BRUSH_CANCEL = "1"
& "$bin/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGrid*
$env:GAMS_BRUSH_CANCEL = $null
$env:QT_QPA_PLATFORM = "offscreen"
1..3 | ForEach-Object { & "$bin/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGrid* }
```

回归通过 58 项单元测试和 64 项离屏界面测试。离屏跳过的 4 项 Vulkan 测试已在 Windows 原生组补测，原生组 13 项全部通过。原生组使用已有的合成 Turbine 地图集。

```powershell
$env:GAMS_BRUSH_GRID = $null
& "$bin/gams_tests.exe" '--gtest_filter=MapDocument.*:MapDraft.*:DraftHistory.*:MapCopy.*:SelectedBrush.*:PlayerClearance.*:MapDiagnostics.*:Adapter.*'
$env:QT_QPA_PLATFORM = "offscreen"
$env:QT_QPA_FONTDIR = "$env:SystemRoot/Fonts"
& "$bin/gams_ui_tests.exe" '--gtest_filter=BrushClipboard.*:BrushStamp.*:BrushSelection.*:ComponentTransform.*:SelectionMenu.*:BrushOwnership.*:SpecialPaste.*:MapEditor.ShiftDrag*:BrushReshape.*:BspTransfer.*:MapEditor.CancelPendingEntityConversion*:MapEditor.*Clipboard*:MapEditor.*Paste*:-BrushSelection.StressGrid*'
$env:QT_QPA_PLATFORM = "windows"
$env:GAMS_TURBINE = "$PWD/build_qa/round12/turbine"
& "$bin/gams_ui_tests.exe" '--gtest_filter=BspTransfer.Vulkan*:ViewPerformance.Round11TurbineMatrix:VulkanLifetime.*Selection*:VulkanPreview.*Selection*:EditorLayoutTest.Vulkan*Selection*:EditorLayoutTest.VulkanWorldDrag*:EditorLayoutTest.*Renderer*:EditorLayoutTest.VulkanStartsAcrossMaps*:MapEditor.ShiftDrag*'
```

## 第一轮 · 36,608 个固体的移动和复制

2026-12-17。录屏 31.5 秒时显示选中 36,608 个固体，状态栏提示点击放置。没有原图，采用同数量的合成 MAP 复现。基线为 `550f813` 加运行前工作区内已有的视口改动。测试使用 Windows、MSVC 2022、Qt 6 Release、RTX 5070 和 1440×900 四视图窗口。未改动真实地图。

### 实测

每轮打开同一份 MAP，按全图取景，顶视框选，按下鼠标，向右连续移动 12 步，松手，再按一次右方向键。Windows 组接着触发 Ctrl+D 对应命令，确认渲染器报告 Vulkan。前后各 3 个独立进程。单位为毫秒，表中按中位数 / P95 排列，P95 取排序后第 ⌈0.95n⌉ 个样本。只统计走完整个动作序列的轮次。旧版另有窗口手势中断的运行，未当成成功拖动样本。

| 操作 | 每版样本 | 原来 | 修改后 |
|---|---:|---:|---:|
| 框选到处理刷新 | 3 | 391.50 / 395.59 | 109.34 / 110.94 |
| 点击已选区到按下事件返回 | 3 | 2.16 / 2.36 | 2.23 / 2.27 |
| 拖动一步含事件处理 | 36 | 1256.20 / 1367.57 | 19.17 / 67.57 |
| 松手提交 | 3 | 3550.21 / 3561.33 | 1008.73 / 1067.00 |
| 方向键移动 | 3 | 3469.04 / 3480.63 | 946.62 / 1073.47 |
| 整组复制 | 3 | 2775.61 / 3411.07，失败 | 1351.84 / 1391.66，成功 |

计时覆盖 Qt 事件处理，不代表显示器实际帧间隔。首次拖动仍有较慢的刷新，按下耗时没有明显改善。仅 3 次样本的 P95 即最大值。修改后另测 12,064 个固体，3 轮共 36 步，拖动中位数 5.75 毫秒，P95 为 12.10 毫秒。大图 Shift 拖动复制单次 1,408.36 毫秒，含移动和放置。另一次在进度框取消复制，版本号和草稿字节均未变。

剪贴板组使用 Qt offscreen 隔离系统剪贴板，软件绘制。36,608 个固体，原版 2 轮、新版 3 轮。复制命令耗时中位数 612.78 → 331.20 毫秒，进入粘贴 572.19 → 277.86 毫秒。移动粘贴预览 24 → 36 步，中位数 664.53 → 73.54 毫秒，P95 为 702.68 → 85.46 毫秒。点击放置原先失败，新版中位数 1,165.34 毫秒。数据见 [逐次计时](../../benchmarks/brush_selection/timings.csv)。未测 Windows 系统剪贴板传输和原图。当前代码仅提供 Vulkan 和软件回退，无法验证 OpenGL 切换。

### 原因和处理

- 原先每步把每个面的每条边加入预览。这张图按 36,608 × 6 × 4 计算得到 878,592 条记录，包含共享边。粘贴还把所有副本加入临时场景。现在大选区只移动 12 条外框边，二维背景复用，放置时仍逐个处理。录屏场景是 MAP 编辑，尚无 BSP 叶区或 PVS 可检查，不需要改 HINT。
- 之前 73,216 个六面体仅固体与面就需要 512,512 个节点，超过 262,144 的预算。保留非面节点上限，加入面后的总上限调整为 524,288。使用多线程准备、按源顺序检查、一次提交。逐个核对副本位置和大小，另存副本重读后核对 SHA-256，验证三步撤销与复制重做。增加的容量可能提高峰值内存，未测长期占用。
- SDHLCSG 1.2.0 x64 的 CSG 在 32,768 个固体时返回 0，32,769 和 36,608 时返回 1，73,216 时同样报告 `Exceeded MAX_MAP_BRUSHES`。实际构建服务识别为 `compiler.brush_limit`，失败后原输入字节不变，小房间重试成功。hltools 1.26.0 的 CSG 通过了 36,608 和 73,216 两张图。73,216 压力图为上下两层，独立于编辑器复制结果。未测 hltools 的极限、完整 BSP/VIS/RAD 或游戏运行。

### 复现

先匹配本机教程索引并核验正文哈希。按 TWHL 的 [Why brushes can't be concave](https://twhl.info/wiki/page/Explanation:_Why_brushes_can't_be_concave)（71272c907001）选用凸六面体，按 [Compiling Introduced](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced)（fe489086c360）单独测试 CSG，参考 [Common Half-Life mapping problems & compile errors](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html)（fdf335155987）让几何远离坐标极限。数量边界取自本机工具运行结果。

从项目根目录运行以下 PowerShell，使用已构建的测试程序及本机已有工具。生成器只新建文件，已有同名压力图时直接复用并跳过生成。合成图按 208 列排列，间距 32，盒底 16×16，高 16～48，使用工具 WAD 的 BLACK_HIDDEN。图未封闭，不作为游戏地图。

```powershell
$bin = "$PWD/build_qa/mass1217/bin"
$tools = "$PWD/build_qa/editor/Release/compiler-toolsets"
$env:TEMP = $env:TMP = "$PWD/build_qa/mass1217"
foreach ($n in 12064,32768,32769,36608,73216) {
    if (!(Test-Path "build_qa/brush_stress/grid_$n.map")) {
        python -B tools/performance/brush_stress.py $n --wad "$tools/shared/sdhlt.wad"
    }
}
$env:GAMS_BRUSH_GRID = "$PWD/build_qa/brush_stress/grid_36608.map"
$env:GAMS_BRUSH_SDHLT = "$tools/sdhlt/tools"
$env:QT_QPA_PLATFORM = "windows"
& "$bin/gams_ui_tests.exe" --gtest_filter=BrushSelection.StressGrid*
& "$bin/gams_tests.exe" '--gtest_filter=MapDocument.*:Adapter.*:CompilerBuild.SyntheticBrushLimit*'
& "$tools/sdhlt/tools/sdHLCSG_x64.exe" -threads 4 -nolog -noinfo "$PWD/build_qa/brush_stress/grid_32769"
& "$tools/hltools/hltools.exe" csg -threads 4 -nolog -noinfo "$PWD/build_qa/brush_stress/grid_73216"
```

改用 `QT_QPA_PLATFORM=offscreen` 并设置 `QT_PLUGIN_PATH` 指向 Qt 插件目录可测剪贴板。单独设置 `GAMS_BRUSH_SHIFT=1` 或 `GAMS_BRUSH_CANCEL=1` 后运行同一压力用例可测 Shift 拖动或取消。单次直接命令应在合成图目录运行，输出与输入同名，勿在游戏目录执行。
