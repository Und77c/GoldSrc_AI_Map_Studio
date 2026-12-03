#include "ui_language.h"
#include "point_plan_view.h"
#include "inspector_view.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gams {
PointPlanDialog::PointPlanDialog(MapDraft& draft, QWidget* parent, inspector::Inputs inputs)
    : QDialog(parent), session_(draft, std::move(inputs)) {
    setObjectName("pointPlanDialog");
    setWindowTitle(uiText("点实体组合 · 先审阅再整批添加"));
    resize(1080, 780);
    auto* layout = new QVBoxLayout(this);
    auto label = [&](const QString& text) {
        auto* result = new QLabel(text);
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        layout->addWidget(result);
        return result;
    };
    label(uiText("一次准备 1–8 个点实体。名称由前缀和局部名称组成；target 填本表另一行的局部名称，留空则不创建引用。\n"
          "默认离线手填，也可单独授权本机模型生成候选；不创建 brush，资源、碰撞和玩法需另行验证。"));
    auto* prefix = new QLineEdit("gams_group");
    prefix->setObjectName("pointPlanPrefix");
    prefix->setMaxLength(32);
    label(uiText("名称前缀（英文字母、数字、下划线，以字母或下划线开头）："));
    layout->addWidget(prefix);
    auto* local = new QCheckBox(uiText("可选：用本机模型生成组合候选"));
    local->setObjectName("pointPlanLocal");
    layout->addWidget(local);
    auto* settings = new QWidget;
    auto* form = new QFormLayout(settings);
    form->setContentsMargins(0, 0, 0, 0);
    auto* endpoint = new QLineEdit("http://127.0.0.1:1234/v1/chat/completions");
    endpoint->setObjectName("pointPlanEndpoint");
    endpoint->setMaxLength(256);
    auto* model = new QLineEdit;
    model->setObjectName("pointPlanModel");
    model->setMaxLength(128);
    auto* instruction = new QLineEdit(uiText("准备两个点实体：info_target 位于 0 0 0，target 指向位于 128 0 32 的 "
                                      "info_teleport_destination。只提出候选，不声称已实现传送玩法。"));
    instruction->setObjectName("pointPlanInstruction");
    instruction->setMaxLength(4096);
    form->addRow(uiText("本机服务"), endpoint);
    form->addRow(uiText("模型名"), model);
    form->addRow(uiText("需求描述"), instruction);
    layout->addWidget(settings);
    settings->hide();
    points_ = new QTableWidget(0, 5);
    points_->setObjectName("pointPlanRows");
    points_->setHorizontalHeaderLabels(
        {uiText("局部名称"), uiText("点实体类"), uiText("origin 坐标"), uiText("angles（可留空）"), uiText("target 局部名称")});
    points_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    points_->setMaximumHeight(210);
    layout->addWidget(points_);
    addRow();
    auto* rowButtons = new QHBoxLayout;
    layout->addLayout(rowButtons);
    auto* add = new QPushButton(uiText("添加一行"));
    add->setObjectName("pointPlanAdd");
    auto* remove = new QPushButton(uiText("移除当前行"));
    remove->setObjectName("pointPlanRemove");
    rowButtons->addWidget(add);
    rowButtons->addWidget(remove);
    rowButtons->addStretch();
    connect(add, &QPushButton::clicked, this, [this] {
        if (points_->rowCount() < 8)
            addRow();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (points_->rowCount() > 1 && points_->currentRow() >= 0)
            points_->removeRow(points_->currentRow());
    });
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    auto* diff = new QTableWidget(0, 4);
    diff->setObjectName("pointPlanDiff");
    diff->setHorizontalHeaderLabels({uiText("局部名称 / 实体"), uiText("字段"), uiText("原值"), uiText("新增值")});
    diff->setEditTriggers(QAbstractItemView::NoEditTriggers);
    diff->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    tabs->addTab(diff, uiText("新增字段差异"));
    auto* source = new QPlainTextEdit;
    source->setReadOnly(true);
    source->setObjectName("pointPlanSource");
    tabs->addTab(source, uiText("提案详情"));
    auto* request = new QPlainTextEdit;
    request->setReadOnly(true);
    request->setObjectName("pointPlanRequest");
    const int requestTab = tabs->addTab(request, uiText("发送预览"));
    tabs->setTabVisible(requestTab, false);
    auto* share = new QCheckBox(uiText("我同意把发送预览中的任务、前缀及类约束共享给这个本机服务"));
    share->setObjectName("pointPlanShare");
    share->hide();
    layout->addWidget(share);
    auto* requestInfo = label("");
    requestInfo->setObjectName("pointPlanRequestInfo");
    requestInfo->hide();
    auto* status = label(uiText("填写组合内容后预览。预览不会改变草稿，取消不添加实体。"));
    status->setObjectName("pointPlanStatus");
    auto* acknowledge = new QCheckBox(uiText("我已审阅全部新增字段，知晓资源、碰撞和玩法尚未验证"));
    acknowledge->setObjectName("pointPlanAcknowledge");
    acknowledge->setEnabled(false);
    layout->addWidget(acknowledge);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Cancel)->setObjectName("pointPlanClose");
    auto* preview = buttons->addButton(uiText("预览整批新增"), QDialogButtonBox::ActionRole);
    preview->setObjectName("pointPlanPreview");
    auto* apply = buttons->addButton(uiText("应用已审阅的组合"), QDialogButtonBox::ActionRole);
    apply->setObjectName("pointPlanApply");
    apply->setEnabled(false);
    apply->setAutoDefault(false);
    preview->setAutoDefault(false);
    connect(acknowledge, &QCheckBox::toggled, this, [=](bool checked) {
        apply->setEnabled(checked && !apply->property("proposalId").toString().isEmpty());
    });
    auto config = [=] {
        return ai::LocalConfig{
            endpoint->text(), model->text(), instruction->text(), ai::LocalTask::CreatePoints, {}};
    };
    auto refresh = [=, this] {
        share->setChecked(false);
        const bool remote = local->isChecked();
        settings->setVisible(remote);
        share->setVisible(remote);
        requestInfo->setVisible(remote);
        points_->setVisible(!remote);
        add->setVisible(!remote);
        remove->setVisible(!remote);
        tabs->setTabVisible(requestTab, remote);
        if (remote)
            tabs->setCurrentWidget(request);
        else
            tabs->setCurrentWidget(diff);
        const auto prepared = ai::prepareLocalPointRequest(session_, config(), prefix->text());
        share->setEnabled(prepared.problem.isEmpty());
        request->setPlainText(
            prepared.problem.isEmpty()
                ? QString::fromUtf8(QJsonDocument::fromJson(prepared.body).toJson(QJsonDocument::Indented))
                : uiText("请填写有效的本机服务、模型名、任务和前缀。"));
        requestInfo->setText(
            prepared.problem.isEmpty()
                ? QString(
                      uiText("%1 · %2 · %3 "
                      "字节。现有地图字段、名称列表和手填表格不发送。服务可能保存或转发内容，请使用可信服务。"))
                      .arg(prepared.endpoint, prepared.model)
                      .arg(prepared.body.size())
                : prepared.problem);
        preview->setText(remote ? uiText("请求模型组合候选") : uiText("预览整批新增"));
        preview->setEnabled(!remote);
    };
    connect(local, &QCheckBox::toggled, this, refresh);
    for (auto* input : {endpoint, model, instruction, prefix})
        connect(input, &QLineEdit::textChanged, this, refresh);
    connect(share, &QCheckBox::toggled, this,
            [=](bool checked) { preview->setEnabled(local->isChecked() && checked && share->isEnabled()); });
    auto review = [=, this](const Result<QJsonObject>& result) {
        if (!result) {
            status->setText(uiText("未添加：") + result.error().code + " · " + result.error().message);
            return;
        }
        const auto view = result.value();
        source->setPlainText(QString::fromUtf8(QJsonDocument(view).toJson(QJsonDocument::Indented)));
        for (const auto& value : view.value("entities").toArray()) {
            const auto entity = value.toObject();
            for (const auto& fieldValue : entity.value("fields").toArray()) {
                const auto field = fieldValue.toObject();
                const int row = diff->rowCount();
                diff->insertRow(row);
                const QStringList cells{QString("%1 / #%2")
                                            .arg(entity.value("localId").toString())
                                            .arg(entity.value("entityId").toInt()),
                                        field.value("key").toString(), uiText("（不存在）"),
                                        field.value("after").toString()};
                for (int c = 0; c < cells.size(); ++c)
                    diff->setItem(row, c, new QTableWidgetItem(cells[c]));
            }
        }
        tabs->addTab(evidenceView(view.value("candidateChecks").toObject(), tabs), uiText("候选检查（未应用）"));
        local->setEnabled(false);
        settings->setEnabled(false);
        share->setEnabled(false);
        points_->setEnabled(false);
        prefix->setEnabled(false);
        add->setEnabled(false);
        remove->setEnabled(false);
        preview->setEnabled(false);
        apply->setProperty("proposalId", view.value("proposalId").toString());
        apply->setProperty("diffDigest", view.value("diffDigest").toString());
        acknowledge->setEnabled(true);
        status->setText(uiText("候选结构检查通过。请审阅全部新增字段，再确认添加。\n") +
                        (view.value("evidenceKind") == "local_model_point_plan"
                             ? uiText("模型理由（未验证）：") + view.value("reason").toString()
                             : uiText("来源：手填组合。")));
    };
    connect(preview, &QPushButton::clicked, this, [=, this] {
        if (local->isChecked()) {
            if (!share->isChecked() || !share->isEnabled())
                return;
            local->setEnabled(false);
            settings->setEnabled(false);
            prefix->setEnabled(false);
            share->setEnabled(false);
            preview->setEnabled(false);
            status->setText(uiText("正在等待本机模型，最多 60 秒。取消终止等待；已经发送的内容无法收回。"));
            run_ = std::make_unique<ai::LocalRun>(session_, config(), prefix->text());
            run_->finished = [=, this](bool ok, const QString& message) {
                if (!ok) {
                    status->setText(uiText("未添加：") + message + uiText("。请重新打开组合窗口。"));
                    return;
                }
                review(run_->pointProposal());
                tabs->setCurrentWidget(diff);
            };
            run_->start(true);
            return;
        }
        QJsonArray entities;
        for (int r = 0; r < points_->rowCount(); ++r) {
            auto text = [&](int c) { return points_->item(r, c)->text(); };
            QJsonArray fields{
                QJsonObject{{"key", "classname"},
                            {"value", qobject_cast<QComboBox*>(points_->cellWidget(r, 1))->currentText()}},
                QJsonObject{{"key", "origin"}, {"value", text(2)}}};
            if (!text(3).isEmpty())
                fields.append(QJsonObject{{"key", "angles"}, {"value", text(3)}});
            QJsonArray links;
            if (!text(4).isEmpty())
                links.append(QJsonObject{{"key", "target"}, {"to", text(4)}});
            entities.append(QJsonObject{{"localId", text(0)}, {"fields", fields}, {"links", links}});
        }
        const auto result = session_.propose({{"prefix", prefix->text()},
                                              {"reason", "User-entered point entity group"},
                                              {"entities", entities}});
        review(result);
    });
    connect(apply, &QPushButton::clicked, this, [=, this] {
        if (applied_)
            return;
        apply->setEnabled(false);
        const auto result =
            session_.commitReviewed(apply->property("proposalId").toString(),
                                    apply->property("diffDigest").toString(), acknowledge->isChecked());
        if (!result) {
            status->setText(uiText("未添加：") + result.error().code + uiText("。请重新打开组合窗口。"));
            return;
        }
        applied_ = true;
        for (const auto& id : result.value().value("entityIds").toArray())
            createdEntities.append(id.toInt());
        apply->setProperty("proposalId", QString{});
        acknowledge->setEnabled(false);
        const auto post = result.value().value("postCheck").toObject();
        setProperty("postCheck", post);
        auto* page = new QWidget;
        auto* postLayout = new QVBoxLayout(page);
        auto* summary = new QLabel(
            post.value("status") == "Checked"
                ? uiText("已整批添加到 r%1；以下为实际提交版本的检查。返回编辑器后可一次 Undo 撤销全部新增。")
                      .arg(post.value("revision").toString())
                : uiText("已整批添加，但回查不可用。返回编辑器重新检查或 Undo。"));
        summary->setWordWrap(true);
        summary->setTextFormat(Qt::PlainText);
        postLayout->addWidget(summary);
        if (post.contains("evidence"))
            postLayout->addWidget(evidenceView(post.value("evidence").toObject(), page));
        tabs->addTab(page, uiText("应用后回查"));
        tabs->setCurrentWidget(page);
        status->setText(uiText("组合已经添加到内存草稿。关闭此窗口不会撤销；原 MAP 文件未覆盖。"));
        buttons->button(QDialogButtonBox::Cancel)->setText(uiText("完成并返回编辑器"));
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] {
        if (run_)
            run_->cancel();
        session_.revoke();
    });
    refresh();
}
void PointPlanDialog::addRow() {
    const int row = points_->rowCount();
    points_->insertRow(row);
    for (int c : {0, 2, 3, 4})
        points_->setItem(row, c,
                         new QTableWidgetItem(c == 0   ? QString("point%1").arg(row + 1)
                                              : c == 2 ? "0 0 0"
                                                       : ""));
    auto* cls = new QComboBox;
    cls->addItems(session_.pointClasses());
    cls->setCurrentText("info_target");
    points_->setCellWidget(row, 1, cls);
    points_->setCurrentCell(row, 0);
}
PointPlanDialog::~PointPlanDialog() {
    if (run_) {
        run_->finished = {};
        run_.reset();
    }
    session_.revoke();
}
void PointPlanDialog::done(int result) { QDialog::done(applied_ ? QDialog::Accepted : result); }
} // namespace gams
