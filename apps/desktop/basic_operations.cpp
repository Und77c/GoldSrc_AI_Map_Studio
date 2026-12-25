#include "basic_operations.h"
#include "assistant_questions.h"
#include "tool_practice.h"
#include "tutorial_lessons.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QStyle>
#include <QTextBrowser>
#include <span>

namespace gams {
namespace {
using namespace editorTools;
// The menu and conversation share these short, read-only walkthroughs.
// Only full operation names and aliases are matched, never a word inside a diagnosis.
struct Operation {
    const char *title, *purpose, *aliases, *steps;
    int tool = -1;
    const char* shortcut = "";
    const char* source = nullptr;
};
constexpr Operation files[] = {
    {"新建工程", "给已有地图建一个目录，把资源和配置放在一起。",
     "新建项目|创建工程|创建项目", "先用 Ctrl+O 打开已有的 MAP。|选「文件 → 新建工程…」，为地图设置工程目录和资源。"},
    {"打开助手", "找回右侧的地图助手，查看操作说明或排查问题。",
     "ai助手|助手|打开ai助手|助手不见了|智能问答|打开智能问答|找回助手",
     "在地图窗口打开「帮助 → 地图助手」。|在右侧选择「学习中心 → 基础操作」，再选择要演示的工具。", -1, "", "帮助菜单"},
    {"新建地图", "从一张空白地图开始画，第一次保存时再取名。",
     "新建|新建图|建图|创建地图|新建空白地图|新建一张地图|新建一个地图|从零开始|ctrl+n",
     "按 Ctrl+N，或选「文件 → 新建地图」。|看到未命名地图后，可以在顶视图开始画。按 Ctrl+S 另存 MAP。"},
    {"打开地图", "打开源文件继续编辑，也可以一次选好几张图。",
     "打开|打开文件|导入地图|打开map|打开map文件|打开rmf|打开jmf|打开vmf|ctrl+o",
     "按 Ctrl+O，选地图源文件。可以多选。|导入 RMF、JMF 或 VMF 后，按 Ctrl+S 另存为 MAP。"},
    {"打开工程", "用工程文件找回上次配置的地图和资源。",
     "打开项目|加载工程|载入工程", "选「文件 → 打开工程…」，找到 project.gams。|到「工具 → 资源浏览器 → 工程文件」核对地图和资源路径。"},
    {"保存地图", "把当前草稿存成 MAP 源文件，方便下次接着改。",
     "保存|存图|另存|另存为|地图另存为|地图保存|保存文件|保存map|导出map|ctrl+s",
     "按 Ctrl+S 保存当前地图。已有 MAP 会先备份，首次保存时选择文件名。|Ctrl+Shift+S 另存为新地图。按 F4 导出编号副本。"},
    {"导出 MAP 副本", "给当前地图留一份带编号的备份。",
     "导出|导出地图|导出副本|导出map副本|再次导出|备份地图|f4",
     "第一次按 F4 时按提示选择保存位置。|已有保存位置时，F4 在上次目录生成带编号的 MAP 副本。"},
    {"查看 BSP", "查看编译后的成品地图，检查里面有哪些内容。",
     "打开bsp|打开bsp文件|bsp检查器|查看成品地图", "按 Ctrl+O 打开编译好的 BSP。|点「BSP 数据」看数据块。要检查问题，在「工具 → 编译与检查 → 检查报告」中点「打开 BSP…」。"},
    {"使用手册", "在离线手册里查功能和快捷键。",
     "手册|帮助|打开帮助|参考手册|快捷键|快捷键列表|查快捷键|快捷键速查|f1",
     "按 F1 打开离线手册。|点「快捷键速查」，或按 Ctrl+F 搜要找的操作。"},
    {"打开配置", "调整编辑器外观、视图或游戏目录。",
     "配置|设置|选项|打开设置|配置gams|游戏配置|f2",
     "在地图里按 F2 打开「配置 GAMS」。在工具窗口按 F2 会先返回地图。|调整设置后点「应用」保留窗口，或点「确定」保存并关闭。"},
    {"切换语言", "更换菜单和按钮显示的语言。",
     "语言|改语言|换语言|切换中文|改成中文|设置中文|切换英文|更改语言",
     "在地图里按 F2，打开「常规 → 外观」。|在「语言」选所需语言，点「确定」。"},
    {"新手引导", "跟着蓝框自己操作，每做完一步就能检查结果。",
     "新手入门|我是新手|开始入门|工具跟练|新手教程|重新开始新手引导|练习工具",
     "打开「地图助手 → 学习中心 → 新手引导」。|想练鼠标操作，选「跟练 11 个工具」。想从房间开始，选「第一张地图」。"}
};
constexpr Operation selection[] = {
    {"顶点对齐移动", "让两个角重合。选中的物体一起平移，形状和朝向保持不变。",
     "点对点连接|顶点对齐|对齐顶点|对齐两个物体|两个物体对齐|对齐两个方块|角点对齐",
     "只选要移动的物体，目标留在选区外。练习图已选好左边的方块。|点「当前选择 → 顶点对齐移动」。练习图会自动进入这一步。|在顶视图点左边方块右上角的蓝色圆点。|指向右边方块左上角的绿色方点。看半透明预览，两块贴齐后单击确认。Esc 取消，Ctrl+Z 撤销。"},
    {"顶点对接", "把一组固体的边贴到另一组上，接好两边的缝隙。",
     "对接|对接固体|对接两组固体", "先选要变形的组合，按住 Ctrl 加选固定组。|点「当前选择 → 顶点对接」，有多个候选边时选一段。|核对黄色虚线和青色实线，点「应用对接」。"},
    {"移动物体", "把选中的物体拖到新位置。",
     "选择/移动|选择工具|移动工具|选择|选中|选中物体|选择物体|选中对象|移动|移动方块|移动对象|移动实体|移动固体|移动选区|拖动物体|shift+s",
     "点地图视图，按 %1 切到选择工具。|点线框或中心叉选中物体。|按住左键拖动选区内部，移到新位置再松手。", Select, "Shift+S"},
    {"多选", "同时选中几个物体，方便一起移动或复制。",
     "多选物体|多选对象|多选实体|多选固体|框选|框选物体|选多个物体|同时选中多个物体",
     "按 %1，点第一个物体。|按住 Ctrl 再点其他物体。要框选，在二维视图从空白处拖框。|按 Ctrl+Q 可清空选择。", Select, "Shift+S"},
    {"取消选择", "让选中的物体回到普通状态，物体仍留在原处。",
     "取消选中|清空选择|取消选区|清除选择|清空选区|ctrl+q|shift+q",
     "先把焦点放回地图视图。|按 Ctrl+Q 或 Shift+Q 清除选择。物体还在原处。"},
    {"修改大小", "把方块拉高、压扁或加宽。",
     "改大小|改变大小|调整大小|改尺寸|调整尺寸|缩放物体|缩放方块|拉伸|改变方块大小|调整方块大小",
     "按 %1 选中方块，看二维视图边缘的白点。|拖边上的白点改一个方向，拖角点改两个方向。|需要输入缩放数值时按 Ctrl+M。", Select, "Shift+S"},
    {"复制物体", "保留原物体，再把副本放到你指定的位置。",
     "复制|复制对象|复制实体|复制固体|复制方块|复制粘贴|复制选中对象|ctrl+c",
     "用选择工具点中要复制的物体。|按 Ctrl+C 复制，再按 Ctrl+V。|移到目标网格，单击放下副本。按 Esc 取消放置。"},
    {"快速复制", "在原物体右边一格生成一份副本。",
     "快速复制一份|复制一份|向右复制一格|克隆|ctrl+d", "选中物体，点回地图视图。|按 Ctrl+D 向右复制一格。要指定份数，用 Ctrl+Shift+V。"},
    {"特殊粘贴", "一次排出多份副本，适合做一排柱子或多级台阶。",
     "批量复制|复制多个|复制多份|阵列复制|ctrl+shift+v", "选中物体按 Ctrl+C。|按 Ctrl+Shift+V 打开特殊粘贴，设置份数和每份的位移、旋转。"},
    {"剪切", "取走选中的物体，准备粘贴到别处。",
     "剪切物体|剪切对象|ctrl+x", "先选中物体，再按 Ctrl+X 剪切。|按 Ctrl+V，单击目标网格放置。"},
    {"粘贴", "把刚才复制或剪切的物体放到指定网格。",
     "粘贴物体|粘贴到网格|ctrl+v", "先用 Ctrl+C 复制物体。|按 Ctrl+V，移动到目标网格再单击。Esc 取消放置。"},
    {"删除", "移除选中的物体，误删时可以撤销。",
     "删除物体|删除对象|删除方块|删除选中对象|删除实体|删掉物体|del|delete", "确认只选中了要删除的物体。|按 Del 删除选区。误删可按 Ctrl+Z 撤销。"},
    {"撤销", "画错或删错时，退回上一次编辑之前。",
     "撤回|回退|撤消|后退一步|撤销上一步|撤销操作|画错了撤销|方块画错了撤销|删错了怎么办|误删了怎么办|ctrl+z",
     "先点回地图视图，避免撤销输入框里的文字。|按 Ctrl+Z 撤销上一次编辑。撤多了按 Ctrl+Y 重做。"},
    {"重做", "撤销得太多时，恢复刚才撤销的操作。",
     "反撤销|取消撤销|恢复撤销|撤销了恢复|撤销后恢复|撤销多了怎么办|ctrl+y",
     "点回地图视图。|按 Ctrl+Y 重做刚撤销的操作。"},
    {"组合", "让几块固体像一个物体一样被选中和移动。",
     "分组|编组|组合物体|组合对象|组合固体|ctrl+g", "按住 Ctrl 点选多块固体。|按 Ctrl+G 组合。再点其中一块就能选中整组。"},
    {"取消组合", "拆开一组固体，方便单独修改其中一块。",
     "解组|拆组|解除组合|取消分组|ctrl+u", "点一块固体，选中整组。|按 Ctrl+U 拆组，再单独选择其中一块。"},
    {"旋转物体", "让物体转一个角度，例如把横放的长墙转成纵向。",
     "旋转|旋转方块|旋转对象|旋转固体|转90度|旋转90度|逆时针旋转|顺时针旋转|ctrl+r|ctrl+shift+r",
     "选中物体，按 Ctrl+R 逆时针转 90°，或 Ctrl+Shift+R 顺时针转 90°。|要指定角度，在 3D 视图按 R 再按 Z，输入角度。|按 Enter 应用，Esc 放弃。"},
    {"翻转", "像照镜子一样把选中的形状左右或上下对调。",
     "镜像|水平翻转|垂直翻转|翻转物体|ctrl+l|ctrl+i", "选中物体。|水平翻转按 Ctrl+L，垂直翻转按 Ctrl+I。"},
    {"变换组件", "用数字精确控制移动距离、旋转角度和缩放比例。",
     "变换|精确移动|精确旋转|精确缩放|ctrl+m", "选中物体，按 Ctrl+M。|输入各轴移动、旋转或缩放值，核对后确认。"},
    {"测量距离", "量两点的距离，或查看两个物体之间留了多宽的空隙。",
     "测距|测量|量距离|测量两个对象的距离|量尺寸|测量尺寸|ctrl+shift+d",
     "选「地图 → 测量距离」或按 Ctrl+Shift+D。|点两个角量点距，点两个物体内部量外沿最短间距。|看右侧距离和 X、Y、Z 差值。按 Esc 退出。"}
};
constexpr Operation drawing[] = {
    {"对象库", "保存常用造型，下次可以直接放进地图。",
     "形态库|固体形态对象库|打开对象库|保存选区|保存形态", "点右侧「新建对象 → 对象库」，选择分类查看预览。|点「放置形态」，再去二维网格单击放下。要存自己的作品，先选中各块，再点「保存当前选区…」。"},
    {"二维底图", "把一张参考图垫在网格下，方便照着画轮廓。",
     "底图|铺底图|添加底图|导入底图|设置底图|二维视图底图", "打开「编辑 → 二维视图底图」，选择要铺图的视图。|载入 PNG 或 BMP，用左上角坐标定位，用「每像素的地图单位」调整大小。"},
    {"检查出生点", "找出可能让玩家卡在墙里的出生点和传送落点。",
     "出生点检测|出生点与传送检测|检查传送落点|检测出生点", "选「地图 → 出生点与传送检测」，勾选「仅看问题」。|双击一行定位。怀疑卡墙时，点「定位阻挡固体」。"},
    {"画方块", "画一块有厚度的长方体。拉高可以做墙，压扁可以做地板。",
     "方块|方块工具|固体工具|画一个方块|画个方块|画方块工具|绘制方块|创建方块|画固体|绘制固体|创建固体|画长方体|画立方体|画墙|画地板|shift+b",
     "按 %1 选左侧立方体，在右侧选方块。|在顶视图按住左键沿对角线拖出矩形，松手后调厚度。|按 Enter 生成方块。还没确认时可按 Esc 取消。", Box, "Shift+B"},
    {"自由画线", "按你画出的线生成有厚度的墙体。",
     "画线|手绘|自由绘制|沿线成墙", "按 %1，在「基本几何 → 对象」选「自由画线」。|在二维视图按住左键画线，回到起点附近可闭合。|松开后调厚度，Enter 生成，Esc 取消。", Box, "Shift+B"},
    {"空心房间", "把实心方块掏空，留下有厚度的墙、地板和天花板。",
     "做房间|建房间|画房间|做一个房间|做个房间|做空心房间|制作空心房间|挖空|掏空|空心化|ctrl+h",
     "先画好房间外形，按 Shift+S 选中这个实心方块。|按 Ctrl+H，填入墙厚并确认。|从侧视图检查内部空隙，厚度不合适可按 Ctrl+Z 重来。"},
    {"裁切固体", "用一条切线切开方块，做出斜面或切掉多余部分。",
     "切割|裁切|切割工具|裁切工具|剪切工具|切割方块|切开方块|切开固体|切割固体|切斜面|shift+x",
     "先选中固体，再按 %1。|在二维视图拖出一条穿过固体的切线，选择保留哪一侧。|按 Enter 确认，或按 Esc 放弃。", ClipBrush, "Shift+X"},
    {"顶点编辑", "拖动角或边来改变形状，例如把方块一端压低做成斜坡。",
     "编辑顶点|顶点|顶点工具|顶点编辑工具|移动顶点|拖顶点|改顶点|shift+v",
     "选中固体，按 %1。|在二维视图拖白点调整角，拖黄点调整边。|松开后从其他视图核对形状。", Vertex, "Shift+V"},
    {"雕刻", "用一个形状在另一个固体上挖洞，例如给墙开门洞。",
     "挖洞|开洞|开门洞|挖门洞|雕刻固体|ctrl+shift+c",
     "画一个穿过墙面的固体作为刀具。|只选中刀具，按 Ctrl+Shift+C。|核对墙上的开口，不合适按 Ctrl+Z 撤销。"},
    {"绘制路径", "把几个位置连成一条路线，供移动物体使用。",
     "路径|路径工具|画路径|画一条路径|创建路径|shift+p",
     "按 %1 切到路径工具。|在二维视图依次单击 2–8 个不同的节点。|按 Enter 生成相连的路径点，Esc 放弃。", Path, "Shift+P"},
    {"放置实体", "在地图里放一个有特定用途的点，例如灯或出生点。演示用灯举例。",
     "实体工具|点实体工具|放置点实体|创建点实体|添加实体|创建实体|放实体|shift+e",
     "按 %1 切到点实体工具。|在右侧选好点实体类型。|在二维网格单击放置，再从侧视图检查高度。", PointEntity, "Shift+E"},
    {"放出生点", "指定玩家进入地图时从哪里出现。",
     "出生点|重生点|放置出生点|设置出生点|添加出生点|创建出生点|加出生点|放一个出生点|放复活点",
     "按 %1，在右侧选游戏对应的出生点类型，例如 Half-Life 单人用 info_player_start。|在二维视图单击房间内部，再从侧视图检查高度。|打开「地图 → 出生点与传送检测」，检查是否卡墙。", PointEntity, "Shift+E"},
    {"放灯", "在房间里放一盏向四周照射的灯。",
     "放一盏灯|放个灯|放置灯光|加灯|添加灯光|添加光源|放置光源|创建点光源|加一盏灯",
     "按 %1，在右侧点实体列表选 light。|在二维网格点一下，再从侧视图确认灯在室内。|用选择工具选中灯，按 Alt+Enter 查看 _light。", PointEntity, "Shift+E"},
    {"对象属性", "查看和修改单个实体的设置，例如灯的颜色和亮度。",
     "属性窗口|实体属性|打开属性|打开对象属性|打开实体属性|查看实体属性|修改实体属性|改属性|alt+enter",
     "用选择工具点中要查看的实体。|按 Alt+Enter，在「类信息」看字段，在「标志」看开关。|「确定」应用更改，「取消」放弃。"},
    {"地图属性", "设置整张地图共用的内容，例如天空盒。",
     "打开地图属性|修改地图属性|查看地图属性", "打开「地图 → 地图属性…」。|这里显示整张地图的 worldspawn 属性。单个物体的属性用 Alt+Enter。"},
    {"绑定实体", "让普通固体有特殊用途，例如把一块板变成门。",
     "绑定|绑定固体|固体转实体|把固体绑到实体|把固体变成实体|ctrl+t", "选中要绑定的固体。|在右侧选择固体实体类，按 Ctrl+T 绑定。多块会编为同一组。"},
    {"分离实体", "把有特殊用途的固体变回普通地图固体。",
     "解绑|解绑实体|解除绑定|分离固体|实体转固体|ctrl+w", "选中已绑定的固体实体。|按 Ctrl+W 分离回地图固体。"},
    {"连接实体", "让一个实体触发另一个，例如按下按钮打开门。",
     "连接两个实体|实体连接|连实体|ctrl+k", "先用选择工具点触发方，例如按钮。|按住 Ctrl 加选接收方，例如滑动门。|按 Ctrl+K，再点「检查所选」核对连接。"},
    {"定位对象", "根据编号、坐标或报错信息找到地图里的位置。",
     "按坐标定位|按编号定位|定位报错|定位坐标|查找实体|ctrl+shift+g", "按 Ctrl+Shift+G 打开「按编号或坐标定位」。|输入实体或固体编号、XYZ 坐标，也可以粘贴整行编译报错。|坐标位置看红十字，再从候选列表选固体。"}
};
constexpr Operation materials[] = {
    {"纹理锁定", "移动或改变物体形状时，让表面的图案跟着物体走。",
     "锁定纹理|锁贴图|纹理锁|贴图锁定|锁定贴图", "移动和旋转时的纹理锁定用 Shift+L 切换。|缩放时用 Ctrl+Shift+L，移动顶点时用 Ctrl+Alt+L。", -1, "", "shortcuts.md"},
    {"调整纹理", "改变表面图案的位置、大小和方向，方便对齐砖缝。",
     "旋转纹理|缩放纹理|调整贴图|调整纹理大小|贴图旋转|纹理比例|纹理偏移", "按 %1，在三维视图 Ctrl+单击选面。|到「表面特性」调偏移、比例或旋转。|点「应用」提交，点「取消」回到上次应用的效果。", FacePaint, "Shift+A"},
    {"载入 WAD", "把 WAD 纹理包里的图案加入可用列表。",
     "wad|加载wad|添加wad|导入wad|载入wad纹理|添加纹理包|导入纹理|加载纹理|纹理包",
     "在「视图 → 载入 WAD 纹理…」选纹理包。|按 F7 打开纹理栏，选 WAD，再点缩略图。"},
    {"纹理浏览器", "按名称查找墙面、地板等要用的图案。",
     "打开纹理浏览器|选纹理|查找纹理|选择纹理|shift+t", "按 Shift+T 打开纹理浏览器。|按名称筛选，双击选用。按 Esc 关闭。"},
    {"贴图", "给物体的某一面换上选好的图案。",
     "贴纹理|贴材质|给墙贴图|给墙面贴图|换贴图|换纹理|换材质|给墙换纹理|刷纹理|面纹理工具|纹理工具|纹理应用模式|shift+a",
     "按 Shift+T，在纹理浏览器双击选一张纹理。|按 %1 进入面纹理工具。|在三维视图用右键点目标面。左键是取样。", FacePaint, "Shift+A"},
    {"吸取纹理", "从现有表面取样，方便把相同的图案贴到别处。",
     "吸管|吸管工具|取样|吸取面纹理|复制纹理|取样纹理|吸纹理|吸取贴图",
     "在左侧选「吸取面纹理」工具。|在三维视图用左键点要取样的面。|要贴到另一面，切换到面纹理工具，右键点目标面。", SampleTexture},
    {"放置贴花", "在表面加一个局部标记，例如墙上的标志。",
     "贴花工具|贴花|贴贴花|放贴花|添加贴花|shift+d",
     "按 %1，在贴花名输入框填名称。|在三维视图用左键单击目标表面。", Decal, "Shift+D"},
    {"导入图片", "把自己的图片转成地图可以使用的纹理。",
     "添加图片|导入图片纹理|图片转纹理|导入贴图|图片转wad", "按 Shift+T，点「添加图片…」。|选择 PNG、JPEG 或 BMP，核对尺寸。|点「自动转换并添加」。保存时，已有的 GAMS 图片包会先备份再合并，其他同名包需另取名。"},
    {"替换纹理", "把指定范围内相同的图案一次换成另一种。",
     "批量替换纹理|替换贴图|批量换纹理|批量替换贴图", "在表面面板点「替换…」，填原名称和新名称。|选择范围，可用「只标记匹配对象」检查。|确认范围再替换，Ctrl+Z 能一次撤销。"},
    {"换天空盒", "改变地图远处显示的天空和背景。",
     "选择天空盒|设置天空盒|天空盒浏览器|改天空盒|更换天空盒|添加天空盒",
     "打开「地图 → 地图属性…」，在 skyname 行点「天空盒浏览…」。|选名称，或点「文件…」选自制天空盒的任意一面 TGA，确认预览显示 6/6 面可用。|点「使用此天空盒」，再点「确定」。", -1, "", "objects.md"},
    {"资源浏览器", "预览模型、精灵和天空盒，也可以试听声音。",
     "模型浏览器|声音浏览器|精灵浏览器|找模型|查看模型|预览模型|找声音|试听声音|查看精灵|打开资源浏览器",
     "打开「工具 → 资源浏览器」。|切到模型、精灵、声音或天空盒页签，选目录再筛选。|没有资源时，按 F2 检查「游戏配置 → 目录」。"},
    {"缺少资源", "贴图不显示时，查出缺了哪些文件，再告诉编辑器去哪里找。",
     "缺少纹理|贴图丢失|纹理丢失|缺贴图|缺失资源|找不到贴图|没有纹理|贴图不显示",
     "按 Alt+F3 看消息里的缺失文件名和引用实体。|用「视图 → 载入地图资源包目录…」选含 WAD 的外层文件夹。|要指定地图使用的纹理包，选「视图 → 载入 WAD 纹理…」。"}
};
constexpr Operation views[] = {
    {"全屏", "让整个编辑器占满屏幕，腾出更多绘图空间。",
     "进入全屏|退出全屏|切换全屏|全屏显示|f11", "按 F11 让整个应用全屏，再按一次退出。|只想放大一个视图，点中它按 Shift+Z。"},
    {"切换窗口", "在几张已打开的地图之间来回切换。",
     "切换地图|切换地图窗口|多开地图|打开多张地图|ctrl+tab|ctrl+shift+tab", "用 Ctrl+O 多选地图。|Ctrl+Tab 切到下一个窗口，Ctrl+Shift+Tab 切回上一个。也能从「窗口 → 已打开的地图」按名称选。"},
    {"显示全图", "找不到画好的东西时，让整张地图回到视野里。",
     "全图显示|查看全图|找不到地图了|地图不见了|地图跑丢了|找回地图|找不到地图|看不到地图",
     "选「视图 → 显示全图」，把整张地图收进视野。|若之前按 H 隐藏过物体，点回视图按 U 恢复。"},
    {"居中选区", "把选中的物体放到画面中心，地图里的位置保持不变。",
     "居中|居中选中对象|定位选中物体|居中所选对象|ctrl+e|ctrl+3",
     "先选物体。二维视图按 Ctrl+E，三维视图按 Ctrl+3。|若已建编号组 3，Ctrl+3 优先切组，改用「视图」菜单居中。"},
    {"平移视图", "拖动画面，查看网格另一边的内容。",
     "平移|移动视图|拖动画面|平移画面|移动画面", "在二维视图按住中键拖动。|也可按住空格拖左键。用滚轮缩放。"},
    {"缩放视图", "放大看细节，或缩小看更大的范围。",
     "放大镜|放大镜工具|放大|缩小|缩放|缩小视图|shift+g", "按 %1 切换到放大镜。|在二维视图左键放大、右键缩小，也可以滚动滚轮。", Magnify, "Shift+G"},
    {"转动视角", "转动三维视图里的相机，看看周围有什么。",
     "相机|摄像机|相机工具|旋转视角|移动相机|调整视角|shift+c",
     "按 %1 选相机。|在三维视图按住左键拖动，转到想看的方向。", CameraTool, "Shift+C"},
    {"切换视图", "换到顶视、侧视、前视或三维透视来观察地图。",
     "切换视图类型|切换视角|切换到3d|打开3d视图|切换顶视图|切换显示模式",
     "点视图左上角的名称，选顶视、侧视、前视或透视。|透视图按 Tab 切到下个显示模式，Shift+Tab 切回上个。"},
    {"最大化视图", "临时放大其中一个视图，方便处理细节。",
     "放大一个视图|放大视图|单视图|最大化当前视图|shift+z", "点目标视图，按 Shift+Z 放大。|再按 Shift+Z 还原。整个应用全屏用 F11。"},
    {"恢复四视图", "找回同时显示的四个视图。",
     "四视图恢复|恢复布局|重置布局|恢复默认布局|均分四视图|四视图|ctrl+4",
     "若只放大了一幅，按 Shift+Z 还原。按 Ctrl+4 均分四视图。|若有编号组 4，Ctrl+4 优先切组，可从「窗口」菜单均分或恢复初始四视图布局。"},
    {"找回面板", "重新显示被关掉的工具栏、对象面板或纹理栏。",
     "工具栏|工具栏不见了|显示工具栏|面板不见了|对象面板|纹理栏|显示筛选|纹理栏不见了|f6|f7|f8",
     "在「窗口 → 工具栏和面板」勾选要显示的项目。|F6 切换对象面板，F7 切换纹理栏，F8 切换显示筛选。"},
    {"调整网格", "改变每一格的大小，控制物体移动时吸附的距离。",
     "网格|网格大小|改变网格大小|调整网格大小|把网格调小|网格调小|网格调大|调网格|网格步长|吸附步长|[|]",
     "点回地图视图，按 [ 减小步长，按 ] 增大步长。|也可以直接修改视图工具栏的「网格」数字。"},
    {"显示网格", "显示或收起画面里的参考线。",
     "网格线|隐藏网格|关闭网格|打开网格|网格不见了|三维网格|shift+r", "二维视图按 Shift+R 开关网格线。|三维表面的世界网格用 P 切换。"},
    {"隐藏物体", "暂时藏起挡住视线的物体，方便修改后面的部分。",
     "隐藏|隐藏对象|隐藏选中对象|隐藏选中的物体|隐藏选区|只显示选中对象|只显示选中|隔离|ctrl+shift+h",
     "选好对象，按 H 隐藏选中对象。|要只显示选中对象，按 Ctrl+Shift+H。按 U 恢复临时隐藏。"},
    {"恢复隐藏", "让之前临时隐藏的物体重新出现。",
     "取消隐藏|解除隐藏|显示隐藏物体|隐藏的东西显示出来|恢复隐藏对象|恢复显示|全部显示|显示全部",
     "在地图视图按 U 恢复临时隐藏的对象。|若之前用编号组单独显示，按 Ctrl+0 退出该组。"},
    {"可见组", "给常看的几个区域编上号，随时切换到其中一组。",
     "编号组|创建可见组|创建编号组|显示组|ctrl+1|ctrl+2|ctrl+0|ctrl+shift+1|ctrl+shift+2|ctrl+shift+3|ctrl+shift+4",
     "框选物体，按 Ctrl+Shift+1 加入组 1。编号 1–4 都可用。|按 Ctrl+1 只看组 1，按 Ctrl+0 恢复原视图。"},
    {"行走预览", "像玩家一样在地图里试走，检查通道和房间大小。",
     "漫游|试走|进入漫游|进入行走预览|进入地图|预览地图|f5|退出漫游|退出行走预览|退出f5|f5退出|f5移动|f5返回|行走|漫游模式",
     "在地图里按 F5 试走。|默认 WASD 移动，鼠标转头，空格跳，Ctrl 蹲，E 使用。|按 Esc 返回地图。改键可在 F2 的「3D视图」查看。", -1, "", "views.md · shortcuts.md"},
    {"自由飞行", "在漫游中穿过墙体或飞到高处，查看难以到达的区域。",
     "飞行|自由观看|穿墙|f5飞|f5飞行|f5穿墙|漫游飞行|漫游飞|漫游穿墙",
     "进入 F5 后默认按 V 切换自由观看。|WASD 飞行，空格上升，Ctrl 下降。此时机关暂停。|回到空旷处再按 V，或按 R 回出生点。"},
    {"漫游存点", "记住试走时的位置，方便稍后回到同一个地方。",
     "存点|读点|f5存点|f5读点|漫游读点|保存位置|记录位置",
     "在 F5 中默认用 1–5 选槽位，按 K 保存并覆盖该位。|按 L 回到该位置。换图或关闭文档后存点清除。"},
    {"漫游出生点", "临时改变试走的起点，地图里的出生点保持不变。",
     "f5出生点|f5设置出生点|回出生点|返回出生点|f5回出生点|漫游返回出生点",
     "F5 中默认按 Tab 打开面板，选出生点或输入坐标。|点「设为出生点并前往」。按 R 回出生点。这里的设置不写入地图。"}
};
constexpr Operation build[] = {
    {"编译地图", "把编辑用的 MAP 源文件生成游戏能读取的 BSP 文件。",
     "编译|开始编译|运行地图|生成bsp|导出bsp|地图编译|打开编译窗口|f9",
     "按 F9 打开当前草稿的编译窗口。|核对输入和各阶段设置。点「开始编译」才会运行。|按 Alt+F3 看消息。也可以点「地图检查 → 上次编译」。"},
    {"编译选项", "为当前地图设置编译时要执行的步骤和参数。",
     "编译设置|保存编译选项|保存编译设置|shift+f9", "按 Shift+F9 打开当前地图编译选项。|调整并保存设置。需要运行时再按 F9。"},
    {"编译器设置", "告诉编辑器去哪里找编译程序，并检测它们是否可用。",
     "设置编译器|配置编译器|编译工具检测|检测编译器", "在「编译 → 编译器设置…」选择工具组、目录和各阶段程序。|点「检测编译器」，核对后点「确定」。"},
    {"编译消息", "查看编译进度和报错，找出出问题的位置。",
     "查看编译消息|查看编译日志|编译日志|打开编译消息|消息窗口|alt+f3",
     "按 Alt+F3 打开或收起编译消息。|双击报错定位，按 Ctrl+Shift+P 可导出消息。"},
    {"停止编译", "中断正在运行的编译任务。",
     "中断编译|取消编译|终止编译|break", "编译进行中按 Break，或选「编译 → 取消编译」。|按 Alt+F3 查看任务状态。"},
    {"导出编译消息", "把编译记录保存成文件，方便之后排查错误。",
     "导出日志|导出编译日志|ctrl+shift+p", "按 Ctrl+Shift+P 或选「编译 → 导出编译消息…」。|选择保存位置，保存为日志或文本。"}
};

struct Category {
    const char *title, *chapter;
    std::span<const Operation> entries;
};
constexpr Category operationCategories[] = {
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
        for (const auto& group : operationCategories)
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
// Several topics share a tool. Only offer playback for the gesture actually demonstrated.
QString demoDescription(const TutorialAnswer& answer) {
    if (answer.toolIndex < 0) return {};
    static const QHash<QString, QString> demos{
        {"画方块", "看黄色指针拖出矩形，停在预览处，再按 Enter 生成方块。"},
        {"移动物体", "看黄色指针选中砖块，再把它向右拖动。"},
        {"顶点编辑", "看按住 Shift 拖动一个角时，上下两个角怎样一起移动。"},
        {"裁切固体", "看切线穿过方块，先预览，再确认裁切。"},
        {"吸取纹理", "看指针点中砖面，取出这块砖的纹理。"},
        {"贴图", "看指针右键点中砖面，把图案换成条纹。"},
        {"放置贴花", "看指针在三维视图中点一下，把贴花放到表面。"},
        {"放置实体", "以灯为例，看助手选中 light，再点一下放到地图里。"},
        {"放灯", "看助手选中 light，再在顶视图里放下一盏灯。"},
        {"绘制路径", "看助手先放起点，再放终点，最后确认生成一段路径。"},
        {"缩放视图", "看指针点一下顶视图，放大画面里的方块。"},
        {"转动视角", "看指针在三维视图里向右拖动，相机跟着转头。"}
    };
    return demos.value(answer.operation);
}
} // namespace

bool hasLiveDemo(const TutorialAnswer& answer) {
    return !demoDescription(answer).isEmpty();
}

void AssistantQuestions::showOperationGuide() {
    if (uiLanguage() != "zh-CN" || walking) return;
    auto* dialog = new QDialog(this);
    dialog->setObjectName("operationGuide");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("功能说明与演示");
    dialog->resize(780, 510);
    auto font = dialog->font();
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 1);
    dialog->setFont(font);
    auto* layout = new QGridLayout(dialog);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);
    auto* search = new QLineEdit;
    search->setObjectName("operationSearch");
    search->setPlaceholderText("想做什么？搜画墙、放灯、复制或 F5");
    search->setAccessibleName("搜索功能");
    search->setClearButtonEnabled(true);
    auto* group = new QComboBox;
    group->setAccessibleName("功能分类");
    group->addItem("全部分类");
    auto* demos = new QCheckBox("只看可播放的演示");
    demos->setEnabled(bool(openToolDemo));
    layout->addWidget(group, 0, 0);
    layout->addWidget(search, 0, 1);
    layout->addWidget(demos, 0, 2);
    auto* list = new QListWidget;
    list->setAccessibleName("功能列表");
    list->setMinimumWidth(165);
    list->setStyleSheet("QListWidget::item { padding: 6px; }"
                        "QListWidget::item:selected { background: #2266be; color: white; }");
    auto* preview = new QTextBrowser;
    preview->document()->setDocumentMargin(18);
    preview->setAccessibleName("功能说明和步骤");
    layout->addWidget(list, 1, 0, 3, 1);
    layout->addWidget(preview, 1, 1, 1, 2);
    layout->setColumnStretch(1, 1);
    auto* steps = new QPushButton("在助手里逐步看说明");
    steps->setObjectName("operationSteps");
    auto* play = new QPushButton("在练习图播放演示");
    play->setObjectName("operationPlay");
    play->setStyleSheet("QPushButton { background: #62dafa; color: #072635; font-weight: bold;"
                        " border-radius: 4px; padding: 0 12px; } QPushButton:hover { background: #a2edff; }"
                        "QPushButton:focus { border: 2px solid #2266be; }");
    const auto icon = style()->standardIcon(QStyle::SP_MediaPlay);
    play->setIcon(icon);
    for (auto* button : {steps, play}) {
        button->setAutoDefault(false);
        button->setMinimumHeight(34);
    }
    layout->addWidget(steps, 2, 1);
    layout->addWidget(play, 2, 2);
    auto* align = new QPushButton("新开方块对齐练习图");
    align->setObjectName("operationPointLinkPractice");
    align->setMinimumHeight(34);
    layout->addWidget(align, 2, 2);
    connect(align, &QPushButton::clicked, dialog, [this, dialog] {
        dialog->accept();
        if (openPointLinkPractice && openPointLinkPractice()) dismissWelcome();
    });
    auto* reading = relatedLessonButton(dialog);
    layout->addWidget(reading, 3, 1, 1, 2);

    enum Role { Group = Qt::UserRole, Keywords, Page, DemoTool };
    int playable = 0;
    for (const auto& section : operationCategories) {
        group->addItem(section.title);
        for (const auto& op : section.entries) {
            const auto answer = operationPreview(op.title);
            const auto demo = openToolDemo ? demoDescription(answer) : QString{};
            auto* item = new QListWidgetItem(op.title);
            item->setData(Group, group->count() - 1);
            item->setData(Keywords, compact(item->text() + "|" + op.aliases + "|" + op.purpose));
            if (!demo.isEmpty()) {
                item->setIcon(icon);
                item->setData(DemoTool, answer.toolIndex);
            }
            QString html = QString("<b>%1</b><h2>%2</h2><p>%3</p><hr><h3>怎么做</h3>")
                               .arg(section.title, op.title, op.purpose);
            for (const auto& line : answer.guidance.section('\n', 1).split('\n'))
                html += "<p>" + line.toHtmlEscaped() + "</p>";
            if (!demo.isEmpty())
                html += "<h3>播放时看什么</h3><p>" + demo + "</p><p>演示会另开练习图。可以暂停，原图不变。</p>";
            else
                html += "<p><b>文字步骤</b>　回到助手后，每次看一步，跟着自己做。</p>";
            item->setData(Page, html);
            if (demo.isEmpty()) list->addItem(item);
            else {
                list->insertItem(item->text() == "画方块" ? 0 : playable, item);
                ++playable;
            }
        }
    }
    const auto display = [=] {
        auto* item = list->currentItem();
        setRelatedLesson(reading, item ? item->text() : QString{});
        play->setVisible(item && item->data(DemoTool).isValid());
        align->setVisible(item && item->text() == "顶点对齐移动" && openPointLinkPractice);
        steps->setEnabled(item);
        if (item) preview->setHtml(item->data(Page).toString());
        else preview->setHtml("<h3>没有找到符合条件的功能</h3><p>试试更短的词，或切回全部分类并取消演示筛选。</p>");
    };
    const auto filter = [=] {
        const auto query = compact(search->text());
        TutorialAnswer exact;
        if (!query.isEmpty()) basicOperation(query, exact);
        int first = -1;
        const QSignalBlocker block(list);
        for (int i = 0; i < list->count(); ++i) {
            auto* item = list->item(i);
            const bool match = (!group->currentIndex() || item->data(Group).toInt() == group->currentIndex()) &&
                (!demos->isChecked() || item->data(DemoTool).isValid()) &&
                (item->text() == exact.operation || item->data(Keywords).toString().contains(query));
            item->setHidden(!match);
            if (match && (first < 0 || item->text() == exact.operation)) first = i;
        }
        list->setCurrentRow(first);
        display();
    };
    connect(search, &QLineEdit::textChanged, dialog, filter);
    connect(demos, &QCheckBox::toggled, dialog, filter);
    connect(group, &QComboBox::currentIndexChanged, dialog, filter);
    connect(list, &QListWidget::currentRowChanged, dialog, display);
    connect(steps, &QPushButton::clicked, dialog, [this, dialog, list] {
        if (!list->currentItem()) return;
        const auto title = list->currentItem()->text();
        dialog->accept();
        ask("演示" + title);
    });
    connect(play, &QPushButton::clicked, dialog, [this, dialog, list] {
        if (!openToolDemo || !list->currentItem()) return;
        const auto tool = list->currentItem()->data(DemoTool);
        if (!tool.isValid()) return;
        dialog->accept();
        if (openToolDemo(tool.toInt())) dismissWelcome();
    });
    filter();
    search->setFocus();
    dialog->open();
}

void addBasicOperations(QMenu& prompts, AssistantQuestions& panel) {
    auto* menu = prompts.addMenu("基础操作");
    menu->menuAction()->setObjectName("questionBasics");
    menu->menuAction()->setVisible(uiLanguage() == "zh-CN");
    for (const auto& group : operationCategories) {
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
