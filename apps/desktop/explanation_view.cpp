#include "ui_language.h"
#include "explanation_view.h"
#include "repair_view.h"
#include "services/ai/explanation.h"
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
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
    auto* local = new QCheckBox(uiText("可选：请本机模型解释选中的问题（最多 16 条）"));
    local->setObjectName("explainLocal");
    layout->addWidget(local);
    auto* controls = new QWidget;
    auto* form = new QFormLayout(controls);
    form->setContentsMargins(0, 0, 0, 0);
    auto* endpoint = new QLineEdit("http://127.0.0.1:1234/v1/chat/completions");
    endpoint->setObjectName("explainEndpoint");
    endpoint->setMaxLength(256);
    auto* model = new QLineEdit;
    model->setObjectName("explainModel");
    model->setMaxLength(128);
    auto* instruction =
        new QLineEdit(uiText("请用简短中文说明这些诊断，并给出需要人工核对的下一步。不要建议自动修改。"));
    instruction->setObjectName("explainInstruction");
    instruction->setMaxLength(4096);
    form->addRow(uiText("服务地址"), endpoint);
    form->addRow(uiText("模型名"), model);
    form->addRow(uiText("问题"), instruction);
    layout->addWidget(controls);
    controls->hide();
    auto* tabs = new QTabWidget;
    tabs->setObjectName("explainTabs");
    auto editor = [&](const QString& name, const QString& title) {
        auto* view = new QPlainTextEdit;
        view->setObjectName(name);
        view->setReadOnly(true);
        tabs->addTab(view, title);
        return view;
    };
    auto* guide = editor("explainGuide", uiText("本地规则说明"));
    auto* modelText = editor("explainModelText", uiText("模型解释 · 未验证"));
    auto* preview = editor("explainRequest", uiText("发送预览"));
    layout->addWidget(tabs, 1);
    auto* info = note("", "explainRequestInfo");
    info->hide();
    auto* share = new QCheckBox(uiText("我同意把预览中的诊断、对应字段和问题发送给此本机服务"));
    share->setObjectName("explainShare");
    share->hide();
    layout->addWidget(share);
    auto* generate = new QPushButton(uiText("生成模型解释"));
    generate->setObjectName("explainGenerate");
    generate->setAutoDefault(false);
    generate->setEnabled(false);
    generate->hide();
    layout->addWidget(generate);
    auto* status =
        note(broker_.valid() ? (guidance.isEmpty() ? uiText("选区没有本地诊断。这不代表已经验证玩法或所有资源。")
                                                   : uiText("默认只显示离线规则说明，不连接模型。双击问题可定位字段。"))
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
    auto config = [=] {
        return ai::LocalConfig{endpoint->text(), model->text(), instruction->text(),
                               ai::LocalTask::ExplainFindings, ids()};
    };
    auto details = [=, this] {
        const int row = findings->currentRow();
        locate->setEnabled(row >= 0);
        repair->setEnabled(row >= 0 && findings->isEnabled());
        batchRepair->setEnabled(ids().size() >= 2 && ids().size() <= 16 && findings->isEnabled());
        if (row < 0) {
            guide->setPlainText(uiText("没有选中问题。没有诊断不等于地图已经通过完整验证。"));
            modelText->setPlainText(uiText("没有模型解释。"));
            return;
        }
        const auto item = guidance[row].toObject(), finding = item.value("finding").toObject();
        guide->setPlainText(uiText("【离线规则说明，不是额外验证】\n\n") + item.value("explanation").toString() +
                            uiText("\n\n下一步人工核对：\n") + item.value("nextCheck").toString() + uiText("\n\n原始诊断：\n") +
                            finding.value("message").toString() +
                            "\n\nFinding ID: " + finding.value("findingId").toString());
        modelText->setPlainText(uiText("此问题没有模型解释。本地规则说明仍可使用。"));
        if (!run_)
            return;
        for (const auto& value : run_->explanation().value("items").toArray()) {
            const auto modelNote = value.toObject();
            if (modelNote.value("finding").toObject().value("findingId") != finding.value("findingId"))
                continue;
            modelText->setPlainText(
                uiText("【模型推测 · 未验证】\n引用匹配只表示找到了这条原始诊断，不证明解释正确。\n\n") +
                modelNote.value("explanation").toString() + uiText("\n\n建议人工核对：\n") +
                modelNote.value("nextCheck").toString() +
                uiText("\n\n原始规则与严重度保持不变。来源及共享内容见发送预览。"));
        }
    };
    auto refresh = [=, this] {
        details();
        if (started_)
            return;
        share->setChecked(false);
        const bool enabled = local->isChecked();
        controls->setVisible(enabled);
        share->setVisible(enabled);
        generate->setVisible(enabled);
        info->setVisible(enabled);
        const auto request = ai::prepareLocalRequest(broker_, config());
        share->setEnabled(enabled && request.problem.isEmpty());
        preview->setPlainText(
            request.problem.isEmpty()
                ? QString::fromUtf8(QJsonDocument::fromJson(request.body).toJson(QJsonDocument::Indented))
                : uiText("选择 1–16 条诊断，并填写本机服务和模型，才能预览要发送的内容。"));
        info->setText(
            request.problem.isEmpty()
                ? uiText("%1 · %2 · %3 "
                          "字节\n只发送选中的诊断及对应字段。本机服务可能保存或转发内容，请使用可信服务。")
                      .arg(request.endpoint, request.model)
                      .arg(request.body.size())
                : request.problem);
        generate->setEnabled(false);
    };
    connect(local, &QCheckBox::toggled, this, refresh);
    connect(endpoint, &QLineEdit::textChanged, this, refresh);
    connect(model, &QLineEdit::textChanged, this, refresh);
    connect(instruction, &QLineEdit::textChanged, this, refresh);
    connect(findings, &QTableWidget::itemSelectionChanged, this, refresh);
    connect(findings, &QTableWidget::currentCellChanged, this, details);
    connect(share, &QCheckBox::toggled, this, [=, this](bool checked) {
        generate->setEnabled(!started_ && local->isChecked() && checked && share->isEnabled());
    });
    connect(generate, &QPushButton::clicked, this, [=, this] {
        if (started_ || !share->isChecked())
            return;
        started_ = true;
        controls->setEnabled(false);
        local->setEnabled(false);
        share->setEnabled(false);
        generate->setEnabled(false);
        findings->setEnabled(false);
        repair->setEnabled(false);
        batchRepair->setEnabled(false);
        status->setText(uiText("正在等待本机模型，最多 60 秒。关闭窗口可取消；已发送的内容无法收回。"));
        run_ = std::make_unique<ai::LocalRun>(broker_, config());
        run_->finished = [=](bool ok, const QString& result) {
            findings->setEnabled(true);
            status->setText(ok ? uiText("解释已收到，均标为未验证；原始诊断、草稿和构建结论没有改变。")
                               : uiText("模型解释失败：") + result + uiText("。离线规则说明仍可使用；重试请重新打开窗口。"));
            details();
            if (ok)
                tabs->setCurrentWidget(modelText);
        };
        run_->start(true);
    });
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
        if (run_)
            run_->cancel();
        broker_.revoke();
    });
    if (!guidance.isEmpty())
        findings->setCurrentCell(0, 0);
    refresh();
}
ExplanationDialog::~ExplanationDialog() {
    if (run_) {
        run_->finished = {};
        run_.reset();
    }
    broker_.revoke();
}
} // namespace gams
