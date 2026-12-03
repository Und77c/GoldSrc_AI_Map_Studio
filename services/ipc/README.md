# Qt–Godot 预览会话

## P3.3 三维碰撞与移动配置

握手能力 `hull_shell_v1` 支持 `show_collision` 的 `geometry="shell"`。可选参数有 hull（0–3）、model、scope（0 单模型，1 世界与静态墙，2 全部编译模型原始姿态）、edges 和 visible。省略 geometry 继续使用水平切片。当前活动请求完成时发送 collision_ready 或 collision_failed，包含 request_id、snapshot_id、polygons、triangles、terminal_roots 及 error。切换模型或关闭场景可以取代正在构建的显示请求。

scene_ready 的 cs_reference_profiles 数组按 AA 10、100 给出校准配置哈希。simulate 的 profile_hash 可选取其中一项。原有 kz_profiles 哈希继续选择 P3.2 规则。

## P3.2 轨迹请求

hello/welcome 协商可选能力 `kz_motion_v1`。支持此能力时，scene_ready 的 kz_profiles 顺序给出 air acceleration 10、100 的档案哈希。以下请求均使用活动快照 ID。继续兼容只协商 v1 BSP 预览能力的调用方。

| 请求 | 字段与结果 |
| --- | --- |
| simulate | start 为 GoldSrc 中心坐标 [x,y,z]；air_acceleration、profile_hash 指定档案；inputs 每行为 [前进量,右移量,yaw,pitch,跳,蹲]。移动量范围 −1..1，角度为弧度，yaw 0 朝 GoldSrc +X，正值向左。first_tick 默认为 0，last_tick 为行数减 1 |
| trajectory_ready | 在受理应答之后返回事件，trajectory_id 为对应请求 ID。包含快照 ID、参数指纹、轨迹 SHA256、末状态和最后一个完整飞行段。每帧最多推进 16 tick，输入上限 12,000，同时受 1 MiB 控制帧限制 |
| trajectory_samples | trajectory_id 加 first、count，从零开始取最多 128 条。返回 [完成的 tick 序号,中心坐标,速度,接地,蹲姿,最后接触法线]，向量采用 GoldSrc 轴。tick 序号从 1 开始 |
| cancel | 取消指定活动任务，返回确认并发出 trajectory_failed/CANCELLED。运行中换图或关闭会取消任务；旧句柄失效。完成结果在下一个任务或清理前可分页读取 |

档案或输入错误会在受理前返回错误。遇到缺 hull、不可处理的 contents 或卡入实体会终止计算。单独的 Qt–Godot 集成测试用仓库合成房间验证了完整导入、两次独立运算、哈希一致和逐 tick 数据读取。

P3.1 由 PreviewSession 启动用户指定的 Godot 4 程序。Qt 使用本机 IPv4 随机端口，将端口、私有快照目录和一次性 nonce 放入子进程环境。hello/welcome 协商 v1.0 和能力交集后关闭监听。帧使用四字节大端长度与 UTF-8 JSON，每帧最多 1 MiB。

Qt 为每次打开或重载生成 UUID，将一个自包含场景包以仅新建方式写入临时会话目录，发布前关闭文件并设置只读。open_snapshot 携带包长度、包 SHA256、BSP SHA256 和格式版本；匹配同目录构建清单时附 build_id。查看器只接受该目录内与快照 ID 对应的文件名，对同一份已读字节先验哈希再解析。所有纹理和图集内置于包中。

打开请求先收到 response，成功加载后才收到 scene_ready。scene_failed 保留上一有效画面。Qt 同时只发送一个加载请求，后续重载合并到最新选择。场景指令校验 snapshot_id；事件按 session、event_seq 和打开请求 ID 关联。Godot 缓存最近 256 个请求的答复，重复 ID 与不同内容返回 ID_CONFLICT。

支持 open_snapshot、close_snapshot、set_mode、show_collision、set_camera、ping、shutdown。Qt 每秒检查会话，常规超时 15 秒、加载超时 120 秒。断线或进程退出后丢弃会话；桌面端 Reconnect 使用新 nonce 和 session 重开冻结字节。场景切换、正常关闭和进程退出均回收对应文件租约。显式关闭桌面程序时给予子进程退出期限。

[协议设计](../../docs/architecture/preview-engine.md) · [原生生命周期测试](../../tests/integration/preview.cpp) · [分帧与过期请求测试](../../tests/integration/preview_protocol.py)

## P1 历史预留
P2 拟由桌面进程显式启动 Godot 4.x 预览器。首个请求包含 protocol_version、已校验的只读 BSP 路径、SHA256 和 request_id，回复返回 request_id 和实际加载状态。P1 只保留契约，不注册传输、不声明预览可用。
