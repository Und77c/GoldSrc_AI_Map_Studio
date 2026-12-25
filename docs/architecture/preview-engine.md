# Game Preview 与 Qt–Godot IPC v1

本页为 P3 协议草案。现有 IPC 预留说明（历史路径 services/ipc/README.md，Git 版本 7db42e6） 只约定 BSP 的只读路径、哈希、版本与请求 ID。P3 由 Qt 显式启动独立 Godot 4.x 子进程并提供预览窗口，进程内渲染和输入循环由 Godot 管理；关闭该窗口释放快照租约，Qt 文档会话继续工作。

## 两种地图来源，两种显示模式

| 来源 / 模式 | 可以回答的问题 | 数据与界面标记 |
| --- | --- | --- |
| MAP 草稿 | 实体放在哪，指定 brush 是否遮住路线，改动是否改变落点 | MapDocument 指定 revision 导出平面求交后的凸体三角面、纹理轴、实体和近似碰撞；未支持的面或缺纹理显示占位。状态栏显示 MAP、版本、未烘焙 |
| 已编译 BSP | 某次构建的面、子模型、烘焙光照与碰撞数据是什么 | 只从验证通过的 BSP 提取所需几何、texinfo、lightmap/style、model/hull 与实体。显示 build_id（独立打开时仅指纹）和 BSP 哈希 |
| GoldSrc Compatibility Preview | 查看当前档案下的原纹理、光照、碰撞体、触发与移动近似 | 使用源数据和显式兼容配置，列出外部 WAD、特殊表面、动画样式等未支持项，显示校准状态 |
| Artistic Preview | 查看雾、色调、动态灯光与后期处理下的构图 | 视觉设置保存在预览配置；模式切换保留相机、坐标和模拟条件，编辑 MAP 灯光实体另走事务 |

MAP/BSP 来源与显示模式独立选择。P3 可用基础材质和模型包围盒，P4 通过资产索引加载 MDL、SPR 和外部纹理。选中预览中的实体只向 Qt 发送 ID 和来源版本；移动手柄或模型拖放只产生意图，实际地图修改须在 Qt 查看 Diff 并提交。

## L1–L5 预览能力

等级按当前输入、预览器版本和配置记录。各级通过对应夹具才可宣称支持；视图可列出部分能力与缺项。P3 第一个可交付版本以 **BSP 的 L1–L3** 为目标，先完成几何、纹理、烘焙光照与碰撞，再扩展 MAP、玩家运动和实体行为。

| 等级 | 能力和数据 | 验收观察 |
| --- | --- | --- |
| L1 空间 | BSP 世界与 brush 子模型的可见面、位置、坐标轴和自由相机 | 非对称房间的三轴、面朝向和子模型位置与夹具一致 |
| L2 表面 | texinfo/UV、内嵌纹理、显式指定 WAD 的纹理及有效光照样式的烘焙采样 | 有方向的测试纹理与亮暗梯度落在预期面；无采样面、缺资源及未支持的 style 分别标注 |
| L3 碰撞 | 在 L2 场景叠加指定 BSP hull，显示扫掠起止、命中面和净空 | 墙面、低顶、台阶的固定探针有预期命中/未命中结果。缺 hull 时标记不可评估 |
| L4 玩家模拟 | 按选定配置、输入和固定步长回放站立/蹲伏、跳跃、滑坡与 KZ 轨迹 | 同一快照和输入重放得到一致的逐 tick 结果，界面列出配置及校准状态 |
| L5 实体交互模拟 | 在 L4 上实现列明的实体行为、触发链和事件时序 | 合成传送区记录进入与到达；遇未实现行为，实体面板与事件轨迹均显示 **Unknown**、classname、实体 ID 和原因，该分支停在此处 |

**显示模式独立于能力等级。** Artistic Preview 记录艺术灯光和后期参数，用于看构图；GoldSrc Compatibility Preview 显示 BSP 数据、模拟配置与遗漏项，用于检查编译结果、碰撞和已支持行为。两种模式共享同一输入指纹。切换模式不会升级能力等级。未实现的实体行为在所有等级统一显示 `Unknown`，不生成成功触发事件。

**实际引擎运行验证是单独的证据来源。** 只有经授权的目标 GoldSrc 客户端/服务端运行记录才可标为实测，并注明客户端或服务端观测范围、构建版本、BSP SHA256、模组、配置及记录。L5 仍属于模拟。真实引擎证据可用于比较误差，不能据单一样本认证整个预览器。P3 首版也不以具备真实运行记录为前提。

## 传输与生命周期

拟用 Qt 启动子进程并监听随机端口的 IPv4 loopback TCP，Godot 主动连接。进程私有启动通道传入端口与一次性随机 nonce，不将 nonce 写入命令行或日志。首帧验证 nonce，成功后绑定 sessionId 并关闭额外连接入口。大块资源放在每会话只读快照目录，由 Qt 管理租约。地图加载通过许可的资源句柄，不接受来自对端的任意路径。可用性、吞吐与断线行为在 P3 合成测试验证。

帧为 **4 字节无符号大端长度 + 指定字节数的 UTF-8 JSON**。v1 提议最大 1 MiB 控制帧；先验长再分配，处理半帧/粘帧。快照文件在控制通道外传递。公共字段为 protocol_version、session_id、type、request_id 或 event_seq。request/response 使用相同 request_id，event 独立单调编号；error 包含 code、message、可选 location。握手以主版本匹配、次版本取共同值与能力交集为准；必需能力缺失显示原因。

| 方向 | 消息 | 参数 / 处理 |
| --- | --- | --- |
| Godot → Qt → Godot | hello / welcome | 支持的版本范围、nonce、能力；返回选定版本、session_id、帧限制、心跳间隔。握手前仅允许 hello |
| Qt → Godot | open_snapshot | snapshot_id、来源、revision 或 build_id、已校验只读路径、sha256、资源清单和格式版本；先验证根、长度、文件哈希及边界再加载 |
| Godot → Qt | response / scene_ready | open_snapshot 的成功响应仅表示受理。加载成功事件含原 request_id、snapshot_id、对象计数、遗漏项；失败发 scene_failed 并保留上一帧有效场景 |
| Qt → Godot | set_mode、set_camera、show_collision、simulate、cancel | 场景操作均带 snapshot_id；simulate 增 profile_hash、输入序列、tick 范围，返回轨迹句柄与参数摘要 |
| Godot → Qt | selection_changed、trigger_event、trajectory_ready | 携带快照、对象句柄、模拟 tick；Qt 丢弃旧场景迟到事件，找不到唯一源实体时定位到只读 BSP |
| 双向 | ping / response、close_snapshot / response、shutdown / response | 超时取消；释放租约后才清回收文件。关闭时给予退出期限，超时只结束本会话子进程 |

以下为 open_snapshot 合成示例。path 始终位于本会话导出根下；sha256 标识该 path 的实际字节。对于 MAP，path 指向场景包，source_sha256 另记 MAP 快照哈希。BSP 输入可用经许可的只读 BSP 副本，校验后使用 Qt 导出的几何/碰撞包，清单列出每个依赖的格式、大小和哈希。

```json
{
  "protocol_version": "1.0",
  "session_id": "s1",
  "type": "request",
  "request_id": "q7",
  "method": "open_snapshot",
  "params": {
    "snapshot_id": "s1-map-17",
    "source": "map",
    "revision": 17,
    "path": "snapshots/s1-map-17/scene.bin",
    "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
    "source_sha256": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
    "format_version": 1,
    "assets": []
  }
}
```

Qt 维护 launching → handshaking → ready → loading → active。加载失败回到先前 active 或 ready。断线废弃旧 session 和在途请求，不重放输入；用户重开时重新握手并发送当前所选完整快照。重复的请求 ID 与同内容返回已知状态，异载荷返回 ID_CONFLICT。心跳连续超时报告 DISCONNECTED；其他约定错误有 UNSUPPORTED_VERSION、HASH_MISMATCH、INVALID_SNAPSHOT、STALE_SNAPSHOT、CANCELLED。并发加载只发布最近一个仍有效的请求，旧结果释放租约。P3 优先以完整快照切换；增量更新待有性能数据后再引入。

## 坐标、碰撞和 KZ 模拟

模拟内部使用 GoldSrc 地图单位，输入以 tick、按键、视角和移动意图记录。拟约定 GoldSrc 的前/左/上 (+X/+Y/+Z) 映射 Godot 的前/左/上 (−Z/−X/+Y)，显示坐标为 s·(−y,z,−x)，s 为配置的显示比例。顶点、法线、平面、相机和 hull 使用同一变换及逆变换；视距、跳距和速度回报为地图单位。三基向量、单面绕序、非对称房间和实体朝向都须做往返夹具。

| 子系统 | 分级实现的模型 | 对比依据 |
| --- | --- | --- |
| 第一人称与碰撞 | 自由相机/玩家视角分开；按档案选择站立/蹲伏 hull。BSP 走经过验证的碰撞树做扫掠，MAP 使用派生凸体；显示接触点、平面和净空 | 固定起点做墙面滑动、低顶、台阶和斜坡测试，注明来源和缺失 hull |
| 玩家移动 | 固定步长，保存 tick 时长、重力、摩擦、地面/空中加速、最大速度、跳跃与蹲姿参数、算法版本 | 同一输入重复播放，比较逐 tick 位置、速度、着地时刻。没有参照轨迹时显示“模拟，未校准” |
| KZ 路线 | 用户标起跳边、候选落点与分段输入，叠加轨迹、速度、离地和着地位置。报告注明距离口径（中心位移或边到边） | 按移动档案和输入序列复算，记录失败段与误差。可达性结论仅覆盖该输入 |
| 触发预览 | 按档案实现选定 trigger_teleport 与目的地等白名单行为，显示进入/触发/传送事件；未实现的 class 或外部插件行为显示 Unknown | 合成触发区、多个目的地、缺失目标和未知类分别验收 |

真实 CS 版本、FPS 配置及模组可能影响运动；由以后单独获准的参考轨迹给出逐 tick 误差、水平落点偏差和触发次序。在此之前不得标注引擎实测或据此认证 KZ 成绩。
