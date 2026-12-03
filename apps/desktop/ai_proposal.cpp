#include "ui_language.h"
#include "ai_proposal.h"
#include "inspector_view.h"
#include "services/ai/https_profile.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QUuid>
#include <QVBoxLayout>

namespace gams {
namespace {
QString connectionFailure(const QString& code) {
    if (code == "API_ACCESS_DENIED")
        return uiText("服务拒绝访问，请检查 API Key 和模型权限。");
    if (code == "HTTP_404")
        return uiText("服务找不到接口或模型，请检查完整地址和模型 ID。");
    if (code == "HTTP_400" || code == "HTTP_422")
        return uiText("服务拒绝测试请求，请检查模型 ID 和 Chat Completions 参数支持。");
    if (code == "API_RATE_LIMITED")
        return uiText("服务限流或额度不足，请检查账户额度后重试。");
    if (code == "TLS_HANDSHAKE_FAILED")
        return uiText("HTTPS 验证失败，请检查地址和服务端证书。");
    if (code == "TIMEOUT")
        return uiText("等待模型回复超时，可重新测试。");
    if (code == "PROVIDER_UNAVAILABLE")
        return uiText("无法连接服务，请检查地址、端口和网络。");
    if (code == "INVALID_TEST_RESPONSE" || code == "PROTOCOL_ERROR")
        return uiText("已连接到服务，但模型未返回预期的 JSON 回复。");
    return uiText("连接测试失败（") + code + "）。";
}
} // namespace
AiProposalDialog::AiProposalDialog(MapDraft& draft, const QList<int>& selection, QWidget* parent,
                                   inspector::Inputs inspectionInputs)
    : QDialog(parent), broker_(draft, selection, 120000, std::move(inspectionInputs)) {
    setObjectName("aiProposalDialog");
    setWindowTitle(uiText("AI 建议 · 审阅后应用"));
    resize(980, 760);
    auto* layout = new QVBoxLayout(this);
    auto label = [&](const QString& text) {
        auto* widget = new QLabel(text);
        widget->setTextFormat(Qt::PlainText);
        widget->setWordWrap(true);
        layout->addWidget(widget);
        return widget;
    };
    auto* explanation = label("");
    label(uiText("草稿 r%1 · 已选 %2 个实体 · 本次审阅会话有效期为 2 分钟")
              .arg(draft.revision())
              .arg(selection.size()));
    auto* provider = new QComboBox;
    auto* preferences = new QSettings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS",
                                      "CompilerStudio", this);
    preferences->setFallbacksEnabled(false);
    provider->setObjectName("aiProvider");
    provider->addItems({uiText("离线演示（默认）"), uiText("本机模型（回环 HTTP）"), uiText("AI 接口（OpenAI 兼容 HTTPS）")});
    layout->addWidget(provider);
    auto* localPanel = new QWidget;
    auto* form = new QFormLayout(localPanel);
    form->setContentsMargins(0, 0, 0, 0);
    auto* profiles = new QComboBox;
    profiles->setObjectName("aiProfiles");
    auto* profileName = new QLineEdit;
    profileName->setObjectName("aiProfileName");
    profileName->setMaxLength(64);
    profileName->setPlaceholderText(uiText("例如：工作账号"));
    form->addRow(uiText("配置列表"), profiles);
    form->addRow(uiText("配置名称"), profileName);
    auto* endpoint = new QLineEdit("http://127.0.0.1:1234/v1/chat/completions");
    endpoint->setObjectName("aiEndpoint");
    endpoint->setMaxLength(256);
    auto* apiEndpoint = new QLineEdit;
    apiEndpoint->setObjectName("aiApiEndpoint");
    apiEndpoint->setPlaceholderText("https://api.openai.com/v1/chat/completions");
    apiEndpoint->setMaxLength(512);
    auto* apiKey = new QLineEdit;
    apiKey->setObjectName("aiApiKey");
    apiKey->setEchoMode(QLineEdit::Password);
    apiKey->setMaxLength(4096);
    apiKey->setPlaceholderText(uiText("填写此服务的 API Key"));
    auto* model = new QLineEdit;
    model->setObjectName("aiModel");
    model->setMaxLength(128);
    model->setPlaceholderText(uiText("填写服务商提供的模型 ID"));
    auto* instruction = new QPlainTextEdit;
    instruction->setObjectName("aiInstruction");
    instruction->setPlaceholderText(uiText("描述要改哪个字段，例如「把选中实体的 origin 向上移动 8 个单位」"));
    instruction->setMaximumHeight(72);
    form->addRow(uiText("本机服务地址"), endpoint);
    form->addRow(uiText("完整接口地址"), apiEndpoint);
    form->addRow("API Key", apiKey);
    form->addRow(uiText("模型 ID"), model);
    auto* testRow = new QWidget;
    auto* testLayout = new QHBoxLayout(testRow);
    testLayout->setContentsMargins(0, 0, 0, 0);
    auto* testConnection = new QPushButton(uiText("测试连接"));
    testConnection->setObjectName("aiTestConnection");
    testConnection->setAutoDefault(false);
    testConnection->setToolTip(uiText("向所填模型发送一条固定测试消息，可能消耗少量 API 额度。"));
    auto* saveConfig = new QPushButton(uiText("保存配置"));
    saveConfig->setObjectName("aiSaveConfig");
    saveConfig->setAutoDefault(false);
    saveConfig->setToolTip(uiText("连接测试成功后，可为当前 Windows 用户保存地址、模型和 API Key。"));
    auto* clearConfig = new QPushButton(uiText("清除配置"));
    clearConfig->setObjectName("aiClearConfig");
    clearConfig->setAutoDefault(false);
    clearConfig->setEnabled(false);
    auto* testResult = new QLabel;
    testResult->setObjectName("aiConnectionResult");
    testResult->setTextFormat(Qt::PlainText);
    testResult->setWordWrap(true);
    testLayout->addWidget(testConnection);
    testLayout->addWidget(saveConfig);
    testLayout->addWidget(clearConfig);
    testLayout->addWidget(testResult, 1);
    form->addRow("", testRow);
    form->addRow(uiText("任务"), instruction);
    layout->addWidget(localPanel);
    localPanel->hide();
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs, 1);
    auto* context = new QPlainTextEdit;
    context->setObjectName("aiContext");
    context->setReadOnly(true);
    context->setPlainText(QString::fromUtf8(QJsonDocument(broker_.context()).toJson(QJsonDocument::Indented)));
    tabs->addTab(context, uiText("选中字段"));
    tabs->addTab(evidenceView(broker_.sharedEvidence(), tabs), uiText("本地检查"));
    auto* requestPreview = new QPlainTextEdit;
    requestPreview->setObjectName("aiRequest");
    requestPreview->setReadOnly(true);
    const int requestTab = tabs->addTab(requestPreview, uiText("请求预览"));
    tabs->setTabVisible(requestTab, false);
    auto* diff = new QTableWidget;
    diff->setObjectName("aiDiff");
    diff->setColumnCount(4);
    diff->setHorizontalHeaderLabels({uiText("实体 / 字段"), uiText("键名"), uiText("原值"), uiText("建议值")});
    diff->setEditTriggers(QAbstractItemView::NoEditTriggers);
    diff->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    tabs->addTab(diff, uiText("建议改动"));
    auto* inputs = new QHBoxLayout;
    auto* delta = new QDoubleSpinBox;
    delta->setObjectName("aiDeltaZ");
    delta->setRange(-1024, 1024);
    delta->setDecimals(3);
    delta->setValue(8);
    auto* deltaLabel = new QLabel(uiText("沿 Z 轴移动 origin（地图单位）"));
    inputs->addWidget(deltaLabel);
    inputs->addWidget(delta);
    auto* generate = new QPushButton;
    generate->setObjectName("aiGenerate");
    inputs->addWidget(generate);
    layout->addLayout(inputs);
    auto* share = new QCheckBox;
    share->setObjectName("aiShare");
    share->hide();
    layout->addWidget(share);
    auto* requestInfo = label("");
    requestInfo->setObjectName("aiRequestInfo");
    requestInfo->hide();
    auto* status = label(broker_.valid() ? uiText("请先核对选中字段，再生成建议。") : broker_.problem());
    status->setObjectName("aiStatus");
    auto* reason = label("");
    reason->setObjectName("aiReason");
    reason->hide();
    auto* acknowledge = new QCheckBox(uiText("我已审阅建议检查中的警告及未验证项"));
    acknowledge->setObjectName("aiAcknowledge");
    acknowledge->hide();
    layout->addWidget(acknowledge);
    auto* buttons = new QDialogButtonBox;
    auto* apply = buttons->addButton(uiText("将已审阅的改动应用到草稿"), QDialogButtonBox::ActionRole);
    apply->setObjectName("aiApply");
    apply->setEnabled(false);
    auto* cancel = buttons->addButton(uiText("取消"), QDialogButtonBox::RejectRole);
    cancel->setObjectName("aiCancel");
    cancel->setDefault(true);
    apply->setAutoDefault(false);
    generate->setAutoDefault(false);
    layout->addWidget(buttons);
    generate->setEnabled(broker_.valid());
    auto config = [=] {
        ai::LocalConfig cfg{endpoint->text(), model->text(), instruction->toPlainText()};
        if (provider->currentIndex() == 2) {
            cfg.service = ai::ModelService::HttpsApi;
            cfg.endpoint = apiEndpoint->text();
            cfg.apiKey = apiKey->text();
        }
        return cfg;
    };
    auto resetConnectionTest = [=, this] {
        connectionTest_.reset();
        saveConfig->setEnabled(false);
        const bool api = provider->currentIndex() == 2;
        form->setRowVisible(testRow, api);
        testConnection->setEnabled(api && ai::prepareConnectionTest(config()).problem.isEmpty());
        testResult->setText(uiText("仅发送固定测试消息，可能消耗少量 API 额度。"));
    };
    connect(provider, &QComboBox::currentIndexChanged, this, resetConnectionTest);
    connect(apiEndpoint, &QLineEdit::textChanged, this, resetConnectionTest);
    connect(model, &QLineEdit::textChanged, this, resetConnectionTest);
    connect(apiKey, &QLineEdit::textChanged, this, resetConnectionTest);
    resetConnectionTest();
    connect(testConnection, &QPushButton::clicked, this, [=, this] {
        testConnection->setEnabled(false);
        saveConfig->setEnabled(false);
        testResult->setText(uiText("正在等待模型回复（最多 30 秒）…"));
        connectionTest_ = std::make_unique<ai::LocalRun>(config());
        connectionTest_->finished = [=](bool ok, const QString& result) {
            testResult->setText(ok ? uiText("连接成功，可保存配置供下次使用。") : connectionFailure(result));
            testConnection->setEnabled(true);
            saveConfig->setEnabled(ok);
        };
        connectionTest_->start(true, 30000);
    });
    auto refresh = [=, this] {
        const bool api = provider->currentIndex() == 2;
        const bool online = provider->currentIndex() != 0;
        localPanel->setVisible(online);
        form->setRowVisible(profiles, api);
        form->setRowVisible(profileName, api);
        form->setRowVisible(endpoint, !api);
        form->setRowVisible(apiEndpoint, api);
        form->setRowVisible(apiKey, api);
        delta->setVisible(!online);
        deltaLabel->setVisible(!online);
        share->setVisible(online);
        share->setText(api ? uiText("我同意向上述 HTTPS 服务发送预览内容，并使用所填 API Key 认证")
                           : uiText("我同意将预览内容发送到上述本机服务"));
        share->setChecked(false);
        requestInfo->setVisible(online);
        tabs->setTabVisible(requestTab, online);
        generate->setText(online ? uiText("发送请求并生成建议") : uiText("生成离线建议"));
        explanation->setText(
            online ? uiText("发送前请核对服务地址和「请求预览」。服务将收到选中字段、本地检查结果和任务。")
                   : uiText("离线演示只调整实体的高度。请选择含一个 origin "
                     "字段的实体，或切换到模型接口来修改其他现有字段。"));
        generate->setEnabled(broker_.valid() && !online);
        if (!online)
            return;
        const auto request = ai::prepareLocalRequest(broker_, config());
        share->setEnabled(request.problem.isEmpty());
        requestPreview->setPlainText(
            request.problem.isEmpty()
                ? QString::fromUtf8(QJsonDocument::fromJson(request.body).toJson(QJsonDocument::Indented))
                : uiText("填写有效的服务地址、模型 ID 和任务后即可预览。HTTPS 接口还需填写 API Key。"));
        requestInfo->setText(
            request.problem.isEmpty()
                ? QString("%1 · %2 · %3 bytes · SHA256 %4")
                      .arg(request.endpoint, request.model)
                      .arg(request.body.size())
                      .arg(QString::fromLatin1(
                          QCryptographicHash::hash(request.body, QCryptographicHash::Sha256).toHex()))
            : request.problem == "INVALID_HTTPS_ENDPOINT" ? uiText("请填写以 /chat/completions 结尾的完整 HTTPS 地址。")
            : request.problem == "INVALID_API_KEY"        ? uiText("请填写服务商提供的 API Key。")
            : request.problem == "INVALID_MODEL_OR_TASK"
                ? uiText("请检查模型 ID（最多 128 字符）和任务（最多 4096 字符）。")
                : request.problem);
    };
    auto populateProfiles = [=](const QString& selected, bool fallback) {
        const QSignalBlocker block(profiles);
        profiles->clear();
        profiles->addItem(uiText("新建配置…"), QString{});
        for (const auto& item : ai::httpsProfiles(*preferences))
            profiles->addItem(item.name, item.id);
        const int index = profiles->findData(selected);
        const int defaultIndex = fallback && profiles->count() > 1 ? 1 : 0;
        profiles->setCurrentIndex(index > 0 ? index : defaultIndex);
    };
    auto loadSelection = [=] {
        const auto id = profiles->currentData().toString();
        ai::LocalConfig fields;
        QString message;
        if (!id.isEmpty()) {
            const auto saved = ai::loadHttpsProfile(*preferences, id);
            if (saved) {
                fields = saved.value();
                message = uiText("已填入所选配置。");
            } else {
                message = saved.error().message;
            }
        }
        {
            const QSignalBlocker blockUrl(apiEndpoint), blockModel(model), blockKey(apiKey);
            apiEndpoint->setText(fields.endpoint);
            model->setText(fields.model);
            apiKey->setText(fields.apiKey);
        }
        const auto newName = profiles->count() == 1 ? uiText("默认配置") : QString{};
        profileName->setText(id.isEmpty() ? newName : profiles->currentText());
        resetConnectionTest();
        clearConfig->setEnabled(!id.isEmpty());
        refresh();
        if (!message.isEmpty())
            testResult->setText(message);
    };
    auto rememberSelection = [=] {
        const auto id = profiles->currentData().toString();
        if (!id.isEmpty() && preferences->value(ai::activeProfileKey).toString() != id) {
            preferences->setValue(ai::activeProfileKey, id);
            preferences->sync();
        }
    };
    connect(profiles, &QComboBox::currentIndexChanged, this, [=] {
        loadSelection();
        rememberSelection();
    });
    connect(saveConfig, &QPushButton::clicked, this, [=] {
        auto id = profiles->currentData().toString();
        if (id.isEmpty())
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto saved = ai::saveHttpsProfile(*preferences, config(), id, profileName->text());
        if (!saved) {
            testResult->setText(saved.error().message);
            profileName->setFocus();
            return;
        }
        populateProfiles(id, false);
        loadSelection();
        rememberSelection();
        testResult->setText(uiText("配置已保存，可从配置列表切换。"));
    });
    connect(clearConfig, &QPushButton::clicked, this, [=, this] {
        const auto id = profiles->currentData().toString();
        QMessageBox confirm(QMessageBox::Question, uiText("清除配置"),
                            uiText("删除「%1」的接口地址、模型 ID 和 API Key？").arg(profiles->currentText()),
                            QMessageBox::NoButton, this);
        confirm.setTextFormat(Qt::PlainText);
        auto* remove = confirm.addButton(uiText("确认清除"), QMessageBox::DestructiveRole);
        auto* keep = confirm.addButton(uiText("取消"), QMessageBox::RejectRole);
        confirm.setDefaultButton(keep);
        confirm.setEscapeButton(keep);
        confirm.exec();
        if (confirm.clickedButton() != remove)
            return;
        const auto cleared = ai::clearHttpsProfile(*preferences, id);
        if (!cleared) {
            testResult->setText(cleared.error().message);
            return;
        }
        populateProfiles({}, false);
        loadSelection();
        testResult->setText(uiText("已清除所选配置。"));
    });
    connect(provider, &QComboBox::currentIndexChanged, this, [=] {
        if (provider->currentIndex() == 2) {
            populateProfiles(preferences->value(ai::activeProfileKey).toString(), true);
            loadSelection();
        } else {
            apiKey->clear();
            refresh();
        }
        if (provider->currentIndex() != 0)
            tabs->setCurrentIndex(requestTab);
    });
    connect(apiEndpoint, &QLineEdit::textChanged, this, [=] {
        apiKey->clear();
        refresh();
    });
    connect(apiKey, &QLineEdit::textChanged, this, refresh);
    connect(endpoint, &QLineEdit::textChanged, this, refresh);
    connect(model, &QLineEdit::textChanged, this, refresh);
    connect(instruction, &QPlainTextEdit::textChanged, this, refresh);
    refresh();
    if (!ai::httpsProfiles(*preferences).isEmpty())
        provider->setCurrentIndex(2);
    connect(share, &QCheckBox::toggled, this, [=, this](bool checked) {
        generate->setEnabled(broker_.valid() && (provider->currentIndex() == 0 || checked));
    });
    connect(acknowledge, &QCheckBox::toggled, this, [apply](bool checked) {
        apply->setEnabled(!apply->property("proposalId").toString().isEmpty() && checked);
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] {
        connectionTest_.reset();
        if (run_)
            run_->cancel();
        if (localRun_)
            localRun_->cancel();
        broker_.revoke();
    });
    connect(generate, &QPushButton::clicked, this, [=, this] {
        const bool online = provider->currentIndex() != 0;
        if (!online && delta->value() == 0) {
            status->setText(uiText("请输入非零高度偏移。"));
            return;
        }
        generate->setEnabled(false);
        resetConnectionTest();
        delta->setEnabled(false);
        provider->setEnabled(false);
        localPanel->setEnabled(false);
        share->setEnabled(false);
        status->setText(online ? uiText("正在等待模型返回建议（最多 60 秒），可随时取消。")
                               : uiText("正在生成离线建议，可随时取消。"));
        auto onFinished = [=, this](bool ok, const QString& result) {
            if (!ok) {
                QString hint = uiText("请检查任务和服务配置后重新打开窗口。");
                if (result == "API_ACCESS_DENIED")
                    hint = uiText("请检查 API Key 和模型访问权限。");
                else if (result == "API_RATE_LIMITED")
                    hint = uiText("请检查服务额度或稍后重试。");
                else if (result == "TLS_HANDSHAKE_FAILED")
                    hint = uiText("HTTPS 验证失败，请检查服务地址和服务端证书。");
                status->setText(uiText("草稿未修改（") + result + "）。" + hint);
                apply->setEnabled(false);
                return;
            }
            const auto response = broker_.proposal(result);
            if (response.contains("error")) {
                status->setText(uiText("建议已过期或草稿已更改，请重新打开窗口生成建议。"));
                return;
            }
            const auto proposal = response.value("result").toObject();
            reason->setText(uiText("建议理由（未验证）：") + proposal.value("reason").toString());
            reason->show();
            const auto fields = proposal.value("diff").toArray();
            diff->setRowCount(int(fields.size()));
            for (int row = 0; row < fields.size(); ++row) {
                const auto field = fields[row].toObject();
                const QStringList values{QString("#%1 / %2")
                                             .arg(field.value("entityId").toInt())
                                             .arg(field.value("pairId").toString()),
                                         field.value("key").toString(), field.value("before").toString(),
                                         field.value("after").toString()};
                for (int col = 0; col < values.size(); ++col)
                    diff->setItem(row, col, new QTableWidgetItem(values[col]));
            }
            apply->setProperty("proposalId", result);
            apply->setProperty("diffDigest", proposal.value("diffDigest").toString());
            const auto semantic = proposal.value("semantic").toObject();
            tabs->addTab(semanticView(semantic, tabs), uiText("建议检查"));
            const bool requiresAcknowledgement = semantic.value("acknowledgementRequired").toBool();
            acknowledge->setVisible(requiresAcknowledgement);
            apply->setEnabled(!requiresAcknowledgement);
            tabs->setCurrentWidget(diff);
            status->setText(
                uiText("请逐项核对原值与建议值，并查看「建议检查」。资产检查使用已有快照，玩法效果需另行验证。"));
        };
        if (online) {
            localRun_ = std::make_unique<ai::LocalRun>(broker_, config());
            localRun_->finished = onFinished;
            localRun_->start(share->isChecked());
        } else {
            run_ = std::make_unique<ai::OfflineRun>(broker_, ai::offlinePython(), ai::offlineScript());
            run_->finished = onFinished;
            run_->start(delta->value());
        }
    });
    connect(apply, &QPushButton::clicked, this, [=, this] {
        apply->setEnabled(false);
        const auto result =
            broker_.commitReviewed(apply->property("proposalId").toString(),
                                   apply->property("diffDigest").toString(), acknowledge->isChecked());
        if (result.contains("error")) {
            status->setText(uiText("草稿未修改（") + result.value("error").toObject().value("code").toString() +
                            uiText("）。请重新打开窗口生成建议。"));
            return;
        }
        accept();
    });
}
AiProposalDialog::~AiProposalDialog() {
    if (localRun_) {
        localRun_->finished = {};
        localRun_.reset();
    }
    if (run_) {
        run_->finished = {};
        run_.reset();
    }
    broker_.revoke();
}
} // namespace gams
