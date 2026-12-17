# GAMS 更新服务

客户端在启动约 2.5 秒后检查一次，随后每 6 小时检查，也可以从「帮助 → 检查更新…」立即查看。软件按发布序号和已安装序号比较。编译器栏展示上游发布动态，每个家族单独记忆已提醒的序号，并链接到该版本的官方说明。离线时仍可正常编辑。首次安装和从 beta.1 升级需要手动取得 beta.2 或更新的便携包。

公开目录为 `/usr/share/nginx/html/gams/updates/`。入口是[签名清单](http://114.55.10.104/gams/updates/latest.json)。外层 JSON 的 `payload` 和 `signature` 都是 Base64。Windows 客户端用内置的 RSA-3072 公钥验证原始 payload 的 PKCS#1 v1.5 / SHA-256 签名，随后解释其中的软件版本、发布序号、长度、摘要以及编译器发布条目。

### x64 便携版原地更新

从「帮助 → 检查更新」下载软件更新。校验完成后，可先保存打开的地图，再点击「重启并安装更新」。编辑器沿用正常的退出确认。取消退出后可以继续编辑并稍后重试。已经发布的 beta.8 及之前版本只会保存 ZIP，首次切换到带此功能的版本需手动解压。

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

### 现有发布流程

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

2026-12-04 已发布 Windows x64 便携版 **0.1.0-beta.7**，软件序号 **7**。本版包含 F9 专家命令表、多地图窗口及实体标志等桌面更新。已从公开地址完整下载并校验签名清单、104,805,248 字节的 ZIP 和 SHA-256 `55c2546773546924342f46b945f65a05a0f87b5c7a94ea4076359dc7f37b95fe`。[下载 beta.7](http://114.55.10.104/gams/updates/GAMS-0.1.0-beta.7-win-x64.zip)

2026-12-03 已发布 Windows x64 便携版 0.1.0-beta.6，软件发布序号为 6。已实测完整解压启动、合成 RMF 导入及 MCP 初始化。公网回读的签名清单和完整 ZIP 校验通过，包大小为 104,645,242 字节，SHA-256 为 `7a8f1f8b8cf9d994c1b8822e5c583c99257cfe1228e4db0eba0ec65b3ade6d82`。[下载 beta.6](http://114.55.10.104/gams/updates/GAMS-0.1.0-beta.6-win-x64.zip)

1. 在根 CMakeLists.txt 提高 `GAMS_RELEASE_REVISION`（跨版本保持递增），确认 `GAMS_RELEASE_VERSION` 与准备发布的 ZIP 版本相同。构建 Windows x64 便携包，验证完整解压后能启动。
2. 在本机以 `Get-FileHash -Algorithm SHA256` 取得 ZIP 摘要。通过 SSH/SFTP 将 ZIP 上传到服务器私有目录 `/var/lib/gams-updates/`，例如 `incoming.zip`。使用现有 SSH 登录方式，凭据保存在发布环境。
3. 在服务器执行以下命令，将示例中的版本、序号和摘要替换为本次实值。程序会核对上传内容，在发布新清单前就位版本化 ZIP，并拒绝同名异内容的文件。相同参数可重试。

```sh
cd /var/lib/gams-updates
python3 publish.py app --zip incoming.zip --version 0.1.0-beta.3 --revision 3 --sha256 "$sha256"
```

发布成功后可删除本次私有暂存 ZIP，通过公网回读清单和 ZIP 核对摘要。已安装客户端下次检查时会提示。源文件的未发布修改不会触发通知。

本机发布公钥现可通过受限 SSH 命令上传软件 ZIP 并调用同一个签名发布器。服务端接收程序见 [receive_app.py](receive_app.py)。公钥在服务器的 authorized_keys 中使用 `restrict` 并固定执行此程序。`gams-release-check` 检查授权，`gams-release VERSION REVISION SHA256 BYTES` 从标准输入接收 ZIP 原始字节。在 Windows 上可用 Python 以二进制文件句柄连接 SSH 的标准输入。示例中的版本和序号仅适用于本次发布。

```python
import hashlib
from pathlib import Path
import subprocess

version, revision = '0.1.0-beta.5', '5'
package = Path(f'GAMS-{version}-win-x64.zip')
with package.open('rb') as stream:
    digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    stream.seek(0)
    subprocess.run(['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'StrictHostKeyChecking=yes',
                    'root@114.55.10.104', 'gams-release', version, revision, digest,
                    str(package.stat().st_size)], stdin=stream, check=True)
```

## 编译器发布监控

beta.3 的发布器从 GitHub Release 资产元数据中选取官方 SDHLT ZIP 或 HLTools Windows x64 ZIP，把 HTTPS 下载地址、长度和 SHA-256 加入签名清单。缺少可校验的 Windows 包时仅提供公告。客户端在 `gams.exe` 旁的 `compiler-toolsets` 目录准备新副本，检测通过后保存当前配置、目录和发布序号。旧版装在 AppData 的工具可通过「安装并使用」重新安装同版本。自动更新仅跟踪此配置当前启用的托管工具组，用户可在更新窗口关闭。源码变更、Linux 包和未签名的下载地址不会触发安装。

`gams-compiler-releases.timer` 按服务器时间每日 00:15、06:15、12:15、18:15 运行。服务只查询 SDHLT 与 HLTools 官方 GitHub Releases 的最新稳定版本。新标签会更新对应家族的序号。查询某个上游失败时保留该家族此前的记录，下一轮重试。可用 `systemctl list-timers gams-compiler-releases.timer` 查看下一次运行，用 `journalctl -u gams-compiler-releases.service` 查看结果。

其他编译器家族可由维护者在核对官方发布说明后手动发布。例如将 `tag` 和 `release_url` 设为对应版本及官方 HTTPS 公告地址，执行 `python3 publish.py compiler --name VHLT --version "$tag" --url "$release_url"`。相同公告可重试，自动检查会保留手动发布的记录。

私有目录中的 `publish.py` 对软件发布和编译器刷新共用文件锁。备份服务器时应一并保管私有目录的 `signing.pem` 与 `state.json`。生产私钥仅供发布服务签名，客户端内置公钥位于 feed.cpp。更换密钥需要先安排现有客户端的信任迁移。

## 2026-12-01 编译器自动安装验证

beta.3 的 8 项更新模块测试、9 项适配器测试、5 项桌面回归和 4 项 Linux 发布器测试通过。合成包复现 SDHLT 的 Win32/Win64 并列目录及共享资源，另一个合成包复现 HLTools 在全局帮助中报告版本的行为。测试覆盖摘要不符、缺少阶段、版本不符、取消安装、配置变化、重开后保留指定的 VIS。桌面程序从公网清单显示了两款编译器的安装按钮。第三方发行包的实际安装与地图编译未验证。

## 2026-12-01 发布验证

实测 beta.2 公网 ZIP 为 103,958,746 字节，SHA-256 为 `ef90275f5ea3a12b604d7b44c015c5bc6578548068001ef5ad2952717c24bf67`。从 ZIP 解压后验证了桌面启动、合成 RMF 导入和 MCP 初始化。4 项 Windows 签名与提醒测试和 3 项 Linux 发布器测试通过。用同一套客户端代码模拟较低的软件发布序号，实测自动提示软件、SDHLT、HLTools，下载结果与发布摘要一致，重复自动检查保持安静，手动检查可重新查看。服务器计时器已启用并手动执行过一次。后续定时轮次与未来第三方版本的实际兼容性待发布后验证。
