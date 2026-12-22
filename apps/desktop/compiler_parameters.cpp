#include "compiler_parameters.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
enum class Input { Switch, Integer, Decimal, Color, Text, Numbers, Choice, StageMode, Reference };
struct Option {
    const char* flag;
    const char* help;
    double initial = 0, minimum = 0, maximum = 0;
    Input input = Input::Switch;
    const char* syntax = "";
    bool repeatable = false;
};
constexpr int intMax = std::numeric_limits<int>::max();
constexpr double numberLimit = std::numeric_limits<float>::max();
Option integer(const char* flag, const char* help, int initial = 0, int min = 0, int max = intMax) {
    return {flag, help, double(initial), double(min), double(max), Input::Integer};
}
Option real(const char* flag, const char* help, double initial = 0,
            double min = -numberLimit, double max = numberLimit) {
    return {flag, help, initial, min, max, Input::Decimal};
}
Option operandOption(const char* flag, const char* help, Input type, const char* syntax = "", bool repeatable = false) {
    return {flag, help, 0, 0, 0, type, syntax, repeatable};
}
// Typed controls and defaults specific to each family.
const QList<Option> sdhltOptions[] = {
    {{"-worldextent", "设置世界几何范围的总宽度。默认 65536，对应原点两侧各 32768 单位。",
      65536, 1, std::numeric_limits<int>::max(), Input::Integer}},
    {{"-nohull3", "跳过第 3 号碰撞外壳，会影响蹲下和小型可推动物体的碰撞。"}},
    {},
    {{"-aoscale", "设置环境光遮蔽的距离。数值越大，阴影向外延伸得越远。", 32, 1, 1024, Input::Decimal},
     {"-aogain", "设置环境光遮蔽的衰减。小于 1 会扩散，大于 1 会集中到角落。", 1, 0.125, 8, Input::Decimal},
     {"-aolevel", "设置环境光遮蔽的采样级别。默认 3，级别越高，编译越慢。", 3, 1, 8, Input::Integer},
     {"-aominweight", "跳过权重低于此值的遮蔽射线。填 0 会保留所有射线。", 0.045, 0, 0.1, Input::Decimal},
     {"-aostudio", "设置模型的遮蔽追踪方式。0 沿用实体设置，1 快速，2 正常，3 精细。", 0, 0, 3, Input::Integer},
     {"-aoopacity", "设置遮蔽强度。1 是默认，0 隐藏遮蔽效果。", 1, 0, 8, Input::Decimal},
     {"-aocolor", "设置遮蔽色调，依次填写红、绿、蓝三个数值。默认 0 0 0。", 0, 0, 0, Input::Color},
     {"-aomode", "设置遮蔽颜色的混合方式。0 正常，1 加法。", 0, 0, 1, Input::Integer},
     {"-aostats", "在编译日志中输出环境光遮蔽统计。"},
     {"-blurclamp", "减少模糊滤镜把亮光带入阴影边缘。填 0 使用原有滤镜。", 0, 0, 1, Input::Decimal},
     {"-pcf", "平滑阴影边缘。1 关闭额外采样，数值越高，编译越慢。", 1, 1, 8, Input::Integer},
     {"-bounce", "设置光线反弹的次数。填 0 关闭反弹光。", 8, 0, 1000, Input::Integer}}};
const Option threads{"-threads", "设置这个阶段使用的工作线程数，可填 1 到 256。", 2, 1, 256, Input::Integer};

const QList<Option> memoryOptions{
    integer("-texdata", "设置纹理数据上限，单位 KB。", 32768, 1, intMax / 1024),
    integer("-lightdata", "设置光照数据上限，单位 KB。", 49152, 1, intMax / 1024)};

const QList<Option> sdhltGeneral{
    integer("-console", "设为 0 可关闭编译器弹出的控制台窗口。", 1, 0, 1),
    operandOption("-lang", "指定编译器使用的语言文件。", Input::Text, "文件路径"),
    {"-chart", "输出 BSP 统计表。"},
    {"-low", "以较低的进程优先级编译。"},
    {"-high", "以较高的进程优先级编译。"},
    {"-nolog", "关闭编译器自己的日志文件。"},
    {"-estimate", "显示编译进度的时间估算。"},
    {"-noestimate", "关闭进度的时间估算。"},
    {"-verbose", "输出详细编译消息。"},
    {"-noinfo", "隐藏工具配置摘要。"},
    integer("-dev", "设置开发调试消息级别。")};

// The public stage switches shared by the SDHLT 1.3.1 and HLTools 1.27.0 CLIs.
const QList<Option> sharedOptions[] = {
    {operandOption("-wadinclude", "把匹配指定名称的 WAD 纹理嵌入 BSP。", Input::Text, "WAD 名称", true),
     {"-nowadautodetect", "保留 WAD 配置中的未使用条目。具体效果取决于工具和纹理模式。"},
     operandOption("-wadcfgfile", "使用指定的 WAD 配置文件。", Input::Text, "文件路径"),
     operandOption("-wadconfig", "选择 WAD 配置文件中的分组。", Input::Text, "分组名"),
     operandOption("-cliptype", "选择碰撞外壳的生成算法。", Input::Choice, "smallest|normalized|simple|precise|legacy"),
     {"-noclip", "跳过生成碰撞外壳。"},
     {"-noskyclip", "跳过天空笔刷额外生成的碰撞体。"},
     real("-scale", "按比例缩放地图几何。", 1),
     real("-brushunion", "设置重叠笔刷警告的比例阈值。", 0.1),
     operandOption("-hullfile", "使用自定义碰撞尺寸配置。相对路径从 MAP 所在目录解析。", Input::Text, "文件路径"),
     operandOption("-nullfile", "读取需要转成 NULL 的项目列表。", Input::Text, "文件路径"),
     {"-nolightopt", "保留具名灯光的目标名。"},
     operandOption("-onlyents", "将 CSG 模式设为「仅更新实体」。", Input::StageMode, "entities")},
    {integer("-maxnodesize", "设置门户节点拆分前的最大尺寸。", 1024, 1),
     integer("-subdivide", "设置表面细分的尺寸。", 240, 1),
     {"-noopt", "写入 BSP 时保留未使用的平面或纹理映射记录。"},
     {"-noclipnodemerge", "关闭重复碰撞节点合并。"},
     {"-notjunc", "关闭 T 形接缝处理。"},
     {"-nobrink", "关闭碰撞边缘修正。"},
     {"-noclip", "跳过处理碰撞外壳。"},
     {"-nohull2", "跳过大型怪物等使用的 2 号碰撞外壳。"},
     {"-nofill", "跳过外部空间填充。"},
     {"-noinsidefill", "跳过空的封闭空间填充。"},
     {"-leakonly", "执行漏点检查后停止。"},
     {"-nonulltex", "保留 NULL 表面。"}},
    {{"-nofixprt", "跳过为 J.A.C.K. 改写门户文件。"},
     operandOption("-fast", "将 VIS 模式设为「快速」。", Input::StageMode, "fast")},
    {operandOption("-extra", "将 RAD 模式设为「额外采样」。", Input::StageMode, "extra"),
     {"-fast", "快速计算光照。"},
     operandOption("-lights", "使用工程设置中的 RAD 灯光文件。GAMS 会把它放入构建快照。", Input::Reference),
     operandOption("-vismatrix", "选择光照可见性矩阵的存储方式。", Input::Choice, "normal|sparse|off"),
     operandOption("-waddir", "添加 WAD 搜索目录。", Input::Text, "目录路径", true),
     operandOption("-ambient", "设置全局环境光，每个分量通常在 0 到 1 之间。", Input::Numbers, "R G B"),
     operandOption("-colourgamma", "分别设置三个颜色通道的伽马。", Input::Numbers, "R G B"),
     operandOption("-colourscale", "分别设置三个颜色通道的亮度比例。", Input::Numbers, "R G B"),
     operandOption("-colourjitter", "为三个颜色通道加入独立噪声。", Input::Numbers, "R G B"),
     operandOption("-jitter", "设置光照抖动的分量。", Input::Numbers, "R G B"),
     operandOption("-drawsample", "导出指定球体内的光照采样点。", Input::Numbers, "X Y Z R"),
     {"-ao", "烘焙环境光遮蔽，让墙角和凹处更暗。"},
     {"-pre25", "使用 Half-Life 25 周年更新前的光照裁剪阈值。"},
     {"-nospread", "关闭阳光的角度扩散。"},
     {"-nostudioshadow", "关闭模型阴影追踪。部分 HLTools 版本要求显式关闭才能忽略模型阴影。"},
     {"-notexscale", "光照计算块的大小不随纹理缩放。"},
     {"-nosubdivide", "关闭光照计算块的细分。"},
     {"-nolerp", "关闭反弹光的采样插值。"},
     {"-noskyfix", "关闭天空光照修正。"},
     {"-incremental", "使用或保留反弹光传递缓存。"},
     {"-dump", "导出光照计算块的调试信息。"},
     {"-circus", "用调试颜色标记未照亮的区域。"},
     {"-customshadowwithbounce", "在反弹光计算中考虑自定义阴影。"},
     {"-rgbtransfers", "按颜色通道计算光照传递。"},
     {"-notextures", "反弹光计算忽略纹理颜色。"},
     {"-nobleedfix", "关闭减少漏光的修正。"},
     {"-noemitterrange", "关闭发光纹理的发射范围修正。"},
     {"-drawpatch", "导出光照计算块的位置。"},
     {"-drawedge", "导出平滑边的位置。"},
     {"-drawlerp", "显示反弹光插值的调试信息。"},
     {"-drawnudge", "标记为避开障碍而移动的采样点。"},
     {"-drawoverload", "标记全亮区域。"},
     real("-chop", "设置普通纹理的光照计算块尺寸。", 64, 1),
     real("-texchop", "设置发光纹理的光照计算块尺寸。", 32, 1),
     real("-smooth", "设置表面之间的光照平滑角度。", 50, 0, 180),
     real("-smooth2", "设置不同纹理之间的光照平滑角度。", 50, 0, 180),
     real("-coring", "丢弃低于此阈值的光照。", 0.01, 0),
     real("-dlight", "设置直接光照阈值。", 10, 0),
     real("-dscale", "设置直接光照强度倍率。", 1, 0),
     real("-fade", "设置全局光照衰减。数值越大，照射距离越短。", 1, 0.000001),
     real("-scale", "设置全局光照强度倍率。", 2, 0),
     real("-gamma", "设置光照贴图的伽马。", 0.55, 0.000001),
     real("-sky", "设置天空漫射光倍率。", 1, 0),
     real("-limiter", "设置光照亮度裁剪阈值。", 255, -1),
     real("-texlightgap", "设置发光纹理与受光面之间的距离阈值。", 0, 0),
     real("-depth", "设置半透明材料的光照深度。", 2, 0),
     real("-texreflectgamma", "设置纹理反射率的伽马。", 1.76, 0),
     real("-texreflectscale", "设置白色纹理的反射率。", 0.7, 0),
     real("-blur", "设置光照贴图的模糊程度。", 1.5, 0),
     integer("-compress", "设置单通道光照传递数据的压缩格式。", 1, 0, 2),
     integer("-rgbcompress", "设置 RGB 光照传递数据的压缩格式。", 2, 0, 3),
     integer("-minlight", "设置表面的最低亮度。", 0, 0, 255),
     integer("-softsky", "柔和天空光。0 关闭，1 开启。", 1, 0, 1),
     integer("-blockopaque", "不透明实体是否阻挡光线。0 关闭，1 开启。", 1, 0, 1)}};

const QList<Option> sdhltAdditional[] = {
    {{"-nowadtextures", "把所用纹理嵌入 BSP。"},
     {"-clipeconomy", "开启碰撞节点精简。"},
     {"-skyclip", "开启天空笔刷的额外碰撞。"},
     {"-wadautodetect", "开启 WAD 自动检测。"},
     {"-nonulltex", "保留 NULL 纹理表面。"},
     {"-nonullifytrigger", "保留触发器的 AAATRIGGER 表面。"},
     {"-notextconvert", "保留 game_text 的原文字编码。"},
     {"-noresetlog", "继续写入原有日志文件。"},
     {"-viewsurface", "写出用于查看笔刷表面的调试数据。"},
     real("-tiny", "丢弃面积小于此阈值的笔刷面。", 0, 0)},
    {{"-viewportal", "把门户边界写入调试点文件。"},
     integer("-client", "指定 NetVIS 工作客户端编号。仅支持 NetVIS 的版本使用。")},
    {operandOption("-full", "将 VIS 模式设为「完整」。", Input::StageMode, "full"),
     integer("-maxdistance", "限制可见性计算距离。", 0),
     operandOption("-connect", "连接 NetVIS 主机。仅支持 NetVIS 的版本使用。", Input::Text, "主机地址"),
     {"-server", "以 NetVIS 主机模式运行。仅支持 NetVIS 的版本使用。"},
     integer("-port", "指定 NetVIS 端口。", 21212, 1, 65535),
     integer("-rate", "设置 NetVIS 状态更新频率。", 1, 1)},
    {{"-nopaque", "关闭不透明实体的阴影。"},
     integer("-client", "指定 NetVIS 工作客户端编号。仅支持 NetVIS 的版本使用。")}};

const QList<Option> hltoolsAdditional[] = {
    {{"-wadtextures", "保留外部 WAD 引用。"},
     {"-nullifytrigger", "GAMS 默认添加一次，把触发器的 AAATRIGGER 表面改成 NULL。"},
     real("-worldextent", "设置世界几何范围。", 65536, 1)},
    {{"-allleaks", "报告所有检测到的漏点。"}},
    {{"-nofull", "使用普通可见性计算。请同时把 VIS 模式设为「正常」。"},
     operandOption("-maxdistance", "HLTools 1.27.0 识别此开关，但尚未实现距离限制。", Input::Reference)},
    {{"-gpu", "用支持 Vulkan 的显卡计算部分光照。不支持的工作会交回 CPU。"},
     integer("-bounce", "设置光线反弹的次数。填 0 关闭反弹光。", 8),
     {"-noopaque", "关闭不透明实体的阴影。"},
     {"-dumpgather", "导出各面的光照采样数据。"},
     {"-nochart", "隐藏 BSP 统计表。"},
     {"-aoflat", "关闭与反射率相关的多次遮蔽反弹。"},
     {"-aodebug", "将遮蔽值写入光照贴图，便于检查。"},
     integer("-softsamples", "设置软阴影每个采样点的射线数。", 16, 1, 1024),
     integer("-aorays", "设置每个环境光遮蔽采样点的射线数。", 64, 4, 4096),
     real("-lightradius", "设置没有指定半径的灯光的默认半径。", 0, 0, 4096),
     real("-aodist", "设置环境光遮蔽的作用距离。", 128, 1, 8192),
     real("-aostrength", "设置全局环境光遮蔽强度。", 1, 0, 1),
     real("-aoambient", "设置环境光受遮蔽影响的比例。", 1, 0, 1),
     real("-aobounce", "设置反弹光受遮蔽影响的比例。", 1, 0, 1),
     real("-aodirect", "设置直接光受遮蔽影响的比例。", 0, 0, 1),
     real("-aobias", "设置射线起点的法线偏移，减少接缝伪影。", 0.5, 0, 16),
     operandOption("-aofalloff", "选择环境光遮蔽随距离衰减的方式。", Input::Choice, "binary|linear|quadratic|smooth")}};

const QList<Option>& optionsFor(Family family, int stage) {
    static const auto catalogs = [] {
        QMap<Family, QList<QList<Option>>> result;
        for (auto type : {Family::SDHLT, Family::UnifiedHLTools}) {
            const bool sdhlt = type == Family::SDHLT;
            for (int i = 0; i < stageNames.size(); ++i) {
                auto options = sharedOptions[i];
                if (sdhlt) options << sdhltOptions[i] << sdhltAdditional[i] << sdhltGeneral;
                else options << hltoolsAdditional[i];
                if (sdhlt || Stage(i) == Stage::RAD) options << memoryOptions;
                options << threads;
                std::sort(options.begin(), options.end(), [](const Option& first, const Option& second) {
                    return qstrcmp(first.flag, second.flag) < 0;
                });
                result[type] << options;
            }
        }
        return result;
    }();
    return catalogs.constFind(family).value().at(stage);
}
}

CompilerParameters::CompilerParameters(QStackedWidget* fields, std::function<void(Stage, const QString&)> modeSetter)
    : arguments(fields), setMode(std::move(modeSetter)) {
    auto* layout = new QFormLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    picker = new QWidget;
    auto* body = new QVBoxLayout(picker);
    body->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    title = new QLabel;
    row->addWidget(title);
    stages = new QComboBox;
    stages->setObjectName("compilerParameterStage");
    stages->setAccessibleName(uiText("编译阶段"));
    row->addWidget(stages);
    options = new QComboBox;
    options->setObjectName("compilerParameterOption");
    options->setMaxVisibleItems(15);
    row->addWidget(options, 1);
    value = new QSpinBox;
    value->setObjectName("compilerParameterValue");
    value->setAccessibleName(uiText("参数值"));
    row->addWidget(value);
    decimal = new QDoubleSpinBox;
    decimal->setObjectName("compilerParameterDecimal");
    decimal->setAccessibleName(uiText("参数值"));
    decimal->setLocale(QLocale::c());
    decimal->setDecimals(6);
    decimal->setMaximumWidth(125);
    row->addWidget(decimal);
    color = new QLineEdit;
    color->setObjectName("compilerParameterColor");
    color->setAccessibleName(uiText("参数值"));
    color->setPlaceholderText("R G B");
    row->addWidget(color);
    operand = new QLineEdit;
    operand->setObjectName("compilerParameterOperand");
    operand->setAccessibleName(uiText("参数值"));
    row->addWidget(operand, 1);
    choices = new QComboBox;
    choices->setObjectName("compilerParameterChoices");
    choices->setAccessibleName(uiText("参数值"));
    row->addWidget(choices);
    add = new QPushButton(uiText("添加参数"));
    add->setObjectName("compilerParameterAdd");
    add->setAutoDefault(false);
    row->addWidget(add);
    body->addLayout(row);
    help = new QLabel;
    help->setObjectName("compilerParameterDescription");
    help->setWordWrap(true);
    body->addWidget(help);
    layout->addRow(picker);
    auto* parameterRow = new QHBoxLayout;
    parameterRow->addWidget(arguments, 1);
    variables = new QPushButton(uiText("参数"));
    variables->setObjectName("compileParameterMenu");
    variables->setAutoDefault(false);
    auto* menu = new QMenu(variables);
    auto* input = menu->addAction(uiText("地图输入") + "  " + stageMapOperand);
    connect(input, &QAction::triggered, this, [this] {
        auto* field = qobject_cast<QLineEdit*>(arguments->currentWidget());
        const auto options = stageOptionText(field->text());
        field->setText(options.isEmpty() ? stageMapOperand : options + ' ' + stageMapOperand);
        field->setFocus();
    });
    menu->addSeparator();
    const QList<QPair<QString, QString>> operands{
        {uiText("地图名（无扩展名）"), "$file"}, {uiText("地图名（含扩展名）"), "$file.$ext"},
        {uiText("地图所在目录"), "$path"}, {uiText("编译输出目录"), "$bspdir"}};
    for (const auto& [label, token] : operands) {
        auto* action = menu->addAction(label + "  " + token);
        action->setData(token);
        connect(action, &QAction::triggered, this, [this, token = token] {
            auto* field = qobject_cast<QLineEdit*>(arguments->currentWidget());
            field->insert(token);
            field->setFocus();
        });
    }
    variables->setMenu(menu);
    parameterRow->addWidget(variables);
    layout->addRow(uiText("附加参数"), parameterRow);
    connect(stages, &QComboBox::currentIndexChanged, this, &CompilerParameters::selectStage);
    connect(options, &QComboBox::currentIndexChanged, this, &CompilerParameters::selectOption);
    connect(add, &QPushButton::clicked, this, &CompilerParameters::appendOption);
}

void CompilerParameters::setContext(const QMap<Stage, Family>& available, std::optional<Stage> expertStage) {
    families = available;
    variables->setVisible(expertStage.has_value());
    const bool offer = expertStage ? available.contains(*expertStage) : !available.isEmpty();
    setVisible(offer || expertStage.has_value());
    picker->setVisible(offer);
    if (!offer) {
        if (expertStage) arguments->setCurrentIndex(int(*expertStage));
        return;
    }
    const int previous = stages->currentData().toInt();
    const QSignalBlocker block(stages);
    stages->clear();
    for (Stage stage : families.keys())
        stages->addItem(stageNames[int(stage)], int(stage));
    stages->setCurrentIndex(expertStage ? stages->findData(int(*expertStage))
                                        : qMax(0, stages->findData(previous)));
    stages->setVisible(!expertStage);
    selectStage();
}

void CompilerParameters::selectStage() {
    const int stage = stages->currentData().toInt();
    const auto family = families.value(Stage(stage));
    title->setText(family == Family::SDHLT ? uiText("SDHLT 参数") : uiText("HLTools 参数"));
    options->setAccessibleName(title->text());
    arguments->setCurrentIndex(stage);
    const QSignalBlocker block(options);
    options->clear();
    for (const auto& option : optionsFor(family, stage)) options->addItem(option.flag, uiText(option.help));
    selectOption();
}

void CompilerParameters::selectOption() {
    const int stage = stages->currentData().toInt();
    const auto& entries = optionsFor(families.value(Stage(stage)), stage);
    const auto& option = entries.at(options->currentIndex());
    help->setText(options->currentData().toString());
    value->setVisible(option.input == Input::Integer);
    decimal->setVisible(option.input == Input::Decimal);
    color->setVisible(option.input == Input::Color);
    operand->setVisible(option.input == Input::Text || option.input == Input::Numbers);
    choices->setVisible(option.input == Input::Choice);
    add->setEnabled(option.input != Input::Reference);
    if (option.input == Input::Integer) {
        value->setRange(int(option.minimum), int(option.maximum));
        value->setValue(int(option.initial));
    } else if (option.input == Input::Decimal) {
        decimal->setRange(option.minimum, option.maximum);
        decimal->setValue(option.initial);
    } else if (option.input == Input::Color) {
        color->setText("0 0 0");
    } else if (option.input == Input::Text || option.input == Input::Numbers) {
        operand->clear();
        operand->setPlaceholderText(uiText(option.syntax));
    } else if (option.input == Input::Choice) {
        choices->clear();
        choices->addItems(QString::fromLatin1(option.syntax).split('|'));
        if (options->currentText() == "-vismatrix") choices->setCurrentText("sparse");
        if (options->currentText() == "-aofalloff") choices->setCurrentText("linear");
    }
}

void CompilerParameters::appendOption() {
    const auto stage = Stage(stages->currentData().toInt());
    const auto& option = optionsFor(families.value(stage), int(stage)).at(options->currentIndex());
    if (option.input == Input::Reference) return;
    if (option.input == Input::StageMode) {
        setMode(stage, option.syntax);
        help->setText(options->currentData().toString());
        return;
    }
    auto* field = qobject_cast<QLineEdit*>(arguments->currentWidget());
    const auto original = field->text().trimmed();
    const auto current = stageOptionText(original);
    const auto parsed = parseStageArguments(current, stage);
    if (!parsed) {
        help->setText(options->currentData().toString() + "\n" + parsed.error().message);
        field->setFocus();
        return;
    }
    QString flag = options->currentText();
    if (!option.repeatable && parsed.value().contains(flag, Qt::CaseInsensitive)) {
        help->setText(options->currentData().toString() + "\n" + uiText("此参数已添加，可在下方修改或删除。"));
        field->setFocus();
        return;
    }
    if (!value->isHidden()) flag += " " + QString::number(value->value());
    if (!decimal->isHidden()) flag += " " + QString::number(decimal->value(), 'g', 12);
    if (!color->isHidden()) {
        const auto components = color->text().simplified().split(' ', Qt::SkipEmptyParts);
        const auto valid = [](const QString& component) {
            bool ok = false;
            const float number = component.toFloat(&ok);
            return ok && std::isfinite(number) && number >= 0;
        };
        if (components.size() != 3 || !std::all_of(components.cbegin(), components.cend(), valid)) {
            help->setText(uiText("请输入三个用空格分隔的非负颜色值。"));
            color->setFocus();
            return;
        }
        flag += " " + components.join(' ');
    }
    if (option.input == Input::Choice) flag += " " + choices->currentText();
    if (option.input == Input::Numbers) {
        const auto values = operand->text().simplified().split(' ', Qt::SkipEmptyParts);
        const auto validNumber = [](const QString& text) {
            bool ok = false;
            const auto number = text.toFloat(&ok);
            return ok && std::isfinite(number);
        };
        const auto expected = QString::fromLatin1(option.syntax).split(' ').size();
        if (values.size() != expected || !std::all_of(values.cbegin(), values.cend(), validNumber)) {
            help->setText(uiText("请输入 %1 个用空格分隔的数字。").arg(expected));
            operand->setFocus();
            return;
        }
        flag += " " + values.join(' ');
    }
    if (option.input == Input::Text) {
        auto text = operand->text().trimmed();
        if (text.startsWith('"') && text.endsWith('"') && text.size() >= 2) text = text.mid(1, text.size() - 2);
        if (text.trimmed().isEmpty() || text.contains('"') || text.startsWith('-')) {
            help->setText(uiText("请填写参数值。路径中有空格时会自动加双引号。"));
            operand->setFocus();
            return;
        }
        flag += " ";
        flag += text.contains(QRegularExpression("\\s")) ? '"' + text + '"' : text;
    }
    auto updated = current.isEmpty() ? flag : current + " " + flag;
    if (current != original) updated += ' ' + stageMapOperand;
    const auto valid = parseStageArguments(updated, stage);
    if (!valid) {
        help->setText(options->currentData().toString() + "\n" + valid.error().message);
        return;
    }
    field->setText(updated);
    help->setText(options->currentData().toString());
}
} // namespace gams
