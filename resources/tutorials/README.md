# 离线制图教程

通过「扩展 → AI 地图助手 → 教程目录」打开独立阅读窗口。教程可在空地图中使用。选择教程语言后，窗口标题、操作、正文和搜索提示会随之切换。教程语言与编辑器界面语言可以不同，下次打开时会恢复。

- **全部教程**收录 7 个来源的 204 个条目。33 篇有分步指南，另 171 篇附主题制作提示。全部条目提供五语标题和可离线阅读、搜索的中文、英文、日文、韩文、俄文内容。题材相近的文章可共用制作提示。每条保留原文题名与出处，点击原文才会打开浏览器。TWHL 选取 Goldsource Tutorials 与 Mapping 分类交集的书目快照，再补充所用原文。THE303 选取与地图制作有关的文章。这套内容是项目整理的制图实践指南。
- **分步指南**可单独筛出 33 篇带三步操作的教程，覆盖 TWHL 的几何、编译、漏点、可见性、实体、声音和照明，以及 THE303 的纹理系列、精灵、载具和重新烘焙光照。新增指南覆盖白盒、试玩观察、ZHLT 报错、r_speeds、Hammer 实体和 Sven Co-op 合作地图。
- **搜索**同时匹配五语标题、已收录的五语正文、制图关键词和站点名。空格分隔的词都须命中。可以输入“漏点”、`func_door` 或“楼梯 TWHL”。删除查询即可恢复目录。助手聊天也会用对应主题的关键词查找本地步骤。教程里的例子是通用制作方法；判断某张地图的问题仍需该图的检查证据。
- **插图**为项目自绘教学示意图。文字包嵌入程序；安装包独立分发，五种语言共享 23 张 1920×1080 PNG。在教程底部点击「安装高清插图包…」并选择 [goldsrc-hd-v1.gamsart](optional/goldsrc-hd-v1.gamsart)。安装后可看原尺寸图片。换电脑时可以直接复制这个安装包。

## 内容与构建

### 五语全文与下载包

英文原文和插图共用一份。四份译文保存为 `translations/{zh-CN,ja,ko,ru}.json`，逐篇绑定英文正文摘要。准备译文在制包机本地完成，软件只读取静态文章。图中文字保留原样，图片说明随正文翻译。中文漏点教程使用逐段校订稿，其他译文可随时切回英文核对。

维护者可用 Argos 的英译中、日、韩、俄语言包，以及 CTranslate2、SentencePiece、markdown-it-py、Beautiful Soup 来重新制包。将对应模型分别放入 `models/zh`、`models/ja`、`models/ko`、`models/ru`，保留原模型目录结构。先创建工作目录，再运行：

```powershell
python -B resources/tutorials/translate_pages.py --pack "<图文包目录>" --models "<模型目录>" --work "<翻译缓存目录>"
python -B resources/tutorials/build_download.py --pack "<图文包目录>" --out "<发布目录>" --base-url "<下载目录的公开地址>"
```

发布按摘要命名的 ZIP，把生成的 `release.json` 内容写入 `catalog.json` 的 `download` 字段后构建软件。下载按钮会显示内置地址和大小，同版本镜像提供的字节必须与内置 SHA-256 一致。程序下载到临时文件，核对摘要并在独立目录解包，校验成功才启用新目录。下载取消或校验失败时，原有教程仍可使用。ZIP 读取使用构建所用 Qt 版本配套的 CorePrivate 头文件。

在教程目录点「下载离线教程包… → 下载并安装」。下载窗口显示大小和进度，允许取消，也可填写同版本镜像地址。应用按内置 SHA-256 校验整包，再逐张检查图片，安装成功后才切换到新包。

选择中文、英语、日语、韩语或俄语即可阅读对应正文。勾选「查看原文」可对照英文。漏点教程的中文全文已校订，其余自动译文有机器翻译标记。源文件发生变化时，旧译文自动失效。正文和图片说明参与搜索，图片仍使用原始像素与段落顺序。源站缺图处保留提示。

本机默认从 `%LOCALAPPDATA%/GAMS/tutorial-pages/v1/tutorial-pages.json` 读个人图文包。同目录的 `images` 保存按内容去重的图片。换机时复制这两项，在「打开离线图文包…」中选择 JSON。原有 23 张项目绘制的示意图仍可通过「安装高清插图包…」单独安装。只有已校验的纯文本缓存时，阅读器仍可显示文章全文。

用本地快照重建个人图文包时，Python 需要 requests、beautifulsoup4 和 Pillow。TWHL 目录需含 articles.json 和 Markdown，THE303 目录需含 manifest.json 和 Markdown，另十个网页的 HTML 按指南 id 命名。工作目录保存采集记录与缺图清单，重复运行会复用已有图片。应用本身离线读取图文。

```powershell
python -B resources/tutorials/prepare_pages.py --twhl "<TWHL Markdown 目录>" --the303 "<THE303 Markdown 目录>" --html "<其余十个 HTML 的目录>" --destination "$env:LOCALAPPDATA/GAMS/tutorial-pages/v1" --work build_qa/tutorial-page-cache
```

临时限流时可在同一命令后加 `--retry-limited` 以较低频率重试。对于已下线的 Wavelength、Vlatitude 原图，可运行 `recover_archive_images.py`，传入相同的 `--work` 和 `--destination`。它在原作者网页的历史快照中查找有来源依据的图片。随后用 `prepare_pages.py --offline` 和原路径参数重新生成图文清单。归档来源保存在清单的 `archivalSources`，待补链接保存在工作目录的 `missing-images.json`。

| 新增来源 | 离线主题与原文 |
| --- | --- |
| The Level Design Book | [白盒布局](https://book.leveldesignbook.com/process/blockout)、[试玩观察](https://book.leveldesignbook.com/process/blockout/playtesting) |
| ZHLT 文档（镜像） | [固体、纹理、漏点与编译错误](https://thederevtso.github.io/zhlt.info.mirror-unofficial/common-mapping-problems.html) |
| Tommy14 | [r_speeds 与掉帧排查](https://www.slackiller.com/tommy14/rspeeds.html) |
| Valve Hammer Editor 3.4 手册（镜像） | [创建点实体与固体实体](https://documentation.help/Valve-Hammer-Editor-3.4/Creating_Entities.htm) |
| Sven Co-op Wiki | [制图目录](https://wiki.svencoop.com/Mapping)、[触发系统](https://wiki.svencoop.com/Mapping/Game_Triggering_System)、[门](https://wiki.svencoop.com/Mapping/Doors)、[导航节点](https://wiki.svencoop.com/Mapping/All_about_info_nodes)、[生存模式](https://wiki.svencoop.com/Mapping/Setting_Up_Survival_Mode) |

`catalog.json` 包含离线教程、标题索引、搜索词和图包校验数据。每篇指南保存具体原文地址和此次取得的来源文本 SHA-256。原文章目保留原文题名；其他语言的题名为项目翻译。网站更新时可用来源地址核对。在新的阅读环境中，原文和插图包都不是启动依赖。

CMake 默认安装程序时只包含基础文字功能。需要单独导出可选安装包时，使用以下命令。输出的 optional 目录可离线分发。

```powershell
cmake --install build_qa/editor --config Release --component TutorialArt --prefix build_qa/tutorial-distribution
```

插图包是含 PNG 的单个 UTF-8 JSON 文件，读取器先核对字节数和 SHA-256，校验通过后才原子写入当前用户的应用数据目录。重绘插图时运行 `python resources/tutorials/make_art_pack.py resources/tutorials/optional/goldsrc-hd-v1.gamsart`（需要 Pillow），用输出的字节数和摘要更新目录，再重新编译应用并运行图包测试。

原文入口见 [TWHL Goldsource Tutorials](https://twhl.info/wiki/page/category:Goldsource_Tutorials) 与 [THE303 Tutorials & Resources](https://www.the303.org/tutorials/index.html)。

助手使用的原文检索索引位于 `reading.json`。准备本机正文、校验来源版本和查看请求引用的方法见[阅读服务说明](../../services/tutorials/README.md)。
