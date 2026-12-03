# GoldSrc AI Map Studio 产品方向

当前制图流程为建立固体、放置实体、实时查看并行走，最后编译地图。AI 是可关闭的建议侧栏。常用操作留在四视图，高级工具由菜单打开。[当前实现与范围](../editor-workspace.md)

## 历史产品架构评审稿

2026-11-25 · 范围为 GoldSrc / CS 1.6 地图 IDE 的设计审计。下列 P1.6–P7 功能均待实施和验收。

## 制图者在一个项目内完成什么

以 KZ 检查点为例。作者打开 MAP，在实体浏览器选中传送触发区，沿 target 跳到目的地，在属性表调整落点。界面显示改动前后的值和坐标，确认后产生一个可撤销的地图版本。第一人称预览可复走落点、显示玩家碰撞体、记录轨迹。作者可把这一版本送入 Compiler Studio，随后在同一项目比较源场景与编译后 BSP，打开对应构建的 QA。任何一步都能追溯到当时使用的地图版本。

| 工作面 | 作者可完成的动作 | 实施阶段 |
| --- | --- | --- |
| Compiler Studio、BSP Inspector | 探测工具、隔离编译、检查 BSP 和追溯历史；扩展编译前资产检查、资源统计和可定位的诊断 | P1/P1.5 已有基础，P4/P5 接入 |
| Entity Studio | 按类、名称或引用浏览实体；结合 FGD 修改属性、批量替换、保存模板、查看差异和撤销 | P1.6 先做只读 QA，P2 编辑 |
| Game Preview | 在独立 Godot 窗口看 MAP 草稿或已编译 BSP，切换艺术效果、兼容画面，试走并检查触发 | P3；P4 丰富资产 |
| Model Browser、Asset Manager | 查看 MDL 动画、包围盒与统计，浏览 SPR 帧和 WAD3 纹理，将选中的模型放入场景 | P4 |
| AI Entity Studio、Inspector、Advisor | 按描述提出实体组合，解释错误和依赖，针对纹理、碰撞、AllocBlock 与 KZ 路线提供证据或估算 | P5 |
| Plugin SDK、Brush Editor | 扩展分析器和命令；编辑 brush、纹理轴及实体，审阅 AI 生成的地图 | P6、P7 |

## 核实到的起点

| 证据性质 | 结果和边界 | 仓内依据 |
| --- | --- | --- |
| 本轮只读核查 | main 尚无提交，暂存和已跟踪 diff 为空，源码与报告均在未跟踪清单内。不能用空 diff 证明文件与历史版本相同 | 根目录 AGENTS.md、CMakeLists.txt、Git 状态 |
| P1 历史实测 | 32 项核心与流水线、1 项桌面工作流；CTest 三个入口通过。Valve SDK 对合成房间完成整链编译 | [P1 报告](../P1-report.md) |
| P1.5 历史实测 | 探测 8 个安装目录，7 个完成合成四阶段；统一 hltools CLI 仅验过模拟调用。初版核心回归 42 项，实图修正后 43 项通过，CTest 3/3；两种计数有重合 | [P1.5 报告](../P1.5-report.md)、[工具矩阵](../compiler/P1.5-matrix.md) |
| 实图历史实测 | 一张 arte_drift 副本，SDHLT x64 完整 VIS、extra RAD，468 个实体。复测保留 12 条警告，其中 2 条为静态目标缺失；四个源输入哈希一致 | [实图验收明细](../qa/p15-results/real-maps/arte_drift/618a0bf1-233e-4022-883a-9260e2f84822/arte_drift-report.md) |
| 估算与未验证 | BSP 已有光照采样格、纹理尺寸等统计；运行时 AllocBlock、插件实体行为、预览渲染和移动精度尚待独立校准。引用到的 MDL/SPR 文件名只能证明出现过该引用 | [现有 QA 规则](../qa/P1.5-rules.md) |

本轮以源码和归档报告为依据，未运行编译器、应用或测试。旧 P2 清单保留为历史记录；其中实体编辑、预览、AI 和 brush 工作分别排入 P2、P3、P5、P7。[旧清单](p2-backlog.md) · [阶段与验收](../roadmap/P2-P7-roadmap.md)

## 审核时要决定的边界

1. **谁能改图。** Qt 持有文档会话。人工、批量、模型拖放及 AI/插件提案最终进入同一个 MAP Core 事务。Diff 绑定基准版本，确认仅提交内存草稿；保存副本和启动编译分别由作者显式发起。
2. **预览结果代表什么。** MAP 视图服务于快速编辑，BSP 视图服务于复核特定编译产物。两者均标注来源。KZ 轨迹显示移动配置和校准状态，艺术效果独立切换。
3. **扩展失败时如何继续制图。** 预览、模型服务与第三方插件按需启用。AI 离线、插件退出或预览崩溃时，桌面仍拥有文档、构建与撤销历史。旧工程可直接打开。
4. **结果如何取信。** 规则诊断、静态估算、模型建议和运行时实测分别携带证据。历史编译结论绑定 build_id 与 BSP 哈希，编辑新版本后仍可查看旧报告。

[模块与目录](module-design.md) · [实体与事务](entity-studio.md) · [AI 契约](ai-system.md) · [插件契约](plugin-sdk.md) · [预览契约](preview-engine.md)

[资源依赖与冲突](asset-dependency.md) · [版本、快照与构建历史](version-management.md) · [架构修订报告](architecture-revision-report.md) · [阶段验收路线图](../roadmap/P2-P7-roadmap.md)
