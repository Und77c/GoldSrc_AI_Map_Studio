#include "ui_language.h"
#include "repair_view.h"
#include "inspector_view.h"
#include "services/ai/explanation.h"
#include "services/ai/repair.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gams {
RepairDialog::RepairDialog(MapDraft& draft, const QList<int>& selection, const QString& findingId,
                           QWidget* parent, inspector::Inputs inputs)
    : RepairDialog(draft, selection, QStringList{findingId}, parent, std::move(inputs), false) {}
RepairDialog::RepairDialog(MapDraft& draft, const QList<int>& selection, const QStringList& findingIds,
                           QWidget* parent, inspector::Inputs inputs)
    : RepairDialog(draft, selection, findingIds, parent, std::move(inputs), true) {}
RepairDialog::RepairDialog(MapDraft& draft, const QList<int>& selection, const QStringList& findingIds,
                           QWidget* parent, inspector::Inputs inputs, bool batch)
    : QDialog(parent), broker_(draft, selection, 120000, std::move(inputs)) {
    setObjectName("repairDialog");
    setWindowTitle(batch ? uiText("批量修复 · 整批审阅与回查") : uiText("单字段修复 · 先审阅再应用"));
    resize(1000, 760);
    auto* layout = new QVBoxLayout(this);
    auto note = [&](const QString& text, const QString& name = {}) {
        auto* label = new QLabel(text);
        label->setObjectName(name);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
        return label;
    };
    const auto checked = batch
                             ? ai::repairBatchContext(broker_.sharedEvidence(), broker_.context(), findingIds)
                             : ai::explanationContext(broker_.sharedEvidence(), broker_.context(), findingIds);
    const auto findingId = findingIds.value(0);
    const auto context = checked ? checked.value() : QJsonObject{};
    const auto findings = context.value("findings").toArray(), fields = context.value("fields").toArray();
    const auto finding = findings.isEmpty() ? QJsonObject{} : findings[0].toObject();
    const auto field = fields.isEmpty() ? QJsonObject{} : fields[0].toObject();
    note(batch ? uiText("本批包含 %1 条诊断、%2 个不同字段。所有目标规则须在候选快照中消失，否则整批拒绝。\n"
                         "应用是一个事务，Undo 可整批恢复；静态检查不证明玩法或资源已全面验证。")
                     .arg(findings.size())
                     .arg(fields.size())
               : uiText("仅修改 #%1 / 字段 "
                         "%2（%3）。目标规则：%4\n预览必须让这条规则不再报告；这不代表玩法或资源已全面验证。")
                     .arg(field.value("entityId").toInt())
                     .arg(field.value("pairId").toString(), field.value("key").toString(),
                          finding.value("rule").toString()));
    auto* value = new QLineEdit(field.value("value").toString());
    value->setObjectName("repairValue");
    value->setMaxLength(4096);
    note(uiText("手填新值（先生成差异，不直接写入）："));
    layout->addWidget(value);
    auto* values = new QTableWidget(int(fields.size()), 4);
    values->setObjectName("repairValues");
    values->setHorizontalHeaderLabels({uiText("实体 / 字段"), "Key", uiText("原值"), uiText("候选新值")});
    values->setEditTriggers(QAbstractItemView::NoEditTriggers);
    values->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    values->setMaximumHeight(180);
    for (int r = 0; r < fields.size(); ++r) {
        const auto item = fields[r].toObject();
        values->setItem(r, 0, new QTableWidgetItem(item.value("fieldId").toString()));
        values->setItem(r, 1, new QTableWidgetItem(item.value("key").toString()));
        values->setItem(r, 2, new QTableWidgetItem(item.value("value").toString()));
        auto* input = new QLineEdit(item.value("value").toString());
        input->setMaxLength(4096);
        input->setObjectName(QString("repairBatchValue%1").arg(r));
        values->setCellWidget(r, 3, input);
    }
    layout->addWidget(values);
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    auto* source = new QPlainTextEdit;
    source->setObjectName("repairSource");
    source->setReadOnly(true);
    source->setPlainText(QString::fromUtf8(QJsonDocument(context).toJson(QJsonDocument::Indented)));
    tabs->addTab(source, uiText("原始诊断与字段"));
    auto* diff = new QTableWidget(0, 3);
    diff->setObjectName("repairDiff");
    diff->setHorizontalHeaderLabels({uiText("字段"), uiText("原值"), uiText("候选新值")});
    diff->setEditTriggers(QAbstractItemView::NoEditTriggers);
    diff->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    tabs->addTab(diff, uiText("修复差异"));
    auto* generate = new QPushButton(uiText("预览修复差异"));
    generate->setObjectName("repairGenerate");
    generate->setAutoDefault(false);
    layout->addWidget(generate);
    auto* status = note(checked ? uiText("填写候选新值，再预览。取消不会修改草稿。")
                                : (broker_.valid() ? checked.error().code : broker_.problem()),
                        "repairStatus");
    auto* acknowledge = new QCheckBox(uiText("我已阅读剩余警告和未验证事项"));
    acknowledge->setObjectName("repairAcknowledge");
    acknowledge->hide();
    layout->addWidget(acknowledge);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setObjectName("repairClose");
    auto* apply = buttons->addButton(uiText("应用已审阅的修复"), QDialogButtonBox::ActionRole);
    apply->setObjectName("repairApply");
    apply->setEnabled(false);
    apply->setAutoDefault(false);
    layout->addWidget(buttons);
    value->setVisible(!batch);
    values->setVisible(batch);
    generate->setEnabled(checked && broker_.valid());
    connect(acknowledge, &QCheckBox::toggled, this, [=](bool enabled) {
        apply->setEnabled(enabled && !apply->property("proposalId").toString().isEmpty());
    });
    connect(generate, &QPushButton::clicked, this, [=, this] {
        generate->setEnabled(false);
        value->setEnabled(false);
        values->setEnabled(false);
        auto review = [=, this](bool ok, const QString& result) {
            if (!ok) {
                const bool retry = broker_.valid() &&
                                   (result == "NO_CHANGE" || result == "SEMANTIC_REJECTED" ||
                                    result == "REPAIR_NOT_RESOLVED" || result == "INVALID_OP");
                status->setText(uiText("未应用：") + result +
                                (retry ? uiText("。可调整手填值后再预览。") : uiText("。请重新检查并打开修复窗口。")));
                if (retry) {
                    generate->setEnabled(true);
                    value->setEnabled(true);
                    values->setEnabled(true);
                }
                return;
            }
            const auto response = broker_.proposal(result);
            if (response.contains("error")) {
                status->setText(uiText("草稿变化或提案过期，请重新检查。"));
                return;
            }
            const auto proposal = response.value("result").toObject();
            const auto rows = proposal.value("diff").toArray();
            diff->setRowCount(int(rows.size()));
            for (int r = 0; r < rows.size(); ++r) {
                const auto row = rows[r].toObject();
                diff->setItem(r, 0,
                              new QTableWidgetItem(
                                  batch ? QString("#%1 / %2 · %3")
                                              .arg(row.value("entityId").toInt())
                                              .arg(row.value("pairId").toString(), row.value("key").toString())
                                        : row.value("key").toString()));
                diff->setItem(r, 1, new QTableWidgetItem(row.value("before").toString()));
                diff->setItem(r, 2, new QTableWidgetItem(row.value("after").toString()));
            }
            const auto semantic = proposal.value("semantic").toObject();
            tabs->addTab(semanticView(semantic, tabs), uiText("修复前后检查"));
            tabs->setCurrentWidget(diff);
            apply->setProperty("proposalId", result);
            apply->setProperty("diffDigest", proposal.value("diffDigest").toString());
            const bool warnings = semantic.value("acknowledgementRequired").toBool();
            acknowledge->setVisible(warnings);
            apply->setEnabled(!warnings);
            status->setText(
                uiText("候选快照已不再报告所选规则。其他风险和玩法仍需人工判断；审阅差异后再应用。\n") +
                uiText("来源：手填候选值。"));
        };
        QJsonArray replacements;
        if (batch)
            for (int r = 0; r < fields.size(); ++r)
                replacements.append(
                    QJsonObject{{"fieldId", fields[r].toObject().value("fieldId")},
                                {"value", qobject_cast<QLineEdit*>(values->cellWidget(r, 3))->text()}});
        const auto proposed =
            batch ? ai::proposeRepairBatch(broker_, context,
                                           {{"evidenceHash", context.value("evidenceHash")},
                                            {"reason", "User-entered batch replacements"},
                                            {"values", replacements}})
                  : ai::proposeRepair(broker_, context,
                                      {{"findingId", findingId},
                                       {"evidenceHash", context.value("evidenceHash")},
                                       {"reason", "User-entered replacement for selected finding"},
                                       {"value", value->text()}});
        review(!proposed.contains("error"),
               proposed.contains("error")
                   ? proposed.value("error").toObject().value("code").toString()
                   : proposed.value("result").toObject().value("proposalId").toString());
    });
    connect(apply, &QPushButton::clicked, this, [=, this] {
        if (applied_)
            return;
        apply->setEnabled(false);
        const auto result =
            broker_.commitReviewed(apply->property("proposalId").toString(),
                                   apply->property("diffDigest").toString(), acknowledge->isChecked());
        if (result.contains("error")) {
            status->setText(uiText("未应用：") + result.value("error").toObject().value("code").toString());
            return;
        }
        setProperty("repairRecord", result.value("result").toObject().value("repairRecord").toObject());
        if (!batch) {
            accept();
            return;
        }
        applied_ = true;
        acknowledge->setEnabled(false);
        apply->setProperty("proposalId", QString{});
        const auto post = result.value("result").toObject().value("postCheck").toObject();
        setProperty("postCheck", post);
        auto* page = new QWidget;
        auto* postLayout = new QVBoxLayout(page);
        auto* summary = new QLabel;
        summary->setObjectName("repairPostSummary");
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        int reported = 0;
        for (const auto& target : post.value("targets").toArray())
            if (target.toObject().value("postStatus") == "StillReported")
                ++reported;
        summary->setText(
            post.value("status") == "Checked"
                ? uiText("已应用到 r%1；应用后回查：%2 条目标规则仍报告。\n"
                          "以下是已提交版本的诊断；资源快照可能已过期。返回编辑器可 Undo 整批恢复。")
                      .arg(post.value("revision").toString())
                      .arg(reported)
                : uiText("已应用，但应用后回查不可用。返回编辑器后重新检查，或 Undo 整批恢复。"));
        postLayout->addWidget(summary);
        if (post.contains("evidence"))
            postLayout->addWidget(evidenceView(post.value("evidence").toObject(), page));
        tabs->addTab(page, uiText("应用后回查"));
        tabs->setCurrentWidget(page);
        status->setText(uiText("整批修复已经应用。查看回查结果后返回编辑器；关闭此窗口不会撤销，Undo 才会恢复。"));
        buttons->button(QDialogButtonBox::Cancel)->setText(uiText("完成并返回编辑器"));
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] {
        broker_.revoke();
    });
}
RepairDialog::~RepairDialog() {
    broker_.revoke();
}
void RepairDialog::done(int result) { QDialog::done(applied_ ? QDialog::Accepted : result); }
} // namespace gams
