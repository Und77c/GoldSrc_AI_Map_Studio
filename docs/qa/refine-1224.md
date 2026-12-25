# 历史测试版与功能整合专项记录

基线为 7db42e62d401755d770c04081c6d0035a4218d2c。开始时 167 个修改、39 个删除、19 个未跟踪文件，暂存区为空。[初始状态](../../build_qa/refine-1224/baseline.txt)和[差异统计](../../build_qa/refine-1224/diff-before.txt)。

## 第一轮清理范围

只处理上次核对的 166 个旧测试目录根层。保留 consolidate-1224、trim-1224、editor、构建工具和 Vulkan 头文件，保留发布区和所有地图、原始报告、截图、测量数据及日志。跳过不可访问目录、链接、其他脚本使用的版本及用途不明的文件。有其他程序的 13 个目录不动 Qt 依赖。清单内的 440 个模拟程序来自 110 组四个同摘要测试桩，未涉及真实编译工具。

[逐文件清单](../../build_qa/refine-1224/verified-history.csv)包含相对 build_qa 的路径、字节数和 SHA-256。清理前逐一检查白名单、实际路径、目录联接、硬链接数、字节数、摘要及独占打开权限。以下为报告中使用的旧程序记录，历史版本不指向新程序。

实测 [1,724 项全部清理](../../build_qa/refine-1224/history-result.txt)，逻辑大小 9,274,015,072 字节，F 盘可用空间增加 9,268,060,160 字节。包含 166 个 gams.exe，以及同批的测试程序、独立进程、模拟测试工具和重复 Qt 库。索引中的旧程序摘要用于核对版本，无法用摘要还原旧程序。若要重新运行这些历史目录里的测试脚本，需要重新构建对应版本。

## 第二轮合并

- 地图编辑和测试都通过 `planTextureReplacement` 计算需要改动的面，保留隐藏物体、选区、比例、未提交预览及 WAD 声明的处理。移除草稿内单独的整图替换实现。测试中单个固体转换走原有批量接口，移动通过一般变换完成，跟练计数使用同一入口。
- 实体关联图菜单共享复制、粘贴、保存操作的创建逻辑。按实体类型、画布只读状态和剪贴板状态设置可用性。编译设置、运行阶段、续编核验和编译器 WAD 查找共用 `StageTool`。
- 第一次增量构建发现跟练测试还有两处调用旧接口，[失败记录](../../build_qa/refine-1224/changes-build.log)。迁移完成并重新编译，[构建记录](../../build_qa/refine-1224/refined-build.log)。

## 第三轮问题复现与验证

1. [天空盒失败记录](../../build_qa/refine-1224/sky-red.log)。同一 worldspawn 含多个 skyname 时，视口取首项，资源检查取末项。共用 `mapSkyName` 后两者都取首项，保留显式空值。用[合成 MAP](../../tests/unit/sky_box.cpp)复测，未改写原始字段。
2. [WAD 与诊断的失败记录](../../build_qa/refine-1224/red.log)。手动打开 alternate.wad 后清空再恢复地图包，原先详情被地图覆盖。现在单独打开成功才暂停跟随，单独重载不会影响地图，点「返回地图纹理包」恢复同步。[界面用例](../../tests/integration/editor_materials.cpp)
3. 同一选区从检查进入说明时原先重复构造检查上下文，较长的合成字段会触发修复会话的容量提示。说明页改为直接使用原检查证据，长字段场景可显示定位提示。定位、修复前继续检查文档标识、修订号和内容摘要。单项与批量修复仍独立核验。[说明与修复用例](../../tests/integration/repair_history.cpp)

## 专项测试

环境为 Windows x64、MSVC 2022、Qt 6.8.1、Ninja Release、GoogleTest，主程序未开启视口对照模式。仅用合成场景、固定测试资源、模拟编译程序和临时设置。以下 PowerShell 命令从项目根目录执行，`$b = "build_qa/refine-1224"`。

| 命令 | 实测结果 |
| --- | --- |
| `& "$b/build.cmd" gams_ui_tests gams_tests gams_update_tests gams` | [构建命令](../../build_qa/refine-1224/build.cmd)、[专项源文件](../../build_qa/refine-1224/focus.cmake)与[修改前构建记录](../../build_qa/refine-1224/baseline-build.log) |
| `powershell -NoProfile -ExecutionPolicy Bypass -File "$b/units.ps1"` | [筛选条件](../../build_qa/refine-1224/units.ps1)，[天空盒、编译器与跟练 9/9](../../build_qa/refine-1224/units.log)，[模拟工具包 4/4](../../build_qa/refine-1224/install.log) |
| `powershell -NoProfile -ExecutionPolicy Bypass -File "$b/run.ps1"` | [离屏筛选](../../build_qa/refine-1224/run.ps1)，[33/33 通过](../../build_qa/refine-1224/verified.log) |
| `powershell -NoProfile -ExecutionPolicy Bypass -File "$b/windows.ps1" -name native` | [原生窗口筛选](../../build_qa/refine-1224/windows.ps1)，[14/14 通过](../../build_qa/refine-1224/native.log)，含关联图、旧渲染设置、MAP、F5、BSP、纹理与[多语言窗口布局](../../build_qa/refine-1224/native-audit/layout.txt) |
| `python -B tests/integration/launcher.py` | [启动器目录选择测试通过](../../build_qa/refine-1224/launcher.log) |
| `.\Start-GAMS.cmd --print-path`、`.\Start-GAMS.cmd --smoke-test` | 选择 refine-1224，直接启动和脚本启动均返回 0。[路径与摘要](../../build_qa/refine-1224/smoke.log) |

首次把关联图放入离屏测试，有两项等待窗口激活超时。[原始日志](../../build_qa/refine-1224/refined.log)记录两处 `isActiveWindow()` 断言。将关联图用例整体转至 Windows 原生环境，未改动断言。最终 60 项 GoogleTest 通过。旧 OpenGL 设置下 3D 和 F5 日志实际识别 Vulkan，设备为 NVIDIA GeForce RTX 5070。测试版没有 Qt OpenGL 文件，[直接依赖](../../build_qa/refine-1224/depends.log)中也未出现该模块。

未验证 x86、真实地图、真实编译器、游戏和全量回归。未打包或发布。没有估算性能提升，没有对其他旧构建目录做整体删除，也未改动用途不明的依赖。

## 测试后清理

[旧构建缓存清单](../../build_qa/refine-1224/old-cache.csv)仅选已确认过期目录中的生成物，排除文档引用、链接和其他程序的依赖。保留历史脚本需要的配置。按[本次中间文件清单](../../build_qa/refine-1224/cleanup.csv)核对时间、长度、占用与目录边界，保留测试版、运行依赖、截图、日志与报告。

- [历史缓存](../../build_qa/refine-1224/old-cache-result.txt)共 803 项，逻辑大小 117,394,905 字节，实测释放 119,050,240 字节。连同历史程序，清理时 F 盘可用空间共增加约 8.74 GiB。
- [本次中间文件](../../build_qa/refine-1224/cleanup-result.txt)共 458 项，逻辑大小 582,357,979 字节，清理时可用空间增加 582,672,384 字节。这部分由本轮构建生成，未计入上面的历史清理量。
- 三份清单逐项复查均无剩余文件。140 份历史报告中 150 个更新的链接均可定位到对应摘要，未发现仍指向本次清理文件的文档链接。[清理后启动结果](../../build_qa/refine-1224/after-cleanup.log)显示直接启动和脚本启动均返回 0，摘要未变。原两版回退程序、editor 预设、qsb 及 Vulkan 头文件仍可读取。
- Git 最终检查包含已有修改，共 318 个修改、39 个删除、21 个未跟踪文件，暂存区为空。差异空白检查通过。

## 历史程序摘要

### archive-align-1221

- `align-1221/gams.exe`　`798a4b2dc20d9b3f0e3330ffdd682d9c7d534a2dc2c120f3c0f8130f42c92955`

### archive-align-click-1221

- `align-click-1221/gams.exe`　`b8778be4e3d0c7bb6a3b5dba04cad1fa2d94a28c9277d6de134c907c666a094f`

### archive-align-detail-1221

- `align-detail-1221/gams.exe`　`463e724c3dccc4bd5b90480d96fa74cf1853c14544f4d02a7ea0ea2d9db9144e`

### archive-align-speed-1221

- `align-speed-1221/gams.exe`　`7479f85ef5d563809454a96cf2b986172d66625b323728f44c77c707bbd4f93f`

### archive-asset-path-x64

- `asset-path-x64/gams.exe`　`4b3574468a830cb8bb34bec44185708e5036b9ae9cca6a66c77a51a7b8cf3c78`

### archive-assistant-basics-x64

- `assistant-basics-x64/gams.exe`　`5cee3fc3a70b338fde57cc7313bf6785efaf6ffb74c6b11ed2d3ebe12874dc62`

### archive-assistant-beginner-x64

- `assistant-beginner-x64/gams.exe`　`74d446ddfcf42114ddccb8ba4a19916bd960dbe38273f8d0fe2ef301b2c6902c`

### archive-assistant-guide-1220

- `assistant-guide-1220/gams.exe`　`9716687681b7896d42ea6a1c8b06e5b0e90601887abe3a35aab75c19b498ce6a`

### archive-assistant-lessons-1220

- `assistant-lessons-1220/gams.exe`　`4917b6a561a8c4a6cb08ad089bccda6483e35fc7a2915276d208571ec2098b38`

### archive-bsp-browser

- `bsp-browser/gams.exe`　`85b045f724deda533ce1679f17485d09c20014a0fc035b631ed52f43d3d6cdc6`

### archive-bsp-chain

- `bsp-chain/gams.exe`　`f9dd67968cf4220679a94822846e908829684e5426a1ae07ee2da412bab7dcaa`

### archive-bsp-controls

- `bsp-controls/gams.exe`　`c320114d68220cae77ea70ea50bf97422d05f541b9afd4c0f7852244ebcf272a`

### archive-bsp-flight-x64

- `bsp-flight-x64/gams.exe`　`cefb0d79fc63f662e091883763b746deb8b2eceb1274a3c2bf2a018a2de82c2b`

### archive-bsp-kit

- `bsp-kit/gams.exe`　`1b1f3ad068d2e461f516b4aeef91226bc928250a33147839d246917569b12a12`

### archive-bsp-links

- `bsp-links/gams.exe`　`1cfe16d658369b05bc63447c43bad126afd58ae9f8d362eed4c024570c9e1ee4`

### archive-bsp-locate-x64

- `bsp-locate-x64/gams.exe`　`9a57da8ac616f77bf9e8ca128e95a41d0fac5ed204bcaeb6c80a820c7409cbfa`

### archive-bsp-properties

- `bsp-properties/gams.exe`　`d5bfce7361f37a88ae1bb818cfa78fd6bf6bb329dc483a2424a54220444db148`

### archive-bsp-through

- `bsp-through/gams.exe`　`0c398252af1b04cf1b8be0082e711d1a4d17f514a895faeb554a2b20245ae638`

### archive-bsp-transfer-x64

- `bsp-transfer-x64/gams.exe`　`d06847ffb21abf771489d6203df8d44b82449cd59fbd7fde47b1def45dfb1776`

### archive-bsp-trigger-x64

- `bsp-trigger-x64/gams.exe`　`3e8c31bbcb7fc7db9e82e0fc76a597ad53354e84cb93dbb86f1eb3c2453fee1b`

### archive-bsp-visibility-x64

- `bsp-visibility-x64/gams.exe`　`f9994f43bc975dd5a3c59505eccb6cf7fd885d3154525af89d95695641c4e8b9`

### archive-bsp-workspace-x64

- `bsp-workspace-x64/gams.exe`　`b2482603d9592c24e420df3ff3708cf5047d77a898214d9cb2e2987fa07254a7`

### archive-compile-map

- `compile-map/gams.exe`　`c5ac1c411c8f13a567fec565fb4f5f2da7482c67d0be1bf866cce601744b90c9`

### archive-compiler-github-1221

- `compiler-github-1221/gams.exe`　`91f43a7ef4e5c22c184d62aa7daa95d98f3db88cf523d31679c7eaabf48cc546`

### archive-compiler-responsive

- `compiler-responsive/gams.exe`　`fe836c100ee4fb7b85a95a9a72dae5ec33b4e65a27609d3ba5c9f54fb52f0f81`

### archive-copy-drag

- `copy-drag/gams.exe`　`3651e021f498f15967f11435dee65bab5885e2d065cbfa2ccbc46e5e91104491`

### archive-ctrl-cycle

- `ctrl-cycle/gams.exe`　`4e340189bc78dcf35c21be124aef53ff13c88bd96d8236be935c5c1a3fc8c2bd`
- `ctrl-cycle/gams_ui_tests.exe`　`c81a414209d19804fcc5f52d10dfa03a391e4f70d3e16693f5bf8b4c1bb8cbc0`

### archive-ctrl-pick

- `ctrl-pick/gams.exe`　`29b6e6c6ff1561cc88ac1c6a0828ea4b992cf1c176378eab1dd15cb66ec843d4`

### archive-curved-road-1221

- `curved-road-1221/gams.exe`　`c33f896163be0a976f80164b42cc9f66f32a97d5153557f011b9e32c0155775b`

### archive-custom-terrain-1221

- `custom-terrain-1221/gams.exe`　`a4efb930f1ce2c20f972b120fb35a3630085fabe885bfd9b47c3cfc0aaa2071e`

### archive-deep-1222

- `deep-1222/gams.exe`　`d30bbffab4e04c8c401cbc2bbdeb64484f5ee5ba8410a81afffebc437c98c453`

### archive-dela-vk-1223

- `dela-vk-1223/gams.exe`　`33cf5281f8355c2bc8b3faa7f4050afcb9662a46f6fb706ca6a40849413576d9`

### archive-direction-zoom-1220

- `direction-zoom-1220/gams.exe`　`40465324a5f2d007d3b049ce0295f39d9adb16d3594a8da8183bd9c4e3472992`

### archive-drag-queue

- `drag-queue/gams.exe`　`56ca5594d3000327c8d6dc4f24d238720dd27b11a489f6f3fec935fda71b86ac`

### archive-entity-graph

- `entity-graph/gams.exe`　`fbdfcb78948f4879a87b0fd3ef5ce024b3c9f98795517db6dc9191c0957c6791`

### archive-entity-graph-copy

- `entity-graph-copy/gams.exe`　`bc78b1ec521e6cc56c4bbcd298871f9d85abf9ccdeb6bfae5ef6d5b2bd418426`

### archive-entity-graph-create

- `entity-graph-create/gams.exe`　`e4d9c752a87252562f55dddfe249e50bd0ef58d2581a7f6ac25ba1bed8e92077`

### archive-entity-graph-delete

- `entity-graph-delete/gams.exe`　`b3d4fe6fe6d7509f066eb44ee6ad39066bc1869c05732f200dbf0cd700447003`

### archive-entity-graph-edit

- `entity-graph-edit/gams.exe`　`d15588e8852173456c55fd5333b7ae370feb3a484215fe142abb5a6bd2a3950d`

### archive-entity-graph-layout

- `entity-graph-layout/gams.exe`　`31e2275586544579a6409d92c6e3b6573294820fc30a9fb6a9abe5b3392a43ba`

### archive-entity-graph-save

- `entity-graph-save/gams.exe`　`3c0b1b667f180efec95f4c0221f2a2a5e53605ff21c145cc600da3c62c8a93f9`

### archive-entity-graph-select

- `entity-graph-select/gams.exe`　`66adc08c772169c9ccbe22ddda23e9feb53b60923baa5ad8c1f9865191b8f299`

### archive-entity-graph-wire

- `entity-graph-wire/gams.exe`　`bf8c57fbc7e892e45f7f72a80d93920685dc79b6d5a97f7e8b7bed33c39e683f`

### archive-entity-icons

- `entity-icons/gams.exe`　`35dbc910b067e015c2a1bd7852c5f31b45268fd2ca1884b208ba5894034a7794`

### archive-entity-library-graph

- `entity-library-graph/gams.exe`　`56009e2abb706d72417fdbd396d01213506d30a68612719cd6780802cb937595`

### archive-entity-visibility

- `entity-visibility/gams.exe`　`8aa9b70962d001b90ffcb9ebcc5bc0b195e02911387dfedced241473a997d2eb`

### archive-f3-trace-1221

- `f3-trace-1221/gams.exe`　`590f7bbee8925a8ababb00e7590107b26df2b807196a23a1cc392a03a4ff45cd`

### archive-face-wire-1222

- `face-wire-1222/gams.exe`　`50c005ef5ea1bc1e966bc5f57b7f0274ffc90f5a7005b983e87e1365c2d0ebbd`

### archive-fgd-menus-1221

- `fgd-menus-1221/gams.exe`　`ef0edd9103e62e2c3022cfbac369c19f694148cf7e433d1576933b897d6dd005`

### archive-fgd-row-1221

- `fgd-row-1221/gams.exe`　`673a2f52462eb8749e1f2e91d775f38e070f26aceefb81153e61b7b560b23d96`

### archive-fgd-source-1221

- `fgd-source-1221/gams.exe`　`e295e75dbef10d140678c99756ac255b76f627d9736c510830c4576a2ff122ee`

### archive-fgd-template-1221

- `fgd-template-1221/gams.exe`　`335d7b93f73ddd7f059a03c733057a8caf4e88ec37accf7175625f07a9cbe74f`

### archive-focus-1222

- `focus-1222/gams.exe`　`f99728b810e7b8108df701d8283f9d00f5dc3170f979e403f91f3a4f499b99bb`

### archive-gpu-f5-1222

- `gpu-f5-1222/gams.exe`　`df73419fc964d6df34ae0cb4e58e21c4b5232257f601f58fc9fd90607c71c0b5`

### archive-gpu-guide-1222

- `gpu-guide-1222/gams.exe`　`e062f3fc61e5f0b82c13eb633002cae719a5f318ef89006ae60ceb14744d9fec`

### archive-gpu-lit-1222

- `gpu-lit-1222/gams.exe`　`b0674067140c11b31f6ef2362e6b8c89b850448f4b6386da2176c0401bdc3779`

### archive-gpu-paint-next-1222

- `gpu-paint-next-1222/gams.exe`　`1fafb7d30bb64de1cf2bec6a260214bc26bd1b830e8123802a81ebe4458221dc`

### archive-graph-clarity

- `graph-clarity/gams.exe`　`4d70b78800ab8e172da9a92977424b27885e17c3a8e6e829c9a417077f39897a`

### archive-graph-copy-1223

- `graph-copy-1223/gams.exe`　`649b150dd7fe35d04a63b232ac1ea7d884f6d3e21f87d905b05c1a3aca927a4b`

### archive-graph-highlight

- `graph-highlight/gams.exe`　`1fff1a333c72d14469aad3e60a34af8702920363d76542b358034a84f8e3f1ee`

### archive-grid-degree-1223

- `grid-degree-1223/gams.exe`　`f9d6a5ac6c8f13f454a810fd09e85a2accdcdad683013005ded044da35404850`

### archive-grid-local

- `grid-local/gams.exe`　`f866bce373006b754ac3f44ff8a8ee0f0262cc8d13eced8d90a6d0063972a03c`

### archive-guide-fields

- `guide-fields/gams.exe`　`737f9fa024073b40bfacdd213340c3ae9149d334054b55996476a3c335102bed`

### archive-guide-goldsrc

- `guide-goldsrc/gams.exe`　`d198ecc14907ed2f48b45800e4a2811a39b23b89f77c8884faedc0da077e0574`

### archive-guide-mods

- `guide-mods/gams.exe`　`635601ca54745307aa6230af7f6a34a777a6264664fe8118f11e3a183c32b3f9`

### archive-hollow-1221

- `hollow-1221/gams.exe`　`900f983563ac26ea04eae2adf1a83d588bc8e19e1474066492ea1785599e38b1`

### archive-hollow-fit-1221

- `hollow-fit-1221/gams.exe`　`411ce691a5878e92000bb30b16fef0036c174eed8a6b8e6357a120c2cce8b39a`

### archive-hollow-geometry-1221

- `hollow-geometry-1221/gams.exe`　`f626ba5e944bb7a30b57f07fe2d48fc9399e88086291680216fdab5f1dac6f3f`

### archive-hollow-select-1221

- `hollow-select-1221/gams.exe`　`27b442b696ac0b5615c48e1d43247298f73bf47579c7509897f7993fa9b30c16`

### archive-icon-spacing

- `icon-spacing/gams.exe`　`0f7387e7c04ac7fc62a30468152da64413800c0243b5e2563fa04f3b36fc3e85`

### archive-interior-fix-1221

- `interior-fix-1221/gams.exe`　`09c154dba3f254304f4501fbcf926d8a971bd16f9bdda1bbc3ba7c4dc50eaa47`

### archive-kit-full-graph

- `kit-full-graph/gams.exe`　`1ed0ea429d47b96105ac07ce0b72ae4f8e1267a4e32c2732f3cb0f80ce789e13`

### archive-kit-object-properties

- `kit-object-properties/gams.exe`　`f763ffd37f7ee8f4470366618320853be74294e6fcc912d42d2ecf9f0a6f9196`

### archive-light-palette

- `light-palette/gams.exe`　`919efb4a2082d4831436040e974c19887be2cef119fe79378a80f1db5edbce5e`

### archive-links-qa

- `links-qa/gams.exe`　`fb75bf859645184f5593669493fe330523ee35c522ba3f0dca1d86fc8074e4ca`

### archive-map-assistant-x64

- `map-assistant-x64/gams.exe`　`4fbdd4b2cfa40111033fe6ad03c51cbc74ac63018453e7d04f03e4eff4b22481`

### archive-map-chain

- `map-chain/gams.exe`　`d1e8c16c70dec49d15392721bd390a7f83e7f25d0499c193c8a39cba64281189`

### archive-map-launch

- `map-launch/gams.exe`　`64f54198b861bbe44cb7bb02d099325450c6fffc2c0da214a343e83dd9ce15db`

### archive-map-return

- `map-return/gams.exe`　`032fe6b9a9c82a34fd9c8cbd3fb6ad7338ee3c8b57e77a8d16057a3ff1082220`

### archive-map-save-1221

- `map-save-1221/gams.exe`　`010d4b0bca991f1fe901f3e1daa3db7708737c17d7404d63207cc7e51997e5d8`

### archive-map-wad-1221

- `map-wad-1221/gams.exe`　`b2d2b53a34f0ef97cf8b6d07357b64d49634dc03ea84fd1bc39f277993c01427`

### archive-mdl-cut

- `mdl-cut/gams.exe`　`aa7e946281680509a816b2dd7043c86c442ab6de7754a5ca1707257ed3b9f802`

### archive-mdl-drag

- `mdl-drag/gams.exe`　`b2cb6f494caf95aa1d8c881c82ca7363e4b7d12f362c0a5918bb0ed346469a38`

### archive-mdl-faces

- `mdl-faces/gams.exe`　`e590838aa1e6cf86631fa8fa65ce14ea5347967746795c9d74b843571f75a200`

### archive-mdl-perf-1220

- `mdl-perf-1220/gams.exe`　`0c4a15c2cd66f5854806abaec2abb6ced01bab3f0a67a63f6b8abad724622d95`

### archive-mdl-qa

- `mdl-qa/gams.exe`　`059f049d9604e7bddbe31c680409f349ddaba03a15012df9f57743e1cf36c7ab`

### archive-mdl-slopes

- `mdl-slopes/gams.exe`　`6e7630604e27ef49a2046ad6c3da4d3c63138d5dac28bcb832711eef19b61059`

### archive-merged-tools-1224

- `merged-tools-1224/gams.exe`　`c8f0c749a7bb3e42521fd78eb66b72540ccef425a247dfe6859f780a06a461c5`

### archive-mixed-drag

- `mixed-drag/gams.exe`　`df5cb2f91ca2326705f375c33721c23e1a17121dcf724fdb8b81d3d08a384329`

### archive-mixed-grid

- `mixed-grid/gams.exe`　`c112dac99129b6ed4d242e928d84ac794f85b42207ce88829d67a87541bdb327`

### archive-mixed-overlap

- `mixed-overlap/gams.exe`　`000a81dddad2270df53190cf14c03b30eac0acf8dfbaa36ec205f30f6a871906`

### archive-mixed-scale

- `mixed-scale/gams.exe`　`b837398b06d0715c78e888b920b285f6091f50c8757b15f21b928b61ecc8ae55`

### archive-mixed-speed

- `mixed-speed/gams.exe`　`a5607b16c3e8ef8e37f5a4e327e07a0502e1f500bca5fb98d69683d2890ca72f`
- `mixed-speed/gams_ui_tests.exe`　`8521cf7a362ab3df83ba7b249cd9186060ae82ac28a2552251b85bbc706c6815`

### archive-motion3-1220

- `motion3-1220/gams.exe`　`7975978c5a6d557516ee40209b814987c34d435e6339db20d8ef79a92ddc811d`
- `motion3-1220/gams_ui_tests.exe`　`ad10b2a1475a979947f6a2dc7b1459f500c5e4248ae0ab89a102f6c95b69dc68`

### archive-motion4-1220

- `motion4-1220/gams.exe`　`c4d8613c217cd6843f1b4b92e8b69b69214d58db64361a4b7056168adc79a807`

### archive-motion5-1220

- `motion5-1220/gams.exe`　`8eb69baf0e561c5ecf2535825aa661a4f4d40fc235478e4f8e730bd2aca93baf`
- `motion5-1220/gams_ui_tests.exe`　`6f60151f807d4fb0bfbb13a05cd439844af206b502310f5886e47ae753744319`

### archive-motion6-1220

- `motion6-1220/gams.exe`　`991f9a594758499c7bdf57dabce229032b3a33d6672772d5098cd6e7a46199a5`
- `motion6-1220/gams_ui_tests.exe`　`1e839df9f2587fccf98732c92c5e88d50a72585e45bb4bbf8bb8cbc8c9d31c43`

### archive-opt23-async

- `opt23-async/gams.exe`　`f173795fe2dab99f606f63de520f89d5c406e6eff2267a94680e6ca17688ca00`

### archive-opt23-review

- `opt23-review/gams.exe`　`a6f26fd93bfadf94ad20acdd329d46c40e5fb1737eaa9e127d2dd092b0958b0b`

### archive-overlap

- `overlap/gams.exe`　`1786b2e81beb0c85b05c1f8170047c68242698c5cb9174d49877f39b920fd2a4`

### archive-paint-fast-1222

- `paint-fast-1222/gams.exe`　`b3300c2a89f05421d5d81d579fd63512a327f46258f5e046a31dda72a9f89849`

### archive-paint-gpu-1222

- `paint-gpu-1222/gams.exe`　`08fe94c4e8af3087fe58f2f4361dd61c1bb718af293baa3cc4b299437d96ccd9`

### archive-passage-shape-1221

- `passage-shape-1221/gams.exe`　`e039ec4acfe047c3688249afefbef381b563e9fcef183be2d2d423781169be9b`

### archive-paste-preview-1223

- `paste-preview-1223/gams.exe`　`35ea58ed16332fae04fd973a8cbdbac67dee9e2d0914ef5535b702c7ca27b346`

### archive-paste-step-1223

- `paste-step-1223/gams.exe`　`f2d3ed09df1e116d44fe83be46ea231554ff1a0098e2b895d35a7747a79782bc`

### archive-ray-gate

- `ray-gate/gams.exe`　`0ce1119ecfac462250bb963b4b3384d86b021fb70e888d1a230a6c09d1585b09`

### archive-ray-tip

- `ray-tip/gams.exe`　`e3629c5e3e13d30a83d4be6b7eef7d68b5ffd0d5a77e2319f87e77191072dc9e`

### archive-recent-maps

- `recent-maps/gams.exe`　`4ffd177aebd13f8fba932c738a218b7efe9c84e2922b5aa01eb0842f1cfa93b7`

### archive-region-actions-1223

- `region-actions-1223/gams.exe`　`031b9fd221cdf4c71a95490fb0d4709eb71118781b455256a0606f9fa2456b3d`

### archive-remove-stats-1224

- `remove-stats-1224/gams.exe`　`02cc4d61f9492e65ce07441d13182ee4a4f5ce38ad49eb9a0af5babe1385b716`

### archive-resource-browser

- `resource-browser/gams.exe`　`5d24af4821761fc7ad92a7ae8db625ca88f0702b7867a5c3e746b3caa0cb3c6a`

### archive-river-points-1221

- `river-points-1221/gams.exe`　`0861ffdf8ab96943ec73dfb2b50d1707156146f84959f6f27905401198811aa6`

### archive-road-points-1221

- `road-points-1221/gams.exe`　`6d8788d6b717e4dba3e6320e72b5db3d21e6e40f4f88994dc16a3049453b4e6c`

### archive-selected-turn

- `selected-turn/gams.exe`　`7595068b0b78540947d3bc099bafb7378a28d1c4643c0f599bf8949d1127d8df`

### archive-selection-f3

- `selection-f3/gams.exe`　`028566fd7c4fef6a006b097bd360bfcea50a08b05132e24654c7b53c10cf7721`

### archive-selection-tools-x64

- `selection-tools-x64/gams.exe`　`a0bae7fcaf4d6663ce07562b1f99091857535e34d5bb9f8f24e4d13134d8510c`

### archive-sky-custom-1224

- `sky-custom-1224/gams.exe`　`398ae2ff0b25a29b4fd68aa462adfa171c83a53bd2a5cc5927a19bb2df3aaf58`

### archive-solid-drag

- `solid-drag/gams.exe`　`0a8c21b4de0747a60721bd29c43dc17fcb8bafed87dcd9b0d4b9a81fec3e5288`

### archive-solid-mdl

- `solid-mdl/gams.exe`　`42d3f1be4a0062739d20cbedc73c42123affd78257da7f620fb4532b42d5d78b`

### archive-solid-overlap

- `solid-overlap/gams.exe`　`e132e6e528e27ed80427cfb7cd81fd7646c28202f1f17d51e4d5e43e27e8977e`

### archive-stroke-reason-1221

- `stroke-reason-1221/gams.exe`　`ef58d67fa5428448d0c3cc053103040c7eb8e6c942623e6867efe4efa755e24a`

### archive-target-link-focus

- `target-link-focus/gams.exe`　`c274ef948ae5e8ed98a6dbff689f2bb2f4511c482bf5426612ce5ce389a7d8dc`

### archive-terrain-local-1221

- `terrain-local-1221/gams.exe`　`daec77e3241ba32ea417b967330e3cd42f7994bfbaf206a610a51eebd742c6da`

### archive-terrain-passages-1221

- `terrain-passages-1221/gams.exe`　`451592d242dbd7f6789f4178a7e029573a71fbe1d11d422946d08e143f8ab471`

### archive-texture-import-x64

- `texture-import-x64/gams.exe`　`b9a1ddeaf5251e21a98500db41eff862775364d71eb11cd94a5d6b9a26bc8328`

### archive-texture-remove-1221

- `texture-remove-1221/gams.exe`　`69685971d970144b953923b7f946aa9f3e621310a236f5b18a8acb88cc5662cf`

### archive-titlebar-theme-1223

- `titlebar-theme-1223/gams.exe`　`ab501d8977c5087d0c91aeb15d32cd7acaed4bab4c3830ca06409cf3f7457369`

### archive-tool-alpha

- `tool-alpha/gams.exe`　`dac14fdcaf9a5a0d67d17c5a81c3ae41d2852d5b946db0e532816bf136080ad1`

### archive-tool-select

- `tool-select/gams.exe`　`36ae32d0bb60b2a2e4e1ae50a2220f2c92b0015b18d314e390da3909a2c15a76`

### archive-train-1220

- `train-1220/gams.exe`　`879aa6a4640aa7d3e95736c15b743786c5e50e4f24ce9d44f12b8a5cf53f32f0`

### archive-tutorial-lessons-1220

- `tutorial-lessons-1220/gams.exe`　`579e713cd089961aba278bbc6452d96ec256157881316e66de226835a8bfe313`

### archive-vertex-1221

- `vertex-1221/gams.exe`　`48be5fc53409f90164c640041f3b30b525467d4a02a9bf20bf9d29f4a165d93f`

### archive-vertex-1222

- `vertex-1222/gams.exe`　`f4f19acd6cc8757ac461f6b52acc71ab283ab2e601019eb647bcdf8a32009de4`

### archive-vertex-batch-1220

- `vertex-batch-1220/gams.exe`　`cf42ea6e1bf0a9d14e993a2be6a5cd443ad737bd3e56f2ccf5f39a32fac9dee7`

### archive-vertex-dpi-1220

- `vertex-dpi-1220/gams.exe`　`7f75889e4f19241ba54730661771e46d1e87cc79fd385941f56b919a44b5a731`

### archive-vertex-drag-1220

- `vertex-drag-1220/gams.exe`　`9bb596c6408fe5261084bd33c000f1fbd720d559b97f8e2e855ef08139297ed7`

### archive-vertex-drop-1220

- `vertex-drop-1220/gams.exe`　`d35d7fcda8819b45307d66bff07699cb17de4043c88efb38159bc21f9476db14`

### archive-vertex-lag-1220

- `vertex-lag-1220/gams.exe`　`fc79b8960145afbf604924be7fed625d21306a91bcae10b8dbfb166e22d405e2`

### archive-vertex-stress-1220

- `vertex-stress-1220/gams.exe`　`551339122e3d0c0c781c684d322a4c550fd25f4f5c26bab4685c367ef4a52cce`

### archive-vk-cache-1221

- `vk-cache-1221/gams.exe`　`cf3c4cc161df4c1bd59811bd2fa49e51eedc9d77d88b58449167c50dfe4d1a81`

### archive-vk-hour-1223

- `vk-hour-1223/gams.exe`　`2c8d632343e6e1e624991d2eb51bd641ea394d2d08b95f5ac4647657f6e2e5ce`

### archive-vk-idle-1223

- `vk-idle-1223/gams.exe`　`648381706572675db0a70de349be29ba71caa6cde59d140f7862fdeba7dcf0b8`

### archive-vk-large

- `vk-large/gams.exe`　`c42760520cf379b1dba391d82b7a87a845932fcc6c38e9110853cba97253bd0c`

### archive-vk-large-1216

- `vk-large-1216/gams.exe`　`0e8a9dd58bcaa2e0688fea597cdc5eb03dcc69fdea5857496293643393865027`

### archive-vk-motion

- `vk-motion/gams.exe`　`f2a1f1d194df7348669844c7c501e4f572e7d83a00ee3d40aeb2715dd714c7ab`

### archive-vk-p01

- `vk-p01/gams.exe`　`6592a124225c8d6acdaf6f1dd3e5181d1e0d3dd2cdd8bb44f2f8ef843cfd49eb`

### archive-vk-p2

- `vk-p2/gams.exe`　`be4a16436d33d850e27aa6673bd8ebaf23e500d3ddf196c72ff36ca34660fc27`

### archive-vk-p2b

- `vk-p2b/gams.exe`　`e91a0e90c208dcfecb7fc8c14dd9b91929311eaf77262cd6a7e7d8e18f3a73b0`

### archive-vk-p2c

- `vk-p2c/gams.exe`　`0e9458d9f620949446727ade60fe6afe9a3504edfad03e987cb448baff4bc485`

### archive-vk-p2d

- `vk-p2d/gams.exe`　`ff9cf40c1fe8532da6aa7021180b6f9d14d594f68a7d8611598aa61f88a72b3b`

### archive-vk-restore-1223

- `vk-restore-1223/gams.exe`　`0164165f2861498f26cebab3822b2d0120f51eaf8126fa5c4b199e4631bbfc11`

### archive-vk-reuse-1223

- `vk-reuse-1223/gams.exe`　`ef6378b90d17baf15a939ec88ac7b2c4bd69af1bbb8b9161226334978a028f87`

### archive-vk-smooth-1220

- `vk-smooth-1220/gams.exe`　`4febd8ef3012f817b9575e13e2918427a05d93ad89ff59ebbe4b2bde627eaaf8`

### archive-vulkan-1221

- `vulkan-1221/gams.exe`　`543cdaacb7282c5897d86f6a3a196478ad64262463dd7797e5b91103d31766be`

### archive-wad-merge-1221

- `wad-merge-1221/gams.exe`　`937f784c21df695f7e6678c1db52367fc68835b2de10e29301df6c7f71c7ca97`

### archive-walk-100-1221

- `walk-100-1221/gams.exe`　`93c7dc41d17c6479e85fac4d941dc2b86a87e6e1b649d039eb2e524856eabf43`

### archive-walk-fast-1221

- `walk-fast-1221/gams.exe`　`b72891177ec7ff542ffb3faf58b56864d93e14a6f8ecec4459a33dd825e2a3a8`

### archive-walk-fix-1221

- `walk-fix-1221/gams.exe`　`10da4f6e4e597edcd3f66d5a3e6adebc966e0a11072ed4969126ce0ffd5e05c9`

### archive-walk-ladder-1221

- `walk-ladder-1221/gams.exe`　`fbd2cad922499b45d4cb2ee2f178151349b1ec6468893f4487c2aa8619cbff08`

### archive-walk-pm-1221

- `walk-pm-1221/gams.exe`　`a47e4e6341ac079ab85667a91c747c9fa1b096cbcce9a2547ebb8e8cb84dd08f`

### archive-walk-tools-1221

- `walk-tools-1221/gams.exe`　`40b6048b642c7e0d620561d572ef77ff4d0212b7e34ba081e464ab509f824e1a`

### archive-walk-trigger-1221

- `walk-trigger-1221/gams.exe`　`beb7f2b0a8c36fd0a9c73ce0f9150197f99de5c286f55ee14852e61a81000eb1`

### archive-walk-water-1221

- `walk-water-1221/gams.exe`　`2c0a05a476387233a4587491304dfc0ae6024bc78f1521bf6c6e689d33f3d1e6`

### archive-wasd

- `wasd/gams.exe`　`a77731dfde88f77c13a72357b2e44d4947ed434a070035db5607a99a1a3f68b0`

### archive-wire-deep-1221

- `wire-deep-1221/gams.exe`　`4de340a5aea36b03d8140843d896fc50900be57da921592ad7c995a7a5752c02`

### archive-wire-f3-1221

- `wire-f3-1221/gams.exe`　`5669bfe60314ab58cb32ef4e483c774069472837e57bbce81579ebf7f6442557`
