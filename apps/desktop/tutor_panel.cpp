#include "tutor_panel.h"
#include "entity_studio.h"
#include "ui_language.h"
#include <QTextBrowser>

namespace gams {
namespace {
QString badge(CheckLevel level) {
    if (level == CheckLevel::Matched) return uiText("已匹配");
    return level == CheckLevel::Review ? uiText("需核对") : uiText("未确认");
}
QString entityLabel(const MapDraft& draft, int id) {
    return "#" + QString::number(id) + "  " + draft.firstValue(id, "classname").simplified().left(48);
}
} // namespace

TutorPanel::TutorPanel(QWidget* parent, EntityStudio& source, std::function<TutorContext()> capture,
                       std::function<void(int)> navigate)
    : QWidget(parent), studio(source), read(std::move(capture)), locate(std::move(navigate)) {
    setObjectName("tutorPanel");
    auto* page = this;
    page->setMinimumWidth(282);
    auto* layout = new QVBoxLayout(page);
    layout->setSpacing(8);
    auto row = [&] {
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        layout->addLayout(line);
        return line;
    };
    auto action = [](QHBoxLayout* line, const char* id, const char* text) {
        auto* b = new QPushButton(uiText(text));
        b->setObjectName(id);
        line->addWidget(b);
        return b;
    };
    auto label = [&](const char* id) {
        auto* l = new QLabel;
        l->setObjectName(id);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        layout->addWidget(l);
        return l;
    };
    auto* nav = row();
    action(nav, "tutorGuide", "实体百科…");
    action(nav, "tutorLesson", "互动跟练…");
    action(nav, "tutorAsk", "返回地图助手");
    context = label("tutorContext");
    auto font = context->font();
    font.setBold(true);
    context->setFont(font);
    auto* checks = row();
    checkSelected = action(checks, "tutorInspect", "检查所选");
    checkDoors = action(checks, "tutorDoors", "检查按钮与门");
    summary = label("tutorSummary");
    results = new QListWidget;
    results->setObjectName("tutorResults");
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setTextElideMode(Qt::ElideRight);
    results->setSpacing(2);
    results->setMinimumHeight(64);
    layout->addWidget(results, 4);
    description = new QTextBrowser;
    description->setObjectName("tutorDetail");
    description->setOpenLinks(false);
    description->document()->setDocumentMargin(10);
    description->setMinimumHeight(95);
    layout->addWidget(description, 5);
    auto* actions = row();
    go = action(actions, "tutorLocate", "定位实体");
    inspectDetails = action(actions, "tutorDetails", "详情与修复…");
    connect(inspectDetails, &QPushButton::clicked, this, [this] {
        sync();
        const auto state = read();
        if (!inspectDetails->isEnabled() || state.draft != studio.activeDraft()) return;
        studio.inspectEntities(selection);
        sync();
    });
    auto* relations = row();
    related = new QComboBox;
    related->setObjectName("tutorRelated");
    related->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    related->setMinimumContentsLength(8);
    relations->addWidget(related, 1);
    goRelated = action(relations, "tutorLocateRelated", "定位关联对象");
    coach = action(row(), "tutorCoach", "带我排查");
    coach->hide();
    connect(coach, &QPushButton::clicked, this, [this] {
        const auto state = read();
        const int row = results->currentRow();
        if (!guidePair || !doors || !state.draft || state.walking || row < 0 || row >= report.rows.size() ||
            state.draft->documentId() != document || state.draft->revision() != revision) return sync(true);
        const auto& item = report.rows.at(row);
        // Only a single verified connection can supply the other role. Never turn a suggestion into a choice.
        guidePair(item.entity, item.verifiedPeer());
    });
    label("tutorNotice")->setText(uiText("定位会选中并显示对象。检查不会修改草稿。"));
    connect(checkSelected, &QPushButton::clicked, this, &TutorPanel::inspectSelection);
    connect(checkDoors, &QPushButton::clicked, this, [this] { run(true); });
    connect(results, &QListWidget::currentRowChanged, this, [this] { detail(); });
    connect(go, &QPushButton::clicked, this, [this] {
        const int row = results->currentRow();
        if (row >= 0 && row < report.rows.size()) jump(report.rows.at(row).entity);
    });
    connect(goRelated, &QPushButton::clicked, this, [this] {
        if (related->currentIndex() >= 0) jump(related->currentData().toInt());
    });
}

void TutorPanel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    sync(true);
}
void TutorPanel::hideEvent(QHideEvent* event) {
    reset({});
    QWidget::hideEvent(event);
}
void TutorPanel::reset(const QString& text) {
    report = {};
    results->clear();
    summary->setText(text);
    detail();
}
void TutorPanel::sync(bool force) {
    const auto state = read();
    const auto* d = state.draft;
    const auto doc = d ? d->documentId() : QUuid();
    const auto rev = d ? d->revision() : 0;
    const bool changed = doc != document || rev != revision;
    if (!force && !changed && selection == state.selection && walking == state.walking && language == uiLanguage())
        return;
    const bool stale = !report.rows.isEmpty() && changed && doc == document;
    const bool discard = force || changed || walking != state.walking || language != uiLanguage() || !doors;
    selection = state.selection;
    document = doc;
    revision = rev;
    walking = state.walking;
    language = uiLanguage();
    const auto selected = selection.isEmpty() ? uiText("未选择") :
        selection.size() == 1 && d ? entityLabel(*d, selection.first()) : uiText("多选") + " × " + QString::number(selection.size());
    context->setText(uiText("当前选择") + "  ·  " + selected);
    checkSelected->setEnabled(d && !walking && !selection.isEmpty() && selection.size() <= 16);
    inspectDetails->setEnabled(checkSelected->isEnabled() && d == studio.activeDraft());
    checkDoors->setEnabled(d && !walking);
    if (discard) {
        if (walking) reset(uiText("退出漫游后继续跟练。"));
        else if (!d) reset(uiText("当前没有可检查的草稿。"));
        else if (stale) reset(uiText("草稿有改动，请再次点击上方的检查按钮。"));
        else {
            reset(checkSelected->isEnabled() ? uiText("检查所选") + "  ·  " + uiText("字段") + " / " +
                  uiText("引用") + " / " + uiText("资源") : uiText("请选择 1 至 16 个实体。"));
            description->setPlainText(uiText("也可检查整张草稿的按钮与滑动门。") + "\n\n" +
                uiText("先看「需核对」，再选一条记录定位。修改后请再次检查。") + "\n\n" +
                uiText("已匹配只表示静态检查通过，门能否移动还要按 F5 测试。"));
        }
    }
}
void TutorPanel::run(bool allDoors) {
    sync();
    const auto state = read();
    if (!state.draft || state.walking) return;
    doors = allDoors;
    if (doors) {
        report = checkDoorLinks(*state.draft);
        report.sortByLevel();
    } else {
        const auto inputs = inspector::Inputs::capture(&studio.catalog(), studio.assetEvidence);
        report = checkTutorSelection(*state.draft, selection, inputs, state.room);
    }
    populate();
}
void TutorPanel::populate() {
    const auto state = read();
    if (!state.draft || state.draft->documentId() != document || state.draft->revision() != revision)
        return sync(true);
    int review = 0, unknown = 0;
    {
        const QSignalBlocker block(results);
        results->clear();
        for (const auto& item : std::as_const(report.rows)) {
            review += item.level == CheckLevel::Review;
            unknown += item.level == CheckLevel::Unknown;
            results->addItem(badge(item.level) + "   " + entityLabel(*state.draft, item.entity) +
                             "  ·  " + item.key.simplified());
        }
        if (results->count()) results->setCurrentRow(0);
    }
    const auto scope = (doors ? uiText("检查按钮与门") : uiText("检查所选")) + "  ·  r" + QString::number(revision);
    summary->setText(scope + "\n" + (report.rows.isEmpty() ? report.notice :
        uiText("需核对 %1  ·  未确认 %2  ·  已匹配 %3").arg(review).arg(unknown).arg(results->count() - review - unknown)));
    detail();
}
void TutorPanel::detail() {
    coach->hide();
    results->setVisible(!report.rows.isEmpty());
    go->setVisible(!report.rows.isEmpty());
    related->clear();
    related->hide();
    goRelated->hide();
    go->setEnabled(false);
    description->clear();
    const int row = results->currentRow();
    if (row < 0 || row >= report.rows.size()) return;
    const auto state = read();
    const auto* d = state.draft;
    if (!d || state.walking || d->documentId() != document || d->revision() != revision) return;
    const auto& item = report.rows.at(row);
    coach->setVisible(doors && bool(guidePair));
    QStringList sections{entityLabel(*d, item.entity) + "\n" + item.title, item.evidence};
    if (!item.next.isEmpty()) sections << item.next;
    description->setPlainText(sections.join("\n\n"));
    go->setEnabled(d->firstValue(item.entity, "classname") != "worldspawn");
    for (int id : item.related)
        if (d->rowOfEntity(id) >= 0 && d->firstValue(id, "classname") != "worldspawn")
            related->addItem(entityLabel(*d, id), id);
    related->setVisible(related->count() > 0);
    goRelated->setVisible(related->count() > 0);
}
void TutorPanel::jump(int id) {
    const auto state = read();
    const auto* d = state.draft;
    if (!d || state.walking || d->documentId() != document || d->revision() != revision ||
        (!doors && selection != state.selection) || d->rowOfEntity(id) < 0 ||
        d->firstValue(id, "classname") == "worldspawn") return sync(true);
    locate(id);
}
} // namespace gams
