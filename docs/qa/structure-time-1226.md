# 大型合成结构图编译计时

2026-12-26，本机 Windows x64，AMD Ryzen 5 5600X，6 核 12 线程。工作区基线为 `cdc7f4cd69f54e43f2f52eaa5c4707f1b2e1481f`，已有 88 项未暂存修改和 29 项未跟踪文件，暂存区为空。保留[初始状态](../../build_qa/structure-time-1226/baseline.txt)及[原有差异统计](../../build_qa/structure-time-1226/diff-before.txt)。

## 实测

**只看结构约 10.38 秒，标准编译约 79.53 秒**。下表单位为秒。每轮从同一份 MAP 重新开始，在独立空目录中依次运行四个工具。计时用 Python `perf_counter`，从启动各进程前到退出后，含启动和文件读写。结构时间取 CSG 和 BSP 之和，标准时间取四阶段之和。中位数逐列计算。可见性和光照合计占总时间约 86.94%。

| 轮次 | CSG 几何处理 | BSP 空间划分 | 只看结构 | VIS 可见性 | RAD 光照 | 标准编译 |
|---|---:|---:|---:|---:|---:|---:|
| [1](../../build_qa/structure-time-1226/n16_1.log) | 1.2241 | 9.8867 | 11.1108 | 41.0604 | 27.3596 | 79.5308 |
| [2](../../build_qa/structure-time-1226/n16_2.log) | 0.7636 | 9.6069 | 10.3705 | 42.5727 | 26.7356 | 79.6788 |
| [3](../../build_qa/structure-time-1226/n16_3.log) | 0.7633 | 9.6150 | 10.3783 | 42.4275 | 26.6632 | 79.4690 |
| 中位数 | 0.7636 | 9.6150 | 10.3783 | 42.4275 | 26.7356 | 79.5308 |

## 测试条件与复现

- 选用 16 × 16 个相互连通的房间，室内总尺寸为 6,144 × 6,144 × 192 地图单位。每间有 4 根柱子、2 个箱体、1 根梁和 1 盏灯，门洞交错。全图 3,238 个世界笔刷，256 盏灯，1 个出生点，1 种 GRID 纹理。MAP 大小 1,717,118 字节，SHA-256 为 `f150d34c83721622edfa368d07b5b45ba0259922dab7ee880b46bacad8d814e3`。
- 使用现有 `build_release/Release/compiler-toolsets/sdhlt/tools` 内 SDHLT 1.2.0 x64。12 线程，工具设置自动追加 `-low`，VIS 普通模式，RAD 默认 8 次反弹。输入为合成 MAP、测试夹具 `tests/fixtures/room/grid.wad` 和内置 `shared/sdhlt.wad` 的副本。
- 在项目根目录依次执行下列命令。[本机计时脚本](../../build_qa/structure-time-1226/measure.py)会创建各轮独立目录，复测时换用未占用的轮次号，避免覆盖现有日志。[逐轮数据](../../build_qa/structure-time-1226/results.jsonl)和表中的原始日志保留在本机。

```powershell
python -B build_qa/structure-time-1226/measure.py 16 1
python -B build_qa/structure-time-1226/measure.py 16 2 3
```

每轮在 `build_qa/structure-time-1226/n16_轮次号` 内按以下参数运行，程序从上述工具目录按绝对路径调用。

```text
sdHLCSG_x64.exe -threads 12 -nowadtextures level
sdHLBSP_x64.exe -threads 12 level
sdHLVIS_x64.exe -threads 12 level
sdHLRAD_x64.exe -threads 12 level
```

## 验证和限制

- **实测** 3 轮 12 个阶段退出码均为 0，均生成了门户文件和 BSP v30。检查 15 个数据段边界、灯数、可见性和光照数据是否非空，以及叶子和面的引用起点。每轮均有 22,304 个面、4,297 个叶子。三轮输出均约 5.38 MiB，碰撞节点数分别为 7,621、7,641、7,440，可见性数据大小也略有差异。未验证碰撞行为是否完全一致。
- **编译器估算** 容量表的光照贴图分配项 `AllocBlock` 为 70/64，超过表中参考值。编译成功，游戏内兼容性仍未验证。
- **未验证** 未计入编辑器 F9 预检、资源打包或载入时间。未运行游戏、HLDS 或回归测试。未测试真实地图、其他工具组、快速 VIS 或高质量光照。不同布局的可见范围和灯光开销不同，不能只按笔刷数量换算耗时。

### 教程依据

按 `catalog.json` 选题，用 `reading.json` 的 URL 和 SHA-256 校验了本机原文。[Compiling Introduced](https://twhl.info/wiki/page/Tutorial:_Compiling_Introduced) 说明各阶段的用途，[How to fix those leaks](https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks) 说明封闭外壳和门户文件的关系，[R_speeds and lag reduction](https://www.slackiller.com/tommy14/rspeeds.html) 提示用实墙和错位通道限制长距离视线。对应原文哈希前缀依次为 `fe489086c360`、`523027b12e67`、`03643864ffb5`。以上资料仅用于选取场景和核查步骤，表中计时全部来自本次进程测量。

## 清理核验

保存报告和三轮外部日志后，按[清单](../../build_qa/structure-time-1226/manifest.json)核对 SHA-256，删除本次 24 个临时文件和 3 个空目录。包括 MAP、BSP、WAD 副本、中间文件和重复日志。复查 24 个路径均已不存在。按删除前文件系统报告的分配量合计释放 27,680,816 字节，约 26.4 MiB。
