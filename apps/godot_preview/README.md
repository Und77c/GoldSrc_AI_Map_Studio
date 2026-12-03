# Godot BSP Viewer

## 第一人称与轨迹

**First person · Record** 从当前选择的出生点或自由相机进入。相机位置按站姿眼高换算为 hull 中心。游戏式输入只在录制期间捕获，Esc 或窗口失焦会结束录制并恢复观察相机。**Replay trajectory** 每个物理 tick 重放一行输入，并逐项核对位置、速度、站蹲、接地和接触法线。

每 tick 为 10 ms，单段最多 12,000 tick。内存中保留本快照最近一段录制。重新录制会替换它，关闭或切换快照会释放它。轨迹的绿色路径为接地、橙色为空中，起跳和落地分别用绿色与蓝色短线表示。完成的飞行段包含起止 tick、峰高、起跳前与峰值水平速度、中心水平位移。走下边缘也记作飞行段，IPC 摘要的 jump_pressed 区分主动起跳。

支持世界模型及无旋转的静态 func_wall。交互实体的模型在开始前按数量提示排除。站姿采用 Hull 1，蹲姿采用 Hull 3。移动使用独立扫掠与固定步长，水域、梯子、传送、移动平台及各服插件行为均未校准。[参数、夹具与结果](../../docs/P3.2-report.md)

从 GAMS 的 BSP Inspector 打开独立预览窗口。该工程以 Godot 4 的 Compatibility 渲染器显示经 Qt 验证的场景包。单独打开 project.godot 会显示桌面端入口提示。

| 模式 | 数据与操作 |
| --- | --- |
| BSP Preview | 有静态采样的面将 RGB 光照乘入纹理。无采样面按原纹理显示 |
| GoldSrc Texture Preview | 使用 mip 0、GoldSrc 调色板和原纹理坐标。以 { 开头的纹理按调色板索引 255 镂空。未解析的纹理显示棋盘格 |
| Lightmap Preview | 按 UV2 读取静态 style 0 图集。紫色标记缺少静态采样的面。其他 style ID 保留在场景包中 |
| Collision Preview | 灰色几何提供位置参照，绿色截面表示所选 hull 在指定高度的 SOLID 区域。Hull 0 解释 Nodes/Leaves；Hull 1–3 解释 Clipnodes 和具有符号的 contents 终点 |

同一个 **Collision slice** 开关可在任一模式叠加或隐藏截面。当前截面限定在所选模型的水平范围外扩 64 u 内，矩形取景外边缘来自显示范围。没有分割的终点、未知 contents 和复杂度超限分别给出说明。实体使用 classname 与 targetname 标签，有 origin 的实体按其坐标显示，无 origin 的 brush 实体使用编译边界中心。没有空间位置的逻辑实体只计入实体总数。

右键环绕，中键平移，滚轮缩放，右键加 WASD 飞行。若有出生点会从第一个出生点进入，**Go to spawn** 切换下一个，F 返回整体。切换预览模式保留视角。

场景单位与 GoldSrc 相同。GoldSrc 的 (x,y,z) 对应 Godot 的 (−y,z,−x)。碰撞平面、模型平移和实体共用该变换。渲染使用顺时针正面、按纹理与光照页分组的 ArrayMesh。场景中不创建 Godot 物理碰撞体。

在 Collision Preview 里选 **3D hull** 可旋转查看 SOLID 与相邻非 SOLID 的分界。范围可选单个模型、世界与静态墙、全部编译模型的原始姿态。终点根只计数。可关闭 Edges，或改选 **Z slice** 查看已有水平截面。**Probe view 256u** 显示从相机出发的路径、首次接触位置、距离及法线。探针报告使用 GoldSrc 坐标。

第一人称的 **CS 1.6 · DLL reference** 采用 10 ms 干地规则。旧算法可选 P3.2 legacy。逐 tick 精度、参考数据与限制见 [P3.3 验收报告](../../docs/P3.3-report.md)。基础渲染见 [P3.1 验收报告](../../docs/P3.1-report.md)。
