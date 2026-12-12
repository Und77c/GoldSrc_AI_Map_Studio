# BSP Core 与 P3.1 场景导入

`inspectBsp` 在查询叶区或投影纹理前，拒绝零法线、非有限平面参数和非有限纹理轴或偏移。世界模型的可见叶区数必须排除保留的 0 号叶区。错误位置指向 `Planes[i]`、`Texinfo[i]` 或 `Models[0]`。

`WorldPvs::topLeaves` 继续按偏移复用计数。新偏移的行必须先完整解码。若叶区集合与上次解码相同，就复用对应的世界面集合。只额外保留上一行，不跨地图缓存。回归用例见 `Bsp.*` 和 `Qa.*`，可单独启用 `Qa.DISABLED_DenseVisibilityTiming` 测量重复行。

检查报告用 `bsp.t_junction` 标记疑似 T 形接缝。检查器按模型 0 的面范围读取有向边，将共面世界面的角点按坐标建立索引。其他面的顶点落在一条边的两端之间时，记录长边所属面的原始 BSP 面号和接点坐标。两个短面共用同一坐标时，每个长边面只报一次。已知面积为零或顶点偏离平面的面由几何检查单独报告。候选比较超过 33,554,432 次或结果超过 65,536 条时，报告注明本项检查未完成。[三矩形合成 BSP](../../tests/fixtures/t_junction.h)

检查器按 BSP 面号遍历有向边，覆盖世界模型、子模型，以及没有光照采样的面。构成面的扇形三角形全部面积为零，或顶点偏离该面引用的平面时，报告为该面列一条 `bsp.face_geometry` 警告，显示纹理名和命中原因。最大偏离距离按垂距 `|n·p − d| / |n|` 计算。判定允许 BSP 单精度坐标和平面系数的舍入误差。纹理槽缺失时显示「未知」。[三面合成 BSP](../../tests/fixtures/face_geometry.h)

BSP 检查和预览输入保留 256 MiB 上限。读取器按打开时的文件大小申请缓冲，在返回前检查实际字节数和最终文件大小。预览依赖的 WAD 共用这一读取路径。

VHLT 只运行 CSG、BSP 时会留下空的 Visibility、Lighting 数据块。检查器可读取这种中间 BSP 的零值占位记录，场景导入显示无烘焙光照的面。非零越界偏移仍由引用和采样范围检查报告。相关回归在 `tests/unit/p15.cpp`。

P3.2 对实体增加 instance_origin 与 static_wall。前者保留该实体实例的原点，后者标记有效、无旋转的静态 func_wall。碰撞层按实例处理平移，共用内联模型的两个墙实体各自保留位置。触发器、动态 brush 和无效原点不进入静态碰撞列表。

inspectBsp 负责 BSP v30 目录、记录大小、引用、实体、纹理、Lighting 范围与有向树检查。importScene 接收同一份不可变字节和显式 WAD 路径，再从已经检查的 lump 视图解码。Godot 的输入格式只包含派生面、纹理、光照页、碰撞树、模型、实体和源指纹。

- 每个纹理槽保持原始 miptex 编号。内嵌 mip 优先，外部纹理按显式 WAD3 的顺序匹配同名目录项，并校验各级尺寸、偏移及 256 色调色板。
- 使用带符号的 Surfedge 找边起点，按面平面和 side 确定各扇形三角形的朝向。零面积三角形计数后跳过。每个模型使用自己的 firstface/numfaces。
- 纹理 UV 来自原始坐标投影。光照格使用 16 u 网格、像素中心偏移，以及所有激活 style 的 RGB 跨度。CPU 只把 style 0 装入 512×512 图集。
- 平面和有向树独立于视觉网格。导出根节点、子节点、叶内容、模型边界、原点与平移，供查看器按指定模型和高度解释真实 BSP 数据。
- 单文件读取上限 256 MiB，场景包上限 128 MiB。导入器对角点、纹理像素、图集页和树记录另设上限。超出限制返回诊断。

[单元测试](../../tests/unit/preview.cpp) · [非对称合成夹具](../../tests/fixtures/preview.h)

`BspWorld::loadVisibility` 校验 BSP v30 并读取世界模型的节点、叶区、PVS 和面区间。调用 `leafAt` 用世界坐标找叶区，`visibility` 解码该叶的 VIS 行并按世界模型的面号去重。PVS 位 0 对应世界叶区 1。返回值保留缺失或损坏数据的原因。构建历史只读取统计所需的数据，视口通过同一类的 `load` 另外取得面多边形。[合成对照测试](../../tests/integration/history_visibility.cpp)

在校验各面的 Lighting 范围时，`Bsp::topLightFaces` 保留 RGB 采样最多的 10 个受光面。样式共享同一张采样网格时，按网格点数乘有效样式数统计。范围覆盖世界模型和子模型，面号采用 Faces 块中的原始下标。纹理名经 Texinfo 的 miptex 槽解析，包括只保留纹理头的外部 WAD 纹理。检查报告的 `statistics.lightmap_summary.top_faces` 保存 `face_index`、`texture`、`rgb_samples`，缺失纹理名为 JSON null。新报告没有受光面时返回空列表；读取旧报告时允许缺少该字段。

## 四个光照样式槽均已用满的面

检查器验证每个面的 Lighting 范围时读取四个无符号样式字节。255 代表空槽，0 是有效编号。四槽都有样式且有对应采样数据的面进入 `statistics.lightmap_summary.full_style_faces`，按 BSP 面号排列，保存 `face_index`、`texture` 和槽位顺序的 `styles`。缺少纹理名时保存 null。此表涵盖所有符合条件的面；光照采样排名仍单独取前 10 个。[合成 BSP](../../tests/fixtures/light_styles.h)

## 全图叶区的 PVS 排名

`WorldPvs` 保存检查过的 VIS、叶区和面的引用表。视口、同视点比较和全图排名共用行解码与世界面去重逻辑。生成检查报告时，`topLeaves()` 遍历世界模型中的非实心叶区，共用同一 VIS 偏移的叶区复用计数。同分时保留叶区号较小者。任一参评叶区缺少有效行时，全图排名标为无法判断。

报告字段 `statistics.visibility_summary` 保存状态和 `top_leaves`。每行包含 BSP 叶区号 `leaf_index`、潜在可见叶区数 `visible_leaves`、候选世界面数 `candidate_world_faces`。[三叶区合成 BSP](../../tests/fixtures/leaf_ranking.h) · [报告测试](../../tests/unit/qa.cpp)

## 世界模型的纹理面数

`Bsp::worldFacesByTexture()` 按已校验的模型 0 起始面号和面数遍历 Faces，每个面只计一次。经 Texinfo 和 miptex 槽取得纹理名，按大写名称合并，空键表示无名纹理。没有世界模型时返回错误，存在世界模型但其中没有面时返回空表。统计可用于没有 VIS 数据的 BSP。

## 玩家出生点的原点

树结构及跨块引用校验通过后，检查器从世界模型的 hull 0 根节点定位玩家出生实体的原点。与视口共用平面判侧和叶区查询，仅对内容为 `CONTENTS_SOLID`（−2）的叶区生成 `bsp.spawn_in_solid` 警告。报告保留 BSP 实体下标、类名、坐标和叶区编号。该查询不需要 VIS。读取不到三个有限坐标的实体跳过此项检查。[合成房间](../../tests/fixtures/room/spawn-in-solid.map) · [检查器测试](../../tests/unit/qa.cpp)
