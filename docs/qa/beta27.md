# Beta 27 发布验证

2026-12-27，版本 `0.1.0-beta.27`，更新序号 29。起点为 `cdc7f4c` 和本地 131 项变更。Windows x64，MSVC 2022，C++20，Qt 6.8.1 Widgets，CMake Ninja Release，GoogleTest 1.15.2。测试使用合成数据及仓库固定样例。x86 程序在 WoW64 下运行。构建关闭独立视口、故障注入、在线助手和详细跟踪。

## 回归实测

发布前合成回归按架构和用例名去重，x64 通过 489 项，x86 通过 475 项。x86 跳过 3 项。下表按组记录通过次数，同一项可出现在多个组。checked 组在便携包副本中另测，未计入上述合计。

| 组别 | x64 | x86 |
| --- | ---: | ---: |
| features | 78 | 77（跳过 1） |
| core | 125 | 125 |
| ui | 81 | 81 |
| gpu | 32 | 27（跳过 1） |
| walk | 2 | 2 |
| regression | 62 | 62 |
| graph | 3 | 3 |
| isolated | 8 | 8 |
| clipboard | 15 | 15 |
| native | 94 | 93（跳过 1） |
| large | 7 | 未运行 |
| wad | 1 | 未运行 |
| checked-ui | 63 | 63 |
| checked-recent | 4 | 4 |
| checked-update | 18 | 18 |

## 首轮发现与复测

- x64 首轮桌面回归的字段帮助检查失败。两份新增 HLTools FGD 合计增加 346 个展开字段。补充 171 个说明条目、172 个中文标签映射和 4 个标志译名。保留原有逐字段说明、范围及示例校验，核对 18 份定义共 28,879 个字段。首轮记录为 `first-regression-x64.xml`。
- x64 首轮图形组有 1 项失败。126,000 个盒子使用每顶点 36 字节的紧凑格式后，静态缓冲只有 163,296,000 字节。测试改为按每个盒子 36 个顶点生成超过 260 MiB 的数据，仍要求大于 256 MiB，并检查画面、转向后上传量和释放。首轮记录为 `first-gpu-x64.xml`。
- x86 首轮工具选择测试把本机构建的 32 位模拟程序当成 64 位，浏览器回退测试也把安装成功与主机自动选择混在一起。现在分别检查模拟程序位数、安装目录和自动识别。另发现 WoW64 上的 32 位便携包缺少 64 位工具时不能自动选择内置 SDHLT。现在先找完整的 64 位工具组，缺失时再找 32 位 SDHLT。手动位数不变。首轮记录为 `first-features-x86.xml` 和 `first-regression-x86.xml`。
- 首次重新链接把构建目录的 x86 导入器覆盖，最近地图测试等待导入。停止该测试进程，重新链接后恢复已验证的便携导入器，再跑原生窗口组。中断记录为 `first-native-x86.log`。
- 初次未启用 WAD 复用用例，设置 `GAMS_WAD_QA=1` 后补测。保留每轮同名日志及 XML。x86 的光线查询用例受本机设备支持限制，跳过项不计为通过。构建有变量遮蔽、常量条件和类型转换等警告。
- 便携包的 x86 安装组首次有 1 项失败。模拟 ZIP 只含 32 位 HLTools 替身，不能按 64 位宿主的自动选择结果判断安装。测试现在分别检查匹配架构的发布与回退，以及自动选择拒绝位数不匹配的程序。仅重建两个更新测试程序，交付包未变。原始记录为 `first-checked-update-x86.xml`。

features 组覆盖四行路径、自动选择、混用和参数编辑、FGD、快捷键、对象属性及更新进度。Vulkan 组检查 MAP 与 F5 忽略旧版 OpenGL 设置，另测 BSP 视图。高内存场景和单独的 large 组仅在 x64 执行。未估算性能收益。

## 发布附件

| 文件 | 字节 | SHA-256 |
| --- | ---: | --- |
| GAMS-0.1.0-beta.27-win-x64.zip | 82,592,117 | `7815b3c4bfe607543a7c58f3db109fee194f4c8b027a675f8ea21452f6959c81` |
| GAMS-0.1.0-beta.27-win-x86.zip | 102,315,465 | `71d1b75209532530fb0125d02aa2b9146f8b04b51f9505ab4a2f168bd34027d2` |
| latest.json | 1,721 | `0c73f72ab46da3a3f5707ef622971cde1900118019aa122003a4b87def36172b` |

本地 Beta 26 两个 ZIP 与 GitHub 的大小及摘要一致。沿用依赖和工具，替换桌面程序、MCP 程序、手册、更新记录和使用说明。逐文件检查编译器不变，工具更新条目与官方地址、长度及摘要一致。未下载或替换编译器。两包均未发现 OpenGL 或 ANGLE 模块。

核验签名、程序位数、ZIP 和更新地址。两种架构均测试便携启动、RMF 导入、MCP 初始化、安装回滚和原地升级。用 Beta 26 标签中的安装脚本升级隔离副本，核对新版文件与额外的合成 MAP。x64 另测共享运行库、JMF 和 VMF 导入及本地 MCP HTTP 服务。

## 命令与记录

本机工作目录为 `build_release/publish-beta27`。保留构建脚本、每组过滤清单、日志、XML 和测量数据。以下命令从项目根目录执行，需使用空的构建目录和本机签名账户。

~~~powershell
$d = 'build_release/publish-beta27'
& "$d/build-x64.cmd"
& "$d/build-x86.cmd"
python -B "$d/run_all.py"
python -B "$d/suite.py" x64 wad
python -B "$d/package_check.py"
~~~

本轮修正后使用 `retry.py` 重跑受影响的测试组，使用 `resume.py` 完成两个架构的更新测试和 x86 包复测。解压副本通过 `Desktop.BundledProgramsMatchPortableArchitecture` 逐阶段读取程序的 PE 机器类型。

构建目标为 gams、gams_tests、gams_ui_tests、gams_update_tests。打包验证脚本调用 `pwsh -File services/updates/sign_github.ps1 -Directory $d`，将 `GAMS_TEST_RELEASE_MANIFEST` 设为清单绝对路径后运行两组更新测试。汇总记录见本机 `audit-packages.log`、`verify-local.log`、`upgrade-x64.log` 和 `upgrade-x86.log`。发布流程见[更新说明](../../services/updates/README.md)。

未运行完整仓库测试，未验证原生 32 位 Windows、其他显卡、真实地图、游戏或 HLDS。
