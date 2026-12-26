# GAMS 更新与 GitHub 发布

## Beta版 27

版本 `0.1.0-beta.27` 使用更新序号 29。[签名清单](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.27/latest.json) 同时提供 Windows x64 和 x86 便携包。随包工具和独立编译器更新条目沿用 Beta 26。主程序更新保留额外文件。[发布验证](../../docs/qa/beta27.md)

## 测试版的编译器校验

编译器设置中的「高级工具组设置…」可以指定四个阶段的本地执行文件。在线更新仍单独校验包大小、摘要、文件路径和各阶段的发布版本。缺少阶段、版本不匹配或取消时不启用该包。

## 发布入口

发布仍按下文的 GitHub Releases 流程执行。旧服务器接收、发布脚本和定时服务已移除。保留 GitHub 清单签名、编译器清单和本地测试工具。[清理记录](../../docs/qa/trim-1224.md)

## Beta版 26

版本 `0.1.0-beta.26` 使用更新序号 28。[签名清单](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.26/latest.json) 同时提供 Windows x64 和 x86 的包大小与摘要。随包工具及编译器更新条目沿用 Beta 25。[验证记录](../../docs/qa/beta26.md)

## Beta版 25

版本 `0.1.0-beta.25` 使用更新序号 27。Windows x64 和 x86 共用[签名清单](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.25/latest.json)。内置工具和独立工具更新条目沿用 Beta 24 Fix 2。[升级验证](../../docs/qa/beta25.md)

从 Beta 21 起，Windows x64 和 x86 统一使用[项目发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/latest)。Beta 20 及更早的程序仍指向原来的服务，请手动下载适合系统的 ZIP，完整解压到新的可写目录并启动一次。

启动约 2.5 秒后检查一次，此后每 6 小时检查，也可从「帮助 → 检查更新…」手动检查。离线时可照常编辑。客户端从 [GitHub 最新正式发布的 latest.json](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/latest/download/latest.json) 获取清单，允许最多五次 HTTPS 重定向。清单不超过 64 KiB。`payload` 和 `signature` 均为 Base64，Windows 客户端用内置的 RSA-3072 公钥验证原始 payload 的 PKCS#1 v1.5 / SHA-256 签名。程序按自身位数选择 `app` 的 x64 摘要或 `app.x86` 的 x86 摘要，再从同一仓库的 `v版本号` 标签下载对应 ZIP。缺少 x86 摘要时拒绝更新。

## 内置编译器更新

客户端独立查询 [SDHLT](https://api.github.com/repos/seedee/SDHLT/releases/latest) 和 [HLTools](https://api.github.com/repos/speedrun-16/hltools/releases/latest) 的 GitHub Releases。x86 只查询 SDHLT。按数字比较正式版标签，只接受指定仓库对应的 `sdhlt-v版本.zip` 或 `hltools-windows-x64.zip`，要求有 SHA-256 和长度。上游的新版本信任 GitHub HTTPS 接口提供的摘要。帮助菜单同时检查 GAMS 签名清单。已知版本可用内嵌 [compilers.json](compilers.json)，同版优先签名清单，再用内嵌摘要。主程序始终要求有效签名。无法确认上游时标明已知版本，用户仍可导入该版本。

元数据请求限时 15 秒。下载 12 秒无数据或总时长超过 45 秒时停止。可随时点 GitHub 按钮中止直连并打开对应标签发布页。仅在窗口打开且用户点过手动下载时，每 1.25 秒检查系统下载目录中新增或变化的指定 ZIP，包括浏览器的 ` (1)` 等重名后缀。其他目录用选择按钮。原 ZIP 保留。

两条路径都先检查长度和 SHA-256。压缩包最多 64 MiB，解压总量最多 256 MiB。拒绝危险路径和链接，在临时目录逐项探测 CSG、BSP、VIS、RAD 和版本。安装完成后用文件锁及 `QSaveFile` 切换内置工具目录记录。失败、取消或编译占用时不切换。随包目录及早期版本保留，避免覆盖手动配置引用的程序。首次安装后跟随自动更新开关。旧版由 GAMS 管理且当前仍使用的工具组可在升级时迁移。详见[专项验证](../../docs/qa/compiler-github-1221.md)。

## Beta版 24 Fix 2

版本 `0.1.0-beta.24-fix.2` 使用更新序号 26。两个架构一起更新桌面程序、MCP 教程资源和多语言手册。签名清单保留此前的工具版本。升级验证以 Fix 1 副本为起点，检查额外 MAP 文件与新包逐文件一致性。

## Beta版 24 Fix 1

版本 `0.1.0-beta.24-fix.1`，更新序号 25，标签 `v0.1.0-beta.24-fix.1`。仅更新翻译相关界面与说明。Beta 24 仍可独立下载，工具清单和内置工具不变。[验证记录](../../docs/qa/beta24-fix1.md)

## Beta版 24

主程序序号 24，标签 `v0.1.0-beta.24`。x64 随包更新 HLTools 到 1.27.0，对应清单序号 3。x86 仅提供 SDHLT。两包沿用 Beta 23 的 SDHLT 1.2.0，独立更新清单仍提供 1.3.1。发布前逐字节对照 HLTools 官方包和上一版 SDHLT，按下方流程验证两个架构的原地升级。[验证记录](../../docs/qa/beta24.md)

## Beta版 23

更新序号 23，版本 0.1.0-beta.23，标签 v0.1.0-beta.23。Beta 21 和 Beta 22 可使用「帮助 → 检查更新…」。两种架构沿用 Beta 22 的编译工具。见 [下载页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.23) 和 [验证记录](../../docs/qa/beta23.md)。

## Beta版 22

主程序和发布页显示「Beta版 22」，签名清单使用 `0.1.0-beta.22` 和序号 22，标签为 `v0.1.0-beta.22`。Beta 21 可直接检查更新。发布前检查两种 ZIP，签名脚本会拒绝包含 Qt OpenGL、软件 OpenGL 或 ANGLE 模块的包。旧版升级器会保留包外文件，旧目录中可能还留有未使用的 DLL。[发布与下载](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.22) · [发布验证](../../docs/qa/beta22.md)

## 发布 Beta 21 及后续版本

1. 用户明确要求更新版本后，递增根 `CMakeLists.txt` 的 `GAMS_RELEASE_REVISION`，并同步设置 `GAMS_RELEASE_VERSION`。更新序号必须单调递增，版本后缀使用 `beta.N` 或 `beta.N-fix.M`。签名脚本读取这两个值。更新变更记录、手册及下载链接。构建和验证两种位数的便携包，命名为 `GAMS-版本号-win-x64.zip` 和 `GAMS-版本号-win-x86.zip`。把两个 ZIP 放在同一发布目录。
2. 核对 [compilers.json](compilers.json) 中的官方发布地址、长度、摘要与序号。Beta 21 沿用上次发布的编译器条目，只有确认上游变更时才更新对应条目并递增其序号。编译器公告随 GitHub 清单分发。旧服务器定时任务和上传脚本不再参与发布。
3. 用签名账户在 PowerShell 7 中执行 `./services/updates/sign_github.ps1 -Directory build_release/publish-beta21`，后续版本替换目录名。脚本从当前 Windows 用户的 CNG 密钥库打开 `GAMS.GitHub.Releases.Und77c.v1`，先与 `feed.cpp` 公钥匹配，再签发 `latest.json`。私钥不进 Git 或发布包。更换机器前应安全迁移签名密钥，丢失密钥会影响旧版的自动升级。
4. 将 `GAMS_TEST_RELEASE_MANIFEST` 设为清单的绝对路径，分别运行 x64 和 x86 的 `gams_update_tests.exe`，核验签名、架构和实际 ZIP。测试便携启动、安装回滚、地图保留和相关编辑器功能。
5. 推送已验证的源码提交和对应 `v版本号` 标签，在该标签下创建 GitHub Release 草稿。上传两个 ZIP 和 `latest.json`，核对三个附件的大小及 SHA-256 后发布并设为 Latest。通过公开地址回读清单和附件，核对版本及摘要。不要把发布标记为预发布，否则最新发布入口无法使用它。

### 便携版原地更新

从「帮助 → 检查更新」下载软件更新。校验完成后，可先保存打开的地图，再点击「重启并安装更新」。编辑器沿用正常的退出确认。取消退出后可以继续编辑并稍后重试。

主程序进度条下方显示已写入大小、清单中的包大小、近期下载速度和预计剩余时间。没有可用速度时显示「—」。剩余时间只估计传输过程，不含校验和安装。[本地分段下载测试](../../docs/qa/download-progress-1226.md)

更新程序随编辑器内置，在编辑器退出后读取同一次确认对应的更新包，复核 SHA-256 后把文件解压到安装目录内的临时工作区。安装按包内路径逐项替换，保留额外文件，最后替换主程序并从原路径启动。遇到文件占用或写入失败时，按相反顺序恢复已替换文件。整个操作使用当前用户的权限。

2026-12-04 在 Windows x64 临时目录中，使用合成软件包验证了等待旧进程退出、原地替换并启动新程序、保留额外文件、拒绝错误摘要与越界路径、文件占用时回退。界面用本地 HTTP 服务验证了下载校验失败后重试，以及取消退出后未保存的地图仍可编辑。本次验证未发布更新清单。

## 发布后续软件版本

### x64 便携包共用 .NET 运行库

在取得含两套自包含工具的 x64 ZIP 后，可用下面的命令生成一份单独的瘦身包。输出目录须已存在。在 Windows 打包机上使用 Python 3、.NET SDK 和与输入包运行库版本匹配的 win-x64 apphost pack。

```powershell
python services/updates/share_dotnet.py build_release/update-beta7/GAMS-0.1.0-beta.7-win-x64.zip build_release/GAMS-0.1.0-beta.7-win-x64-slim.zip
```

两个工具都从包内的 `mcp-http/` 加载 .NET。打包脚本逐字节核对同名依赖，把导入器专用的 DLL 和配置放到同一目录，并用 SDK 生成仍在 `map-import/Gams.MapImport.exe` 的启动程序。原有编辑器、MCP 程序和导入器托管代码均沿用输入 ZIP 的内容。同名文件内容不同或运行库版本不同时，命令会退出并报告冲突。

**2026-12-04 本地打包实测。** 对公开的 beta.7 x64 ZIP 和本地候选包使用相同的 Deflate 压缩级别，分别解压到同一磁盘的新目录并核对文件内容。

| 项目 | 原版 | 共享后 | 节省 |
| --- | ---: | ---: | ---: |
| ZIP 字节数 | 104,805,248 | 71,598,324 | 33,206,924 |
| 解压文件字节数 | 243,868,581 | 169,932,253 | 73,936,328 |
| 本机文件实际分配字节数 | 244,991,944 | 170,715,080 | 74,276,864 |
| 文件数 | 579 | 397 | 182 |

可运行 `python tests/integration/shared_dotnet_package.py 原版解压目录 瘦身包解压目录` 复验，两个目录都应直接包含 `gams.exe`。实测桌面启动、四份合成 JMF/RMF/VMF 导入结果比对、MCP HTTP 初始化、列出工具、调用地图检查以及停止服务均通过。启动日志确认两套工具使用候选包中的同一份 CoreCLR。在单独的候选包副本中运行导入与 MCP 界面 GoogleTest，9 项通过。该次比较使用 beta.7 原包和本机 x64 候选包。

### 旧版本发布记录（仅供查阅）

#### 2026-12-17 · 0.1.0-beta.20

[GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.20) 提供两个 Windows 便携包，发布序号均为 **20**。程序内更新只分发 x64 包。保存工作后，选择「帮助 → 检查更新…」，下载完成后点击「重启并安装更新」。x86 用户可手动下载 [32 位 ZIP](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.20/GAMS-0.1.0-beta.20-win-x86.zip)，解压到新目录后运行 `gams.exe`。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 80,944,862 | `588c645183606b81d1d430f6efdf4f59d9f1d9dff9c8036d8613dde6ad894a5a` |
| Windows x86 | 100,793,366 | `eaca46c962ce2cbac101003f88734c7dafb08de25c824f53d3a79d2b46312e79` |

在 Windows x64 上，用 beta.18、beta.19 各自的原版安装脚本升级隔离副本。升级前后均可启动，升级后的 471 个文件与 x64 发布包逐字节一致，额外放入的合成地图保持原样。两种架构的编译工具分别与对应的 beta.19 便携包逐文件比对，一致。

#### 2026-12-15 · 0.1.0-beta.19

[GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.19) 提供两个 Windows 便携包，发布序号均为 **19**。自动更新清单只分发 x64 包。可从「帮助 → 检查更新…」下载，保存工作后选择「重启并安装更新」。x86 用户请手动下载 [32 位 ZIP](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.19/GAMS-0.1.0-beta.19-win-x86.zip)，解压到新目录后运行 `gams.exe`。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 80,597,894 | `18b6790676d3c5d95610ee00bf0c4f8d84e4cfd109815ebd0f7b9234d07b3458` |
| Windows x86 | 100,464,291 | `07f8fc32134b1fedc561d27dce43669a7037ccf30ebfb01f6ada3f6d7ae104dd` |

在 Windows x64 上，分别用 beta.17、beta.18 原版安装脚本更新隔离副本。更新前后均可启动，升级后 471 个文件逐一匹配，额外放入的合成地图内容不变。两种架构均沿用各自 beta.18 的编译工具，未修改编译器发布条目。

#### 历史发布

Windows x64 和 x86（32 位）**0.1.0-beta.18** 共用发布序号 **18**。请从 [GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.18) 下载对应版本，完整解压到新目录。本次未修改独立的自动更新服务器。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 79,353,193 | `7db44fde095e1580049d5291db343461a0444aa2a0ea9f564173d2f0d04d1d3e` |
| Windows x86 | 99,257,865 | `683b764b694b0c39a178792d079dcde13c35951f3459cf8e834229750b71a643` |

两版使用 MSVC 2022 Release 构建，沿用各自 beta.17 包的编译工具，逐文件核对内容。F1 内置手册和 ZIP 中的 `docs/manual` 均已更新中、英、俄三种语言。

Windows x64 和 x86（32 位）**0.1.0-beta.17** 共用发布序号 **17**。两个便携包均在 [GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.17) 发布。自动更新服务器已提供 x64 版。可从「帮助 → 检查更新…」下载，保存工作后选择「重启并安装更新」。x86 用户请手动下载 [32 位 ZIP](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.17/GAMS-0.1.0-beta.17-win-x86.zip)，完整解压到新目录后运行 `gams.exe`。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 79,253,497 | `5636bf1506f69b8b39a4590b33a18e1c2a2a163f68b76ff48b86a52f9f1d8e66` |
| Windows x86 | 99,158,764 | `664d458767ff6382f6f70d48425490a4fcd1dd13e885876c8adf9ff8142ee954` |

两版均验证启动、合成 RMF 导入、MCP 标准输入输出和本机 HTTP 调用。用随包工具编译合成房间，x64 的 SDHLT、HLTools 和 x86 的 SDHLT 均完成 CSG、BSP、VIS、RAD。与各自上一版相比，编译器工具组的 27 个和 18 个文件分别逐字节相同。使用 beta.16 安装脚本升级 x64 临时副本，432 个文件核验通过，额外放入的合成 MAP 保持原样。x86 在 WoW64 下验证，未在原生 32 位 Windows 上测试。

Windows x64 **0.1.0-beta.16** 使用软件发布序号 **16**。在「帮助 → 检查更新…」获取新版，或从 [GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.16) 下载便携包。Windows x86 仍使用 beta.13。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 79,086,407 | `6efea97fc2727a8129a77e64d5cb4dfa74aee48d8c5173cbab8e235b0c050f39` |

实测用 beta.15 的原版安装脚本升级临时副本，重启自检通过。核对 431 个文件，额外的合成 MAP 内容保留。与 beta.15 相比只更新主程序、MCP、更新日志和使用说明。随包的 27 个编译器工具组文件逐字节相同。

Windows x64 **0.1.0-beta.15** 使用软件发布序号 **15**。x64 用户可在「帮助 → 检查更新…」中升级，或从 [GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.15) 获取便携包。Windows x86 仍使用 beta.13。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 78,886,093 | `f73b9a7fa34881b03511617a85fabf72f72faa78aa825f44920c86d73b5a9cdf` |

从 beta.13 和 beta.14 的 x64 副本分别用原版更新脚本升级，启动自检和 431 个包内文件校验通过，额外放入的合成 MAP 内容保持一致。与 beta.14 相比，随包的 27 个编译器工具组文件未变。解压副本通过 85 项桌面测试、13 项更新测试以及合成地图导入与 MCP 检查。

Windows x64 **0.1.0-beta.14** 使用软件发布序号 **14**。本次只在 [GitHub Release](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.14) 发布 x64 便携包，未更新独立的签名清单。完整解压到新目录后运行 `gams.exe`。32 位 Windows 仍可使用 beta.13。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 78,847,502 | `5baf430a5af696a6cec5db28d800798f430ea329da52e47d0984e2304739e5c8` |

解压后逐项核对 429 个文件，启动、合成地图导入和 MCP 检查通过。在解压副本中运行 54 项桌面测试与 13 项更新测试，均通过。Ctrl+1 演示保存在 `docs/media/overview/ctrl-1.gif`。

Windows **0.1.0-beta.13** 使用软件发布序号 **13**。x64 用户可通过「帮助 → 检查更新」升级。32 位 Windows 用户可从 GitHub 下载 x86 便携包。[发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.13)

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 77,282,792 | `990ba3c0b4d7e4b270385b14a1426e2638ec8e93804e31742f409032989e1f7f` |
| Windows x86 | 97,228,549 | `e2f8cdef813d614622e147f5e25660c58abd4895f92e631f0374be81acf64c38` |

在 64 位 Windows 上，两个便携包均已通过启动、合成 RMF 导入及 MCP 初始化检查。用 beta.12 自带的更新程序升级一份 x64 副本后，启动自检通过，424 个包内文件逐项匹配，原有合成地图的内容也通过了逐字节校验。

Windows **0.1.0-beta.12** 使用软件发布序号 **12**。x64 客户端可从「帮助 → 检查更新」原地升级。x64 便携包含 SDHLT 1.2.0 和 HLTools 1.26.0，x86 便携包含 SDHLT 1.2.0。两者均随包提供 `sdhlt.wad`。[GitHub 发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.12)

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 77,036,052 | `4982f21608a1183e0431018c2b2d1e1c74dbcb8d21d8625a69b473eb8a88bde3` |
| Windows x86 | 96,843,886 | `dd7afabfbb3aef64b523ee18b4f8c17fec81382c73015522cc633a913285f46d` |

两个包均在 Windows x64 上验证启动、合成 RMF 导入及 MCP 初始化。对 beta.11 的 x64 便携版副本执行原地升级后，新版启动自检通过，包内 421 个文件逐项校验通过，目录中原有的合成 MAP 字节保持一致。

Windows **0.1.0-beta.11** 使用软件发布序号 **11**。x64 客户端通过「帮助 → 检查更新」获取便携包，两个架构的 ZIP 均可从 [GitHub 发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.11) 下载。

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 71,952,659 | `472a49792fd954038f273c38c1af9d87b477564524ec7009d852a73feb7e41ff` |
| Windows x86 | 95,054,000 | `9b112a0880c051c09eb4d6a48342bfa5b1e9f6816f137029ed1dd35a66eaffd6` |

Windows **0.1.0-beta.10** 使用软件发布序号 **10**，新增道路与岩壁的自动接缝。x64 和 x86 便携包在 64 位 Windows 上分别通过 42 项编辑器测试和 12 项更新测试。使用 beta.9 的 x64 安装副本实测原地升级，新版启动成功，包内 398 个文件逐个校验通过，额外保存的合成地图内容保持完整。[beta.10 发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.10)

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 71,728,140 | `5c626eefacc33fa3424e4a8cdbdf5e0a6173623112082d7fc47b3da6b648295a` |
| Windows x86 | 94,845,240 | `e2616b39a1c1bf7a1dfd82e35276c4c72130c3ee7bc0657a7502492adffc368a` |

Windows **0.1.0-beta.9** 使用软件发布序号 **9**。两个便携包均在 Windows x64 上解压验证，x86 版通过 WoW64 运行。beta.8 及更早版本的 x64 客户端收到提醒后，需将下载的包手动解压一次。后续版本可从 beta.9 的更新窗口原地安装。[beta.9 发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.9)

| 便携包 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Windows x64 | 71,691,969 | `c772233fedb1dd26fdde87da2df8ed92311462e83c8ab96e6d8ca6671e042635` |
| Windows x86 | 94,811,307 | `1f46c148276ceeae0997e86befdb510340db0e2ddc7f74e10edb14ed3f39df96` |

Windows **0.1.0-beta.8** 使用软件发布序号 **8**。x64 便携包共用 .NET 运行库，ZIP 为 71,626,993 字节，SHA-256 为 `d9786e8b166f19a7f445760d0ef93a623bec9db01dcf05b169e5af0e9443348a`。桌面端通过签名清单发现 x64 ZIP，x86 包从 GitHub Release 下载。[beta.8 发布页](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/tag/v0.1.0-beta.8)

2026-12-04 已发布 Windows x64 便携版 **0.1.0-beta.7**，软件序号 **7**。本版包含 F9 专家命令表、多地图窗口及实体标志等桌面更新。已从公开地址完整下载并校验签名清单、104,805,248 字节的 ZIP 和 SHA-256 `55c2546773546924342f46b945f65a05a0f87b5c7a94ea4076359dc7f37b95fe`。

2026-12-03 已发布 Windows x64 便携版 0.1.0-beta.6，软件发布序号为 6。已实测完整解压启动、合成 RMF 导入及 MCP 初始化。公网回读的签名清单和完整 ZIP 校验通过，包大小为 104,645,242 字节，SHA-256 为 `7a8f1f8b8cf9d994c1b8822e5c583c99257cfe1228e4db0eba0ec65b3ade6d82`。

## 2026-12-01 编译器自动安装验证

beta.3 的 8 项更新模块测试、9 项适配器测试、5 项桌面回归和 4 项 Linux 发布器测试通过。合成包复现 SDHLT 的 Win32/Win64 并列目录及共享资源，另一个合成包复现 HLTools 在全局帮助中报告版本的行为。测试覆盖摘要不符、缺少阶段、版本不符、取消安装、配置变化、重开后保留指定的 VIS。桌面程序从公网清单显示了两款编译器的安装按钮。第三方发行包的实际安装与地图编译未验证。

## 2026-12-01 发布验证

实测 beta.2 公网 ZIP 为 103,958,746 字节，SHA-256 为 `ef90275f5ea3a12b604d7b44c015c5bc6578548068001ef5ad2952717c24bf67`。从 ZIP 解压后验证了桌面启动、合成 RMF 导入和 MCP 初始化。4 项 Windows 签名与提醒测试和 3 项 Linux 发布器测试通过。用同一套客户端代码模拟较低的软件发布序号，实测自动提示软件、SDHLT、HLTools，下载结果与发布摘要一致，重复自动检查保持安静，手动检查可重新查看。服务器计时器已启用并手动执行过一次。后续定时轮次与未来第三方版本的实际兼容性待发布后验证。
