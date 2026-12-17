# BSP 检查与实体关系

`describeEntities(const Bsp&)` 从已校验的 BSP 生成实体列表、按原顺序保存的字段、目标定义和引用状态。独立 BSP 浏览器直接使用此结果，打开文件时无需计算完整检查报告的叶区可见性排名。`evaluate` 继续通过同一个函数填充报告的 `entity_qa`。

用 `gams_tests --gtest_filter=Qa.*:Bsp.*` 检查合成数据和报告。桌面端的 `BspTransfer.*` 与 `Desktop.EntityWarningDoubleClickPropertiesAndSnapshotIdentity` 分别覆盖直接打开文件和从检查报告定位实体。
