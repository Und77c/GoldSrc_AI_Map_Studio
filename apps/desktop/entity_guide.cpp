#include "entity_guide.h"
#include "ui_language.h"
#include "core/map_core/draft.h"
#include "services/tutorials/reading.h"
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace gams {
namespace {
struct Lesson {
    const char* purpose{};
    const char* article{};
};
const QMap<QString, Lesson> lessons{
    {"func_door", {"滑动门。门板沿一个方向移动，开门时需要留出空间。", "door"}},
    {"func_button", {"按钮。按下后给目标发送信号，例如让门打开。", "door"}},
    {"func_ladder", {"梯子。它决定哪里能爬，梯子的外观要另外做。", "ladder"}},
    {"light", {"点光源。像灯泡一样向四周照明。", "light"}},
    {"ambient_generic", {"环境音。用它播放风声、机器声等音效。", "sound"}},
    {"multi_manager", {"定时触发器。可以先开灯，再等几秒开门。", "sequence"}},
    {"multisource", {"联动开关。所有输入都激活后才满足条件。", "interlock"}},
    {"func_conveyor", {"传送带。可以让表面滚动或推动玩家。", "conveyor"}},
    {"env_sprite", {"精灵。用二维图片表现火焰或光斑。", "sprite"}},
    {"func_vehicle", {"可驾驶的载具。先确认游戏是否支持。", "vehicle"}},
    {"worldspawn", {"地图的世界实体。普通墙壁和地板通常都属于它。", "sky"}},
};
QString paragraph(const QString& text) {
    return "<p>" + text.toHtmlEscaped() + "</p>";
}
QString heading(const QString& text) {
    return "<h3>" + text.toHtmlEscaped() + "</h3>";
}
} // namespace

QString guidePurpose(const QString& key) {
    const auto lesson = lessons.value(key);
    return lesson.purpose ? uiText(lesson.purpose) : QString();
}
QString guideArticle(const QString& key) {
    return QString::fromLatin1(lessons.value(key).article);
}
QString explainField(const QString& key, const QString& name) {
    if (name == "classname") return uiText("实体的类型，决定它能做什么。");
    if (name == "origin") return uiText("实体原点的位置，依次为 X、Y、Z 坐标。");
    if (name == "targetname") return uiText("它自己的名字，供其他实体引用。");
    if (name == "target") return uiText("它指向谁？通常填写对方的 targetname。");
    if (name == "spawnflags") return uiText("多个开关合用一个数字。勾选项的数值相加就是这里的值。");
    if (key == "func_door" && name == "speed") return uiText("门的移动速度。数值越大，走完同样距离用时越短。");
    if (key == "ambient_generic" && name == "message") return uiText("声音文件路径，从 sound 文件夹里面开始写。");
    return {};
}

namespace {
QStringList activeOptions(const FgdField& field, const QString& value) {
    QStringList labels;
    bool ok = false;
    const auto bits = value.toULongLong(&ok);
    for (const auto& option : field.options) {
        if (field.type == "choices" && option.value == value)
            labels.append(option.label);
        if (field.type == "flags" && ok) {
            const auto mask = option.value.toULongLong();
            if (mask && (bits & mask) == mask) labels.append(option.label);
        }
    }
    return labels;
}
QString lessonText(const QString& article, const QString& language) {
    for (const auto& value : tutorials::catalog().value("articles").toArray()) {
        const auto data = value.toObject();
        if (data.value("id").toString() != article) continue;
        const auto notes = data.value("text").toObject().value(language).toArray();
        if (notes.isEmpty()) break;
        QString html = heading(notes.first().toString());
        for (qsizetype i = 1; i < notes.size(); ++i)
            html += paragraph(QString::number(i) + ".  " + notes.at(i).toString());
        return html + paragraph(data.value("site").toString() + " · " + data.value("title").toString())
                    + paragraph(data.value("url").toString());
    }
    return {};
}

QTextBrowser* reader(const char* name) {
    auto* page = new QTextBrowser;
    page->setObjectName(name);
    page->setOpenLinks(false);
    page->document()->setDocumentMargin(18);
    auto font = page->font();
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 1);
    page->setFont(font);
    return page;
}
} // namespace

EntityGuide::EntityGuide(QWidget* parent) : QDialog(parent) {
    setWindowTitle(uiText("实体百科 · 离线"));
    setObjectName("entityGuide");
    resize(820, 610);
    auto* layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    context = new QLabel;
    context->setObjectName("guideContext");
    context->setTextFormat(Qt::PlainText);
    context->setWordWrap(true);
    top->addWidget(context, 1);
    auto* lesson = new QPushButton(uiText("互动跟练…"));
    lesson->setObjectName("guideDoorLesson");
    lesson->setAutoDefault(false);
    top->addWidget(lesson);
    auto* ask = new QPushButton(uiText("地图助手…"));
    ask->setObjectName("guideQuestions");
    ask->setAutoDefault(false);
    top->addWidget(ask);
    follow = new QPushButton(uiText("回到当前选择"));
    follow->setObjectName("guideFollow");
    follow->setAutoDefault(false);
    top->addWidget(follow);
    connect(follow, &QPushButton::clicked, this, &EntityGuide::followSelection);
    layout->addLayout(top);

    auto* split = new QSplitter;
    split->setChildrenCollapsible(false);
    layout->addWidget(split, 1);
    auto* left = new QWidget;
    auto* listLayout = new QVBoxLayout(left);
    listLayout->setContentsMargins(0, 0, 0, 0);
    search = new QLineEdit;
    search->setObjectName("guideSearch");
    search->setPlaceholderText(uiText("搜索实体或用途"));
    search->setClearButtonEnabled(true);
    listLayout->addWidget(search);
    classes = new QListWidget;
    classes->setObjectName("guideClasses");
    listLayout->addWidget(classes);
    split->addWidget(left);
    auto* tabs = new QTabWidget;
    overview = reader("guideOverview");
    tabs->addTab(overview, uiText("是什么 · 怎么用"));
    auto* props = new QWidget;
    auto* body = new QVBoxLayout(props);
    fieldSearch = new QLineEdit;
    fieldSearch->setObjectName("guideFieldSearch");
    fieldSearch->setPlaceholderText(uiText("搜索属性或选项"));
    fieldSearch->setClearButtonEnabled(true);
    body->addWidget(fieldSearch);
    fields = reader("guideFields");
    body->addWidget(fields);
    tabs->addTab(props, uiText("属性详解"));
    split->addWidget(tabs);
    split->setSizes({215, 540});
    connect(fieldSearch, &QLineEdit::textChanged, this, &EntityGuide::showFields);
    connect(classes, &QListWidget::currentTextChanged, this, &EntityGuide::browse);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& text) {
        const auto query = text.trimmed();
        QListWidgetItem* first = nullptr;
        QListWidgetItem* exact = nullptr;
        for (int i = 0; i < classes->count(); ++i) {
            auto* item = classes->item(i);
            const bool hit = item->data(Qt::UserRole).toString().contains(query, Qt::CaseInsensitive);
            item->setHidden(!hit);
            if (hit && !first) first = item;
            if (item->text().compare(query, Qt::CaseInsensitive) == 0) exact = item;
        }
        // An unknown draft class has no list row, so clearing the row alone emits no change.
        if (!first && !classes->currentItem())
            browse({});
        else if (exact)
            classes->setCurrentItem(exact);
        else if (!classes->currentItem() || classes->currentItem()->isHidden())
            classes->setCurrentItem(first);
    });
}

void EntityGuide::present(const FgdCatalog& definitions, const MapDraft* draft, int id, bool multiple, bool rebuild) {
    const int row = draft && !multiple && id >= 0 ? draft->rowOfEntity(id) : -1;
    pairs.clear();
    brushCount = 0;
    selected.clear();
    if (row >= 0) {
        const auto& entity = draft->document().entities().at(row);
        selected = draft->firstValue(id, "classname").toLower();
        brushCount = int(entity.brushes.size());
        for (const auto& pair : entity.pairs)
            pairs.emplaceBack(draft->display(pair.key), draft->display(pair.value));
    }
    follow->setEnabled(!selected.isEmpty());
    context->setText(multiple ? uiText("选中了多个实体，请单选一个查看属性。")
                     : selected.isEmpty() ? uiText("在地图中点选实体，或从左侧查找。")
                     : uiText("当前选择") + "  #" + QString::number(id) + "  ·  " + selected);
    if (rebuild || language != uiLanguage()) {
        catalog = definitions;
        language = uiLanguage();
        const QSignalBlocker block(classes);
        classes->clear();
        QMap<QString, QString> entries;
        for (const auto& cls : catalog.classes())
            if (cls.kind != "baseclass") entries.insert(cls.name.toLower(), cls.description);
        for (auto it = lessons.cbegin(); it != lessons.cend(); ++it)
            entries[it.key()] += " " + uiText(it->purpose);
        for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
            auto* item = new QListWidgetItem(it.key(), classes);
            const QString description = it.key() + " " + it.value();
            item->setData(Qt::UserRole, description);
            item->setToolTip(description.toHtmlEscaped());
        }
    }
    followSelection();
}

void EntityGuide::followSelection() {
    const QSignalBlocker block(classes);
    search->clear();
    const auto found = classes->findItems(selected, Qt::MatchFixedString);
    classes->setCurrentItem(found.isEmpty() ? nullptr : found.first());
    browse(selected);
}

void EntityGuide::browse(const QString& key) {
    current = key;
    const QSignalBlocker block(fieldSearch);
    fieldSearch->clear();
    showFields();
    if (key.isEmpty()) {
        overview->setPlainText(search->text().trimmed().isEmpty() ? context->text() : uiText("没有匹配项"));
        return;
    }
    auto cls = catalog.classes().value(key);
    if (cls.kind == "baseclass") cls = {};
    const auto lesson = lessons.value(key);
    QString html = "<h2>" + key.toHtmlEscaped() + "</h2>";
    if (lesson.purpose) html += paragraph(uiText(lesson.purpose));
    if (!cls.description.isEmpty()) html += paragraph("FGD · " + cls.description);
    if (cls.kind.isEmpty()) html += paragraph(uiText("当前 FGD 没有此类定义，无法核实游戏支持情况。"));
    if (key == selected) {
        html += heading(uiText("当前草稿"));
        html += paragraph(uiText("属性 %1 项 · 固体 %2 个").arg(pairs.size()).arg(brushCount));
        for (const auto& [name, value] : pairs)
            if (name.compare("target", Qt::CaseInsensitive) == 0 || name.compare("targetname", Qt::CaseInsensitive) == 0)
                html += paragraph(name + " = " + (value.isEmpty() ? uiText("空字符串") : value));
        if (cls.kind == "solidclass" && !brushCount && key != "worldspawn")
            html += paragraph(uiText("这个实体需要固体，但草稿里没有绑定任何固体。"));
    }
    if (lesson.article || cls.kind == "pointclass" || cls.kind == "solidclass")
        html += heading(uiText("操作示例"));
    if (key != "worldspawn") {
        if (cls.kind == "pointclass")
            html += paragraph(uiText("按 Shift+E，选择点实体类，再单击网格放置。"));
        if (cls.kind == "solidclass")
            html += paragraph(uiText("选中固体，选择固体实体类，按 Ctrl+T 绑定。"));
    }
    if (key == "func_door" || key == "func_button")
        html += paragraph(uiText("先选按钮，按住 Ctrl 加选门，再按 Ctrl+K 连接。"));
    if (lesson.article) html += lessonText(lesson.article, language);
    overview->setHtml(html);
}

void EntityGuide::showFields() {
    if (current.isEmpty()) {
        fields->setPlainText(search->text().trimmed().isEmpty() ? context->text() : uiText("没有匹配项"));
        return;
    }
    auto cls = catalog.classes().value(current);
    if (cls.kind == "baseclass") cls = {};
    const auto query = fieldSearch->text().trimmed();
    QString html;
    QSet<QString> written;
    auto add = [&](const QString& name, const QString* value, const FgdField* def) {
        QString notes;
        if (def) {
            notes = def->ambiguous ? uiText("FGD 定义冲突，仅显示原值。") :
                def->type + " · " + def->description(language == "zh-CN");
        }
        const QString explanation = def && def->ambiguous ? QString() : explainField(current, name.toLower());
        if (!(name + " " + notes + " " + explanation).contains(query, Qt::CaseInsensitive)) return;
        html += heading(name);
        if (!explanation.isEmpty()) html += paragraph(explanation);
        if (value) {
            html += paragraph(uiText("当前草稿") + " · " + (value->isEmpty() ? uiText("空字符串") : *value));
            if (def && !def->ambiguous && !value->isEmpty()) {
                const auto labels = activeOptions(*def, *value);
                if (!labels.isEmpty()) html += paragraph(uiText("当前选项") + " · " + labels.join(" / "));
            }
        } else if (current == selected)
            html += paragraph(uiText("草稿未填写"));
        if (!notes.isEmpty()) html += paragraph("FGD · " + notes);
    };
    if (current == selected) {
        for (const auto& [name, value] : pairs) {
            written.insert(name.toLower());
            add(name, &value, cls.kind.isEmpty() ? nullptr : catalog.field(current, name));
        }
    }
    for (const auto& field : cls.fields)
        if (!written.contains(field.key.toLower())) add(field.key, nullptr, &field);
    fields->setHtml(heading(current) + (html.isEmpty() ? paragraph(uiText("没有匹配项")) : html));
}
} // namespace gams
