#include "basic_operations.h"
#include "assistant_questions.h"
#include "tool_practice.h"
#include "ui_language.h"
#include <QMenu>
#include <QRegularExpression>
#include <span>

namespace gams {
namespace {
using namespace editorTools;
// The menu and conversation share these short, read-only walkthroughs.
// Only full operation names and aliases are matched, never a word inside a diagnosis.
struct Operation {
    const char *title, *aliases, *steps;
    int tool = -1;
    const char* shortcut = "";
    const char* source = nullptr;
};
constexpr Operation files[] = {
    {"新建工程", "新建项目|创建工程|创建项目", "先用 Ctrl+O 打开已有的 MAP。|选「文件 → 新建工程…」，为地图设置工程目录和资源。"},
    {"打开助手", "ai助手|助手|打开ai助手|助手不见了|智能问答|打开智能问答|找回助手",
     "在地图窗口打开「帮助 → 地图助手」。|在右侧选择「学习中心 → 基础操作」，再选择要演示的工具。", -1, "", "帮助菜单"},
    {"新建地图", "新建|新建图|建图|创建地图|新建空白地图|新建一张地图|新建一个地图|从零开始|ctrl+n",
     "按 Ctrl+N，或选「文件 → 新建地图」。|看到未命名地图后，可以在顶视图开始画。按 Ctrl+S 另存 MAP。"},
    {"打开地图", "打开|打开文件|导入地图|打开map|打开map文件|打开rmf|打开jmf|打开vmf|ctrl+o",
     "按 Ctrl+O，选地图源文件。可以多选。|导入 RMF、JMF 或 VMF 后，按 Ctrl+S 另存为 MAP。"},
    {"打开工程", "打开项目|加载工程|载入工程", "选「文件 → 打开工程…」，找到 project.gams。|到「工具 → 工程浏览器」核对地图和资源路径。"},
    {"保存地图", "保存|存图|另存|另存为|地图另存为|地图保存|保存文件|保存map|导出map|ctrl+s",
     "按 Ctrl+S 打开「地图另存为…」。|选好目录和新文件名，保存 MAP 副本。下次要生成带编号的副本可按 F4。"},
    {"导出 MAP 副本", "导出|导出地图|导出副本|导出map副本|再次导出|备份地图|f4",
     "第一次按 F4 时按提示选择保存位置。|已有保存位置时，F4 在上次目录生成带编号的 MAP 副本。"},
    {"查看 BSP", "打开bsp|打开bsp文件|bsp检查器|查看成品地图", "打开「工具 → 编译与检查 → BSP 检查器」。|选编译好的 BSP。要打开地图源文件，用 Ctrl+O。"},
    {"使用手册", "手册|帮助|打开帮助|参考手册|快捷键|快捷键列表|查快捷键|快捷键速查|f1",
     "按 F1 打开离线手册。|点「快捷键速查」，或按 Ctrl+F 搜要找的操作。"},
    {"打开配置", "配置|设置|选项|打开设置|配置gams|游戏配置|f2",
     "在地图里按 F2 打开「配置 GAMS」。在工具窗口按 F2 会先返回地图。|调整设置后点「应用」保留窗口，或点「确定」保存并关闭。"},
    {"切换语言", "语言|改语言|换语言|切换中文|改成中文|设置中文|切换英文|更改语言",
     "在地图里按 F2，打开「常规 → 外观」。|在「语言」选所需语言，点「确定」。"},
    {"新手引导", "新手入门|我是新手|开始入门|工具跟练|新手教程|重新开始新手引导|练习工具",
     "打开「帮助 → 新手引导」。|想练鼠标操作，选「跟练 11 个工具」。想从房间开始，选「第一张地图」。"}
};
constexpr Operation selection[] = {
    {"顶点对接", "对接|对接固体|对接两组固体", "先选要变形的组合，按住 Ctrl 加选固定组。|点「当前选择 → 顶点对接」，有多个候选边时选一段。|核对黄色虚线和青色实线，点「应用对接」。"},
    {"移动物体", "选择/移动|选择工具|移动工具|选择|选中|选中物体|选择物体|选中对象|移动|移动方块|移动对象|移动实体|移动固体|移动选区|拖动物体|shift+s",
     "点地图视图，按 %1 切到选择工具。|点线框或中心叉选中物体。|按住左键拖动选区内部，移到新位置再松手。", Select, "Shift+S"},
    {"多选", "多选物体|多选对象|多选实体|多选固体|框选|框选物体|选多个物体|同时选中多个物体",
     "按 %1，点第一个物体。|按住 Ctrl 再点其他物体。要框选，在二维视图从空白处拖框。|按 Ctrl+Q 可清空选择。", Select, "Shift+S"},
    {"取消选择", "取消选中|清空选择|取消选区|清除选择|清空选区|ctrl+q|shift+q",
     "先把焦点放回地图视图。|按 Ctrl+Q 或 Shift+Q 清除选择。物体还在原处。"},
    {"修改大小", "改大小|改变大小|调整大小|改尺寸|调整尺寸|缩放物体|缩放方块|拉伸|改变方块大小|调整方块大小",
     "按 %1 选中方块，看二维视图边缘的白点。|拖边上的白点改一个方向，拖角点改两个方向。|需要输入缩放数值时按 Ctrl+M。", Select, "Shift+S"},
    {"复制物体", "复制|复制对象|复制实体|复制固体|复制方块|复制粘贴|复制选中对象|ctrl+c",
     "用选择工具点中要复制的物体。|按 Ctrl+C 复制，再按 Ctrl+V。|移到目标网格，单击放下副本。按 Esc 取消放置。"},
    {"快速复制", "快速复制一份|复制一份|向右复制一格|克隆|ctrl+d", "选中物体，点回地图视图。|按 Ctrl+D 向右复制一格。要指定份数，用 Ctrl+Shift+V。"},
    {"特殊粘贴", "批量复制|复制多个|复制多份|阵列复制|ctrl+shift+v", "选中物体按 Ctrl+C。|按 Ctrl+Shift+V 打开特殊粘贴，设置份数和每份的位移、旋转。"},
    {"剪切", "剪切物体|剪切对象|ctrl+x", "先选中物体，再按 Ctrl+X 剪切。|按 Ctrl+V，单击目标网格放置。"},
    {"粘贴", "粘贴物体|粘贴到网格|ctrl+v", "先用 Ctrl+C 复制物体。|按 Ctrl+V，移动到目标网格再单击。Esc 取消放置。"},
    {"删除", "删除物体|删除对象|删除方块|删除选中对象|删除实体|删掉物体|del|delete", "确认只选中了要删除的物体。|按 Del 删除选区。误删可按 Ctrl+Z 撤销。"},
    {"撤销", "撤回|回退|撤消|后退一步|撤销上一步|撤销操作|画错了撤销|方块画错了撤销|删错了怎么办|误删了怎么办|ctrl+z",
     "先点回地图视图，避免撤销输入框里的文字。|按 Ctrl+Z 撤销上一次编辑。撤多了按 Ctrl+Y 重做。"},
    {"重做", "反撤销|取消撤销|恢复撤销|撤销了恢复|撤销后恢复|撤销多了怎么办|ctrl+y",
     "点回地图视图。|按 Ctrl+Y 重做刚撤销的操作。"},
    {"组合", "分组|编组|组合物体|组合对象|组合固体|ctrl+g", "按住 Ctrl 点选多块固体。|按 Ctrl+G 组合。再点其中一块就能选中整组。"},
    {"取消组合", "解组|拆组|解除组合|取消分组|ctrl+u", "点一块固体，选中整组。|按 Ctrl+U 拆组，再单独选择其中一块。"},
    {"旋转物体", "旋转|旋转方块|旋转对象|旋转固体|转90度|旋转90度|逆时针旋转|顺时针旋转|ctrl+r|ctrl+shift+r",
     "选中物体，按 Ctrl+R 逆时针转 90°，或 Ctrl+Shift+R 顺时针转 90°。|要指定角度，在 3D 视图按 R 再按 Z，输入角度。|按 Enter 应用，Esc 放弃。"},
    {"翻转", "镜像|水平翻转|垂直翻转|翻转物体|ctrl+l|ctrl+i", "选中物体。|水平翻转按 Ctrl+L，垂直翻转按 Ctrl+I。"},
    {"变换组件", "变换|精确移动|精确旋转|精确缩放|ctrl+m", "选中物体，按 Ctrl+M。|输入各轴移动、旋转或缩放值，核对后确认。"},
    {"测量距离", "测距|测量|量距离|测量两个对象的距离|量尺寸|测量尺寸|ctrl+shift+d",
     "选「地图 → 测量距离」或按 Ctrl+Shift+D。|点两个角量点距，点两个物体内部量外沿最短间距。|看右侧距离和 X、Y、Z 差值。按 Esc 退出。"}
};
constexpr Operation drawing[] = {
    {"对象库", "形态库|固体形态对象库|打开对象库|保存选区|保存形态", "点右侧「新建对象 → 对象库」，选择分类查看预览。|点「放置形态」，再去二维网格单击放下。要存自己的作品，先选中各块，再点「保存当前选区…」。"},
    {"二维底图", "底图|铺底图|添加底图|导入底图|设置底图|二维视图底图", "打开「编辑 → 二维视图底图」，选择要铺图的视图。|载入 PNG 或 BMP，用左上角坐标定位，用「每像素的地图单位」调整大小。"},
    {"检查出生点", "出生点检测|出生点与传送检测|检查传送落点|检测出生点", "选「地图 → 出生点与传送检测」，勾选「仅看问题」。|双击一行定位。怀疑卡墙时，点「定位阻挡固体」。"},
    {"画方块", "方块|方块工具|固体工具|画一个方块|画个方块|画方块工具|绘制方块|创建方块|画固体|绘制固体|创建固体|画长方体|画立方体|画墙|画地板|shift+b",
     "按 %1 选左侧立方体，在右侧选方块。|在顶视图按住左键沿对角线拖出矩形，松手后调厚度。|按 Enter 生成方块。还没确认时可按 Esc 取消。", Box, "Shift+B"},
    {"自由画线", "画线|手绘|自由绘制|沿线成墙", "按 %1，在「基本几何 → 对象」选「自由画线」。|在二维视图按住左键画线，回到起点附近可闭合。|松开后调厚度，Enter 生成，Esc 取消。", Box, "Shift+B"},
    {"空心房间", "做房间|建房间|画房间|做一个房间|做个房间|做空心房间|制作空心房间|挖空|掏空|空心化|ctrl+h",
     "先画好房间外形，按 Shift+S 选中这个实心方块。|按 Ctrl+H，填入墙厚并确认。|从侧视图检查内部空隙，厚度不合适可按 Ctrl+Z 重来。"},
    {"裁切固体", "切割|裁切|切割工具|裁切工具|剪切工具|切割方块|切开方块|切开固体|切割固体|切斜面|shift+x",
     "先选中固体，再按 %1。|在二维视图拖出一条穿过固体的切线，选择保留哪一侧。|按 Enter 确认，或按 Esc 放弃。", ClipBrush, "Shift+X"},
    {"顶点编辑", "编辑顶点|顶点|顶点工具|顶点编辑工具|移动顶点|拖顶点|改顶点|shift+v",
     "选中固体，按 %1。|在二维视图拖白点调整角，拖黄点调整边。|松开后从其他视图核对形状。", Vertex, "Shift+V"},
    {"雕刻", "挖洞|开洞|开门洞|挖门洞|雕刻固体|ctrl+shift+c",
     "画一个穿过墙面的固体作为刀具。|只选中刀具，按 Ctrl+Shift+C。|核对墙上的开口，不合适按 Ctrl+Z 撤销。"},
    {"绘制路径", "路径|路径工具|画路径|画一条路径|创建路径|shift+p",
     "按 %1 切到路径工具。|在二维视图依次单击 2–8 个不同的节点。|按 Enter 生成相连的路径点，Esc 放弃。", Path, "Shift+P"},
    {"放置实体", "实体工具|点实体工具|放置点实体|创建点实体|添加实体|创建实体|放实体|shift+e",
     "按 %1 切到点实体工具。|在右侧选好点实体类型。|在二维网格单击放置，再从侧视图检查高度。", PointEntity, "Shift+E"},
    {"放出生点", "出生点|重生点|放置出生点|设置出生点|添加出生点|创建出生点|加出生点|放一个出生点|放复活点",
     "按 %1，在右侧选游戏对应的出生点类型，例如 Half-Life 单人用 info_player_start。|在二维视图单击房间内部，再从侧视图检查高度。|打开「地图 → 出生点与传送检测」，检查是否卡墙。", PointEntity, "Shift+E"},
    {"放灯", "放一盏灯|放个灯|放置灯光|加灯|添加灯光|添加光源|放置光源|创建点光源|加一盏灯",
     "按 %1，在右侧点实体列表选 light。|在二维网格点一下，再从侧视图确认灯在室内。|用选择工具选中灯，按 Alt+Enter 查看 _light。", PointEntity, "Shift+E"},
    {"对象属性", "属性窗口|实体属性|打开属性|打开对象属性|打开实体属性|查看实体属性|修改实体属性|改属性|alt+enter",
     "用选择工具点中要查看的实体。|按 Alt+Enter，在「类信息」看字段，在「标志」看开关。|「确定」应用更改，「取消」放弃。"},
    {"地图属性", "打开地图属性|修改地图属性|查看地图属性", "打开「地图 → 地图属性…」。|这里显示整张地图的 worldspawn 属性。单个物体的属性用 Alt+Enter。"},
    {"绑定实体", "绑定|绑定固体|固体转实体|把固体绑到实体|把固体变成实体|ctrl+t", "选中要绑定的固体。|在右侧选择固体实体类，按 Ctrl+T 绑定。多块会编为同一组。"},
    {"分离实体", "解绑|解绑实体|解除绑定|分离固体|实体转固体|ctrl+w", "选中已绑定的固体实体。|按 Ctrl+W 分离回地图固体。"},
    {"连接实体", "连接两个实体|实体连接|连实体|ctrl+k", "先用选择工具点触发方，例如按钮。|按住 Ctrl 加选接收方，例如滑动门。|按 Ctrl+K，再点「检查所选」核对连接。"},
    {"定位对象", "按坐标定位|按编号定位|定位报错|定位坐标|查找实体|ctrl+shift+g", "按 Ctrl+Shift+G 打开「按编号或坐标定位」。|输入实体或固体编号、XYZ 坐标，也可以粘贴整行编译报错。|坐标位置看红十字，再从候选列表选固体。"}
};
constexpr Operation materials[] = {
    {"纹理锁定", "锁定纹理|锁贴图|纹理锁|贴图锁定|锁定贴图", "移动和旋转时的纹理锁定用 Shift+L 切换。|缩放时用 Ctrl+Shift+L，移动顶点时用 Ctrl+Alt+L。", -1, "", "shortcuts.md"},
    {"调整纹理", "旋转纹理|缩放纹理|调整贴图|调整纹理大小|贴图旋转|纹理比例|纹理偏移", "按 %1，在三维视图 Ctrl+单击选面。|到「表面特性」调偏移、比例或旋转。|点「应用」提交，点「取消」回到上次应用的效果。", FacePaint, "Shift+A"},
    {"载入 WAD", "wad|加载wad|添加wad|导入wad|载入wad纹理|添加纹理包|导入纹理|加载纹理|纹理包",
     "在「视图 → 载入 WAD 纹理…」选纹理包。|按 F7 打开纹理栏，选 WAD，再点缩略图。"},
    {"纹理浏览器", "打开纹理浏览器|选纹理|查找纹理|选择纹理|shift+t", "按 Shift+T 打开纹理浏览器。|按名称筛选，双击选用。按 Esc 关闭。"},
    {"贴图", "贴纹理|贴材质|给墙贴图|给墙面贴图|换贴图|换纹理|换材质|给墙换纹理|刷纹理|面纹理工具|纹理工具|纹理应用模式|shift+a",
     "按 Shift+T，在纹理浏览器双击选一张纹理。|按 %1 进入面纹理工具。|在三维视图用右键点目标面。左键是取样。", FacePaint, "Shift+A"},
    {"吸取纹理", "吸管|吸管工具|取样|吸取面纹理|复制纹理|取样纹理|吸纹理|吸取贴图",
     "在左侧选「吸取面纹理」工具。|在三维视图用左键点要取样的面。|要贴到另一面，切换到面纹理工具，右键点目标面。", SampleTexture},
    {"放置贴花", "贴花工具|贴花|贴贴花|放贴花|添加贴花|shift+d",
     "按 %1，在贴花名输入框填名称。|在三维视图用左键单击目标表面。", Decal, "Shift+D"},
    {"导入图片", "添加图片|导入图片纹理|图片转纹理|导入贴图|图片转wad", "按 Shift+T，点「添加图片…」。|选择 PNG、JPEG 或 BMP，核对尺寸。|点「自动转换并添加」，新 WAD 保存在所选目录的 gams_textures 下。"},
    {"替换纹理", "批量替换纹理|替换贴图|批量换纹理|批量替换贴图", "在表面面板点「替换…」，填原名称和新名称。|选择范围，可用「只标记匹配对象」检查。|确认范围再替换，Ctrl+Z 能一次撤销。"},
    {"换天空盒", "选择天空盒|设置天空盒|天空盒浏览器|改天空盒|更换天空盒|添加天空盒",
     "打开「地图 → 地图属性…」，在 skyname 行点「天空盒浏览…」。|选名称，确认预览显示 6/6 面可用。|点「使用此天空盒」，再点「确定」。", -1, "", "objects.md"},
    {"资源浏览器", "模型浏览器|声音浏览器|精灵浏览器|找模型|查看模型|预览模型|找声音|试听声音|查看精灵|打开资源浏览器",
     "打开「工具 → 资源与预览 → 资源浏览器」。|切到模型、精灵、声音或天空盒页签，选目录再筛选。|没有资源时，按 F2 检查「游戏配置 → 目录」。"},
    {"缺少资源", "缺少纹理|贴图丢失|纹理丢失|缺贴图|缺失资源|找不到贴图|没有纹理|贴图不显示",
     "按 Alt+F3 看消息里的缺失文件名和引用实体。|用「视图 → 载入地图资源包目录…」选含 WAD 的外层文件夹。|要指定地图使用的纹理包，选「视图 → 载入 WAD 纹理…」。"}
};
constexpr Operation views[] = {
    {"全屏", "进入全屏|退出全屏|切换全屏|全屏显示|f11", "按 F11 让整个应用全屏，再按一次退出。|只想放大一个视图，点中它按 Shift+Z。"},
    {"切换窗口", "切换地图|切换地图窗口|多开地图|打开多张地图|ctrl+tab|ctrl+shift+tab", "用 Ctrl+O 多选地图。|Ctrl+Tab 切到下一个窗口，Ctrl+Shift+Tab 切回上一个。也能从「窗口 → 已打开的地图」按名称选。"},
    {"显示全图", "全图显示|查看全图|找不到地图了|地图不见了|地图跑丢了|找回地图|找不到地图|看不到地图",
     "选「视图 → 显示全图」，把整张地图收进视野。|若之前按 H 隐藏过物体，点回视图按 U 恢复。"},
    {"居中选区", "居中|居中选中对象|定位选中物体|居中所选对象|ctrl+e|ctrl+3",
     "先选物体。二维视图按 Ctrl+E，三维视图按 Ctrl+3。|若已建编号组 3，Ctrl+3 优先切组，改用「视图」菜单居中。"},
    {"平移视图", "平移|移动视图|拖动画面|平移画面|移动画面", "在二维视图按住中键拖动。|也可按住空格拖左键。用滚轮缩放。"},
    {"缩放视图", "放大镜|放大镜工具|放大|缩小|缩放|缩小视图|shift+g", "按 %1 切换到放大镜。|在二维视图左键放大、右键缩小，也可以滚动滚轮。", Magnify, "Shift+G"},
    {"转动视角", "相机|摄像机|相机工具|旋转视角|移动相机|调整视角|shift+c",
     "按 %1 选相机。|在三维视图按住左键拖动，转到想看的方向。", CameraTool, "Shift+C"},
    {"切换视图", "切换视图类型|切换视角|切换到3d|打开3d视图|切换顶视图|切换显示模式",
     "点视图左上角的名称，选顶视、侧视、前视或透视。|透视图按 Tab 切到下个显示模式，Shift+Tab 切回上个。"},
    {"最大化视图", "放大一个视图|放大视图|单视图|最大化当前视图|shift+z", "点目标视图，按 Shift+Z 放大。|再按 Shift+Z 还原。整个应用全屏用 F11。"},
    {"恢复四视图", "四视图恢复|恢复布局|重置布局|恢复默认布局|均分四视图|四视图|ctrl+4",
     "若只放大了一幅，按 Shift+Z 还原。按 Ctrl+4 均分四视图。|若有编号组 4，Ctrl+4 优先切组，可从「窗口」菜单均分或恢复初始四视图布局。"},
    {"找回面板", "工具栏|工具栏不见了|显示工具栏|面板不见了|对象面板|纹理栏|显示筛选|纹理栏不见了|f6|f7|f8",
     "在「窗口 → 工具栏和面板」勾选要显示的项目。|F6 切换对象面板，F7 切换纹理栏，F8 切换显示筛选。"},
    {"调整网格", "网格|网格大小|改变网格大小|调整网格大小|把网格调小|网格调小|网格调大|调网格|网格步长|吸附步长|[|]",
     "点回地图视图，按 [ 减小步长，按 ] 增大步长。|也可以直接修改视图工具栏的「网格」数字。"},
    {"显示网格", "网格线|隐藏网格|关闭网格|打开网格|网格不见了|三维网格|shift+r", "二维视图按 Shift+R 开关网格线。|三维表面的世界网格用 P 切换。"},
    {"隐藏物体", "隐藏|隐藏对象|隐藏选中对象|隐藏选中的物体|隐藏选区|只显示选中对象|只显示选中|隔离|ctrl+shift+h",
     "选好对象，按 H 隐藏选中对象。|要只显示选中对象，按 Ctrl+Shift+H。按 U 恢复临时隐藏。"},
    {"恢复隐藏", "取消隐藏|解除隐藏|显示隐藏物体|隐藏的东西显示出来|恢复隐藏对象|恢复显示|全部显示|显示全部",
     "在地图视图按 U 恢复临时隐藏的对象。|若之前用编号组单独显示，按 Ctrl+0 退出该组。"},
    {"可见组", "编号组|创建可见组|创建编号组|显示组|ctrl+1|ctrl+2|ctrl+0|ctrl+shift+1|ctrl+shift+2|ctrl+shift+3|ctrl+shift+4",
     "框选物体，按 Ctrl+Shift+1 加入组 1。编号 1–4 都可用。|按 Ctrl+1 只看组 1，按 Ctrl+0 恢复原视图。"},
    {"行走预览", "漫游|试走|进入漫游|进入行走预览|进入地图|预览地图|f5|退出漫游|退出行走预览|退出f5|f5退出|f5移动|f5返回|行走|漫游模式",
     "在地图里按 F5 试走。|默认 WASD 移动，鼠标转头，空格跳，Ctrl 蹲，E 使用。|按 Esc 返回地图。改键可在 F2 的「3D视图」查看。", -1, "", "views.md · shortcuts.md"},
    {"自由飞行", "飞行|自由观看|穿墙|f5飞|f5飞行|f5穿墙|漫游飞行|漫游飞|漫游穿墙",
     "进入 F5 后默认按 V 切换自由观看。|WASD 飞行，空格上升，Ctrl 下降。此时机关暂停。|回到空旷处再按 V，或按 R 回出生点。"},
    {"漫游存点", "存点|读点|f5存点|f5读点|漫游读点|保存位置|记录位置",
     "在 F5 中默认用 1–5 选槽位，按 K 保存并覆盖该位。|按 L 回到该位置。换图或关闭文档后存点清除。"},
    {"漫游出生点", "f5出生点|f5设置出生点|回出生点|返回出生点|f5回出生点|漫游返回出生点",
     "F5 中默认按 Tab 打开面板，选出生点或输入坐标。|点「设为出生点并前往」。按 R 回出生点。这里的设置不写入地图。"}
};
constexpr Operation build[] = {
    {"编译地图", "编译|开始编译|运行地图|生成bsp|导出bsp|地图编译|打开编译窗口|f9",
     "按 F9 打开当前草稿的编译窗口。|核对输入和各阶段设置。点「开始编译」才会运行。|按 Alt+F3 看消息。也可以点「地图检查 → 上次编译」。"},
    {"编译选项", "编译设置|保存编译选项|保存编译设置|shift+f9", "按 Shift+F9 打开当前地图编译选项。|调整并保存设置。需要运行时再按 F9。"},
    {"编译器设置", "设置编译器|配置编译器|编译工具检测|检测编译器", "在「编译 → 编译器设置…」选各阶段程序。|到「工具 → 编译工具检测」选择工具组和目录，点「检测编译器」。"},
    {"编译消息", "查看编译消息|查看编译日志|编译日志|打开编译消息|消息窗口|alt+f3",
     "按 Alt+F3 打开或收起编译消息。|双击报错定位，按 Ctrl+Shift+P 可导出消息。"},
    {"停止编译", "中断编译|取消编译|终止编译|break", "编译进行中按 Break，或选「编译 → 取消编译」。|按 Alt+F3 查看任务状态。"},
    {"导出编译消息", "导出日志|导出编译日志|ctrl+shift+p", "按 Ctrl+Shift+P 或选「编译 → 导出编译消息…」。|选择保存位置，保存为日志或文本。"}
};

struct Category {
    const char *title, *chapter;
    std::span<const Operation> entries;
};
constexpr Category categories[] = {
    {"文件和设置", "projects.md", files},
    {"选区和编辑", "objects.md", selection},
    {"绘图和实体", "objects.md", drawing},
    {"纹理和资源", "materials.md", materials},
    {"视图和漫游", "views.md", views},
    {"编译", "compiler.md", build}
};

QString compact(QString text) {
    static const QRegularExpression spaces(R"([\s？?。！!，,]+)");
    return text.toLower().remove(spaces);
}

struct Entry {
    const Operation* op{};
    const char* chapter{};
};
Entry findOperation(const QString& name) {
    static const auto index = [] {
        QHash<QString, Entry> result;
        for (const auto& group : categories)
            for (const auto& op : group.entries) {
                const Entry entry{&op, op.source ? op.source : group.chapter};
                result.insert(compact(op.title), entry);
                for (const auto& alias : QString::fromUtf8(op.aliases).split('|'))
                    result.insert(alias, entry);
            }
        return result;
    }();
    return index.value(name);
}
} // namespace

void addBasicOperations(QMenu& prompts, AssistantQuestions& panel) {
    auto* menu = prompts.addMenu("基础操作");
    menu->menuAction()->setObjectName("questionBasics");
    menu->menuAction()->setVisible(uiLanguage() == "zh-CN");
    for (const auto& group : categories) {
        auto* section = menu->addMenu(group.title);
        for (const auto& op : group.entries) {
            auto* action = section->addAction(op.title);
            QObject::connect(action, &QAction::triggered, &panel, [&panel, action] {
                panel.ask("演示" + action->text());
            });
        }
    }
}

bool basicOperation(QString question, TutorialAnswer& answer, const TutorialAnswer* previous) {
    if (uiLanguage() != "zh-CN") return false;
    auto q = compact(question);
    static const QRegularExpression polite(R"(^(?:请问|请|麻烦你?|可不可以|能不能|能|可以|帮我|给我|我想知道|我想要?|我要|教教我|教我|带我)+)");
    static const QRegularExpression end(R"((?:吗|呢|啊|呀|吧|嘛|一下|好吗|可以吗)+$)");
    static const QRegularExpression demo(R"(^(?:再|重新)?(?:演示|示范|分步演示)(?:一下|一遍|给我看)?)");
    static const QRegularExpression how(R"((?:应该|可以|要)?(?:怎么才能|怎么样|怎么|如何|怎样|咋)(?:操作|使用|弄|用|做(?=$))?)");
    static const QRegularExpression suffix(R"((?:的?快捷键(?:是什么|是啥|是哪个|是多少)?|按什么键|按哪个键|用什么键|在哪[里儿]?|是干嘛的|是干什么的|有什么用|的用法)$)");
    static const QRegularExpression trailingDemo(R"((?:可以|能不能|能)?(?:演示|示范)(?:一遍)?$)");
    q.remove(polite).remove(end);
    const bool show = q.contains(demo) || q.contains(trailingDemo);
    q.remove(demo);
    if (show) q.remove(trailingDemo);
    int step = show ? 0 : -1;
    if (previous && !previous->operation.isEmpty() &&
        ((show && q.isEmpty()) || q == "全部步骤" || q == "说简单点" ||
         (previous->operationStep >= 0 && (q == "下一步" || q == "上一步" || q == "然后呢")))) {
        if (q == "下一步" || q == "然后呢") step = previous->operationStep + 1;
        if (q == "上一步") step = previous->operationStep - 1;
        if (q == "说简单点") step = 0;
        q = compact(previous->operation);
    } else if (previous) {
        // A new subject goes through the normal course and diagnosis checks.
        return false;
    } else if ((show && q.isEmpty()) || q == "基础操作" || q == "基本功能" || q == "你能演示什么") {
        answer.guidance = "想看哪个操作？试试「演示画方块」「演示复制物体」或「演示贴图」。\n也可从「学习中心 → 基础操作」选一项。";
        return true;
    }
    auto match = findOperation(q);
    if (!match.op) {
        q.remove(suffix);
        const auto split = how.match(q);
        match = findOperation(QString(q).remove(how));
        // “方块怎么画” and “怎么画方块” should find the same instruction.
        if (!match.op && split.capturedStart() > 0)
            match = findOperation(q.mid(split.capturedEnd()) + q.left(split.capturedStart()));
    }
    const auto* op = match.op;
    if (!op) return false;
    const auto steps = QString::fromUtf8(op->steps).split('|');
    answer.operation = op->title;
    answer.operationCount = int(steps.size());
    answer.operationStep = qMin(step, answer.operationCount - 1);
    answer.toolIndex = op->tool;
    answer.defaultKey = op->shortcut;
    QStringList lines;
    for (int i = 0; i < answer.operationCount; ++i) {
        if (step >= 0 && i != answer.operationStep) continue;
        const auto number = step < 0 ? QString::number(i + 1) + ". " :
                                       QString("第 %1/%2 步  ").arg(i + 1).arg(steps.size());
        lines << number + QString(steps.at(i)).replace("%1", answer.defaultKey);
    }
    answer.guidance = answer.operation + "\n" + lines.join('\n');
    answer.source = QString("GAMS · %1").arg(match.chapter);
    return true;
}
} // namespace gams
