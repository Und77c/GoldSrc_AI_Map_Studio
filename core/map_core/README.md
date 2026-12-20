# MAP Core

## 批量平移时复用已验证的固体

`parseMapWithBrushes` 接收以新文件中固体起始字节为键的已解析片段。外层解析器读到固体时，检查片段结构、语法状态和完整固体字节。命中后修正固体、面和纹理的区间，面数仍计入原有预算。其余固体沿用普通解析。实体边界、键值、文件摘要和节点限制仍按整份文件处理。

`MapDocument.ValidatedBrushFragmentsMatchFullParseAndIgnoreStaleHints` 用普通解析结果对照原片段、纹理被修改和结尾被截断三种情况。另见[混合选择平移测试](../../docs/qa/all-release.md)。

## 拖动点实体时修改坐标

单次设置 `origin` 且只产生一处替换时，`MapDraft::apply` 可用 `reparseMapPoint` 重读该点实体。要求源文件语法已识别、实体前后字节未变、新旧边界与字段数可核对。按字节长度差修正后续实体、键值对、固体、面及纹理的区间，重新计算完整文件摘要。遇到其他改动或结构异常时仍走完整解析和草稿校验。

回归包括 `MapDocument.PointOriginKeepsWorldAndRelocatesFollowingBrushSpans` 和 `MapDocument.PointEditFallsBackWhenTheRestOfTheDocumentChanged`，见[松手耗时对照](../../docs/qa/mdl-release.md)。

## 混合选区平移

`joinMapBrushes` 可在合并已校验的世界固体时，一起替换后续实体中的坐标或固体。所有替换位置都以旧 MAP 原文为准。先记录新世界实体的实际结束位置，再解析后续实体，避免坐标变长时产生偏移。越过世界实体边界的替换会失败。见 [混合拖动验证](../../docs/performance/SELECTION_MIXED.md)。

## 大坐标固体

基本几何、自由绘制和地形创建不再按 ±32768 拒绝坐标。仍校验非有限值和退化尺寸。自由绘制以局部坐标划分三角形，再恢复原位置。MAP 面片重建根据定义点扩大初始裁剪方形，接触外沿时检查固体是否开放，避免缺面的固体产生虚假外边。BSP 单元重建和编译检查沿用原规则。见[大坐标回归](../../docs/qa/grid-local.md)。

## 编译输入校验

`hashFile` 在 Windows 上对至少 64 KiB 的普通文件优先用系统 CNG 分块计算 SHA-256，每次重新读取文件。小文件、其他平台和无法初始化 CNG 的情况走 Qt。读取或计算中途失败会报错。`worldWads` 在固体内跳过普通坐标与材质文本，继续识别注释、引号和嵌套花括号，也会检查固体后面的 WAD 字段。

用 `MapInfo.*` 核对分块边界、截断输入和注释内的括号。[合成计时和复现步骤](../../docs/qa/compiler-map-input.md)。

## 后台导出移动后的 MAP

`PendingMapCopy::prepare` 和 `publish` 可在独立草稿快照上执行。成功后，界面线程用 `recordPublication` 把已保存的哈希、版本号和路径同步到同一文档。未发布或来自其他文档的结果不能更新保存记录。若后续编辑改变了内容，草稿仍标记为有修改。

Windows 使用系统 CNG 计算源文件和临时文件的 SHA-256。临时文件仍用同一个锁定的句柄做流式校验和禁止覆盖的重命名。保留源文件冲突检测、可选备份和目标目录限制。用 `MapCopy.*` 回归并参照[大图导出实测](../../docs/performance/SELECTION_ACTIONS.md)。

## 已解析世界固体的分块平移和拉伸

每个分片首次遇到小数时分配 4,096 个缓存位置。按数值的哈希查找，只有数值相同才复用十进制原文，冲突时重新格式化并覆盖旧条目。这样处理到后面的地形时仍能复用附近的坐标和贴图偏移。`MapDocument.FractionalWorldEditsKeepExactDecimalsAfterThousandsOfDistinctValues` 用 4,200 个固体核对重读结果。见[连续变换测试](../../docs/performance/SELECTION_QUEUE.md)。

移动和拉伸共用一个分片内可重复使用的数字缓冲区。按坐标组、纹理组分别追加到 MAP，继续使用原来的整数格式与 17 位有效数字。测试 `MapDocument.ScaledSlicesMatchReparseAndRespectTextureLocks` 覆盖两次变换后重读，检查坐标、纹理轴、偏移、缩放和摘要。见[全选操作验证](../../docs/performance/SELECTION_CHAIN.md)。

`translateMapBlock` 只处理已知语法的 MAP。用原面坐标和 Valve 220 纹理轴计算新坐标与锁纹理偏移，在写出可往返的十进制数时记录面、材质和固体的字节范围。未选固体保留原文，只校正位置。分片使用全图索引的选择掩码，复制时按原有规则重映射组。调用方检查闭合与地图边界，`joinMapBrushes` 检查预算并拼接各块。分片本身不能发布为用户地图。

`scaleMapBlock` 复用这套分块写入流程，所有分片使用同一缩放中心，按各轴正比例缩放后再平移。可传入与世界固体总数等长的选择掩码，按全图编号处理非零项。空掩码表示全选，长度不符则拒绝分片。打开纹理锁时，按各轴缩放比例的倒数换算纹理梯度，计算偏移后单独归一化纹理轴。关闭锁时直接保留纹理字段原文。零比例、负比例和非有限值不进入这条缩放路径。见[局部选区测试](../../docs/performance/SELECTION_PARTIAL.md)。

`tests/unit/map_document.cpp` 将分片拼接结果与完整重新解析结果对照，并检查纹理锁两种状态下的采样坐标。另见[整图移动和局部编辑实测](../../docs/performance/SELECTION_HANDOFF.md)和[全选松手与缩放实测](../../docs/performance/SELECTION_RELEASE.md)。

## 在实体末尾追加固体

`MapDraft::patchBrush` 在追加时通过 `appendMapBrushes` 生成新快照。若原 MAP 已完整解析，沿用插入点之前的实体、键值和固体，旧节点仍计入总数。新固体和后续实体在新字节串中解析，保证面、材质和字段的偏移正确。追加块必须在原实体的结束括号处收束，不能夹带字段。原图有未知语法或诊断时回到完整解析。替换、删除仍走完整解析。发布前继续检查实体和固体数量。

整批替换或追加首实体固体时，`joinMapBrushes` 接收已分别解析的纯固体块，按原顺序拼接，修正固体、面和材质的字节范围。保留原实体字段，在新位置重新解析后续实体。替换时若字段与固体交错，调用方使用常规路径。几何裁切交替使用两个临时数组，超过 12 个顶点时自动扩容，单测包含 32 边形。

所有快照均对完整字节串计算 SHA-256。Windows 上大小达到 64 KiB 时优先用系统 CNG 实现，调用失败和其他平台使用 Qt。MAP 文件上限为 768 MiB。实体、字段、诊断和不足四面的固体合计上限为 262,144 项，计入至少四面的固体后上限为 1,310,720 项，计入所有面后总上限为 8,388,608 项。完整读取、增量追加和分块合并使用同一规则。读取到第 4 个有效面时为常见的六面体预留 6 个面的位置，空固体不预留。压力图已验证从 585,728 个六面体复制至 1,171,456 个，实际可编辑数量还取决于各固体的面数和其他内容。编译器有独立的限制。

运行 `gams_tests --gtest_filter=MapDocument.*:MapDraft.*:DraftHistory.*:MapCopy.*`。追加测试比较完整重读的字节范围、面坐标、纹理轴和摘要，覆盖中间实体、未知语法、节点上限、撤销重做和无效输入。

MapParser::number 在完整分隔符前对最多 15 位的常见整数或定点数累加十进制数字。整数分子和十进制分母均可用 double 精确表示，除法后恢复符号，包括负零。其他形式继续由 Qt 对原始完整字段执行转换和有限性检查，保留长度和原字节范围限制。MapDocument.CommonAndExceptionalNumbersMatchQtIncludingNegativeZero 检查负零、长数、小数、科学计数法及非法结尾。

`meshBspCell` 将 BSP Hull 0 的一组朝内平面裁成凸多面体，丢弃没有实际面的冗余分割平面。最多接受 64 个单位法向量平面。拒绝非有限值、超出编辑范围或未封闭的结果。只在离整数网格不足 0.0005 个地图单位时消除顶点舍入误差。桌面复制另行验证重建的 MAP 面和模型范围。回归见 `BspTransfer.HullClipsRedundantPlanesAndRejectsUnboundedCells` 和 `BspTransfer.SplitTriggerKeepsBothVolumesAndTheGapInOneEntity`。

`DoorConnection::plan` 接受只读草稿与期望版本，返回计划使用的目标名和待改字段。它与既有连接命令共用类型、同名冲突、重复键、自动命名和定时输出规则。预览不会提交或写入撤销记录。执行原有连接命令时 `DoorConnection::apply` 按当前草稿重新计算计划，校验版本后由原事务提交。计划只描述字段变化，实际写入仍受草稿校验约束。用 `EntityLink.*` 和 `DoorGuidance*.*` 检查保留字段 ID、空字符串、占用名称跳号、旧版本拒绝、撤销重做及预览一致性。

`carve_stamp.h` 供桌面雕刻和编译服务共同使用。标记覆盖单个世界或实体笔刷。实体标记用于编译时识别切口，薄片清理仍仅适用于世界笔刷，校验时去掉末尾的 GAMS-CARVED 注释再比较 SHA-256。修改几何、材质或其他原始字节会使该笔刷的标记失效。读取时不补写标记。用 `BrushCarve.CompiledSeamsCloseAndKeepCollisionAndTextureData` 验证去除标记后跳过重建。

整数圆柱生成时，若三点取整后共线、反折或转角过小，`primitiveGeometry` 会尝试沿一个截面轴将中间点调整 1 单位。保持轴向范围、外轮廓尺寸和分段数，重建两端与侧壁，再由 `orientConvexFaces` 复核整个凸体。仍然无法闭合时保留原有报错。小数模式沿用原始轮廓。用 `BrushCarve.SnappedFlatCylinderKeepsTwentyDistinctSides` 和 `MapEditor.RoundedCylinderRejectsCollapsedFacesAndKeepsFractionalMode` 覆盖三个轴向、过小空间与小数模式。

`mapInfo` 直接在原始字节上校验 UTF-8 和 BOM，避免为编码识别再生成整份 UTF-16 文本。`worldWads` 要求首个实体只声明一次 `classname`，且值为 `worldspawn`。WAD 字段按完整字符串校验，UTF-8 不完整时按系统本地编码解码。无法可靠定位时，构建流程在重写工作副本前报错。用 `MapInfo.*` 检查编码和字段边界。

生成岩壁和山体时，每条横截面上的相邻岩块共用顶点。写入前，生成器按预期段数核对分块数量，逐一检查三角柱的内部侧面。相邻两面必须共用四个顶点且绕序相反。闭环也检查尾段和首段。自由笔画在高度计算后检查每个顶点高于底面。校验失败时整组不写入草稿。

几何封闭性检查使用 MAP 面的朝向和位置。只有确认笔刷有内部空间，且存在能向无穷远延伸的方向时，`hasUnboundedBrushInterior` 才返回真。五面三角柱可以封闭，缺顶的五面方块会被识别为开放。[合成 MAP](../../tests/fixtures/room/open-brush.map)

`convexBrushVolume` 从 MAP 面平面裁剪出封闭凸笔刷的多边形，在局部坐标下用双精度累加各面三角形构成的四面体体积。面上的三个定义点可以在真实角点以外。无法重建封闭体时返回空值。[实现](brush_mesh.cpp) · [三种已知体积的合成笔刷](../../tests/fixtures/room/small-brush-volumes.map)

四视图编辑器使用 MAP 行注释保存草稿的可见组和二维底图。文件头的 `GAMS-LAYERS-1` 记录组的显示状态，以及按视图保存的图像和定位参数。点实体和固体内的 `GAMS-VIS-1` 记录各自的组名。移动对象和删除前面的固体时，组名随对象保留。山脊校验会跳过成员标记，重新生成地形时按原笔刷的相对位置继承所属组。

UTF-8 草稿在粘贴点实体、固体或固体选区前校验片段编码。拒绝的粘贴保留原始字节、修订号和撤销历史。旧编码草稿仍可接收同编码的原始片段。

`MapDraft::appendGeneratedBrushes` 按文档 ID、版本、所属实体和笔刷数量校验，整批追加预览几何。环形和弯道写入 worldspawn，`appendStrokeExtension` 将笔画续建的几何写入原实体。一次撤销可恢复生成前的 MAP 字节。

[MAP 文件与结构限制](source.h)由解析器和续建预检共用。整份 MAP 的语法预算见上文。续建预检继续按 262,144 个节点保守估算。续建自动分段时累计计算所有段和原文档的用量，提交仍需通过整份 MAP 的解析校验。

笔画山体和岩壁的第一块笔刷在 MAP 注释 `GAMS-RIDGE-V1` 中保存源参数，整组每块笔刷的 `GAMS-RIDGE-PART` 记录从零开始的序号。`readRidge` 从点中的笔刷定位源参数，重建整组并与当前字节核对（兼容 LF 和 CRLF）。分块缺失、单独调整过几何或纹理时不会覆盖现有修改。`replaceRidge` 检查文档及版本，在原位置一次替换整组，并保留绘制时的纹理、投影和比例。

`FreehandStroke` 的值比较包含控制点顺序、逐点高度、绘制平面、地形参数和造型种子。桌面编辑器用这个值保存预览步骤，撤销时以同一组输入重建几何。

自由画线松手后标记 `pointsAreControls`。地形预览可向 `freehandGeometry` 请求每个控制点对应的脊顶坐标，用于侧面拖动。坐标取自最终顶面顶点，包含造型偏移、圆角和整数取整。生成失败时清空手柄。

`FreehandStroke::pointHeights` 记录各控制点相对笔画底面的峰高，0 表示自动，空列表沿用原有地形。手动高度跟随控制点索引，平滑转角时绑定在圆角中点。相邻控制点只要有一端指定高度，就沿路径长度插值到另一端的峰高，包括闭合路径的末段。地图整数模式在最后将顶点对齐到整数。

路径地形使用 `FreehandStroke::terrain`。笔画经简化、网格对齐和平滑后，按转角两侧的偏移交点构造横截线，保留每个拐角，并按路径长度分配额外分段。横截面取四条带，沿用矩形地形的山坡和陡壁高度曲线。每个三角柱有平底和独立的斜顶面，相邻笔刷共用横截面顶点。闭合路径复用首截面接缝。预览和提交复用种子与几何参数，越界、交叉或无法形成有效宽度的路径会返回错误。

文字及 PNG 通过 `PatternDesign` 生成静态笔刷。文字先读取字体矢量轮廓，PNG 按采样精度缩小后在白底上合成透明度，用亮度阈值划分前景。图案以墨迹中心对准所点的网格位置，高度按墨迹范围缩放。三个绘图平面均按屏幕左右及上下方向映射文字。

`patternGeometry` 一次处理整个覆盖区域，包括内孔及独立区域。「沿轮廓成墙」先按地图单位扩展边界。三角化后合并共边且并集仍为凸形的部分，再挤出并沿用 MAP 的材质投影设置。预览按最终凸块计数，`MapDraft::addPattern` 在一个草稿版本中提交。

自由画线通过 `freehandControlPoints` 简化采样，桌面编辑器在松手后用这些点修形。`FreehandStroke::closed` 控制首尾相接，`fillClosed` 控制闭合后是否填满。闭合墙沿整条闭合路径展开，保留孔洞。直接调用核心接口时默认延续闭合填充的行为。平滑强度从 0 到 1，只在缓弯处插入二次曲线采样，保留端点和直角、尖角。

预览和提交共用 `freehandGeometry` 生成凸块。对简单的开放墙，沿用墙两侧的偏移顶点，依次连接每段两端的横截线，挤出凸四边形。跨线、自交和整数取整后的退化情况由轮廓检查与逐段凸性检查识别。不能按横截线分块时，简单轮廓沿用凸分解，复杂覆盖区域连同孔洞一起三角化。生成操作统一写入一个草稿版本。

岩壁和山体沿较长的水平边分段，横向分成四带。每个网格单元按交替对角线拆成两个封闭凸笔刷，相邻笔刷共用顶点。「岩壁」在前后坡之间形成陡面，「山体」沿两侧降低。二者均沿世界 Z 轴向上，预览与写入 MAP 共用同一组几何。编辑器为每次放置分配随机种子，山体和岩壁的所有底面共用绘制框最低的 Z 坐标，随机起伏保留在上表面，岩石从三维方向取样，扰动半径后依绘制框缩放。整数模式先对点取整，再求凸包并合并共面多边形。新标记 boulder-N 存储分段数，rock 和 rock-cut 保留原有几何解释。带种子的岩石在 MAP 注释中保留种子，重开后调边数可沿用原造型。

可绑定的固体类不再包含旧模型转换工具的标记。右键「转换成 MDL…」将选区替换为模型点实体，整次转换共用一条草稿撤销记录。

编辑器通过 `MapDraft` 在 worldspawn 按地图的经典或 Valve 220 投影创建长方体，对已知凸固体执行删除、移动、沿轴缩放、整块替换纹理。每次操作重新解析受影响的文档并产生一次可撤销版本，未编辑的字节保持原样。点实体和固体共享历史。覆盖用例见 `tests/integration/map_editor.cpp`。

### 多面贴图事务

`paintFaces` 以版本号及实体、固体、面索引提交一次修改，支持经典 MAP 的角度以及 Valve 220 的显式纹理轴。`replaceTexture` 只匹配固体表面的纹理名称。相邻面使用不同纹理轴或比例时，各面坐标按传入值独立保存。输入无效或版本过期时整次操作取消。一次撤销恢复所有涉及的面。

### 基本形状、面材质与实体归属

`primitiveGeometry` 为四个编辑视图和 MAP 写入提供相同的凸多面体。方块、楔形、圆柱、锥体、球体、岩石和拱门沿绘制平面的法向确定厚度。球体的赤道可设 3–32 段，较高分段会增加纬圈，32 段时仍是一块 128 面的凸固体。半圆拱门按分段拼出开口。`addPrimitive` 将所有分段作为一次操作提交和撤销。

`paintFace` 替换选中面的纹理，可单独调整偏移和比例。`convertBrush` 在 worldspawn 与固体实体之间转移原始固体字节，移走实体中最后一个固体时一并移除该实体的属性。每步可独立撤销。回归覆盖三个投影视图、经典和 Valve 220 MAP、实体与字段身份以及 F9 编译。[编辑工作台](../../docs/editor-workspace.md)

### 开关与门的连接

点实体 `trigger_auto` 可以直接连接到门，也可以连接到点实体 `multi_manager`。后者会把管理器的名字写入触发器的 `target`，保留管理器的各条输出。右键编辑进图延迟时，`setTriggerAutoDelay` 将非负秒数写入标准 `delay` 字段，保留原有字段 ID 和连接。旧 MAP 缺少此字段时按 0 秒预览。

按钮或固体触发区可以连到 `trigger_counter`，再由计数器连到滑动门或旋转门。右键编辑次数时只修改计数器的 `count`，可独立撤销。F5 从草稿读取次数，旧地图省略该字段或填 0 时使用默认值 2。

两个按钮可分别将自己的 `target` 指向同一个 `multisource.targetname`，再将 `multisource.target` 连到门。控制器无需保存输入列表，F5 从当前 MAP 的引用重新识别各按钮。多块固体属于同一按钮时，共用一个输入状态。

按钮或固体触发区可连接到点实体 `multi_manager`。管理器可以输出到门、`trigger_relay`、`multisource` 或另一个 `multi_manager`，在 MAP 中保存为「目标的 targetname → 管理器启动后等待的秒数」。给目标命名与写入输出共用一次撤销，再次连接可以修改该条延迟。目标管理器从收到信号时开始计算自己的各条输出延迟。管理器触发中继时，中继按自己的 `delay` 等待后触发自己的 `target`。读取已有 MAP 时，带 `#` 后缀的输出按前面的目标名解析。同一管理器多次触发同一个 `multisource` 时，每次切换它自己的那一路输入。

按钮和固体触发区也可连到点实体 `trigger_relay`，再由中继连到门或另一个 `multi_manager`。未命名的中继作为连接目标时使用可用的 `relay_N` 名字。从中继连接时只更新中继的 `target` 和接收方需要补足的 `targetname`。中继已有的名字、`delay` 和接收方管理器的输出均会保留。一次撤销可还原这条连接。

滑动门 `func_door` 和旋转门 `func_door_rotating` 都可作为连接目标。绑定旋转门时，门板和标记门轴的 ORIGIN 固体可以一起选中。

`DoorConnection` 使用先后点选的稳定实体 ID 检查来源和门，以一次 `MapDraft::apply` 写入 `target` 和 `targetname`。已有名字可复用；给门生成名字时避开已有名称和引用。字段更新复用原有字段 ID。[连接及撤销测试](../../tests/integration/entity_link.cpp)

### 批量绑定与分离

`MapDraft::convertBrushes` 按 MAP 源码顺序将选中的固体移入同一个新实体或原有 worldspawn，返回转换后的选区。单固体接口共用这条路径。草稿会验证每块固体的原始字节，保留存续实体和字段的 ID，一次提交绑定或分离的全部改动。[核心及编译测试](../../tests/integration/map_editor.cpp)

### 裁切与顶点调整

几何工具先将候选凸固体序列化并重新读取预览，再按文档身份和版本把相同字节写进草稿。切成两半只占一次撤销。未更改的存续面保留源码记录；新面从相邻原面继承材质参数。新增的合成回归在 `tests/integration/brush_reshape.cpp`。

### 空心房间

空心房间工具沿凸固体的每个面生成等厚墙壳，默认保留外轮廓，也可保留原固体占据的室内空间。分出的墙体沿用原属实体和相应面的纹理投影。预览使用将要写入的 MAP 字节，确认时以一个草稿事务替换原固体。[用例](../../tests/integration/brush_reshape.cpp)

### 多固体变换与组合

四视图可把多个世界固体和实体所属固体一起移动或旋转。每次操作先在同一版草稿上准备所有成员的结果，再一次提交。组合标记写在固体开头的 MAP 注释里，撤销、另存和重开与地图共用一份记录。[回归用例](../../tests/integration/brush_selection.cpp)

### 特殊粘贴与草稿历史

特殊粘贴与普通粘贴共用一次性写入草稿的操作。所有副本先按目标地图格式生成，最后一起分配实体和字段 ID。撤销及重做能恢复整批对象、组合编号与原始地图字节。[几何和撤销测试](../../tests/integration/special_paste.cpp)

### 多固体剪贴板

整批粘贴在提交前验证各固体的目标位置和纹理投影，给新增实体及字段分配独立 ID。整批删除按实体整理选中的固体，同时删除已经没有成员的固体实体。两者共用草稿的撤销和重做记录。[测试](../../tests/integration/brush_clipboard.cpp)

### 点实体复制和剪切

`PointStamp` 保存单个点实体的完整 MAP 片段。粘贴在目标网格坐标替换 `origin`，保留自定义键、重复键、顺序与注释，并为副本分配独立的实体和字段 ID。草稿校验目标边界后把整次粘贴记为一次撤销。[点实体和四视图右键用例](../../tests/integration/brush_stamp.cpp)

### 固体复制和旋转

四视图复制时取出单个固体的 MAP 字节，用独立快照重建几何。放置时按目标地图的投影写入，旋转时同时变换面和纹理坐标。每次确认生成一个可撤销版本。跨文档与坡面碰撞的合成测试见 [brush_stamp.cpp](../../tests/integration/brush_stamp.cpp)。

## P2.1 只读解析

P5.8 新增 `previewPoints` / `createPoints`：1–8 个点实体、每实体至多 32 个显式字段；临时预览保留稳定 ID，任一项失败不发布，成功批次只发布一次事务/历史通知，支持整批 Undo/Redo。原文字节作为前缀保留，编码与结构检查复用 createPoint。PointPlan 在上层另做类、引用、名称和 Inspector 检查。[组合提案与边界](../../services/ai/point_plan.md)

P5.1 新增 `MapDraft::preview(expectedRevision, edits)`：在保留当前稳定实体/字段 ID 的临时副本上调用同一事务校验，返回候选 MapDocument。原草稿内容、revision、撤销/重做栈和通知回调不改变。离线助手据此生成主机 Diff，确认后再通过 apply 提交；并不授予 provider 提交能力。[提案模块](../../services/ai/README.md)

`gams_map` 提供针对 GoldSrc 文本 MAP 的不可变字节快照。使用 `MapDocument::read(path)` 读取文件，或用 `MapDocument::parse(QByteArrayView)` 解析内存数据。编辑器的源码读取函数 `readMapBytes` 按文件实长分配缓冲，并在读取后复核长度；文件上限为 768 MiB。前者以二进制只读方式打开，后者复制调用方的原始字节。文件 I/O 错误、输入超限通过 `Result` 返回错误；遇未知或损坏语法时可取得带诊断的文档。

```cpp
auto result = gams::MapDocument::read(path);
if (result) {
    const auto& doc = result.value();
    for (const auto& entity : doc.entities())
        for (const auto& pair : entity.pairs) {
            const auto rawKey = doc.view(pair.key);
            const auto rawValue = doc.view(pair.value);
            // rawKey and rawValue borrow bytes from doc.
        }
    const QByteArray original = doc.originalBytes();
}
```

- 每个实体、键值对、brush、已识别的面与纹理名均有半开字节区间 `[begin,end)`，相对原始文件计数，包含 BOM 对后续偏移的影响。键、值和加引号的纹理名称区间指向引号内部。各数组按源顺序，混合排列的键值与 brush 可按起始偏移还原。重复键、空值和自定义 classname 均保留。
- 面记录保存三个平面点、纹理名、偏移、旋转和缩放；Valve 220 另外保存两组三维纹理轴。每个基础面在一个物理行中读取；支持带正负号、小数的有限数值，以及类似 `{GLASS` 的纹理名。解析结果用于读取语法，不进行凸体或游戏内几何校验。
- 原文独立于解析结果。无改动往返直接取 `originalBytes()`；注释、BOM、换行、尾部空白和非 UTF-8 字节均不会经历解码再编码。`view()` 返回借用视图，生命周期受文档约束，非法区间返回空视图。`sha256()` 对完整原始缓冲计算。
- `Known` 表示识别了本层语法；`Opaque` 保留未知行或平衡扩展块；`Damaged` 标记缺值、坏面、括号失配、未闭合引号或块注释等。容器反映其子内容的最高严重度，诊断给出规则码及原文范围。遇未闭合引号保守停止；遇嵌入 NUL，结构分析止于首个 NUL，全部后缀仍保留。普通双引号字段中的反斜杠按字面处理。支持行注释及块注释，未知转义方言不作语义保证。
- 文件与内存入口均限制为 768 MiB。语法预算按上文的三项上限检查。资源预算失败不返回部分成功文档。旧 `mapInfo`、`worldWads` 及编译暂存仍使用原有调用约定。

[接口](document.h) · [合成测试](../../tests/unit/map_document.cpp) · [P2.1 验收](../../docs/P2.1-report.md)

## P2.2 内存草稿

`MapDraft(MapDocument)` 冻结打开时的源快照，`original()` 与 `document()` 分别给出基准和当前视图。会话中的 entityId 从 0 开始，模板只在末尾分配新实体。每条键值另有不重复的 pairId，邻近行删除、键名改写和变长替换均保留其身份。重新打开 MAP 会创建独立会话。

`apply(expectedRevision, edits)` 接收 Set、Append、Remove 指令。Set 和 Remove 按实体与 pairId 定位。删除只移除两个带引号的 token，保留它们之间的注释与空白。提交先验证版本、批内重复操作、父边界与编码，再拼接字节补丁、重新解析，核对诊断原文与实体、brush、键值数。整批成功才发布新快照。无变化保持 revision。含顶层多余右括号或 NUL 的文档锁定；损坏的实体只读；已解析实体中的可信字段可与 Opaque 兄弟共存。

有效 UTF-8 源支持 UTF-8 新值；非 UTF-8 源按单字节映射显示，替换和新增限 ASCII，未经编辑的原始高位字节保持不变。引号、换行和 NUL 不能写入字段。`createPoint` 只接收显式有序字段。历史扩展接口 `setHistorySink` 接收每次成功提交的 revision、提交前后快照与稳定 ID，供后续 Undo/Redo 使用。当前没有 MAP 写盘入口。

`EntityIndex` 从草稿建立正反向名称索引，保留具体引用行。支持 target、master、killtarget、targetname 及 FGD 的 target_destination / target_source。以 `!` 开头的目标在界面显示为运行时目标。

## P2.3 历史与独占另存

`MapDraft(document, path)` 将磁盘路径与打开时的不可变文档关联。`undo()`、`redo()` 按事务切换包含有序字段和稳定 ID 的快照，每次成功导航产生新 revision。撤销后形成新分支时清除 redo，已经分配的点实体 ID 与 pairId 不再分配给其他对象。使用 `entityIdAt(row)` 和 `rowOfEntity(id)` 在当前视图行与稳定 ID 之间转换。历史在提交时最多保留 64 步，保留的旧 MAP 原文字节总量上限为 1,152 MiB。这项预算不含解析结构、基准和当前快照。

`changes()` 对照打开时的基准，按 pairId 给出各实体字段的新增、删除和修改。返回的行号指向对应版本，-1 表示该侧缺行。窗口另行对照字节前后缀，字段语义相同而空白发生变化时仍可审阅。

另存分两步。用 `PendingMapCopy::prepare(draft, reviewedRevision, absoluteNewPath)` 创建目标同目录的唯一临时文件，写入并刷新选定版本；用 `publish(draft)` 复核原文件、目标和临时内容并独占发布。显式审阅外部源变化后可传入 `inspectDiskSource()` 返回的指纹。失败通过 `Result` 返回，草稿、历史和最后成功副本记录保留；释放未发布对象会清理其临时文件。Windows 实现以同一文件句柄验证临时内容和执行禁止替换的重命名。

成功时记录导出的 revision、目标路径和内容哈希。`dirty()` 比较当前内容与最近成功导出的内容（首份副本前比较打开时的源内容）。准备之后新增的编辑仍可继续撤销和重做。独立项目编译工作流保持原有输入路径。

实体报告使用稳定的实体 ID 删除点实体或完整固体实体。世界实体和有未解析固体的实体受到保护。删除只产生一次草稿修改，撤销后实体及其属性、几何一并恢复。地图属性的修改也通过同一版本检查批量提交。

新建固体可选沿世界轴或沿表面投影纹理。桌面编辑器在移动、旋转、缩放或拉顶点时按对应的纹理锁定设置生成面定义，按一次操作提交草稿。凸合并只接受同一实体内的固体，可用一次撤销恢复全部输入面。

新建基本几何时，每块固体的 MAP 注释记录形状名。桌面编辑器结合这个名称和实际面定义识别可调整的固体。旧版生成的几何也能按面定义识别。拱门由相邻的凸块组成，调整分段时整座拱门在一次草稿修改中更新。

MapDraft::addLayout 复用单体几何与纹理投影，先生成完整的固体组合，再把固体和点实体作为同一次修改提交。任何部件失败时，不发布中间结果。

房子和拱形桥面由基础几何生成器直接输出一组凸固体，沿用 MapDraft 的单次提交。房子由 8 块固体组成，前门净宽 64、高 96，墙厚 16。桥面按较长水平边分段，相邻段共用端面。

编译问题定位按实体和固体的源顺序读取 MAP。MapDraft::repairBrushSource 仅替换所选固体的完整字节区间，重新解析后发布一次可撤销修改。删除用空字节表示。实体或固体边界未闭合时保留源文本供查看。

多块固体同时绑定为实体时，转换操作为所有成员写入同一个组编号。实体归属和组合一次撤销，仍可从 MAP 重新读取。带生成记录的山脊可以在组合状态下继续调整形状。

耗时的固体编辑可以在独立草稿上准备。副本沿用原文档和实体的编号。提交时检查文档编号和起始版本，成功后写入一条撤销记录。

## 固体表面与模型转换

`brush_mesh.h` 提供 `BrushSurface`、纹理投影及工具面分类。桌面预览与编译服务均通过 `meshBrushPlanes` 重建凸多面体，按源面的顺序应用 `setTextureMapping`，确保两种转换时机的贴图方向与偏移一致。
