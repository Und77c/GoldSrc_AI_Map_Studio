# BSP 检查与实体关系

## BSP 数据与诊断

`describeLumps(const Bsp&)` 为检查报告和只读 BSP 页生成相同的 15 行数据块信息。浏览时复用已校验的 BSP，无需再次读文件或生成完整报告。编译诊断与数据块在检查报告里分开显示，导出仍保留完整报告。见[专项验证](../../docs/qa/merged-tools-1224.md)。

`describeEntities(const Bsp&)` 从已校验的 BSP 生成实体列表、按原顺序保存的字段、目标定义和引用状态。独立 BSP 浏览器直接使用此结果，打开文件时无需计算完整检查报告的叶区可见性排名。`evaluate` 继续通过同一个函数填充报告的 `entity_qa`。

用 `gams_tests --gtest_filter=Qa.*:Bsp.*` 检查合成数据和报告。桌面端的 `BspTransfer.*` 与 `Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity` 分别覆盖直接打开文件和从检查报告定位实体。
