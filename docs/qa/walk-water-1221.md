# F5 游泳和机关联动专项 · 2026-12-21

## 体验路线

用本轮 [Windows x64 测试版（已清理）](refine-1224.md#archive-walk-water-1221) 打开[泳池工程](../../tests/fixtures/room/walk-water.gams)。固定的[合成 MAP](../../tests/fixtures/room/walk-water.map) 和[泳池 WAD](../../tests/fixtures/wad/pool.wad) 仅用于预览测试。

1. F5 自动传送到水里。按 Ctrl 潜至[池底](../../build_qa/walk-water-1221/finalroute/dive.png)，伤害区会扣血。
2. 按住 W 和空格游上对岸，经过治疗区，停在[关闭的栅门](../../build_qa/walk-water-1221/finalroute/bank.png)前。
3. 按 E，观察[门升起](../../build_qa/walk-water-1221/finalroute/door.png)。走上传送带后松开 W，被送到[终点](../../build_qa/walk-water-1221/finalroute/finish.png)。Esc 返回编辑器。

## 实测

以提交 `56a1d5bc7aa667ddca336ad171d9879cbae60e49` 及[已有工作区差异](../../build_qa/walk-water-1221/baseline.txt)为基线，63 个已修改文件、29 个未跟踪文件，无暂存。使用 Windows、MSVC 2022 x64、Qt 6、CMake Ninja Release、GoogleTest。只运行[本次新增的 9 项](../../tests/integration/walk_entities.cpp)。

| 项目 | 结果 |
| --- | --- |
| 深度、视线和碰撞 | 水纹理、内容笔刷和水实体均区分涉水、游泳及浸没。斜向上游、下潜、保持水面和阻挡面通过。 |
| 呼吸和液体 | 测试半条命运动配置下的空体积、水、黏液、熔岩。缺氧后扣血，离水后回气，恢复因缺氧损失的生命。 |
| 上岸 | 水面 152、岸高 160 时可上岸继续前进。岸高 220 或头顶有低矮阻挡时不能穿过去。 |
| 区域和按钮 | 延时开关、冷却、伤害每半秒结算、治疗上限、接触一次按钮、致死及重置、重力比例延续与复位通过。 |
| 门、墙与传送带 | 接触开门、按键切换门、到位后传送带反向通过。可重复区域经两个中继控制可切换墙，在人离开后恢复碰撞与显示。 |
| 实际窗口 | F5 按键测试临时写入旧 `opengl` 设置并验证实际报告 Vulkan，退出恢复原偏好。到达 X≈448 的门口、X≈624 的终点，退出后原始 MAP 字节未变。测试目录[未发现 OpenGL 文件](../../build_qa/walk-water-1221/modules.log)。 |

[首次构建](../../build_qa/walk-water-1221/initial-build.log)在字段改名尚未完成时中断，完成实现后[重新构建](../../build_qa/walk-water-1221/second-build.log)成功。[初测](../../build_qa/walk-water-1221/trial.log) 7 项中有 2 项断言失败。1.9 秒时人已站在岸上但 X 约为 76，改成先检查跨过 X=64 的岸沿，再继续走 0.3 秒检查 X 超过 100。另一处检测门的玩家包围盒压入旁边 8 单位高的传送带，抬高探测位置后单独检查门。补齐墙体和触碰测试后[9 项通过](../../build_qa/walk-water-1221/mechanisms.log)。

[普通缩放](../../build_qa/walk-water-1221/route.log) 和 [200% 缩放](../../build_qa/walk-water-1221/dpi.log)通过后，复核[界面截图](../../build_qa/walk-water-1221/dpi/dive.png)发现窄窗口中导航条下方露出被截断的坐标。隐藏重复标题，并纠正按 E 操作门时的提示。

[最终构建](../../build_qa/walk-water-1221/final-build.log)的[普通缩放 3 轮](../../build_qa/walk-water-1221/finalroute.log)和 [Qt 200% 缩放 1 轮](../../build_qa/walk-water-1221/finaldpi.log)共 36 次用例执行全部通过。复核[高 DPI 水下画面](../../build_qa/walk-water-1221/finaldpi/dive.png)，顶部已无残留坐标，开门后提示正确。

## 实现依据与未验证项

参数依据项目自带的 [CS 中文实体定义](../../resources/fgd/Counter-Strike/counter-strike.zh-CN.fgd)。视线方向游动、无输入下沉参考 [Valve 移动逻辑](https://github.com/ValveSoftware/halflife/blob/master/pm_shared/pm_shared.c)，伤害区的开关与接触处理参考 [Valve 触发器实现](https://github.com/ValveSoftware/halflife/blob/master/dlls/triggers.cpp)。本次实现采用编辑器自身碰撞、视口和预览计时。Ctrl 下潜、12 秒氧气、浮出水面恢复和重生是试走规则。

未用真实地图、未启动游戏或 HLDS、未编译 BSP、未运行回归或打包。没有用游戏实测对齐速度与伤害数值。未覆盖全部门轴、初始开启的各类组合、真实鼠标转向、受阻重生和多人规则。静态水体可游泳，未模拟可升降水位、列车、完整战斗与模组脚本。没有性能收益估算。

## 清理核验

按[本轮文件清单](../../build_qa/walk-water-1221/rebuildable.csv)删除 459 个编译中间文件、测试执行程序与缓存，实测合计 578,833,394 字节（552.02 MiB）。清单残留 0 项。保留当前测试版、依赖、固定样例、各轮截图和日志。清理前后测试版 SHA-256 均为 `2C0A05A476387233A4587491304DFC0AE6024BC78F1521BF6C6E689D33F3D1E6`。已核验本地链接和 Git 差异。

## 复现命令

在项目根目录使用独立的新 QA 目录。

```powershell
& F:/VSBuildTools2022/Common7/Tools/Launch-VsDevShell.ps1 -Arch amd64 -HostArch amd64 -SkipAutomaticLocation;
$b='build_qa/walk-water-repeat'
New-Item -ItemType Directory -Force "$b/tmp","$b/route","$b/dpi"
$env:TEMP=$env:TMP="$pwd/$b/tmp"; $env:Path="$pwd/.deps/bin;$env:Path"; $env:QT_PLUGIN_PATH="$pwd/.deps/plugins"; $env:QT_QPA_PLATFORM='windows'; $env:QT_FORCE_STDERR_LOGGING='1';
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /nologo" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams_ui_tests gams
$env:GAMS_WATER_SHOTS="$pwd/$b/route"
& "$b/gams_ui_tests.exe" "--gtest_filter=WalkEntities.Water*:WalkEntities.F5Water*" --gtest_repeat=3
$env:QT_SCALE_FACTOR='2'
$env:GAMS_WATER_SHOTS="$pwd/$b/dpi"
& "$b/gams_ui_tests.exe" "--gtest_filter=WalkEntities.Water*:WalkEntities.F5Water*"
```
