# GoldSrc BSP v30 检查范围

读取器按小端 32 位版本号、15 对有符号的 offset / length 解码 124 字节头部。所有非空区间都必须位于头部之后。检查先比较剩余长度，再建立已界定的字节视图。独立 lump 的非空区间重叠视为损坏。零长度区间可共址。纹理目录可用 -1 表示空槽，重复的合法纹理偏移只解码一次。各几何记录可以引用同一个有效目标。

| ID | Lump | 每条记录的字节数或解析方式 |
| --- | --- | --- |
| 0 | Entities | 以 NUL 终止的实体块和引号键值 |
| 1 | Planes | 20 |
| 2 | Textures | 目录、40 字节 miptex、四级 mip、内嵌调色板或外部 WAD 引用 |
| 3 | Vertices | 12 |
| 4 | Visibility | 原始字节和叶子引用偏移 |
| 5 | Nodes | 24 |
| 6 | Texinfo | 40 |
| 7 | Faces | 20 |
| 8 | Lighting | 原始 RGB 字节和面的采样起始偏移 |
| 9 | Clipnodes | 8，经典有符号子节点 |
| 10 | Leaves | 28 |
| 11 | Marksurfaces | 2 |
| 12 | Edges | 4 |
| 13 | Surfedges | 4 |
| 14 | Models | 64 |

节点的负子索引按叶子编号处理。负 surfedge 使用扩展宽度后取反，最小有符号整数不会溢出。引用校验覆盖面、平面、贴图信息、边、顶点、叶、模型和碰撞节点。读取器在第一个结构错误处返回具体规则和位置。安全读取上限为每文件 256 MiB、每纹理目录 65,536 个槽。MAP 静态信息读取上限为 128 MiB。

QA 使用 INFO、WARNING、ERROR、FATAL，输出契约在 resources/qa.schema.json。空的 VIS、Lighting 或 Clipnodes 记录为信息，缺少几何数据给出提示，缺失世界实体数据或模型报告错误。潜在纹理风险统计包括尺寸、最大纹理面积和单轴超过 512 的个数。实际 AllocBlock 使用量留待引擎实测。本阶段仅检查 VIS 与光照引用起点，不解压 PVS 或重建每个面的完整光照采样布局。

格式参考 [Valve SDK bspfile.h](https://github.com/ValveSoftware/halflife/blob/master/utils/common/bspfile.h)。本项目独立实现读取器。
