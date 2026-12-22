# 特殊纹理与 AAATRIGGER 四组实编 · 2026-12-21

**本张合成图中，HLTools 1.26.0 加 `-nullifytrigger` 和 SDHLT 1.2.0 默认设置的特殊纹理处理结果一致。** 触发器保留实体、模型、触发目标和体积，两边都没有写入它的六个渲染面。未在游戏里触发。

[合成 MAP](../../build_qa/real-textures-1221/fixture.map) · [共享 sdhlt.wad](../../build_qa/shared-wad-1221/compiler-toolsets/shared/sdhlt.wad) · [普通 grid.wad](../../tests/fixtures/room/grid.wad) · [全部命令、返回码和 SHA-256](../../build_qa/real-textures-1221/runs.json) · [读回明细](../../build_qa/real-textures-1221/observations.json) · [逐组比较](../../build_qa/real-textures-1221/comparison.log)

## 实测条件

基线 56a1d5b，工作区已有 140 个跟踪文件修改。Windows x64，直接调用本机 beta.23 验证目录已有的真实编译器。使用与 GAMS 新默认设置相同的触发器参数。未经过 F9 界面。SDHLT 本机版本为 1.2.0，未以源码查阅的 1.3.1 代替实测。

四个隔离目录输入相同，每份 MAP 的 SHA-256 均为 `2836c5044b5f30624f3e677646000bf956b2558cbf0914cc64635a9ee932de0e`。共享 WAD 包含 27 个名称，脚本逐一核对 MAP 中使用的纹理名集合。几何样例包括密闭房间、普通方块、切面、碰撞、六种水流、旋转门、触发区域和天空顶。CSG、BSP、VIS、RAD 都设 2 线程，RAD 设一次反弹，保留各自的 WAD 打包默认值。全部 16 个进程退出码均为 0。四份最终 BSP 均读回为版本 30，保留在下表。

| 结果文件 | CSG 触发器开关 | 触发器面 | 总面 | 碰撞节点 | 原始日志 |
| --- | --- | ---: | ---: | ---: | --- |
| [SDHLT 默认](../../build_qa/real-textures-1221/sd.bsp) | 无 | 0 | 230 | 228 | [CSG](../../build_qa/real-textures-1221/sd-csg.log) · [BSP](../../build_qa/real-textures-1221/sd-bsp.log) · [VIS](../../build_qa/real-textures-1221/sd-vis.log) · [RAD](../../build_qa/real-textures-1221/sd-rad.log) |
| [HLTools 按 GAMS 设置](../../build_qa/real-textures-1221/hl.bsp) | `-nullifytrigger` | 0 | 230 | 228 | [CSG](../../build_qa/real-textures-1221/hl-csg.log) · [BSP](../../build_qa/real-textures-1221/hl-bsp.log) · [VIS](../../build_qa/real-textures-1221/hl-vis.log) · [RAD](../../build_qa/real-textures-1221/hl-rad.log) |
| [HLTools 原生默认](../../build_qa/real-textures-1221/hl_raw.bsp) | 无 | 6 | 236 | 228 | [CSG](../../build_qa/real-textures-1221/hl_raw-csg.log) · [BSP](../../build_qa/real-textures-1221/hl_raw-bsp.log) · [VIS](../../build_qa/real-textures-1221/hl_raw-vis.log) · [RAD](../../build_qa/real-textures-1221/hl_raw-rad.log) |
| [SDHLT 保留面](../../build_qa/real-textures-1221/sd_keep.bsp) | `-nonullifytrigger` | 6 | 236 | 227 | [CSG](../../build_qa/real-textures-1221/sd_keep-csg.log) · [BSP](../../build_qa/real-textures-1221/sd_keep-bsp.log) · [VIS](../../build_qa/real-textures-1221/sd_keep-vis.log) · [RAD](../../build_qa/real-textures-1221/sd_keep-rad.log) |

## BSP 证据

- 主对照为前两行。两边均有 3 个模型、73 个节点、51 个叶子，VIS 数据相同。按模型、顶点、朝向、纹理名和纹理轴匹配表面后，逐面光照数据及每个叶子引用的面集合相同。比较三个模型四套树的分割平面、前后子树和末端内容，12 组均相同。
- 四组均有 `trigger_multiple` 实体 `test_zone`、模型 `*1`、目标 `test_door` 和 `wait=1`。模型范围从 (368, 268, 48) 至 (432, 332, 176)。模型单独查询中心为内部，向 X 正方向移 80 单位后为外部。模型的体积未被删掉。该结果不代表游戏中玩家会被它挡住。
- 每组对世界模型取 81,600 个位置，触发器模型取 11,907 个位置，每处查 Hull 0–3。四组对应的内容序列摘要一致。反向对照两组的世界碰撞树 1、2 结构和部分世界光照记录有差异，节点总数相差 1，未推断成触发器开关造成的差异。
- 主对照文件大小分别为 87,436 和 88,580 字节。HLTools 嵌入普通 `GRID`，SDHLT 的 worldspawn 保留 `grid.wad;` 外部依赖。主对照的纹理、顶点、面引用和光照等数据块有排列差异。不能直接用文件哈希判断处理效果。

| 测试位置 | 两个主对照实测 |
| --- | --- |
| `AAATRIGGER` | 模型 0 面，纹理表也没有该名称。两组保留面设置都得到 6 个同名面 |
| `NULL`、`SOLIDHINT`、`NOCLIP` | 普通方块 6 面，三种单面标记各剩 5 面。前两者保留碰撞，NOCLIP 中心在 Hull 1–3 为空 |
| `BEVEL`、`BEVELHINT` | 单面标记侧外 8 单位不扩张，对侧仍扩张，均剩 5 面 |
| `CLIP`、`CLIPHULL1/2/3` | 无渲染面。CLIP 只在 Hull 1–3 有碰撞，编号版只在对应 Hull 有碰撞 |
| `CLIPBEVEL`、`CLIPBEVELBRUSH` | 前者只在标记侧取消扩张，后者左右两侧均不扩张。均无渲染面 |
| `HINT`、`SKIP`、`SPLITFACE` | X=13 处存在 1 个 HINT 分割节点，无 HINT 或 SKIP 渲染面。相交方块得到 14 个 GRID 面，普通对照为 6 面 |
| `black_HIDDEN` | BSP 保留该面，但叶子没有引用它 |
| `ORIGIN`、`BOUNDINGBOX` | 旋转门中心字段 (532, 300, 112)，边界字段 (520, 260, 40) 至 (600, 340, 184) |
| `CONTENTEMPTY`、`CONTENTWATER`、`sky` | 中心内容分别为空、水、天空。天空处 Hull 1–3 有碰撞 |
| 六种 `!cur_*` | 0、90、180、270、up、dwn 的中心内容码依次为 −9 至 −14，逐一相同 |

## 教程依据与复现

按 catalog.json 的主题和 reading.json 的 URL 核对本机缓存全文 SHA-256。TWHL [Hint Brushes](https://twhl.info/wiki/page/Tutorial:_Hint_Brushes)（70bc7f49e654）用于单面 HINT、其余 SKIP 的布置。[Doors](https://twhl.info/wiki/page/Tutorial:_Doors)（edbb935e4d43）用于把 ORIGIN 和门体放在同一实体。[Compiling Introduced](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced)（fe489086c360）用于确认四阶段顺序。教程只指导样例设计。上述数据均来自本次实际产物。

[生成及编译脚本](../../build_qa/real-textures-1221/compile.py) · [只读 BSP 分析脚本](../../build_qa/real-textures-1221/compare.py)。保留原目录，复现时在项目根执行以下命令，脚本会使用本机现有文件。具体参数见上方命令清单。

```powershell
$b='build_qa/real-textures-repeat'
New-Item -ItemType Directory $b -ErrorAction Stop
Copy-Item build_qa/real-textures-1221/compile.py,build_qa/real-textures-1221/compare.py $b
$env:TEMP=$env:TMP=(Resolve-Path $b).Path
python "$b/compile.py"
python "$b/compare.py"
```

## 范围及清理

未启动游戏或 HLDS，未验证触发回调、水流推力或画面。未测试其他地图、SDHLT 1.3.1、x86、其他参数组合或性能。未下载或替换编译器，未改写真实地图，未运行项目回归或打包。保留合成输入、四份 BSP、日志、测量数据和复现脚本。

按[本轮清单](../../build_qa/real-textures-1221/cleanup.csv)逐项核实并清理 28 个工作副本和中间文件，删除文件长度实测共 976,931 字节。未测磁盘分配块的变化。
