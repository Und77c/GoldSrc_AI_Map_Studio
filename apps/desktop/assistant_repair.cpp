#include "assistant_questions.h"
#include "lesson_focus.h"
#include "map_editor.h"
#include "map_overview_p.h"
#include "tutor_panel.h"
#include "ui_language.h"
#include "core/map_core/entity_link.h"
#include "services/compiler/player_clearance.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>

namespace gams {
namespace {
QString fixKey(const FixHint& hint) {
    switch (hint.kind) {
    case FixHint::Delay: return "delay";
    case FixHint::Count: return "count";
    case FixHint::Target: return "target";
    case FixHint::Master: return "master";
    case FixHint::Clearance:
    case FixHint::Origin: return "origin";
    case FixHint::Timer:
    case FixHint::Field: return hint.key == "classname" ? QString() : hint.key;
    default: return {};
    }
}

bool spawnReady(const QAction* tool, const QComboBox* box) {
    if (!tool || !tool->isChecked() || !box) return false;
    return box->currentText() == "info_player_start" || box->currentText() == "info_player_deathmatch";
}

QString targetProblem(const map_analysis::Overview& map, const map_analysis::Link& link) {
    if (link.dynamic()) return uiText("动态目标需要在运行时确认。");
    const auto matches = map.owners.value(link.name);
    if (matches.isEmpty()) return uiText("没有找到同名的静态目标。");
    if (matches.size() > 1) return uiText("目标重名");
    const auto& receiver = map.nodes.at(matches.first());
    return receiver.ambiguous ? receiver.problem : QString();
}

QString instruction(const FixHint& hint, int step) {
    if (step == 0) {
        switch (hint.kind) {
        case FixHint::Build: return uiText("按 Alt+F3 查看本次编译日志。");
        case FixHint::Spawn: return uiText("出生点决定玩家从哪里出发。") + "\ninfo_player_start / info_player_deathmatch";
        case FixHint::World: return uiText("请核对 worldspawn 数量。");
        case FixHint::Brush: return uiText("按编号找到固体，在顶视图和侧视图核对轮廓。");
        case FixHint::Bind: return uiText("核对当前 FGD 的固体实体类和所属笔刷。检查是否只剩属性，或笔刷绑到了其他实体。");
        default: return uiText("先选中 #%1。按 Alt+Enter 打开对象属性，在「类信息」里找到下方提到的字段。").arg(hint.entity);
        }
    }
    if (step == 2) {
        if (hint.kind == FixHint::Build)
            return uiText("用相同设置重新编译，对照新日志检查原问题是否消失。");
        if (hint.kind == FixHint::Brush) return uiText("重新选中要检查的固体。复查只检查当前选区。");
        return uiText("改过属性就点「确定」。回到助手点「复查」，对照新报告查看结果。");
    }
    switch (hint.kind) {
    case FixHint::Delay: return uiText("双击 delay 的值。立即触发填 0，等半秒填 0.5。");
    case FixHint::Count: return uiText("双击 count 的值。要收到两次信号再触发，就填 2。请用正整数。");
    case FixHint::Target:
        return uiText("先看接收方的 targetname。若叫 gate，就在发送方的 target 填 gate，大小写和空格要一致。");
    case FixHint::Master:
        return uiText("把解锁实体的 targetname 填入 master。再单独核对开门信号。");
    case FixHint::Timer:
        return uiText("定时器的秒数从这台定时器启动时算起。") + "\n" +
               uiText("请输入大于或等于 0 的秒数，例如 2 或 0.5。");
    case FixHint::TimerTarget:
        return uiText("在 multi_manager 中，用接收方的 targetname 作键名，值填延迟秒数。");
    case FixHint::Origin:
        return uiText("实体原点的位置，依次为 X、Y、Z 坐标。") + "\norigin = 128 64 80" +
               "\n" + uiText("示例坐标，请按实际位置填写。");
    case FixHint::Clearance:
        return uiText("调整 origin，把落点移出阻挡物。留出 32 × 32 × 72 单位的站立空间。");
    case FixHint::Spawn: return uiText("放置出生点或灯。先选实体类型，再在二维视图单击位置。") + "\n" + hint.advice;
    case FixHint::Build:
        if (!hint.advice.isEmpty() && hint.advice != uiText("按 Alt+F3 查看本次编译日志。")) return hint.advice;
        return uiText("先查第一条错误及其编译阶段。") + "\n" +
               uiText("双击含实体和固体编号或坐标的编译消息，可定位到地图。");
    default: return hint.advice;
    }
}

// Never infer success from disappearance from the ranked, truncated report.
QString verifyItem(const QuestionContext& state, const FixHint& hint, bool* passed = nullptr) {
    using namespace map_analysis;
    if (passed) *passed = false;
    const auto verdict = [passed](bool ok) {
        if (passed) *passed = ok;
        return ok ? uiText("本项检查通过") : uiText("仍需修改");
    };
    const auto key = fixKey(hint);
    if (!state.draft || (key.isEmpty() && hint.kind != FixHint::Spawn)) return {};
    const auto& draft = *state.draft;
    Overview map;
    if (!map.read(draft).isEmpty()) return {};
    if (hint.kind == FixHint::Spawn) return verdict(map.spawns > 0) + " · " + uiText("出生点");
    const int row = draft.rowOfEntity(hint.entity);
    if (row < 0 || map.nodes.at(row).ambiguous) return {};
    const auto prefix = map.nodes.at(row).label() + " · ";
    if (hint.kind == FixHint::Clearance || hint.kind == FixHint::Origin) {
        if (map.geometryTooLarge()) return uiText("几何检查超出范围，未核对站立空间。");
        const auto report = checkPlayerClearance(draft.document());
        for (const auto& site : report.sites) {
            if (site.entity != row) continue;
            if (site.state == ClearanceState::Blocked || site.state == ClearanceState::InvalidOrigin)
                return prefix + verdict(false);
            if (site.state == ClearanceState::Clear && !report.skippedBrushes) {
                if (passed) *passed = true;
                return prefix + uiText("站立空间估算未发现阻挡。");
            }
        }
        return {};
    }
    int occurrences = 0;
    for (const auto& pair : draft.document().entities().at(row).pairs)
        if (draft.display(pair.key) == key) ++occurrences;
    if (occurrences != 1) return {};
    const auto value = draft.firstValue(hint.entity, key);
    const auto evidence = prefix + key + " = " + shortName(value) + "\n";
    if (value.trimmed().isEmpty()) return evidence + verdict(false);
    if (hint.kind == FixHint::Delay || hint.kind == FixHint::Timer)
        return evidence + verdict(triggerAutoDelay(value).has_value());
    if (hint.kind == FixHint::Count) return evidence + verdict(value.toInt() > 0);
    if (hint.kind == FixHint::Field) {
        inspector::Inputs inputs;
        if (state.catalog) inputs.catalog = *state.catalog;
        if (state.assetEvidence) inputs.assets = state.assetEvidence();
        const auto result = checkTutorSelection(draft, {hint.entity}, inputs, state.room);
        if (!result.inspected) return {};
        for (const auto& item : result.rows)
            if (item.key == key && item.level != CheckLevel::Matched) return evidence + verdict(false);
        return evidence + verdict(true);
    }
    for (const auto& link : std::as_const(map.links)) {
        if (link.row != row || link.key != key) continue;
        const auto reason = targetProblem(map, link);
        if (!reason.isEmpty())
            return evidence + (link.dynamic() ? uiText("待验证") : verdict(false)) + " · " + reason;
        return evidence + verdict(true) + " · " + uiText("仅核对静态名称，触发效果待验证。");
    }
    return {};
}
} // namespace

void AssistantQuestions::attachFixEditor(MapEditor* editor, std::function<void()> openProperties,
                                         std::function<QWidget*()> topView) {
    repairEditor = editor;
    openFixProperties = std::move(openProperties);
    fixTopView = std::move(topView);
    fixFocus = new LessonFocus(editor, this, [] {});
    fixPointClass = editor->findChild<QComboBox*>("editorPointClass");
    fixPointTool = editor->findChild<QAction*>("pointTool");
    const auto updateSpawn = [this] {
        if (!fix || fix->hint.kind != FixHint::Spawn || fix->verified) return;
        fix->step = spawnReady(fixPointTool, fixPointClass) ? 1 : 0;
        render();
    };
    if (fixPointTool) connect(fixPointTool, &QAction::toggled, this, updateSpawn);
    if (fixPointClass) connect(fixPointClass, &QComboBox::currentTextChanged, this, updateSpawn);
}

void AssistantQuestions::checkFixProgress(const QuestionContext& state) {
    if (structureFix()) return checkStructure(state);
    // A draft revision is only a reason to check. It is not proof of a repair.
    fix->feedback = verifyItem(state, fix->hint, &fix->verified);
    if (fix->verified) fix->step = 2;
    else if (fix->step == 2)
        fix->step = fix->hint.kind == FixHint::Spawn && !spawnReady(fixPointTool, fixPointClass) ? 0 : 1;
}

void AssistantQuestions::guideProperties(int id, QTableWidget& fields, QComboBox& schema, QPushButton& add,
                                        QPushButton& ok, QLabel& tip) {
    if (!fix || !fixFocus || !isVisible()) return;
    sync();
    if (!fix || fix->verified || id != fix->hint.entity || selected != id || multiple) return;
    const auto key = fixKey(fix->hint);
    if (key.isEmpty()) return;
    fix->step = 1;
    render();
    const auto outline = [](QWidget* parent, const char* name) {
        auto* border = new QFrame(parent);
        border->setObjectName(name);
        border->setAttribute(Qt::WA_TransparentForMouseEvents);
        border->setFocusPolicy(Qt::NoFocus);
        border->setStyleSheet("border: 2px solid #10b9eb; border-radius: 3px; background: transparent;");
        border->hide();
        return border;
    };
    auto* field = outline(fields.viewport(), "fixFieldHighlight");
    auto* confirm = outline(&ok, "fixConfirmHighlight");
    auto* input = outline(&schema, "fixSchemaHighlight");
    auto* insert = outline(&add, "fixAddHighlight");
    const auto rowForKey = [&fields, key] {
        for (int row = 0; row < fields.rowCount(); ++row)
            if (auto* item = fields.item(row, 0); item && item->text() == key) return row;
        return -1;
    };
    const int row = rowForKey();
    if (row >= 0) {
        fields.setCurrentCell(row, 1);
        fields.scrollToItem(fields.item(row, 1), QAbstractItemView::PositionAtCenter);
    }
    tip.setTextFormat(Qt::PlainText);
    tip.setWordWrap(true);
    tip.setStyleSheet("border-left: 3px solid #10b9eb; padding: 5px;");
    tip.show();
    const auto title = "#" + QString::number(id) + " · " + key + "   ";
    const auto advice = instruction(fix->hint, 1);
    // Changing the outgoing name does not change the receiver index. Reuse it
    // while typing and always read the actual draft again after the dialog.
    map_analysis::Overview receivers;
    const bool link = fix->hint.kind == FixHint::Target || fix->hint.kind == FixHint::Master;
    if (link) {
        const auto state = capture();
        if (!state.draft || !receivers.read(*state.draft).isEmpty()) {
            tip.setText(title + uiText("超出本机检查范围，未得出结论。"));
            return;
        }
    }
    // The modal dialog owns the timer. Never keep a cell pointer or draft across
    // row changes. Only recompute the candidate when its value actually changes.
    const auto update = [this, &fields, &schema, &add, &ok, &tip, rowForKey, field, confirm, input, insert,
                         id, key, title, advice, link, receivers = std::move(receivers), stamp = generation,
                         previous = QString(), reason = QString(), valid = false]() mutable {
        const auto show = [](QFrame* border, const QRect& rect, bool visible) {
            if (visible) {
                border->setGeometry(rect);
                border->raise();
            }
            border->setVisible(visible);
        };
        if (!fix || generation != stamp) {
            for (auto* border : {field, confirm, input, insert}) border->hide();
            tip.hide();
            return;
        }
        const int r = rowForKey();
        const auto* cell = r < 0 ? nullptr : fields.item(r, 1);
        const bool named = schema.currentText().trimmed() == key;
        show(input, schema.rect(), !cell && !named);
        show(insert, add.rect(), !cell && named);
        if (!cell) {
            previous.clear();
            valid = false;
            field->hide();
            confirm->hide();
            tip.setText(title + uiText("在下方输入 %1，再点「添加属性」。").arg(key));
            return;
        }
        QString value = cell->text();
        if (auto* edit = qobject_cast<QLineEdit*>(QApplication::focusWidget());
            edit && fields.viewport()->isAncestorOf(edit) && fields.currentItem() == cell)
            value = edit->text();
        if (previous != value || previous.isNull()) {
            previous = value;
            valid = false;
            reason.clear();
            const auto kind = fix->hint.kind;
            if (!value.trimmed().isEmpty()) {
                if (kind == FixHint::Delay || kind == FixHint::Timer) {
                    valid = triggerAutoDelay(value).has_value();
                    if (!valid) reason = uiText("延迟无效");
                } else if (kind == FixHint::Count) {
                    valid = value.toInt() > 0;
                    if (!valid) reason = uiText("计数无效");
                } else if (link) {
                    reason = targetProblem(receivers, {-1, key, value, value});
                    valid = reason.isEmpty();
                } else {
                    auto c = capture();
                    if (c.draft && c.draft->documentId() == document && c.draft->revision() == revision &&
                        c.draft->firstValue(id, key) != value) {
                        const auto pair = fields.item(r, 0)->data(Qt::UserRole).value<PairId>();
                        const auto preview = c.draft->preview(revision, {
                            {pair ? PairAction::Set : PairAction::Append, id, pair, key, value}});
                        if (preview) {
                            MapDraft candidate(preview.value());
                            auto hint = fix->hint;
                            hint.entity = candidate.entityIdAt(c.draft->rowOfEntity(id));
                            c.draft = &candidate;
                            c.room = nullptr;
                            verifyItem(c, hint, &valid);
                        }
                    }
                }
            }
        }
        show(field, fields.visualItemRect(cell), !valid);
        show(confirm, ok.rect(), valid);
        tip.setText(title + (valid ? uiText("点「确定」保存，助手会再检查草稿。") :
                             reason.isEmpty() ? advice : reason + "\n" + advice));
    };
    auto* timer = new QTimer(&tip);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, update);
    const auto refresh = [timer] { timer->start(0); };
    connect(&fields, &QTableWidget::itemChanged, &tip, refresh);
    connect(fields.model(), &QAbstractItemModel::rowsRemoved, &tip, refresh);
    connect(&schema, &QComboBox::currentTextChanged, &tip, refresh);
    for (auto* bar : {fields.horizontalScrollBar(), fields.verticalScrollBar()})
        connect(bar, &QScrollBar::valueChanged, &tip, refresh);
    for (auto* header : {fields.horizontalHeader(), fields.verticalHeader()})
        connect(header, &QHeaderView::sectionResized, &tip, refresh);
    connect(qApp, &QApplication::focusChanged, &tip,
            [&fields, timer, editing = QMetaObject::Connection()](QWidget*, QWidget* now) mutable {
        QObject::disconnect(editing);
        if (auto* line = qobject_cast<QLineEdit*>(now); line && fields.viewport()->isAncestorOf(line))
            editing = QObject::connect(line, &QLineEdit::textChanged, timer, [timer] { timer->start(80); });
        timer->start(0);
    });
    refresh();
}

void AssistantQuestions::setupFixControls(QVBoxLayout* layout) {
    fixControls = new QWidget;
    auto* grid = new QGridLayout(fixControls);
    grid->setContentsMargins(0,0,0,0);
    layout->addWidget(fixControls);
    const auto button = [&](const char* name, const char* title, int slot) {
        auto* b = new QPushButton(uiText(title));
        b->setObjectName(name);
        b->setMinimumHeight(30);
        grid->addWidget(b, slot / 2, slot % 2);
        return b;
    };
    connect(button("fixLocate", "定位实体", 0), &QPushButton::clicked, this, [this] {
        sync();
        if (structureFix()) return locateStructure();
        if (!fix || fix->hint.entity < 0 || !locateIssueEntity) return;
        locateIssueEntity(fix->hint.entity);
        sync();
        if (fixFocus && fix && !fix->verified && !multiple && selected == fix->hint.entity &&
            !fixKey(fix->hint).isEmpty()) {
            fix->step = 1;
            render();
        }
    });
    connect(button("fixReturn", "返回报告", 1), &QPushButton::clicked, this, [this] { finishFix(false); });
    connect(button("fixBack", "上一步", 2), &QPushButton::clicked, this, [this] {
        sync();
        if (fix && fix->step > 0) { --fix->step; render(); }
    });
    auto* advance = button("fixNext", "下一步", 3);
    advance->setStyleSheet("QPushButton { background: #2266be; color: white; border-radius: 4px; }"
                           "QPushButton:hover { background: #1956a5; }"
                           "QPushButton:disabled { background: palette(button); color: palette(mid); }");
    connect(advance, &QPushButton::clicked, this, [this] {
        const auto offered = fix ? fix->step : -1;
        sync();
        if (!fix || fix->step != offered) return;
        if (fixFocus) {
            if (fix->verified) return finishFix(true);
            if (structureFix()) return actOnStructure();
            if (fix->hint.kind == FixHint::Spawn) return;
            if (fixKey(fix->hint).isEmpty()) return finishFix(true);
            if (multiple || selected != fix->hint.entity) return;
            if (fix->step == 1) {
                openFixProperties();
                sync();
                return;
            }
        }
        if (fix->step == 2) return finishFix(true);
        ++fix->step;
        render();
    });
}

void AssistantQuestions::startFix(const QUrl& url) {
    sync();
    if (fix || turns.isEmpty() || inChat() || walking || paused || chatProgress >= 0 || searching) return;
    const auto& answer = turns.constLast().answer;
    if (answer.topic == Topic::Map && url == QUrl(QString("fix:%1/report").arg(generation))) {
        findChild<QTabBar*>("mapSections")->setCurrentIndex(1);
        findChild<QPushButton*>("mapDiagnosis")->click();
        return;
    }
    for (const auto& hint : answer.fixes) {
        if (url != QUrl(QString("fix:%1/%2").arg(generation).arg(hint.number))) continue;
        const auto c = capture();
        if (!c.draft) return;
        fix = FixWalk{hint, answer.topic, c.draft->firstValue(hint.entity, "classname")};
        if (structureFix()) startStructure(c);
        if (fixFocus && hint.kind == FixHint::Spawn && spawnReady(fixPointTool, fixPointClass)) fix->step = 1;
        ++generation;
        render();
        return;
    }
}

QString AssistantQuestions::fixPage(const QString& accent) {
    const auto& hint = fix->hint;
    const int step = fix->step;
    auto* back = fixControls->findChild<QPushButton*>("fixBack");
    auto* nextButton = fixControls->findChild<QPushButton*>("fixNext");
    auto* locate = fixControls->findChild<QPushButton*>("fixLocate");
    const bool spawn = fixFocus && hint.kind == FixHint::Spawn;
    const bool field = fixFocus && !fixKey(hint).isEmpty();
    const bool structure = structureFix();
    const bool manual = fixFocus && !field && !spawn && !structure;
    const bool wrong = field && (multiple || selected != hint.entity) && !fix->verified;
    QString action = instruction(hint, step);
    if (structure) {
        action = structureControls(locate, nextButton, back);
    } else {
        locate->setText(uiText("定位实体"));
        locate->setEnabled(true);
        back->setEnabled(step > 0 && !spawn && !fix->verified);
        nextButton->setText(step == 2 || manual ? uiText("复查") :
                            field && step == 1 ? uiText("对象属性…") : uiText("下一步"));
        nextButton->setEnabled(!wrong && (!spawn || fix->verified));
        locate->setVisible(locateIssueEntity && hint.entity >= 0 && fix->entityType != "worldspawn");
        if (fixFocus) {
            QWidget* target = wrong ? locate : nextButton;
            if (spawn && !fix->verified)
                target = step == 1 ? fixTopView() :
                         fixPointTool && fixPointTool->isChecked() ? fixPointClass.data() : fixFocus->control("pointTool");
            if (manual) target = locate->isHidden() ? nullptr : locate;
            fixFocus->point(isVisible() ? target : nullptr, {});
        }
    }
    const auto plain = [](const QString& text) { return text.toHtmlEscaped().replace("\n","<br>"); };
    auto title = manual ? uiText("待验证") : uiText("分步指导") + QString("　%1 / 3").arg(step + 1);
    if (hint.entity >= 0) title += "　#" + QString::number(hint.entity);
    QString bar = "<table width='100%' cellspacing='3' cellpadding='0'><tr>";
    for (int i = 0; i < 3; ++i)
        bar += QString("<td width='33%' bgcolor='%1' style='font-size:3px'>&nbsp;</td>")
                   .arg(i <= step ? accent : "#87909c");
    bar += "</tr></table>";
    const auto note = !fix->feedback.isEmpty() ? fix->feedback :
                      hint.evidence.isEmpty() ? uiText("草稿已改变，复查时会读取新值。") : hint.evidence;
    if (manual) {
        bar.clear();
        action = "1. " + instruction(hint, 0) + "\n\n2. " + instruction(hint, 1) + "\n\n3. " + instruction(hint, 2);
    } else if (wrong) action = uiText("请点「定位实体」选中 #%1，再修改属性。").arg(hint.entity);
    else if (fix->verified) action = uiText("已核对当前草稿。点「复查」查看其他问题。");
    else if (spawn && step == 0) action = uiText("点选点实体工具，再选 info_player_start 或 info_player_deathmatch。");
    else if (field && step == 0) action = uiText("已选中 #%1。点「下一步」查看要修改的属性。").arg(hint.entity);
    QString tip;
    if (step == 1 && !structure && hint.entity >= 0 && hint.kind != FixHint::Bind && hint.kind != FixHint::Review)
        tip = "<p>" + plain(uiText("找不到字段？关闭「智能」就能看到原始键名。")) + "</p>";
    return "<p style='color:" + accent + "'><b>" + plain(title) + "</b></p>" + bar +
           "<p><b>" + plain(action) + "</b></p>" + tip +
           "<p style='color:" + accent + "'><b>" + uiText("本机检查") + "</b></p><p>" + plain(note) + "</p>";
}

void AssistantQuestions::finishFix(bool verify) {
    sync();
    if (!fix) return;
    const auto session = *fix;
    const bool structure = structureFix();
    fix.reset();
    auto c = capture();
    if (!c.draft) return clear();
    const auto& hint = session.hint;
    TutorialAnswer report;
    if (hint.kind == FixHint::Brush) {
        if (structure && !session.unavailable) c.brushes = {{hint.entity,hint.brush}};
        report = inspectBrushes(c);
    } else if (structure && hint.kind == FixHint::Build) {
        report = session.topic == Topic::MapFaults ? diagnoseFaults(c,true) : reviewLastBuild(c);
    } else if (session.topic == Topic::Inspection) {
        c.selected = hint.entity;
        c.multiple = false;
        c.selection.clear();
        report = reviewSelectedEntities(c);
        remember(c, report);
    } else {
        followUp(uiText("复查刚才的问题"), c, report);
    }
    if (verify) {
        const auto status = structure ? session.feedback : verifyItem(c, hint);
        if (!status.isEmpty()) report.facts.prepend(status + "\n\n");
    }
    clear();
    turns.append({verify ? uiText("复查刚才的问题") : uiText("本机检查"), std::move(report), {}});
    render();
}
} // namespace gams
