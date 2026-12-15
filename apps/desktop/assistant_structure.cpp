#include "assistant_questions.h"
#include "build_evidence.h"
#include "lesson_focus.h"
#include "map_editor.h"
#include "ui_language.h"
#include "services/compiler/map_diagnostics.h"
#include <QAction>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QTextBlock>
#include <QTimer>
#include <QVBoxLayout>

namespace gams {
namespace {
class ModalMarker final : public QFrame {
  public:
    ModalMarker(QWidget* parent, const char* name) : QFrame(parent) {
        setObjectName(name);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setStyleSheet("border: 2px solid #10b9eb; border-radius: 3px; background: transparent;");
        hide();
    }
    void point(QWidget* target) {
        if (!target) { hide(); return; }
        if (target != parentWidget()) {
            parentWidget()->removeEventFilter(this);
            setParent(target);
        }
        target->installEventFilter(this);
        setGeometry(target->rect());
        show();
        raise();
    }
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Resize && object == parentWidget()) setGeometry(parentWidget()->rect());
        return false;
    }
};

// Brush indices are local to an owner and can shift after a deletion or split.
// A changed index is only comparable when the other brush records are intact.
QByteArray contextHash(const MapDocument& map, int row, int index) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const auto& brushes = map.entities().at(row).brushes;
    for (int i = 0; i < brushes.size(); ++i) {
        if (i == index) continue;
        const auto bytes = map.view(brushes.at(i).span);
        hash.addData(QByteArray::number(bytes.size()) + ':');
        hash.addData(bytes);
    }
    return hash.result();
}

QString advice(const Finding& issue) {
    if (issue.rule_id == "map.duplicate_plane")
        return uiText("对照标出的两行。确认是重复面后，只移除多余的一行，保留两端的大括号。");
    if (issue.rule_id == "map.small_brush")
        return uiText("检查固体尺寸。若尺寸有误，拖动边框放大到至少 8 立方单位。");
    if (issue.rule_id == "map.open_brush" || issue.rule_id == "map.invalid_brush")
        return issue.suggestion + " " + uiText("凹形要拆成几块封闭的凸固体。");
    return issue.suggestion;
}

QString previewProblem(const QString& text) {
    const auto bytes = text.trimmed().toUtf8();
    if (bytes.size() > 1024 * 1024) return uiText("超出本机检查范围，未得出结论。");
    const auto parsed = MapDocument::parse("{\n" + bytes + "\n}");
    if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1 ||
        parsed.value().entities().first().brushes.size() != 1 ||
        parsed.value().view(parsed.value().entities().first().brushes.first().span) != bytes)
        return uiText("请输入一个完整固体，只包含包围它的花括号和有效的面。");
    const auto& brush = parsed.value().entities().first().brushes.first();
    if (brush.faces.size() > 128) return uiText("超出本机检查范围，未得出结论。");
    const auto issues = checkBrushInput(brush,0,0);
    return issues.isEmpty() ? QString() : issues.first().description + "\n" + advice(issues.first());
}
} // namespace

bool AssistantQuestions::structureFix() const {
    return repairEditor && fix && (fix->hint.kind == FixHint::Brush || fix->hint.kind == FixHint::Build);
}

void AssistantQuestions::startStructure(const QuestionContext& state) {
    auto& walk = *fix;
    const auto& draft = *state.draft;
    if (walk.hint.kind == FixHint::Brush) {
        walk.site = {qMakePair(draft.rowOfEntity(walk.hint.entity), walk.hint.brush), {}, walk.hint.sides};
    } else if (state.buildEvidence) {
        const auto& record = *state.buildEvidence;
        walk.run = record.runId();
        const auto site = record.site(draft,walk.hint.diagnostic);
        walk.site = site.location;
        walk.logLine = site.line;
        walk.buildGroup = site.group;
    }
    if (!walk.site.sourceNumbers) return;
    const auto [row,index] = *walk.site.sourceNumbers;
    const auto& map = draft.document();
    if (row < 0 || row >= map.entities().size() || index < 0 || index >= map.entities()[row].brushes.size()) {
        walk.site.sourceNumbers.reset();
        walk.site.sides.clear();
        return;
    }
    walk.owner = draft.entityIdAt(row);
    walk.neighbours = contextHash(map,row,index);
    const auto& brush = map.entities()[row].brushes[index];
    walk.original = QCryptographicHash::hash(map.view(brush.span), QCryptographicHash::Sha256);
    if (brush.faces.size() <= 128) {
        const auto findings = checkBrushInput(brush,row,index);
        walk.localError = !findings.isEmpty();
        if (walk.localError && walk.hint.kind == FixHint::Build) {
            walk.hint.key = findings.first().rule_id;
            walk.hint.advice = advice(findings.first());
        }
        if (walk.hint.kind == FixHint::Brush)
            for (const auto& issue : findings)
                if (issue.rule_id == walk.hint.key) { walk.hint.advice = advice(issue); break; }
    }
}

void AssistantQuestions::checkStructure(const QuestionContext& state) {
    auto& walk = *fix;
    const bool build = walk.hint.kind == FixHint::Build;
    walk.verified = false;
    walk.pending = false;
    walk.feedback.clear();
    if (walk.step == 2) walk.step = 1;
    if (!state.draft) return;
    const auto& draft = *state.draft;
    if (build && state.buildEvidence) {
        const auto& record = *state.buildEvidence;
        walk.pending = record.pending();
        walk.feedback = record.summary(&draft).mid(0,4).join('\n');
        if (record.cleared(draft,walk.run,walk.buildGroup)) {
            walk.verified = true;
            walk.step = 2;
            walk.feedback.prepend(uiText("本项检查通过") + "\n");
            return;
        }
    }
    if (!walk.site.sourceNumbers) return;
    const auto& map = draft.document();
    const int row = draft.rowOfEntity(walk.owner);
    const int index = walk.site.sourceNumbers->second;
    walk.unavailable = row < 0 || index >= map.entities()[row].brushes.size() ||
                       contextHash(map,row,index) != walk.neighbours;
    if (walk.unavailable) {
        walk.feedback = uiText("固体编号可能已改变，请重新选择并检查。");
        return;
    }
    walk.site.sourceNumbers->first = row;
    const auto& brush = map.entities()[row].brushes[index];
    if (brush.faces.size() > 128) {
        walk.unavailable = true;
        walk.feedback = uiText("超出本机检查范围，未得出结论。");
        return;
    }
    const bool changed = QCryptographicHash::hash(map.view(brush.span),QCryptographicHash::Sha256) != walk.original;
    const auto findings = checkBrushInput(brush,row,index);
    walk.localError = !findings.isEmpty();
    if (changed) {
        walk.site.point.reset();
        walk.site.sides.clear();
    }
    if (walk.localError) {
        const auto& issue = findings.first();
        walk.hint.key = issue.rule_id;
        walk.site.sides = parseProblemLocation(issue.location).sides;
        walk.hint.advice = advice(issue);
        walk.feedback = uiText("仍需修改") + " · " + issue.description;
    } else if (!build && changed) {
        walk.verified = true;
        walk.step = 2;
        walk.feedback = uiText("本项检查通过") + QString(" · #%1 / %2").arg(walk.owner).arg(index);
    }
}
void AssistantQuestions::locateStructure() {
    const auto state = capture();
    if (!state.draft || fix->verified || fix->pending || fix->unavailable) return;
    const auto site = fix->site;
    bool located = false;
    if (site) {
        located = repairEditor->locateProblem(site);
    } else if (auto* messages = parentWidget()->findChild<QDockWidget*>("editorMessages")) {
        messages->show();
        messages->raise();
        if (auto* output = qobject_cast<QPlainTextEdit*>(messages->widget())) {
            const auto block = output->document()->findBlockByNumber(fix->logLine - 1);
            const bool current = state.buildEvidence && state.buildEvidence->runId() == fix->run &&
                                 state.buildEvidence->state(*state.draft) != BuildEvidence::State::Stale;
            if (current && fix->logLine > 0 && block.isValid()) {
                QTextCursor cursor(block);
                cursor.select(QTextCursor::LineUnderCursor);
                output->setTextCursor(cursor);
                output->centerCursor();
            }
            located = messages->isVisible();
        }
    }
    sync();
    if (!structureFix()) return;
    if (located && (!site.sourceNumbers || selectedBrushes == BrushKeys{{fix->owner,site.sourceNumbers->second}}))
        fix->step = 1;
    render();
}

void AssistantQuestions::actOnStructure() {
    if (fix->step != 1 || fix->pending) return;
    if (fix->hint.kind == FixHint::Build && (!fix->localError || fix->unavailable)) {
        if (auto* action = parentWidget()->findChild<QAction*>("compileEditorDraft"); action && action->isEnabled())
            action->trigger();
        return;
    }
    if (!fix->site.sourceNumbers || fix->unavailable) return;
    const auto index = fix->site.sourceNumbers->second;
    if (selectedBrushes != BrushKeys{{fix->owner,index}}) return;
    if (fix->hint.key == "map.small_brush") {
        if (auto* sizes = repairEditor->findChild<QPushButton*>("brushDimensions"); sizes && sizes->isEnabled()) {
            sizes->click();
            sync();
            return;
        }
    }
    // Re-establish the locator if the user closed its dock while retaining the selection.
    const auto site = fix->site;
    if (repairEditor->locateProblem(site) && structureFix())
        repairEditor->openLocatedSource(fix->owner,index);
    sync();
}

QString AssistantQuestions::structureControls(QPushButton* locate, QPushButton* nextButton, QPushButton* back) {
    const auto& walk = *fix;
    const bool build = walk.hint.kind == FixHint::Build;
    const bool compile = build && (!walk.localError || walk.unavailable);
    const bool rightBrush = walk.site.sourceNumbers &&
                          selectedBrushes == BrushKeys{{walk.owner,walk.site.sourceNumbers->second}};
    locate->setVisible(!walk.verified);
    locate->setEnabled(!walk.pending && !walk.unavailable);
    locate->setText(walk.site.sourceNumbers ? uiText("定位固体") :
                    walk.site.point ? uiText("定位坐标") : uiText("查看编译日志"));
    back->setEnabled(walk.step == 1 && !walk.pending && !walk.unavailable);
    nextButton->setEnabled(walk.verified || (walk.step == 1 && !walk.pending &&
                           (compile || (rightBrush && !walk.unavailable))));
    nextButton->setText(walk.verified ? uiText("复查") : walk.pending ? uiText("正在编译") :
                        compile ? uiText("查看编译设置…") : uiText("修改固体…"));
    auto* target = nextButton->isEnabled() ? nextButton : locate->isEnabled() ? locate : nullptr;
    if (!target && !walk.pending) target = fixControls->findChild<QPushButton*>("fixReturn");
    fixFocus->point(isVisible() ? target : nullptr, {});
    if (walk.verified) return uiText("已核对当前草稿。点「复查」查看其他问题。");
    if (walk.pending) return uiText("正在编译");
    if (walk.unavailable && !build) return uiText("固体编号可能已改变，请重新选择并检查。");
    if (!nextButton->isEnabled()) {
        if (walk.site.sourceNumbers)
            return uiText("点「定位固体」，核对编号和高亮位置。") +
                   QString("\nEntity %1, Brush %2").arg(walk.site.sourceNumbers->first).arg(walk.site.sourceNumbers->second);
        if (walk.site.point) return uiText("红色十字是检查起点，请核对周围的固体。");
        return uiText("按 Alt+F3 查看本次编译日志。");
    }
    QString action = walk.hint.advice;
    if (action.isEmpty() || action == uiText("按 Alt+F3 查看本次编译日志。"))
        action = uiText("先查第一条错误及其编译阶段。");
    if (compile) {
        if (walk.site.sourceNumbers && walk.hint.key.startsWith("map.") && !walk.localError)
            action = uiText("核对当前草稿的完整编译结果。");
        action += "\n" + uiText("修改后用 F9 完整编译。编译成功且原问题未再出现才通过。");
    }
    return action;
}

void AssistantQuestions::guideBrushSource(int owner, int index, QPlainTextEdit& source,
                                          QPushButton& save, QLabel& tip) {
    if (!structureFix() || !isVisible() || fix->verified || fix->unavailable ||
        fix->owner != owner || !fix->site.sourceNumbers || fix->site.sourceNumbers->second != index) return;
    tip.setObjectName("fixBrushTip");
    tip.setTextFormat(Qt::PlainText);
    tip.setWordWrap(true);
    tip.setText(fix->hint.advice);
    tip.show();
    source.setStyleSheet("QPlainTextEdit { border: 2px solid #10b9eb; }");
    auto* mark = new ModalMarker(&save, "fixSaveHighlight");
    auto* timer = new QTimer(&tip);
    timer->setSingleShot(true);
    connect(&source,&QPlainTextEdit::textChanged,&tip,[timer,mark] {
        mark->hide();
        timer->start(120);
    });
    connect(timer,&QTimer::timeout,this,[this, stamp = generation, &tip, &source, &save, mark] {
        if (!structureFix() || stamp != generation) return;
        const auto error = previewProblem(source.toPlainText());
        tip.setText(error.isEmpty() ? uiText("固体检查通过。点「保存」后再核对草稿。") : error);
        mark->point(error.isEmpty() ? &save : nullptr);
    });
}

void AssistantQuestions::guideBrushSize(int owner, int index, const QList<QDoubleSpinBox*>& sizes,
                                        QPushButton& ok, QLabel& tip) {
    if (!structureFix() || !isVisible() || fix->verified || fix->unavailable ||
        fix->owner != owner || !fix->site.sourceNumbers || fix->site.sourceNumbers->second != index ||
        fix->hint.key != "map.small_brush") return;
    const auto state = capture();
    if (!state.draft) return;
    const auto row = state.draft->rowOfEntity(owner);
    if (row < 0 || index < 0 || index >= state.draft->document().entities()[row].brushes.size()) return;
    const auto volume = convexBrushVolume(state.draft->document().entities()[row].brushes[index]);
    if (!volume || *volume <= 0) return;
    auto* mark = new ModalMarker(&tip,"fixSizeHighlight");
    ok.setText(uiText("确定"));
    double factor = *volume;
    for (const auto* size : sizes) factor /= size->value();
    const auto update = [sizes, factor, mark, &ok, &tip] {
        double estimate = factor;
        auto* smallest = sizes.first();
        for (auto* size : sizes) {
            estimate *= size->value();
            if (size->value() < smallest->value()) smallest = size;
        }
        const bool ready = estimate >= defaultSmallBrushVolume;
        tip.setText(uiText("估算体积 %1 立方单位。请调整尺寸至至少 8，再点「确定」。")
                    .arg(estimate,0,'g',6));
        mark->point(ready ? static_cast<QWidget*>(&ok) : smallest);
    };
    tip.setWordWrap(true);
    tip.show();
    for (auto* size : sizes) connect(size,&QDoubleSpinBox::valueChanged,&tip,update);
    update();
}

void AssistantQuestions::guideBuild(QDialog& dialog) {
    if (!structureFix() || !isVisible() || fix->verified || fix->hint.kind != FixHint::Build) return;
    auto* box = dialog.findChild<QDialogButtonBox*>();
    auto* start = box ? box->button(QDialogButtonBox::Ok) : nullptr;
    if (!start) return;
    auto* mark = new ModalMarker(&dialog,"fixBuildHighlight");
    auto* timer = new QTimer(&dialog);
    timer->setSingleShot(true);
    const auto refresh = [timer] { timer->start(0); };
    for (auto* radio : dialog.findChildren<QRadioButton*>())
        connect(radio,&QRadioButton::toggled,timer,refresh);
    for (auto* check : dialog.findChildren<QCheckBox*>())
        connect(check,&QCheckBox::toggled,timer,refresh);
    auto* switchMode = dialog.findChild<QPushButton*>("compileModeSwitch");
    if (switchMode) connect(switchMode,&QPushButton::clicked,timer,refresh);
    auto* tip = new QLabel(&dialog);
    tip->setWordWrap(true);
    tip->setTextFormat(Qt::PlainText);
    tip->setStyleSheet("border-left: 3px solid #10b9eb; padding: 4px;");
    if (auto* layout = qobject_cast<QVBoxLayout*>(dialog.layout()))
        layout->insertWidget(layout->count()-1,tip);
    connect(timer,&QTimer::timeout,&dialog,[&dialog,mark,start,switchMode,tip] {
        for (const auto* stage : {"editorCsgMode","editorBspMode","editorVisMode","editorRadMode"}) {
            auto* off = dialog.findChild<QRadioButton*>(QString(stage) + "_off");
            auto* normal = dialog.findChild<QRadioButton*>(QString(stage) + "_normal");
            if (off && normal && (off->isChecked() || (QString(stage) == "editorCsgMode" && !normal->isChecked()))) {
                tip->setText(uiText("本课需要完整编译。按 F9 核对 CSG、BSP、VIS、RAD 四个阶段，关闭仅更新实体。"));
                mark->point(normal->isVisible() ? static_cast<QWidget*>(normal) : switchMode);
                return;
            }
        }
        for (const auto* name : {"compileVisibleOnly","compileTerrainLayers"}) {
            if (auto* check = dialog.findChild<QCheckBox*>(name); check && check->isEnabled() && check->isChecked()) {
                tip->setText(uiText("取消勾选「%1」，以便核对完整草稿。").arg(check->text()));
                mark->point(check->isVisible() ? static_cast<QWidget*>(check) : switchMode);
                return;
            }
        }
        tip->setText(uiText("修改后用 F9 完整编译。编译成功且原问题未再出现才通过。"));
        mark->point(start->isEnabled() ? start : nullptr);
    });
    refresh();
}
} // namespace gams
