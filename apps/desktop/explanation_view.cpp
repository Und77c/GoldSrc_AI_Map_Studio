#include "ui_language.h"
#include "explanation_view.h"
#include "repair_view.h"
#include "services/ai/explanation.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace gams {
ExplanationDialog::ExplanationDialog(MapDraft& draft, const QList<int>& selection, QWidget* parent,
                                     inspector::Inputs inputs)
    : QDialog(parent), broker_(draft, selection, 120000, inputs) {
    setObjectName("explanationDialog");
    setWindowTitle(uiText("诊断解释 · 只读排查建议"));
    resize(1000, 800);
    auto* layout = new QVBoxLayout(this);
    auto note = [&](const QString& text, const QString& name = {}) {
        auto* label = new QLabel(text);
        label->setObjectName(name);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
        return label;
    };
    auto evidence = broker_.sharedEvidence();
    if (evidence.isEmpty()) {
        const auto localEvidence = inspector::inspect(draft, selection, inputs);
        if (localEvidence)
            evidence = localEvidence.value().json();
    }
    const auto guidance = ai::ruleGuidance(evidence);
    note(uiText("本地规则说明 · 草稿 r%1 · 资源索引：%2\n这些说明不修改地图或构建结论。选中问题查看解释，Ctrl "
                 "可多选。")
             .arg(evidence.value("revision").toString(), evidence.value("assetState").toString()));
    auto* findings = new QTableWidget(int(guidance.size()), 4);
    findings->setObjectName("explainFindings");
    findings->setHorizontalHeaderLabels({uiText("原始级别"), uiText("规则"), uiText("实体 / 字段"), uiText("原始诊断")});
    findings->setEditTriggers(QAbstractItemView::NoEditTriggers);
    findings->setSelectionBehavior(QAbstractItemView::SelectRows);
    findings->setSelectionMode(QAbstractItemView::ExtendedSelection);
    findings->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    findings->horizontalHeader()->setStretchLastSection(true);
    findings->setMaximumHeight(180);
    for (int r = 0; r < guidance.size(); ++r) {
        const auto finding = guidance[r].toObject().value("finding").toObject();
        const QStringList values{
            finding.value("severity").toString(), finding.value("rule").toString(),
            QString("#%1 / %2").arg(finding.value("entityId").toInt()).arg(finding.value("pairId").toString()),
            finding.value("message").toString()};
        for (int c = 0; c < values.size(); ++c) {
            auto* cell = new QTableWidgetItem(values[c]);
            cell->setToolTip(values[c]);
            cell->setData(Qt::UserRole, finding);
            findings->setItem(r, c, cell);
        }
    }
    layout->addWidget(findings);
    auto* guide = new QPlainTextEdit;
    guide->setObjectName("explainGuide");
    guide->setReadOnly(true);
    layout->addWidget(guide, 1);
    auto* status =
        note(broker_.valid() ? (guidance.isEmpty() ? uiText("选区没有本地诊断。这不代表已经验证玩法或所有资源。")
                                                   : uiText("双击问题可定位字段。"))
                             : broker_.problem(),
             "explainStatus");
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* locate = buttons->addButton(uiText("定位当前字段"), QDialogButtonBox::ActionRole);
    locate->setObjectName("explainLocate");
    locate->setAutoDefault(false);
    auto* repair = buttons->addButton(uiText("为当前问题准备修复…"), QDialogButtonBox::ActionRole);
    repair->setObjectName("explainRepair");
    repair->setAutoDefault(false);
    auto* batchRepair = buttons->addButton(uiText("为选中问题批量修复…"), QDialogButtonBox::ActionRole);
    batchRepair->setObjectName("explainBatchRepair");
    batchRepair->setAutoDefault(false);
    layout->addWidget(buttons);
    auto ids = [=] {
        QStringList result;
        for (int row = 0; row < findings->rowCount(); ++row)
            if (findings->item(row, 0)->isSelected())
                result.append(
                    findings->item(row, 0)->data(Qt::UserRole).toJsonObject().value("findingId").toString());
        return result;
    };
    auto details = [=, this] {
        const int row = findings->currentRow();
        locate->setEnabled(row >= 0);
        repair->setEnabled(row >= 0 && findings->isEnabled());
        batchRepair->setEnabled(ids().size() >= 2 && ids().size() <= 16 && findings->isEnabled());
        if (row < 0) {
            guide->setPlainText(uiText("没有选中问题。没有诊断不等于地图已经通过完整验证。"));
            return;
        }
        const auto item = guidance[row].toObject(), finding = item.value("finding").toObject();
        guide->setPlainText(uiText("【离线规则说明，不是额外验证】\n\n") + item.value("explanation").toString() +
                            uiText("\n\n下一步人工核对：\n") + item.value("nextCheck").toString() + uiText("\n\n原始诊断：\n") +
                            finding.value("message").toString() +
                            "\n\nFinding ID: " + finding.value("findingId").toString());
    };
    connect(findings, &QTableWidget::itemSelectionChanged, this, details);
    connect(findings, &QTableWidget::currentCellChanged, this, details);
    auto navigate = [=, &draft, this] {
        if (draft.documentId().toString(QUuid::WithoutBraces) != evidence.value("documentId").toString() ||
            QString::number(draft.revision()) != evidence.value("revision").toString() ||
            draft.document().sha256() != evidence.value("inputHash").toString()) {
            status->setText(uiText("草稿已经变化。这是旧快照的说明，请重新检查后再定位。"));
            return;
        }
        const int row = findings->currentRow();
        if (row < 0)
            return;
        const auto finding = guidance[row].toObject().value("finding").toObject();
        selectedEntity = finding.value("entityId").toInt();
        selectedPair = finding.value("pairId").toString().toULongLong();
        accept();
    };
    connect(locate, &QPushButton::clicked, this, navigate);
    connect(repair, &QPushButton::clicked, this, [=, &draft, this] {
        if (findings->currentRow() < 0)
            return;
        if (draft.documentId().toString(QUuid::WithoutBraces) != evidence.value("documentId").toString() ||
            QString::number(draft.revision()) != evidence.value("revision").toString() ||
            draft.document().sha256() != evidence.value("inputHash").toString()) {
            status->setText(uiText("草稿已经变化，请重新检查后准备修复。"));
            return;
        }
        const auto finding = guidance[findings->currentRow()].toObject().value("finding").toObject();
        RepairDialog dialog(draft, selection, finding.value("findingId").toString(), this, inputs);
        if (dialog.exec() == QDialog::Accepted) {
            repairApplied = true;
            setProperty("repairRecord", dialog.property("repairRecord"));
            accept();
        }
    });
    connect(findings, &QTableWidget::cellDoubleClicked, this, navigate);
    connect(batchRepair, &QPushButton::clicked, this, [=, &draft, this] {
        const auto targets = ids();
        if (targets.size() < 2 || targets.size() > 16)
            return;
        if (draft.documentId().toString(QUuid::WithoutBraces) != evidence.value("documentId").toString() ||
            QString::number(draft.revision()) != evidence.value("revision").toString() ||
            draft.document().sha256() != evidence.value("inputHash").toString()) {
            status->setText(uiText("草稿已经变化，请重新检查后准备批量修复。"));
            return;
        }
        RepairDialog dialog(draft, selection, targets, this, inputs);
        if (dialog.exec() == QDialog::Accepted) {
            repairApplied = true;
            setProperty("repairRecord", dialog.property("repairRecord"));
            accept();
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] {
        broker_.revoke();
    });
    if (!guidance.isEmpty())
        findings->setCurrentCell(0, 0);
    details();
}
ExplanationDialog::~ExplanationDialog() {
    broker_.revoke();
}
} // namespace gams
