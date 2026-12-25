# Asset Manager

## 天空盒路径

`mapSkyName` 从第一个 worldspawn 读取第一个 skyname，包括显式空值。与地图属性的读取顺序一致。`locateSky` 只定位六个面。视口、浏览器与编译检查共用名称校验和目录顺序，六张图必须来自同一目录。指定自制目录后即使缺图也保持该选择。浏览和编译由 `inspectSky` 检查图像，视口仅在文件信息变化或上次解码失败时重新读取。

MAP 里的模型、精灵、声音和 WAD 路径按 UTF-8 解码，字节无效时回退到系统本地编码，与编译预检保持一致。声音按搜索顺序检查首个命中文件，复用 `validateWave` 的格式检查。损坏的首选文件标为无效，后续目录的同名文件不会掩盖问题。历史快照另行核对天空 TGA 和碰撞 HULL 的哈希，两类文件不占用浏览器列表行。

## 天空盒完整性

`skyNameFromFile` 从任一面 TGA 提取天空名。指定自制天空盒目录后，`skyNames`、`inspectSky` 和 `mapSkyFiles` 直接查该文件夹。缺面或文件损坏会阻止使用，不从游戏目录补图。仅此天空盒使用指定文件夹，模型、声音等仍按原路径查找。见[专项验证](../../docs/qa/sky-custom-1224.md)。

`skyNames` 从各资源根的 `gfx/env` 收集并合并同名候选，包括只有部分文件的天空。浏览器和 `mapSkyFiles` 共用 `inspectSky`。优先使用第一套六个文件齐全的天空，其中有损坏文件时报告该套错误。若没有齐全的目录，显示缺面最少的那一套，缺面数相同时保留搜索顺序。不同目录的贴图不会拼在一起。

六个文件都要通过 `readSkyFace` 解码。支持 24/32 位真彩色 TGA、未压缩或 RLE，每边 1–2048 像素，每文件最多 20 MiB。检查覆盖缺失、截断和不支持的格式，不判断画面方向、接缝或视觉质量。回归用例为 `SkyBox.*` 和 `CompilerBuild.PackagesCompleteSkyAndReplaysItFromTheArchive`。

## WAV 文件与循环点

`validateWave` 沿用编译预检的流式 RIFF 检查，跳过未知块和补齐字节。`Wave::open` 供浏览器读取最多 64 MiB、1000–200000 Hz、单或双声道、8/16 位 PCM 的 WAV。按资源索引打开时还要匹配 SHA-256。浏览器拒绝截断、重复数据块、无效 Cue 数量及越界的采样帧。

`Wave::saveLoopCopy` 只接受新的 .wav 路径。在同目录临时文件中写好后再改名。没有 `cue ` 块时在 `data` 前插入一个点并修正 RIFF 长度，有点时更新首点的位置和采样偏移。单位是采样帧，双声道也按一帧计数。保留其余标记、原始 PCM 和其他块。声音浏览器的试听能力不代表游戏支持所有这些格式。

测试见 [WAV 读写](../../tests/unit/wave.cpp) 和 [模拟编译打包](../../tests/integration/build.cpp)。

未指定自制图片目录时，地图在 `worldspawn.skyname` 指定天空后，按搜索顺序选第一个含齐六面 TGA 的资源根。六面须在该根的 `gfx/env/` 下，文件名为天空名加 `rt、lf、bk、ft、up、dn`。预检会列出缺少的文件。声音放置和编译预检会读取 WAV 的 RIFF/WAVE 结构、格式块与采样块，并检查 PCM 帧长度。

WAV 预检与资源索引共用声音字段识别规则，包括环境音的 `message`、`noise` 系列字段及 FGD 声明的 `sound` 字段。先按资源根顺序搜索游戏的 `sound/` 路径，再按相对声音名查找直接配置的声音目录。分体模型的依赖按主模型实际声明的贴图和序列组读取。打包以本次 MAP 的静态引用为准，重复引用保留一份。[编译与打包](../../services/compiler/README.md)

分体模型请在实体的 `model` 字段选择主文件，例如 `models/actor.mdl`，并将 `actorT.mdl` 与它放在同一目录。可在 References 查看缺少的配套文件和无效引用。纯贴图 MDL 可以单独浏览；把它选作实体主模型时，资源管理器会提示选择主文件。放入地图前会重新读取选中的 MDL、SPR 或 WAD。[编译前检查](../../services/compiler/README.md)

在地图页用「视图 → 地图资源管理器…」打开当前地图的资源清单。「添加目录…」追加搜索根，「资源搜索目录…」可以修改顺序。Files 支持 MDL、SPR、WAV 与 WAD。选择 WAV 放置环境声音时，路径相对于 `sound/` 写入 `ambient_generic.message`，新声音实体的音量为 10。选择 WAD 会更新草稿的 `worldspawn.wad` 并刷新选材列表。

P5.2 的 Inspector 可读取 Asset Manager 已完成的当前工程索引副本。正在刷新、待刷新、无 MAP 指纹或历史构建上下文不会提供当前证据；主窗口另核对源 MAP 身份，Inspector 再核对草稿哈希。共享结果剔除绝对路径和索引原始位置文本，只保留选中实体已有资源名的状态及候选指纹。它是冻结快照，不是文件变化监听器；需要检查当前磁盘时手动 Refresh。[Inspector 说明](../../services/inspector/README.md)

打开工程后，**Asset Manager → References** 按输入阶段显示逻辑名、命中状态和位置数。选择行可检查实体字段、刷面、BSP 面或侧车位置。选择候选后点 **Open in browser** 查看对应文件或指定 WAD 目录项。**Files** 浏览索引范围内的 MDL、SPR、WAD。无工程时 **Browse folder…** 可浏览单个目录。**Save index…** 输出新的 UTF-8 JSON 文件。

工程可在 `project.gams` 设置 `asset_roots` 字符串数组，路径以工程目录为基准，先列出的根优先。未配置时以工程目录为根。**Search roots…** 为当前工程保存本机顺序。文件名查找忽略大小写并统一斜杠，外部模型与精灵引用须为相对名。扫描跳过构建目录及链接目录。MAP 贴图以工程 WAD 顺序查找，无显式 WAD 列表时使用 worldspawn 声明。历史工作区重新验证快照和 BSP 的哈希；运行时文件来自当前搜索根。JSON 保留 build_id、输入 SHA256 和各候选的 SHA256，可存档比较。

引用位置与唯一文件分别计数。磁盘字节对每个选中的文件只计一次，内容去重通过整文件 SHA256，WAD 成员序号和成员哈希另存。BSP 的内嵌贴图及合法 *N 子模型归入内部资源。超出 50,000 个资源文件、500,000 个目录项或 300,000 个引用位置时，扫描结束并给出原因。

### 大目录与文件定位

打开 MAP 或 BSP 时，索引校验工程输入和地图引用的候选，未引用文件只登记路径和大小。单独浏览文件夹时，若全部文件能放进 2 GiB 校验预算，仍逐个计算 SHA256。JSON 用 `metadata_only` 和 `deferred_files` 标明延迟读取的文件。实际打开时由相应浏览器读取，放置前仍检查文件格式。如果校验引用本身就超限，`inventory_only` 仅保留文件列表，不提供不完整的引用证据。历史快照继续严格核验，超限时返回错误。

「定位文件」按当前候选的文件编号获取磁盘路径。WAD 内的纹理对应所在 WAD，目录项编号只在浏览器内使用。见 [AssetIndex](../../tests/unit/assets_spr.cpp) 和 [AssetBrowser](../../tests/integration/asset_browser.cpp)。

工程 MAP 下的 MDL/SPR 可拖到 **Place in MAP draft…** 或点击该按钮。选择点实体类或更新选中点实体，确认 model、origin、angles 后生成一次可撤销的草稿操作；在 Entity Studio 使用 Diff 查看结果。取消放置会保留原草稿，保存沿用 Save MAP copy。当前只索引松散文件和 WAD3，插件动态加载、游戏运行时实际搜索结果与 PAK 档案未验证。[可打开的示例工程](../../tests/fixtures/spr/project.gams)

编译预检会逐面解码地图指定天空的六张 TGA，并报告损坏的文件名。天空支持 24/32 位真彩色、无压缩或 RLE，每边最多 2048 像素。恢复旧快照时，地图需要的声音、模型和天空必须能在已校验的归档文件中按游戏相对路径找到。

续编预检同时检查当前 MAP 和 FGD 识别出的资源，以及同一 MAP 的前置快照已确认的声音、主模型和精灵。各文件沿用相同的搜索目录顺序和格式检查。主模型从自身所在目录查找所需的贴图和动画组，每个游戏路径只打包一次。
