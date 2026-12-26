#include "entity_guide.h"
#include "entity_field_help.h"
#include "ui_language.h"
#include "core/map_core/draft.h"
#include "services/tutorials/reading.h"
#include <QDesktopServices>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScreen>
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

const QUrl pointReference("https://developer.valvesoftware.com/wiki/Point_entity");
const QUrl modelReference("https://the303.org/tutorials/gold_mdl_comp.htm");

struct GuideEntry {
    QString game, category, purpose, example;
    QStringList fields;
    bool separator{};
};

QJsonObject readEntries(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

GuideEntry entryFor(const FgdClass& cls, const QString& language) {
    static const auto guide = readEntries(":/tutorials/entity_guide.json");
    static const auto mods = readEntries(":/tutorials/mod_entities.json");
    const auto key = cls.name.toLower();
    GuideEntry result;
    auto entry = guide.value(cls.kind).toObject().value(key).toObject();
    // Match the file that declared the class, even when multiple FGDs were merged.
    if (cls.sourceFile.startsWith(":/fgd/")) {
        const auto game = cls.sourceFile.section('/', 2, 2);
        const auto specific = mods.value(game).toObject().value(key).toObject();
        if (!specific.isEmpty() && specific.value("kind").toString() == cls.kind) {
            entry = specific;
            result.game = game;
            result.separator = entry.value("separator").toBool();
        }
    }
    auto notes = entry.value(language).toArray();
    if (notes.isEmpty()) notes = entry.value("en").toArray();
    const auto group = entry.value("group").toString();
    if (!group.isEmpty()) result.category = uiText(group.toUtf8().constData());
    if (notes.size() == 2) {
        result.purpose = notes.at(0).toString();
        result.example = notes.at(1).toString();
    }
    for (const auto& name : entry.value("fields").toArray())
        result.fields << name.toString().toLower();
    return result;
}

QString kindLabel(const FgdClass& cls) {
    if (cls.kind == "pointclass") return uiText("点实体");
    if (cls.kind == "solidclass" && cls.name.compare("worldspawn", Qt::CaseInsensitive) != 0)
        return uiText("固体实体");
    return {};
}

QString fieldLinks(const FgdClass& cls, const GuideEntry& entry) {
    QStringList links;
    auto append = [&](const FgdField& field) {
        if (field.ambiguous || links.size() >= 4) return;
        const auto href = QString::fromLatin1(QUrl::toPercentEncoding(field.key));
        const auto label = field.label.isEmpty() ? QString() : " · " + field.label;
        links << "<a href=\"field:" + href + "\">" + field.key.toHtmlEscaped() + "</a>" + label.toHtmlEscaped();
    };
    for (const auto& key : entry.fields) {
        const auto it = cls.fields.constFind(key);
        if (it != cls.fields.cend()) append(*it);
    }
    if (links.isEmpty()) {
        // Prefer the mod's own keys over common inherited settings.
        for (const auto& field : cls.fields)
            if (field.origin == cls.name) append(field);
        if (links.isEmpty())
            for (const auto& field : cls.fields) append(field);
    }
    if (links.isEmpty()) return {};
    return heading(uiText("关键属性")) + "<p>" + links.join("<br>") + "</p>";
}

QString reference(const QUrl& url, const QString& label) {
    return "<p><a href=\"" + url.toString().toHtmlEscaped() + "\">" + label.toHtmlEscaped() + "</a></p>";
}

QString fieldHint(const FgdClass& cls, const FgdField& field) {
    const auto name = field.key.toLower();
    const auto key = cls.name.toLower();
    if (field.type == "studio" || field.type == "sprite")
        return uiText("从游戏目录开始写相对路径，包含文件夹和扩展名。检查文件是否存在。");
    if (field.type == "target_destination")
        return uiText("它指向谁？通常填写对方的 targetname。");
    if (cls.kind != "pointclass") return {};
    if (name == "angles")
        return uiText("依次填写俯仰角、偏航角和翻滚角。例如 0 90 0 表示水平转向 90 度。");
    if (key == "cycler_sprite" && name == "sequence")
        return uiText("模型动作的编号，从 0 开始。可用的编号取决于模型文件。");
    if (key == "cycler_sprite" && name == "framerate")
        return uiText("播放精灵动画时每秒显示的帧数。");
    return {};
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

EntityHelp::EntityHelp(QWidget* parent) : QDialog(parent) {
    setObjectName("entityHelp");
    auto* layout = new QVBoxLayout(this);
    search = new QLineEdit;
    search->setObjectName("entityHelpSearch");
    search->setPlaceholderText(uiText("搜索属性或选项"));
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    auto* noMatch = new QLabel(uiText("没有匹配项"));
    noMatch->hide();
    layout->addWidget(noMatch);
    page = reader("entityHelpPage");
    layout->addWidget(page);
    auto* close = new QPushButton(uiText("关闭"));
    close->setAutoDefault(false);
    layout->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(search, &QLineEdit::textChanged, this, [this, noMatch](const QString& query) {
        page->moveCursor(QTextCursor::Start);
        noMatch->setVisible(!query.isEmpty() && !page->find(query));
    });
    connect(search, &QLineEdit::returnPressed, this, [this] {
        if (!search->text().isEmpty() && !page->find(search->text())) {
            page->moveCursor(QTextCursor::Start);
            page->find(search->text());
        }
    });
    const auto area = parent->screen()->availableGeometry().adjusted(12, 12, -12, -48);
    resize(QSize(460, 620).boundedTo(area.size()));
    const auto owner = parent->frameGeometry();
    int x = owner.right() + 12;
    if (x + width() > area.right()) x = owner.left() - width() - 12;
    move(qBound(area.left(), x, area.right() - width() + 1),
         qBound(area.top(), owner.top(), area.bottom() - height() + 1));
}

void EntityHelp::present(const FgdCatalog& definitions, const QString& name, const QStringList& keys,
                         const QString& selectedKey) {
    setWindowTitle(uiText("实体说明") + " · " + name);
    search->clear();
    const auto language = uiLanguage();
    const bool chinese = language == "zh-CN";
    const auto cls = definitions.classes().value(name.toLower());
    QString html = "<h2>" + name.toHtmlEscaped() + "</h2>";
    if (cls.name.isEmpty()) {
        html += paragraph(uiText("当前 FGD 没有此类定义，无法核实游戏支持情况。"));
    } else {
        if (!cls.description.isEmpty()) html += paragraph(cls.description);
        if (cls.sourceFile.startsWith(":/fgd/")) {
            const auto entry = entryFor(cls, language);
            const auto purpose = entry.purpose.isEmpty() ? guidePurpose(name.toLower()) : entry.purpose;
            if (!purpose.isEmpty()) html += paragraph(purpose);
            if (!entry.example.isEmpty()) html += paragraph(entry.example);
        }
    }
    html += heading(uiText("属性详解"));
    QSet<QString> written;
    auto addField = [&](const QString& key, const FgdField* field) {
        const auto lower = key.toLower();
        if (lower.isEmpty() || lower == "classname" || written.contains(lower)) return;
        written.insert(lower);
        QString title = key.toHtmlEscaped();
        if (field) {
            if (!field->label.isEmpty()) title = field->label.toHtmlEscaped() + " · " + title;
            title += " &lt;" + field->type.toHtmlEscaped() + "&gt;";
        }
        if (key.compare(selectedKey, Qt::CaseInsensitive) == 0)
            title = "<a name='selected'>" + title + "</a>";
        html += "<p><b>" + title + "</b>";
        QString meaning;
        if (!field) {
            meaning = chinese ? rawFieldHelp(name, lower, {}).meaning : explainField(name.toLower(), lower);
            if (meaning.isEmpty()) meaning = uiText("当前 FGD 没有此字段定义。");
        } else if (field->ambiguous) {
            meaning = uiText("FGD 定义冲突，仅显示原值。");
        } else {
            meaning = field->helpText;
            if (meaning.isEmpty() && chinese) meaning = chineseFieldHelp(cls, *field).meaning;
            if (meaning.isEmpty()) meaning = explainField(name.toLower(), lower);
            if (meaning.isEmpty()) meaning = fieldHint(cls, *field);
        }
        if (!meaning.isEmpty()) html += "<br>" + meaning.toHtmlEscaped();
        if (field && !field->ambiguous) {
            if (field->defaultValue) {
                const auto& value = *field->defaultValue;
                html += chinese ? "<br>FGD 默认值：" : "<br>FGD default: ";
                html += (value.isEmpty() ? uiText("空字符串") : value).toHtmlEscaped();
            }
            for (const auto& option : field->options) {
                const auto value = option.value.isEmpty() ? uiText("空字符串") : option.value;
                html += "<br>　" + value.toHtmlEscaped() + " = " + option.label.toHtmlEscaped();
                if (option.checked) html += chinese ? "（默认勾选）" : " (default on)";
            }
        }
        html += "</p>";
    };
    // Keep the form order, but place custom keys after the declared fields.
    for (const auto& key : keys)
        if (const auto* field = definitions.field(name, key)) addField(key, field);
    for (const auto& field : cls.fields) addField(field.key, &field);
    for (const auto& key : keys) addField(key, nullptr);
    page->setHtml(html);
    show();
    if (written.contains(selectedKey.toLower())) page->scrollToAnchor("selected");
}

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
    connect(overview, &QTextBrowser::anchorClicked, this, [this, tabs](const QUrl& url) {
        if (url == pointReference || url == modelReference) {
            QDesktopServices::openUrl(url);
        } else if (url.scheme() == "field") {
            const auto key = url.path();
            const auto* field = catalog.field(current, key);
            if (!field || field->ambiguous) return;
            fieldSearch->setText(field->key);
            tabs->setCurrentIndex(1);
        }
    });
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
        for (const auto& cls : catalog.classes()) {
            if (cls.kind == "baseclass") continue;
            const auto entry = entryFor(cls, language);
            entries.insert(cls.name.toLower(), QStringList{cls.description, cls.sourceFile, entry.game, entry.category,
                entry.separator ? QString() : kindLabel(cls), entry.purpose}.join(" "));
        }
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
    const auto entry = entryFor(cls, language);
    QString html = "<h2>" + key.toHtmlEscaped() + "</h2>";
    QStringList labels{entry.game, entry.separator ? QString() : kindLabel(cls), entry.category};
    labels.removeAll(QString());
    if (!cls.description.isEmpty()) labels << "FGD · " + cls.description;
    if (!labels.isEmpty()) html += paragraph(labels.join("   /   "));
    if (!cls.sourceFile.isEmpty()) html += paragraph("FGD · " + cls.sourceFile);
    if (lesson.purpose) html += paragraph(uiText(lesson.purpose));
    if (!entry.purpose.isEmpty()) html += paragraph(entry.purpose);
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
    if (entry.separator) {
        overview->setHtml(html + paragraph(entry.example));
        return;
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
    if (!entry.example.isEmpty()) html += paragraph(entry.example);
    html += fieldLinks(cls, entry);
    if (lesson.article) html += lessonText(lesson.article, language);
    if (cls.kind == "pointclass") {
        html += heading(uiText("点实体基础"));
        html += paragraph(uiText("点实体用 origin 定位，无需绑定固体。它可以显示模型，也可以只给其他实体标记位置。"));
        html += reference(pointReference, "Valve Developer Community · Point entity ↗");
        if (key == "cycler" || key == "cycler_sprite")
            html += reference(modelReference, "The303 · GoldSrc Model Export Tutorial ↗");
    }
    const bool dark = overview->palette().color(QPalette::Base).lightness() < 128;
    overview->document()->setDefaultStyleSheet(dark ? "a { color: #8dcaff; }" : "a { color: #145d9c; }");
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
    const bool chinese = language == "zh-CN";
    auto add = [&](const QString& name, const QString* value, const FgdField* def) {
        FieldHelp help;
        std::optional<FgdField> localized;
        if (chinese) {
            help = def ? chineseFieldHelp(cls, *def)
                       : rawFieldHelp(current, name.toLower(), value ? *value : QString());
            if (def && !def->options.isEmpty() && cls.sourceFile.startsWith(":/fgd/")) {
                localized = *def;
                for (auto& option : localized->options)
                    option.label = chineseOptionLabel(option.label);
                def = &*localized;
            }
        } else if (!def || !def->ambiguous) {
            help.meaning = explainField(current, name.toLower());
            if (def && help.meaning.isEmpty()) help.meaning = fieldHint(cls, *def);
        }
        QString notes;
        if (def) {
            if (def->ambiguous && chinese) {
                notes = "仅列出 " + def->origin + " 的声明，不推断草稿取值。";
                for (const auto& option : def->options)
                    notes += " | " + (option.value.isEmpty() ? QString("空字符串") : option.value)
                             + " = " + option.label;
            } else if (def->ambiguous) {
                notes = uiText("FGD 定义冲突，仅显示原值。");
            } else {
                notes = def->type + " · " + def->description(chinese);
            }
        }
        QString example;
        if (!help.range.isEmpty()) {
            example = name + " = " + help.example;
            if (!help.effect.isEmpty()) example += "（" + help.effect + "）";
        }
        if (!(name + " " + notes + " " + help.meaning + " " + help.range + " " + example)
                 .contains(query, Qt::CaseInsensitive)) return;
        html += heading(name);
        if (!help.range.isEmpty()) {
            html += "<p style='line-height:135%'><b>中文说明</b>&nbsp;&nbsp; " + help.meaning.toHtmlEscaped()
                  + "<br><b>取值范围</b>&nbsp;&nbsp; " + help.range.toHtmlEscaped()
                  + "<br><b>使用示例</b>&nbsp;&nbsp; " + example.toHtmlEscaped() + "</p>";
        } else if (!help.meaning.isEmpty()) html += paragraph(help.meaning);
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
