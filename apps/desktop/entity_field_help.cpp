#include "entity_field_help.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace gams {
namespace {
const QJsonObject& dictionary() {
    static const auto table = [] {
        QFile file(":/tutorials/entity_fields.zh-CN.json");
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject{};
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    return table;
}

QJsonArray lookup(const QString& label) {
    static const auto labels = dictionary().value("labels").toObject();
    static const auto aliases = dictionary().value("aliases").toObject();
    const auto key = label.trimmed().toLower();
    return labels.value(aliases.value(key).toString(key)).toArray();
}

QString displayValue(const QString& value) {
    return value.isEmpty() ? QStringLiteral("空字符串") : value;
}

FieldHelp optionHelp(const FgdField& field, QString meaning, bool bundled) {
    const bool flags = field.type == "flags";
    if (flags) meaning = "用一个整数记录多个开关，勾选的标志按位合并";
    if (meaning.isEmpty()) meaning = "从此属性列出的选项中选择一项";
    if (field.options.isEmpty())
        return {meaning, "FGD 未列出可用选项", "保留原值", {}};

    QStringList values;
    const FgdOption* sample = &field.options.first();
    for (const auto& option : field.options) {
        values << displayValue(option.value);
        if ((sample->value.isEmpty() || sample->value == "0") &&
            !option.value.isEmpty() && option.value != "0")
            sample = &option;
    }
    const QString prefix = flags ? "0 表示全不选，可组合的标志位为 " : "单选，可填 ";
    const auto label = bundled ? chineseOptionLabel(sample->label) : sample->label;
    return {meaning, prefix + values.join("、"), displayValue(sample->value),
            (flags ? "仅勾选「" : "选择「") + label + "」"};
}

FieldHelp describe(const FgdClass& cls, const FgdField& field) {
    const auto key = field.key.toLower();
    const auto entity = cls.name.toLower();

    // The FGD caption distinguishes, for example, volume from health and a vote threshold.
    const bool bundled = cls.sourceFile.startsWith(":/fgd/") || cls.sourceFile.startsWith(":/fgd-locales/");
    const bool localized = !field.label.isEmpty() && field.label.front().script() == QChar::Script_Han;
    const auto row = bundled || localized ? lookup(field.label) : QJsonArray{};
    FieldHelp h{row.at(0).toString(), row.at(2).toString(), row.at(1).toString(), {}};
    const auto& type = field.type;
    if (type == "choices" || type == "flags") {
        if (key == "classname") h.meaning = "选择实体在游戏中使用的类型";
        return optionHelp(field, h.meaning, bundled);
    }
    if (bundled && entity == "func_door" && key == "speed")
        return {"门的移动速度，数值越大开关越快", "整数，单位为地图单位/秒，FGD 未注明上下限",
                "100", "移动 200 个地图单位约需 2 秒"};
    if (bundled && entity == "particle_shooter" && key == "brightness")
        return {"粒子的明亮程度", "数值，FGD 未注明上下限", "190", {}};
    if (bundled && entity == "ambient_generic" && key == "health")
        h.effect = "以 8 级音量播放";
    if (bundled && key == "target" && h.example == "gate_a")
        h.effect = "对方的 targetname 也填 gate_a";
    if (bundled && key == "angles" && h.example == "0 90 0")
        h.effect = "水平转向 90 度";
    if (bundled && entity == "func_door" && key == "wait")
        h.effect = "门打开 4 秒后自动关闭";
    if (bundled && key == "_light" && h.example == "255 220 160 300")
        h.effect = "暖色光，亮度为 300";
    if (key == "origin" || type == "origin" || type == "vector")
        return {"设置原点位置或向量的三个分量", "依次填写 X Y Z，允许负数和小数", "128 64 32", {}};

    // Only fill gaps. A light's four-component value must not be reduced to RGB.
    auto fill = [&](const QString& meaning, const QString& range, const QString& example) {
        if (h.meaning.isEmpty()) h.meaning = meaning;
        if (h.range.isEmpty()) h.range = range;
        if (h.example.isEmpty()) h.example = example;
    };
    if (type == "color255")
        fill("设置颜色", "红、绿、蓝三个整数，各 0～255", "255 180 80");
    else if (type == "studio" || type == "sprite" || type == "sound") {
        if (type == "sound")
            fill("指定播放的声音", "从 sound 文件夹开始的相对路径，包含扩展名", "buttons/button1.wav");
        else if (type == "sprite")
            fill("指定精灵图片", "从游戏目录开始的相对路径，扩展名为 .spr", "sprites/glow01.spr");
        else
            fill("指定模型", (key == "shootmodel" || field.label.contains("sprite", Qt::CaseInsensitive))
                 ? "从游戏目录开始的相对路径，可用 .mdl 或 .spr" : "从游戏目录开始的相对路径，扩展名为 .mdl",
                 "models/demo.mdl");
        h.effect = "请换成游戏目录中实际存在的文件";
    } else if (type == "decal")
        fill("设置要贴在表面的图案", "贴花资源中已有的纹理名", "{shot1");
    else if (type == "target_source")
        fill("指定本实体的名称，供其他实体引用", "填写实体名称", "gate_a");
    else if (type == "target_destination")
        fill("指定要引用的实体", "填写对方的 targetname", "gate_a");
    else if (type == "integer")
        fill("用整数设置此属性", "整数，FGD 未注明上下限", "1");
    else if (type == "float" || type == "angle")
        fill(type == "angle" ? "设置角度，单位为度" : "用数值设置此属性", "数值，FGD 未注明上下限", "1.5");
    else if (key == "angles")
        fill("依次设置俯仰、偏航和翻滚角", "三个角度，以空格分隔，单位为度", "0 90 0");
    else
        fill("按当前定义填写此属性", "文本，FGD 未注明长度限制", "demo");
    return h;
}

void explainReconciledField(FieldHelp& help, const FgdClass& cls, const FgdField& field) {
    static const auto notes = dictionary().value("reconciled").toObject();
    const auto game = cls.sourceFile.section('/', 2, 2);
    const auto entity = cls.name.toLower();
    const auto key = field.key.toLower();
    for (const auto& scope : {game + "/" + entity, "*/" + entity, game + "/*", QString("*/*")}) {
        const auto row = notes.value(scope + "/" + key).toArray();
        if (row.size() < 3) continue;
        help.meaning = row.at(0).toString();
        help.example = row.at(1).toString();
        help.effect = row.at(2).toString();
        if (row.size() > 3) help.range = row.at(3).toString();
        return;
    }
    // Reuse examples by option name, not by bit number. Bit 32 may mean
    // squad leader, auto-start or red blood, even within one game.
    if (field.type != "flags") return;
    static const auto examples = dictionary().value("flagExamples").toObject();
    for (const auto& option : field.options) {
        if (option.value != help.example) continue;
        const auto label = option.label.trimmed().toLower();
        const auto row = examples.value(examples.contains(label) ? label : QString(label).remove(' ')).toArray();
        if (row.size() == 2) {
            help.meaning = row.at(0).toString();
            help.effect = row.at(1).toString();
        }
        break;
    }
}

} // namespace

QString chineseOptionLabel(const QString& original) {
    static const auto options = dictionary().value("options").toObject();
    const auto text = options.value(original.trimmed().toLower()).toString();
    return text.isEmpty() ? original : text + "（" + original + "）";
}

FieldHelp chineseFieldHelp(const FgdClass& cls, const FgdField& field) {
    auto help = describe(cls, field);
    if (field.reconciled && !field.ambiguous) explainReconciledField(help, cls, field);
    if (field.ambiguous) {
        // The reader retains one declaration. Never interpret a draft using it.
        help.meaning = "同名定义冲突，仅参考 " + field.origin + " 的声明。" + help.meaning;
        help.range.prepend("实际范围待确认。该声明为 ");
        help.effect = "仅演示格式，请先核对冲突定义";
    }
    return help;
}

FieldHelp rawFieldHelp(const QString& entity, const QString& key, const QString& value) {
    if (key == "classname")
        return {"实体的类型，决定它能做什么", "当前游戏支持的实体类名", entity, {}};
    if (key == "origin")
        return {"实体原点在地图中的位置", "依次填写 X Y Z，允许负数和小数", "128 64 32", {}};
    if (key == "angle")
        return {"实体的朝向角", "单个角度，特殊值由实体决定", "90", {}};
    if (key == "angles")
        return {"依次设置俯仰、偏航和翻滚角", "三个角度，以空格分隔，单位为度", "0 90 0", {}};
    if (key == "targetname")
        return {"本实体的名字，供其他实体引用", "填写实体名称", "gate_a", {}};
    if (key == "target")
        return {"要触发或引用的对象", "通常填写对方的 targetname", "gate_a", {}};
    if (key == "spawnflags")
        return {"实体的开关组合", "整数，当前 FGD 未列出可用标志", "0", "不设置任何标志位"};
    if (entity == "multi_manager")
        return {"以目标名为键，指定触发这个目标之前等待的时间", "秒数，允许小数", "1.5", "等待 1.5 秒再触发"};
    return {"当前 FGD 未定义此键，具体用途由模组决定", "原始文本，限制未知",
            displayValue(value), "沿用草稿写法，不推断有效性"};
}
} // namespace gams
