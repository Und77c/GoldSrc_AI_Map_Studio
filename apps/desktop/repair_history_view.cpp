#include "ui_language.h"
#include "repair_history_view.h"
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace gams {
RepairHistoryDialog::RepairHistoryDialog(const ai::RepairHistory& history, const MapDraft& draft,
                                         QWidget* parent)
    : QDialog(parent), draft_(draft), records_(history.records()) {
    setObjectName("repairHistoryDialog");
    setWindowTitle(uiText("修复记录 · 历史结果与当前草稿"));
    resize(1000, 720);
    auto* layout = new QVBoxLayout(this);
    auto* note = new QLabel(
        uiText("本次打开的文档保留最近 32 次成功修复；已移出 %1 条。关闭或重新打开文档后清空。\n"
                "导出包含字段原值/新值、目标诊断、模型理由及来源和当时回查摘要。导出前请核对“完整 JSON”页签。\n"
                "这是历史记录，不代表当前地图已通过检查；不含完整提示词、共享授权凭据或无关字段。")
            .arg(history.dropped()));
    note->setWordWrap(true);
    note->setTextFormat(Qt::PlainText);
    layout->addWidget(note);
    table_ = new QTableWidget(int(records_.size()), 4);
    table_->setObjectName("repairHistoryRows");
    table_->setHorizontalHeaderLabels({uiText("完成时间（UTC）"), uiText("草稿版本"), uiText("字段数"), uiText("来源")});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->setMaximumHeight(190);
    for (int row = 0; row < records_.size(); ++row) {
        const auto& record = records_[row];
        const QStringList cells{record.value("completedUtc").toString(),
                                QString("r%1 → r%2")
                                    .arg(record.value("before").toObject().value("revision").toString(),
                                         record.value("after").toObject().value("revision").toString()),
                                QString::number(record.value("fields").toArray().size()),
                                record.value("source").toObject().value("kind") == "local_model_proposal"
                                    ? uiText("本机模型候选")
                                    : uiText("手填候选")};
        for (int col = 0; col < cells.size(); ++col)
            table_->setItem(row, col, new QTableWidgetItem(cells[col]));
    }
    layout->addWidget(table_);
    status_ = new QLabel;
    status_->setObjectName("repairHistoryStatus");
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    layout->addWidget(status_);
    auto* tabs = new QTabWidget;
    auto* changes = new QWidget;
    auto* changesLayout = new QVBoxLayout(changes);
    result_ = new QLabel;
    result_->setObjectName("repairHistoryResult");
    result_->setWordWrap(true);
    result_->setTextFormat(Qt::PlainText);
    changesLayout->addWidget(result_);
    fields_ = new QTableWidget(0, 4);
    fields_->setObjectName("repairHistoryFields");
    fields_->setHorizontalHeaderLabels({uiText("实体 / 字段"), "Key", uiText("原值"), uiText("应用值")});
    fields_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    fields_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    changesLayout->addWidget(fields_);
    tabs->addTab(changes, uiText("字段差异与当时结果"));
    preview_ = new QPlainTextEdit;
    preview_->setObjectName("repairHistoryPreview");
    preview_->setReadOnly(true);
    tabs->addTab(preview_, uiText("完整 JSON"));
    layout->addWidget(tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* refreshButton = buttons->addButton(uiText("刷新草稿对照"), QDialogButtonBox::ActionRole);
    refreshButton->setObjectName("repairHistoryRefresh");
    export_ = buttons->addButton(uiText("导出所选记录…"), QDialogButtonBox::ActionRole);
    export_->setObjectName("repairHistoryExport");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(refreshButton, &QPushButton::clicked, this, &RepairHistoryDialog::refresh);
    connect(export_, &QPushButton::clicked, this, [this] { exportSelected(); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &RepairHistoryDialog::refresh);
    if (!records_.isEmpty())
        table_->setCurrentCell(int(records_.size()) - 1, 0);
    refresh();
}
void RepairHistoryDialog::refresh() {
    reviewed_.clear();
    preview_->clear();
    fields_->setRowCount(0);
    result_->clear();
    export_->setEnabled(false);
    const int row = table_->currentRow();
    if (row < 0 || row >= records_.size()) {
        status_->setText(uiText("暂无成功修复记录。取消或失败的提案不会记为已应用。"));
        return;
    }
    const auto encoded = ai::repairRecordExport(records_[row], draft_);
    if (!encoded) {
        status_->setText(encoded.error().message);
        return;
    }
    reviewed_ = encoded.value();
    const auto fields = records_[row].value("fields").toArray();
    fields_->setRowCount(int(fields.size()));
    for (int r = 0; r < fields.size(); ++r) {
        const auto field = fields[r].toObject();
        const QStringList cells{
            QString("#%1 / %2").arg(field.value("entityId").toInt()).arg(field.value("pairId").toString()),
            field.value("key").toString(), field.value("before").toString(), field.value("after").toString()};
        for (int c = 0; c < cells.size(); ++c)
            fields_->setItem(r, c, new QTableWidgetItem(cells[c]));
    }
    const auto check = records_[row].value("postCheck").toObject();
    result_->setText(check.value("status") == "Checked"
                         ? uiText("当时已应用到 r%1；回查仍报告 %2 条目标规则，选区共有 %3 "
                                   "条诊断。\n资源证据：%4。玩法未验证。")
                               .arg(check.value("revision").toString())
                               .arg(check.value("targetRulesStillReported").toInt())
                               .arg(check.value("findingCount").toInt())
                               .arg(check.value("assetState").toString())
                         : uiText("当时已应用，但回查不可用；请重新检查当前草稿。玩法未验证。"));
    preview_->setPlainText(QString::fromUtf8(reviewed_));
    const auto relation = QJsonDocument::fromJson(reviewed_).object().value("relation").toString();
    const QString text = relation == "ExactRevision" ? uiText("当前草稿与修复完成时的版本、内容一致。")
                         : relation == "SameContent" ? uiText("内容一致，但版本已经变化；历史检查不会自动续期。")
                         : relation == "DifferentContent"
                             ? uiText("草稿内容已变化（可能撤销或继续编辑）；以下检查仅属于历史版本。")
                             : uiText("当前是另一份文档；不能把历史检查作为当前结论。");
    status_->setText(text + uiText("\n对照仅检查文档版本和内容，不重新扫描资源或验证玩法。"));
    export_->setEnabled(true);
}
bool RepairHistoryDialog::exportSelected(const QString& destination) {
    const int row = table_->currentRow();
    if (row < 0 || row >= records_.size() || reviewed_.isEmpty())
        return false;
    const auto path =
        destination.isEmpty()
            ? QFileDialog::getSaveFileName(this, uiText("导出修复记录（新文件）"), "repair-record.json",
                                           "JSON (*.json)", nullptr, QFileDialog::DontConfirmOverwrite)
            : destination;
    if (path.isEmpty())
        return false;
    const auto current = ai::repairRecordExport(records_[row], draft_);
    if (!current || current.value() != reviewed_) {
        refresh();
        status_->setText(uiText("草稿已变化，预览已更新。请重新核对，再点击导出。"));
        return false;
    }
    const auto saved = ai::saveRepairRecord(path, reviewed_);
    status_->setText(saved ? uiText("记录已导出。草稿和原 MAP 未因导出而改变。") : uiText("未导出：") + saved.error().message);
    return bool(saved);
}
} // namespace gams
