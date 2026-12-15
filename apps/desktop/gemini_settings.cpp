#include "gemini_settings.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace gams {
GeminiSession& GeminiSession::current() {
    static GeminiSession session;
    return session;
}

void GeminiSession::send(TutorModel& transport, const TutorRequest& request,
                         std::function<void(TutorReply)> done) const {
    if (!enabled() || !request.gemini) return done({});
    transport.send(request, std::move(done), key);
}

GeminiSettings::GeminiSettings(QNetworkAccessManager* transport) : QGroupBox("Google Gemini") {
    setObjectName("geminiSettings");
    probe = new TutorModel(this, transport);
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(12);
    enabled = new QCheckBox(uiText("启用 AI 助手"));
    enabled->setObjectName("geminiEnabled");
    layout->addWidget(enabled);
    auto* form = new QFormLayout;
    form->addRow(uiText("模型名称"), new QLabel(TutorRequest::geminiModel()));
    input = new QLineEdit;
    input->setObjectName("geminiKey");
    input->setEchoMode(QLineEdit::Password);
    input->setMaxLength(256);
    input->setClearButtonEnabled(true);
    input->setInputMethodHints(Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText);
    input->setPlaceholderText(uiText("粘贴 Google AI Studio 密钥"));
    form->addRow("API Key", input);
    layout->addLayout(form);
    auto note = [&](const QString& text) {
        auto* label = new QLabel(text);
        label->setWordWrap(true);
        label->setTextFormat(Qt::PlainText);
        layout->addWidget(label);
        return label;
    };
    note(uiText("密钥仅在本次运行中使用，所有地图窗口共享。取消勾选并应用即可清除。"));
    note(uiText("测试会向 Google 发送一条固定示例，可能消耗配额。不会附上地图或日志。"));
    check = new QPushButton(uiText("测试连接"));
    check->setObjectName("testGemini");
    check->setAutoDefault(false);
    layout->addWidget(check,0,Qt::AlignLeft);
    status = note({});
    status->setObjectName("geminiStatus");
    reuse = GeminiSession::current().enabled();
    enabled->setChecked(reuse);
    connect(enabled,&QCheckBox::toggled,this,[this](bool on) {
        if (!on) input->clear();
        resetTest();
    });
    connect(input,&QLineEdit::textChanged,this,[this] { resetTest(); });
    connect(check,&QPushButton::clicked,this,[this] { test(); });
    resetTest();
}

void GeminiSettings::resetTest() {
    probe->cancel();
    verified = false;
    const bool on = enabled->isChecked();
    input->setEnabled(on);
    check->setEnabled(on && (reuse || !input->text().trimmed().isEmpty()));
    if (!on) status->setText(uiText("关闭后仅显示地图助手。"));
    else if (reuse && input->text().isEmpty()) status->setText(uiText("本次运行已启用。留空沿用当前密钥。"));
    else status->setText(uiText("测试成功后，点「应用」或「确定」启用。"));
}

void GeminiSettings::test() {
    auto& session = GeminiSession::current();
    const QByteArray key = reuse && input->text().isEmpty() ? session.key : input->text().trimmed().toUtf8();
    static const QRegularExpression token("^[a-zA-Z0-9_.-]{20,255}$");
    if (!token.match(QString::fromUtf8(key)).hasMatch()) {
        status->setText(uiText("请检查 API 密钥。"));
        return;
    }
    verified = false;
    check->setEnabled(false);
    status->setText(uiText("正在测试连接…"));
    TutorRequest request{11434, TutorRequest::geminiModel(), "What does target mean?",
                         {"target identifies the destination by its targetname."}};
    request.gemini = true;
    probe->send(request,[this](const TutorReply& reply) {
        check->setEnabled(true);
        verified = !reply.explanation.isEmpty();
        if (verified) status->setText(uiText("连接成功。点「应用」或「确定」启用 AI 助手。"));
        else if (reply.httpStatus == 429) status->setText(uiText("请求过多或配额不足，请稍后再试。"));
        else if (reply.httpStatus == 400 || reply.httpStatus == 401 || reply.httpStatus == 403)
            status->setText(uiText("请检查密钥、模型权限和服务地区。"));
        else if (reply.httpStatus == 200) status->setText(uiText("已连接，但回复格式未通过检查。"));
        else status->setText(uiText("连接失败，请检查网络后重试。"));
    },key);
}

bool GeminiSettings::ready() {
    if (!enabled->isChecked()) return true;
    if (probe->busy()) return false;
    if (verified || (reuse && input->text().isEmpty() && GeminiSession::current().enabled())) return true;
    status->setText(uiText("请先测试连接，或取消勾选以保持离线。"));
    return false;
}

void GeminiSettings::apply() {
    if (!ready()) return;
    auto& session = GeminiSession::current();
    QByteArray next;
    if (enabled->isChecked())
        next = reuse && input->text().isEmpty() ? session.key : input->text().trimmed().toUtf8();
    if (next != session.key) {
        session.key = next;
        emit session.changed();
    }
    reuse = session.enabled();
    input->clear();
    resetTest();
}
} // namespace gams
