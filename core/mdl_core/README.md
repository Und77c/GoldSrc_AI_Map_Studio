# MDL Core 与桌面 Model Browser

输入为 GoldSrc Studio IDST v10。公开入口 `mdl::open(path)` 返回带有来源、主文件 SHA256、模型数据和伴随文件清单的 Model；失败返回代码、原因与路径。Qt 浏览器保留前一个成功打开的模型。重新打开文件会重新读取主文件和伴随文件。SDK 的结构定义用于核对格式；工程独立解析小端数据，没有 ABI 结构体强制转换。[Valve Studio 格式](https://github.com/ValveSoftware/halflife/blob/master/engine/studio.h)

- **几何**　以每个 Body part 的一个 Submodel 组合显示。支持三角形条带和扇形，逐顶点绑定单根骨骼。右侧统计汇总全部变体，可勾选骨架、模型剔除包围盒和当前序列包围盒。文本另列移动 Hull 范围。
- **纹理**　Texture 标签显示当前选中纹理的调色板解码结果。3D 视图按各 mesh 的 skinref 及所选 skin family 取纹理。支持索引 255 的 masked 透明。纹理或皮肤不可用时用灰色显示几何。
- **动画**　解码骨骼每轴的 RLE 段和重复值，按序列 FPS 播放，按循环标记决定循环或停在末帧。平移线性插值，旋转四元数插值，然后依骨骼层级合成变换。Blend sample 可查看编译好的单个样本。播放动画时保留模型局部参考系。
- **伴随文件**　对同目录中的 `nameT.mdl` 读取贴图与皮肤表，对 `name01.mdl`、`name02.mdl` 等检查 IDSQ v10 并读取对应动画。序列组中声明的名字只用于显示。丢失贴图仍可看几何；缺失某个序列组时禁用该组动画，可查看绑定姿势和其他可用序列。损坏的必需数据有明确错误。
- **显示方式**　Qt 正交软件渲染，使用深度缓冲、双面三角形和未打光的原色纹理，便于检查模型本体。左键环绕、滚轮缩放，Frame model 复位。每帧投影栅格最多 900×700，超过像素工作预算时提示当前网格只绘制了一部分。

MDL 主文件、贴图和外部序列组均按文件头声明的长度解析。文件末尾允许附加换行等额外字节，主文件 SHA256 仍覆盖整个文件。声明长度大于实际大小、短于必需文件头，或数据引用超出声明范围时会报告错误。

各读取操作先检查长度、数组范围和实际使用的引用。单文件上限 64 MiB，外部序列组总上限 64 MiB，索引纹理总上限 16,777,216 像素，可完整读取 64 张 512 × 512 贴图。未使用的 Studio 区块不解析。P4.1 的动画未实现骨骼控制器输入、连续混合、事件和游戏运行时根运动；材质未实现 chrome、additive、游戏光照与玩家颜色重映射。

## 合成样例

`tests/fixtures/mdl/workshop_fan.mdl` 可直接浏览。运行 `python tests/fixtures/mdl/make_fan.py <新输出路径>` 可重建。另一个三角形样例可通过 `python tests/fixtures/mdl/make_sdk_sample.py <新目录>` 生成原始 QC、SMD 和 BMP，在该目录使用现有 GoldSrc studiomdl 编译 reference.qc。正常构建与浏览无需安装 Studio 编译器。
