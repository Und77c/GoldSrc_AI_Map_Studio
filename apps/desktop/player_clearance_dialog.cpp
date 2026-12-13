#include "player_clearance_dialog.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "services/compiler/player_clearance.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
namespace gams {
namespace {
QString status(ClearanceState state) {
    switch (state) {
    case ClearanceState::Blocked:
        return uiText("卡墙风险");
    case ClearanceState::Clear:
        return uiText("未见阻挡");
    case ClearanceState::InvalidOrigin:
        return uiText("坐标无效");
    case ClearanceState::MissingTarget:
        return uiText("找不到落点");
    case ClearanceState::DuplicateTarget:
        return uiText("目标重名");
    case ClearanceState::RelativeTarget:
        return uiText("相对传送，需实测");
    }
    return {};
}
QString coords(const QVector3D& p) {
    return QString("%1  %2  %3").arg(p.x(), 0, 'g', 8).arg(p.y(), 0, 'g', 8).arg(p.z(), 0, 'g', 8);
}
} // namespace
void showPlayerClearance(MapEditor& editor, EntityStudio& studio) {
    const auto* draft = studio.activeDraft();
    if (!draft || editor.walkingPosition())
        return;
    const auto revision = draft->revision();
    const auto document = draft->documentId();
    PlayerClearance result;
    QDialog dialog(&editor);
    dialog.setWindowTitle(uiText("出生点与传送检测"));
    dialog.resize(QSize(980, 460).boundedTo(editor.screen()->availableGeometry().size() - QSize(24, 64)));
    QVBoxLayout layout(&dialog);
    QHBoxLayout header;
    QLabel summary(uiText("正在检查站立空间…"));
    summary.setObjectName("clearanceSummary");
    summary.setWordWrap(true);
    QCheckBox onlyProblems(uiText("仅看问题"));
    onlyProblems.setObjectName("clearanceProblems");
    header.addWidget(&summary, 1);
    header.addWidget(&onlyProblems);
    layout.addLayout(&header);
    QTableWidget table;
    table.setObjectName("clearanceTable");
    table.setColumnCount(6);
    table.setHorizontalHeaderLabels({uiText("状态"), uiText("类型"), uiText("实体类与编号"), uiText("目标名称"),
                                     uiText("实体坐标"), uiText("阻挡固体")});
    auto* columns = table.horizontalHeader();
    columns->setSectionResizeMode(QHeaderView::Stretch);
    const int minWidth = qMax(columns->sectionSizeHint(3), qMax(columns->sectionSizeHint(4), columns->sectionSizeHint(5)));
    columns->setMinimumSectionSize(minWidth);
    for (int col : {0, 1, 2})
        table.horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    table.verticalHeader()->hide();
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setSelectionMode(QAbstractItemView::SingleSelection);
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    table.setAlternatingRowColors(true);
    table.setWordWrap(false);
    layout.addWidget(&table, 1);
    QLabel note(uiText("按 32 × 32 × 72 单位检查站立空间。只检查静态固体，不模拟移动门、其他玩家或插件。"));
    note.setWordWrap(true);
    layout.addWidget(&note);
    QDialogButtonBox buttons(QDialogButtonBox::Close);
    buttons.button(QDialogButtonBox::Close)->setText(uiText("关闭"));
    auto* locate = buttons.addButton(uiText("定位实体"), QDialogButtonBox::ActionRole);
    auto* obstacle = buttons.addButton(uiText("定位阻挡固体"), QDialogButtonBox::ActionRole);
    locate->setObjectName("locatePlayerSite");
    obstacle->setObjectName("locatePlayerObstacle");
    layout.addWidget(&buttons);
    bool goToBrush = false;
    const auto enable = [&] {
        const int row = table.currentRow();
        const bool valid = row >= 0 && row < result.sites.size() && !table.isRowHidden(row);
        locate->setEnabled(valid);
        obstacle->setEnabled(valid && result.sites[row].blocker >= 0);
    };
    const auto filter = [&] {
        int first = -1;
        for (int i = 0; i < table.rowCount(); ++i) {
            const bool hide = onlyProblems.isChecked() && result.sites[i].state == ClearanceState::Clear;
            table.setRowHidden(i, hide);
            if (!hide && first < 0)
                first = i;
        }
        table.setCurrentCell(first, 0);
        enable();
    };
    enable();
    QObject::connect(&onlyProblems, &QCheckBox::toggled, &dialog, filter);
    QObject::connect(&table, &QTableWidget::currentCellChanged, &dialog, enable);
    QObject::connect(&table, &QTableWidget::cellDoubleClicked, locate, [&] { locate->click(); });
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(locate, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(obstacle, &QPushButton::clicked, &dialog, [&] {
        goToBrush = true;
        dialog.accept();
    });
    QFutureWatcher<PlayerClearance> job;
    QObject::connect(&job, &QFutureWatcherBase::finished, &dialog, [&] {
        result = job.result();
        std::stable_sort(result.sites.begin(), result.sites.end(), [](const auto& a, const auto& b) {
            return (a.state == ClearanceState::Clear) < (b.state == ClearanceState::Clear);
        });
        int spawns = 0, blocked = 0, unknown = 0;
        table.setRowCount(int(result.sites.size()));
        for (int i = 0; i < result.sites.size(); ++i) {
            const auto& site = result.sites[i];
            const bool hit = site.state == ClearanceState::Blocked;
            const bool resolved = hit || site.state == ClearanceState::Clear;
            spawns += !site.teleport;
            blocked += hit;
            unknown += !resolved;
            const QStringList values{
                status(site.state),
                site.teleport ? uiText("传送") : uiText("出生点"),
                QString("%1  #%2").arg(site.classname).arg(site.entity),
                site.target,
                resolved ? coords(site.origin) : QStringLiteral("—"),
                hit ? QString("%1  #%2 / %3").arg(site.obstacle).arg(site.blocker).arg(site.brush)
                    : QStringLiteral("—")};
            for (int col = 0; col < values.size(); ++col) {
                auto* cell = new QTableWidgetItem(values[col]);
                cell->setToolTip(values[col].toHtmlEscaped());
                if (!col && (hit || !resolved))
                    cell->setForeground(hit ? QColor("#ff8779") : QColor("#f2c675"));
                table.setItem(i, col, cell);
            }
        }
        auto text = uiText("出生点 %1  ·  传送 %2  ·  卡墙风险 %3  ·  待确认 %4")
                        .arg(spawns)
                        .arg(result.sites.size() - spawns)
                        .arg(blocked)
                        .arg(unknown);
        if (result.skippedBrushes)
            text += "\n" + uiText("%1 个固体无法解析，检测不完整。").arg(result.skippedBrushes);
        summary.setText(text);
        filter();
    });
    job.setFuture(QtConcurrent::run(checkPlayerClearance, draft->document()));
    if (dialog.exec() != QDialog::Accepted || table.currentRow() < 0)
        return;
    const auto* current = studio.activeDraft();
    if (!current || current->documentId() != document || current->revision() != revision)
        return;
    const auto& site = result.sites[table.currentRow()];
    if (goToBrush)
        editor.locateProblem({qMakePair(site.blocker, site.brush), site.standingCenter()});
    else
        editor.locateEntity(current->entityIdAt(site.entity), true);
}
} // namespace gams
