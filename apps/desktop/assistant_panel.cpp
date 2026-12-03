#include <QCheckBox>
#include "ui_language.h"
#include "assistant_panel.h"
#include "services/ai/https_profile.h"
#include <QJsonArray>
#include <QComboBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QLineEdit>
#include <QJsonDocument>
#include <algorithm>
#include "mcp_service_dialog.h"
#include "tutorial_library.h"

#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QToolButton>
#include <QVBoxLayout>

namespace gams {
namespace {
class ChatInput final : public QPlainTextEdit {
  public:
    std::function<void()> submit;
    void keyPressEvent(QKeyEvent* event) override {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            !(event->modifiers() & ~Qt::KeypadModifier)) {
            if (!event->isAutoRepeat())
                submit();
            event->accept();
            return;
        }
        QPlainTextEdit::keyPressEvent(event);
    }
};
} // namespace

AssistantPanel::AssistantPanel(std::function<QString()> mapSummary, std::function<void()> review,
                               QWidget* parent, std::function<TutorialMapContext()> tutorialContext)
    : QWidget(parent), mapSummary_(std::move(mapSummary)), tutorialContext_(std::move(tutorialContext)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 6, 10, 10);
    layout->setSpacing(8);
    auto* header = new QHBoxLayout;
    title_ = new QLabel;
    title_->setTextFormat(Qt::PlainText);
    title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto bold = title_->font();
    bold.setBold(true);
    title_->setFont(bold);
    header->addWidget(title_, 1);
    auto* mcp = new QToolButton;
    mcp->setObjectName("assistantMcpService");
    mcp->setText(uiText("MCP 服务"));
    connect(mcp, &QToolButton::clicked, this, &AssistantPanel::showMcpService);
    header->addWidget(mcp);
    auto* tutorials = new QToolButton;
    tutorials->setObjectName("assistantTutorials");
    tutorials->setText(uiText("教程目录"));
    connect(tutorials, &QToolButton::clicked, this, [this] {
        if (!tutorials_) {
            tutorials_ = new TutorialLibrary(this);
            tutorials_->setAttribute(Qt::WA_DeleteOnClose);
        }
        tutorials_->show();
        tutorials_->raise();
        tutorials_->activateWindow();
    });
    header->addWidget(tutorials);
    auto* history = new QToolButton;
    history->setObjectName("assistantHistory");
    history->setText(uiText("历史"));
    history->setToolTip(uiText("本次打开编辑器的对话"));
    history->setAutoRaise(true);
    history_ = new QMenu(history);
    history->setMenu(history_);
    history->setPopupMode(QToolButton::InstantPopup);
    connect(history_, &QMenu::aboutToShow, this, [this] {
        history_->clear();
        for (qsizetype i = chats_.size(); i-- > 0;) {
            auto* item = history_->addAction(chats_[i].title.left(40).replace('&', "&&"));
            item->setCheckable(true);
            item->setChecked(i == active_);
            connect(item, &QAction::triggered, this, [this, i] { openChat(i); });
        }
    });
    header->addWidget(history);
    auto* fresh = new QToolButton;
    fresh->setObjectName("assistantNewChat");
    fresh->setText("＋");
    fresh->setAccessibleName(uiText("新建对话"));
    fresh->setToolTip(uiText("新建对话"));
    fresh->setAutoRaise(true);
    header->addWidget(fresh);
    layout->addLayout(header);

    pages_ = new QStackedWidget;
    auto* welcome = new QWidget;
    auto* start = new QVBoxLayout(welcome);
    start->setContentsMargins(0, 0, 0, 0);
    for (auto& entry : recent_) {
        entry = new QPushButton;
        entry->setFlat(true);
        entry->setStyleSheet("text-align: left; padding: 4px;");
        start->addWidget(entry);
        connect(entry, &QPushButton::clicked, this, [this, entry] {
            openChat(entry->property("chatIndex").toLongLong());
        });
    }
    start->addStretch();
    auto* heading = new QLabel(uiText("想了解这张地图？"));
    heading->setFont(bold);
    start->addWidget(heading, 0, Qt::AlignHCenter);
    for (const auto& question : {uiText("查看地图概况"), uiText("查看当前选区"), uiText("根据教程制定制图方案")}) {
        auto* prompt = new QPushButton(question);
        prompt->setFlat(true);
        start->addWidget(prompt, 0, Qt::AlignHCenter);
        connect(prompt, &QPushButton::clicked, this, [this, prompt] {
            const auto draft = input_->toPlainText();
            send(prompt->text());
            input_->setPlainText(draft);
        });
    }
    start->addStretch();
    pages_->addWidget(welcome);
    transcript_ = new QTextBrowser;
    transcript_->setFrameShape(QFrame::NoFrame);
    transcript_->setObjectName("assistantTranscript");
    transcript_->setAccessibleName(uiText("聊天记录"));
    transcript_->setStyleSheet("QTextBrowser { background: palette(window); }");
    transcript_->document()->setDocumentMargin(6);
    pages_->addWidget(transcript_);
    layout->addWidget(pages_, 1);

    context_ = new QLabel;
    context_->setTextFormat(Qt::PlainText);
    context_->setWordWrap(true);
    layout->addWidget(context_);
    apply_ = new QPushButton(uiText("应用到草稿"));
    apply_->setObjectName("assistantBuildApply");
    layout->addWidget(apply_);
    connect(apply_, &QPushButton::clicked, this, [this] {
        auto& chat = chats_[active_];
        auto apply = std::move(chat.apply);
        chat.apply = {};
        if (!apply) return;
        const auto status = apply();
        chat.turns.last().reply += "\n" + status;
        renderTurns();
    });
    auto* composer = new QFrame;
    composer->setObjectName("assistantComposer");
    composer->setStyleSheet("QFrame#assistantComposer { background: palette(base); "
                            "border: 1px solid palette(mid); border-radius: 9px; }");
    auto* box = new QVBoxLayout(composer);
    box->setContentsMargins(8, 7, 8, 7);
    auto* input = new ChatInput;
    input_ = input;
    input->setObjectName("assistantInput");
    input->setAccessibleName(uiText("对话输入框"));
    input->setPlaceholderText(uiText("询问地图概况或当前选区…"));
    input->setToolTip(uiText("Enter 发送，Shift+Enter 换行"));
    input->setFrameShape(QFrame::NoFrame);
    input->setTabChangesFocus(true);
    input->setFixedHeight(input->fontMetrics().lineSpacing() * 3 + 10);
    input->submit = [this] { send(input_->toPlainText()); };
    box->addWidget(input);
    models_ = new QComboBox;
    models_->setObjectName("assistantModelPicker");
    models_->setAccessibleName(uiText("对话模型"));
    models_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    box->addWidget(models_);
    directBuild_ = new QCheckBox(uiText("生成后直接应用到草稿"));
    directBuild_->setObjectName("assistantDirectBuild");
    directBuild_->setToolTip(uiText("开启后，当前对话中通过校验的构建会立即应用。Ctrl+Z 可撤销整次构建。"));
    box->addWidget(directBuild_);
    connect(models_, &QComboBox::activated, this, &AssistantPanel::chooseModel);
    auto* actions = new QHBoxLayout;
    modelButton_ = new QPushButton;
    modelButton_->setObjectName("assistantProvider");
    actions->addWidget(modelButton_);
    connect(modelButton_, &QPushButton::clicked, this, &AssistantPanel::configureModel);
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    settings.setFallbacksEnabled(false);
    profileId_ = settings.value("ai/chatProfile").toString();
    if (profileId_ == ai::chatGptProfile) {
        provider_.emplace();
        provider_->service = ai::ModelService::ChatGptAccount;
        provider_->model = "ChatGPT";
    } else if (!profileId_.isEmpty()) {
        const auto profile = ai::loadHttpsProfile(settings, profileId_);
        if (profile) provider_ = profile.value();
    }
    cancel_ = new QPushButton(uiText("停止"));
    cancel_->setObjectName("assistantStop");
    connect(cancel_, &QPushButton::clicked, this, [this] { if (accountRun_) accountRun_->cancel(); else if (run_) run_->cancel(); });
    actions->addWidget(cancel_);
    auto* suggest = new QPushButton(uiText("实体建议…"));
    suggest->setFlat(true);
    suggest->setObjectName("editorSuggest");
    connect(suggest, &QPushButton::clicked, this, std::move(review));
    actions->addWidget(suggest);
    actions->addStretch();
    submit_ = new QToolButton;
    submit_->setObjectName("assistantSend");
    submit_->setText("↑");
    submit_->setToolTip(uiText("发送 (Enter)"));
    submit_->setAccessibleName(uiText("发送"));
    connect(input, &QPlainTextEdit::textChanged, this, &AssistantPanel::updateControls);
    connect(submit_, &QToolButton::clicked, this, input->submit);
    actions->addWidget(submit_);
    box->addLayout(actions);
    layout->addWidget(composer);
    auto newChat = [this] {
        if (active_ < 0 || !chats_[active_].turns.isEmpty() || !input_->toPlainText().isEmpty()) {
            chats_.append(Chat{uiText("新对话"), {}, {}});
            openChat(chats_.size() - 1);
        }
        input_->setFocus();
    };
    connect(fresh, &QToolButton::clicked, this, newChat);
    newChat();
    setSelection({});
}

void AssistantPanel::showMcpService() {
    if (!mcpService_) mcpService_ = new McpServiceDialog(this);
    mcpService_->show();
    mcpService_->raise();
    mcpService_->activateWindow();
}

void AssistantPanel::setSelection(const QString& info) {
    selection_ = info;
    context_->setText(uiText("选区 · ") + (info.isEmpty() ? uiText("未选择") : info.section('\n', 0, 0)));
    context_->setToolTip(info);
}

void AssistantPanel::openChat(qsizetype index) {
    if (active_ >= 0)
        chats_[active_].draft = input_->toPlainText();
    active_ = index;
    const auto& chat = chats_[index];
    qsizetype previous = chats_.size();
    for (auto* entry : recent_) {
        do {
            --previous;
        } while (previous >= 0 && (previous == index || chats_[previous].turns.isEmpty()));
        entry->setVisible(previous >= 0);
        if (previous >= 0) {
            const auto& label = chats_[previous].title;
            entry->setText(entry->fontMetrics().elidedText(label, Qt::ElideRight, 200).replace('&', "&&"));
            entry->setToolTip(label);
            entry->setProperty("chatIndex", previous);
        }
    }
    title_->setText(chat.title);
    title_->setToolTip(chat.title);
    input_->setPlainText(chat.draft);
    populateModels();
    renderTurns();
    input_->setFocus();
}
void AssistantPanel::renderTurns() {
    const auto& chat = chats_[active_];
    transcript_->clear();
    for (const auto& turn : chat.turns)
        appendTurn(turn);
    pages_->setCurrentIndex(chat.turns.isEmpty() ? 0 : 1);
    updateControls();
}

void AssistantPanel::appendTurn(const Turn& turn) {
    const auto escape = [](const QString& message) {
        return message.toHtmlEscaped().replace('\n', "<br>");
    };
    const auto background = palette().color(QPalette::Base).name();
    const auto foreground = palette().color(QPalette::Text).name();
    transcript_->append("<table width='100%' cellspacing='0' cellpadding='8' bgcolor='" + background +
                        "'><tr><td style='color:" + foreground + uiText("'><b>你</b><br>") +
                        escape(turn.question) + uiText("</td></tr></table>"
                        "<p style='margin-top:12px; margin-bottom:12px'><b>地图助手</b><br>") +
                        escape(turn.reply) + "</p>");
    auto* scroll = transcript_->verticalScrollBar();
    scroll->setValue(scroll->maximum());
}

void AssistantPanel::send(const QString& message) {
    const QString question = message.trimmed();
    if (question.isEmpty())
        return;
    if (provider_) {
        if (runningChat_ < 0) sendToModel(question);
        return;
    }
    QString reply;
    const auto matches = [&](const QString& chinese, const QString& english) {
        return question.contains(chinese) || question.contains(english, Qt::CaseInsensitive);
    };
    if (question.startsWith(uiText("查看当前选区")) || question == "/selection" ||
        question.compare("selection", Qt::CaseInsensitive) == 0 || question == "选区")
        reply = selection_.isEmpty() ? uiText("当前没有选中对象。请在视图中点选一个实体或固体。") : selection_;
    else if (question == uiText("查看地图概况") || question == "概况" || question == "地图统计" ||
             question.compare("overview", Qt::CaseInsensitive) == 0 || question == "/map" ||
             (matches("多少", "how many") && (matches("实体", "entities") || matches("固体", "solids"))))
        reply = mapSummary_();
    else {
        const auto topic = question == uiText("根据教程制定制图方案") ? QStringLiteral("create map") : question;
        reply = TutorialLibrary::answer(topic, tutorialContext_ ? tutorialContext_() : TutorialMapContext{});
        if (reply.isEmpty() && (matches("选区", "selection") || matches("选中", "selected")))
            reply = selection_.isEmpty() ? uiText("当前没有选中对象。请在视图中点选一个实体或固体。") : selection_;
        if (reply.isEmpty() && (matches("概况", "overview") || matches("地图统计", "map statistics")))
            reply = mapSummary_();
        if (reply.isEmpty())
            reply = uiText("可查询地图和选区，也可在教程目录中搜索主题。");
    }
    recordTurn({question, reply});
}
void AssistantPanel::recordTurn(Turn turn) {
    auto& chat = chats_[active_];
    chat.apply = {};
    if (chat.turns.isEmpty()) {
        chat.title = turn.question.simplified().left(40);
        title_->setText(chat.title);
        title_->setToolTip(chat.title);
    }
    chat.turns.append(std::move(turn));
    pages_->setCurrentIndex(1);
    appendTurn(chat.turns.last());
    input_->clear();
    updateControls();
    input_->setFocus();
}
void AssistantPanel::configureModel() {
    if (!configureAssistantProvider(this, provider_, profileId_)) return;
    ++providerSession_;
    for (auto& chat : chats_) { chat.apply = {}; chat.selectedModel.clear(); }
    modelListRun_.reset();
    modelChoices_ = {};
    modelListError_.clear();
    modelListRequested_ = false;
    loadingModels_ = false;
    populateModels();
    if (provider_ && provider_->service == ai::ModelService::ChatGptAccount) loadAccountModels();
    updateControls();
    input_->setFocus();
}
void AssistantPanel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (provider_ && provider_->service == ai::ModelService::ChatGptAccount && !modelListRequested_)
        loadAccountModels();
}
void AssistantPanel::populateModels() {
    models_->clear();
    models_->setVisible(bool(provider_));
    if (!provider_ || active_ < 0) return;
    const bool account = provider_->service == ai::ModelService::ChatGptAccount;
    models_->addItem(account ? uiText("模型 · 账号默认") : uiText("模型 · %1").arg(provider_->model), QString{});
    for (const auto& choice : modelChoices_) {
        const auto row = choice.toObject();
        models_->addItem(row.value("displayName").toString(), row.value("model").toString());
        models_->setItemData(models_->count() - 1, row.value("model").toString(), Qt::ToolTipRole);
    }
    const auto& selected = chats_[active_].selectedModel;
    int index = models_->findData(selected);
    if (index < 0) {
        index = models_->count();
        models_->addItem(selected, selected);
    }
    models_->setCurrentIndex(index);
    if (!account) models_->addItem(uiText("输入模型 ID…"));
    else if (!modelListError_.isEmpty()) models_->addItem(uiText("列表读取失败，点击重试"));
    else models_->addItem(loadingModels_
                          ? uiText("正在读取模型列表…") : uiText("刷新模型列表…"));
    models_->setToolTip(modelListError_.isEmpty() ? uiText("选择当前对话下一条消息使用的模型") : modelListError_);
}
void AssistantPanel::loadAccountModels() {
    modelListRequested_ = true;
    loadingModels_ = true;
    modelListError_.clear();
    modelListRun_ = std::make_unique<ai::ChatGptRun>();
    populateModels();
    modelListRun_->finished = [this](bool ok, const QString& error, QJsonObject reply) {
        loadingModels_ = false;
        if (ok) modelChoices_ = reply.value("models").toArray();
        else modelListError_ = error == "CHATGPT_LOGIN_REQUIRED" ? uiText("请先登录 ChatGPT") : error;
        populateModels();
    };
    modelListRun_->start(ai::ChatGptRun::Mode::Models);
}
void AssistantPanel::chooseModel(int index) {
    if (!provider_ || active_ < 0 || index < 0 || runningChat_ >= 0) return;
    const auto data = models_->itemData(index);
    if (data.isValid()) {
        chats_[active_].selectedModel = data.toString();
    } else if (provider_->service == ai::ModelService::ChatGptAccount) {
        if (!loadingModels_) loadAccountModels();
    } else {
        bool accepted = false;
        auto config = *provider_;
        const auto current = chats_[active_].selectedModel;
        config.model = QInputDialog::getText(this, uiText("对话模型"), uiText("服务商提供的模型 ID"),
            QLineEdit::Normal, current.isEmpty() ? config.model : current, &accepted).trimmed();
        if (accepted && !ai::prepareConnectionTest(config).problem.isEmpty()) {
            QMessageBox::information(this, uiText("对话模型"), uiText("模型 ID 须为 1 至 128 个字符，且不能含空格。"));
        } else if (accepted) {
            chats_[active_].selectedModel = config.model == provider_->model ? QString{} : config.model;
            if (models_->findData(config.model) < 0 && !chats_[active_].selectedModel.isEmpty())
                modelChoices_.append(QJsonObject{{"model", config.model}, {"displayName", config.model}});
        }
    }
    populateModels();
    input_->setFocus();
}
void AssistantPanel::updateControls() {
    const bool busy = runningChat_ >= 0;
    modelButton_->setText(!provider_ ? uiText("连接 AI…") : provider_->service == ai::ModelService::ChatGptAccount ? QStringLiteral("ChatGPT") : uiText("接口设置"));
    modelButton_->setToolTip(provider_ && provider_->service == ai::ModelService::ChatGptAccount ? uiText("ChatGPT 账号设置") : provider_ ? provider_->endpoint : uiText("当前使用本地查询。选择 OpenAI、DeepSeek 或自定义接口。"));
    input_->setPlaceholderText(provider_ ? uiText("提问，或描述想构建的地图…") : uiText("本地查询，或点击「连接 AI…」"));
    directBuild_->setVisible(provider_.has_value());
    directBuild_->setEnabled(!busy);
    modelButton_->setEnabled(!busy);
    models_->setEnabled(!busy);
    cancel_->setVisible(busy && runningChat_ == active_);
    submit_->setEnabled(!busy && !input_->toPlainText().trimmed().isEmpty());
    apply_->setVisible(active_ >= 0 && bool(chats_[active_].apply));
    apply_->setEnabled(active_ >= 0 && bool(chats_[active_].apply));
}
void AssistantPanel::sendToModel(const QString& question) {
    auto config = *provider_;
    const auto selectedModel = chats_[active_].selectedModel;
    if (!selectedModel.isEmpty()) config.model = selectedModel;
    config.instruction = question;
    const auto c = buildContext ? buildContext() : AssistantBuildContext{};
    auto geometry = c.geometry();
    const auto document = c.draft ? c.draft->documentId() : QUuid{};
    const auto revision = c.draft ? c.draft->revision() : 0;
    QJsonArray recent;
    const auto& turns = chats_[active_].turns;
    for (qsizetype i = std::max(qsizetype(0), turns.size() - 6); i < turns.size(); ++i) {
        if (turns[i].providerSession == providerSession_)
            recent.append(QJsonObject{{"question", turns[i].question.left(2048)}, {"reply", turns[i].reply.left(4096)}});
    }
    auto input = geometry;
    input.insert("mapSummary", mapSummary_().left(2048));
    input.insert("selectionSummary", selection_.left(2048));
    input.insert("recentTurns", recent);
    const bool account = config.service == ai::ModelService::ChatGptAccount;
    ai::LocalRequest request;
    if (account) {
        run_.reset();
        accountRun_ = std::make_unique<ai::ChatGptRun>();
        request = ai::prepareAssistantRequest(config, input);
    } else {
        accountRun_.reset();
        run_ = std::make_unique<ai::LocalRun>(config, input);
        request = run_->request();
    }
    if (!request.problem.isEmpty()) {
        recordTurn({question, uiText("请检查模型配置和消息长度。") + " " + request.problem});
        return;
    }
    const auto index = active_;
    runningChat_ = index;
    recordTurn({question, uiText("等待模型回复…")});
    auto finish = [this, index, geometry, document, revision, account, direct = directBuild_->isChecked()](bool ok, const QString& code, const QJsonObject& output) {
        runningChat_ = -1;
        auto& chat = chats_[index];
        auto& turn = chat.turns.last();
        auto current = [this, document, revision, geometry] {
            const auto now = buildContext ? buildContext() : AssistantBuildContext{};
            return now.draft && now.draft->documentId() == document && now.draft->revision() == revision &&
                   now.geometry() == geometry;
        };
        if (!ok) {
            if (code == "CANCELLED") turn.reply = uiText("已停止请求。");
            else if (code == "CHATGPT_NETWORK_ERROR" || (code == "TIMEOUT" && account))
                turn.reply = uiText("未收到 ChatGPT 的完整回复。请检查网络或 Windows 系统代理，然后重新发送。草稿尚未更改。");
            else if (code == "CHATGPT_LOGIN_REQUIRED") turn.reply = uiText("请点输入框下的 ChatGPT，在连接设置中重新登录。");
            else if (code == "CODEX_NOT_FOUND") turn.reply = uiText("请安装官方 Codex CLI 或 Codex 桌面版，然后重新发送。");
            else if (code == "API_ACCESS_DENIED") turn.reply = account
                ? uiText("ChatGPT 拒绝了请求。请检查账号登录状态及所选模型的使用权限。")
                : uiText("服务拒绝访问，请检查 API Key 和模型权限。");
            else if (code == "API_RATE_LIMITED") turn.reply = uiText("服务限流或额度不足，请检查账户额度后重试。");
            else turn.reply = uiText("请求失败，可调整设置后重新发送。") + " " + code;
        } else {
            if (output.value("action") != "explain" && !current()) {
                turn.reply = uiText("请确认已打开草稿且选区未变，再重新发送构建要求。");
            } else {
                const auto plan = previewAssistantBuild(buildContext ? buildContext() : AssistantBuildContext{}, output);
                if (!plan) turn.reply = plan.error().message;
                else {
                    turn.providerSession = providerSession_;
                    turn.reply = plan.value().description;
                    if (plan.value().apply) {
                        auto applyToDraft = [this, current, apply = plan.value().apply] {
                            if (!current()) return uiText("草稿、纹理或选区已变，请重新生成。");
                            const auto result = apply(*buildContext().draft);
                            if (!result) return result.error().message;
                            if (draftChanged) draftChanged();
                            return uiText("已应用到草稿。可用 Ctrl+Z 撤销。");
                        };
                        if (direct && active_ == index) {
                            turn.reply += "\n" + applyToDraft();
                        } else {
                            turn.reply += "\n" + uiText("待应用到草稿。");
                            chat.apply = std::move(applyToDraft);
                        }
                    }
                }
            }
        }
        if (active_ == index) renderTurns();
        else updateControls();
    };
    if (account) {
        accountRun_->progress = [this, index](ai::ChatGptRun::Progress stage, int attempts) {
            if (runningChat_ != index) return;
            auto& reply = chats_[index].turns.last().reply;
            switch (stage) {
            case ai::ChatGptRun::Progress::StartingSession: reply = uiText("账号已就绪，正在创建模型会话…"); break;
            case ai::ChatGptRun::Progress::AwaitingModel: reply = uiText("已提交给 Codex，等待模型回复…"); break;
            case ai::ChatGptRun::Progress::Retrying: reply = uiText("暂未收到完整回复，Codex 正在第 %1 次重试…").arg(attempts); break;
            }
            if (active_ == index) renderTurns();
        };
        accountRun_->finished = finish;
        const auto messages = QJsonDocument::fromJson(request.body).object().value("messages").toArray();
        accountRun_->start(ai::ChatGptRun::Mode::Chat, messages, selectedModel);
    } else {
        run_->finished = [this, finish](bool ok, const QString& code) { finish(ok, code, run_->buildProposal()); };
        run_->start(true);
    }
}
} // namespace gams
