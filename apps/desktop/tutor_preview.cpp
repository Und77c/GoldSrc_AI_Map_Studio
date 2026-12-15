#include "tutor_request.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

namespace gams {
bool previewTutorRequest(QWidget* parent, TutorRequest& request, const QString& optionalStep) {
    QDialog preview(parent);
    preview.setObjectName("tutorPreview");
    preview.setWindowTitle(uiText("资料与请求预览"));
    preview.resize(640, 540);
    auto* layout = new QVBoxLayout(&preview);
    bool canSend = false;
#ifdef GAMS_LOCAL_TUTOR_MODEL
    canSend = !request.gemini;
#endif
#ifdef GAMS_GEMINI_ASSISTANT
    canSend = canSend || request.gemini;
#endif
    auto* notice = new QLabel(!canSend ? uiText("离线预览。本版本不会连接模型或发送请求。")
        : request.gemini ? uiText("将向 Google 发送下方问题和编号资料。请先移除私密内容。")
                         : uiText("请检查问题和引用中是否含有隐私信息。仅使用你信任的本机服务。"));
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto* form = new QFormLayout;
    auto* question = new QLineEdit(request.question);
    question->setMaxLength(512);
    question->setObjectName("tutorQuestion");
    form->addRow(uiText("本次问题"), question);
    auto* number = new QSpinBox;
    number->setRange(1024, 65535);
    number->setValue(request.port);
    auto* name = new QLineEdit(request.model);
    name->setObjectName("tutorModelName");
    name->setMaxLength(128);
    name->setPlaceholderText(uiText("输入本机已安装的模型名"));
    if (canSend && !request.gemini) {
        form->addRow(uiText("本机端口"), number);
        form->addRow(uiText("模型名称"), name);
    } else {
        number->setParent(&preview);
        number->hide();
        name->setParent(&preview);
        name->hide();
        if (request.gemini) form->addRow(uiText("模型名称"),new QLabel(request.model));
        else name->setText("offline-preview");
    }
    auto* target = new QLabel;
    target->setTextFormat(Qt::PlainText);
    target->setWordWrap(true);
    form->addRow(uiText("目标地址"), target);
    layout->addLayout(form);
    auto* step = new QCheckBox(uiText("附上课程和进度") + " · " + optionalStep);
    step->setObjectName("tutorShareStep");
    step->setVisible(!optionalStep.isEmpty() && request.courses.isEmpty());
    layout->addWidget(step);
    auto* tabs = new QTabWidget;
    auto* sources = new QPlainTextEdit;
    sources->setReadOnly(true);
    auto* payload = new QPlainTextEdit;
    payload->setObjectName("tutorPayload");
    payload->setReadOnly(true);
    tabs->addTab(sources, uiText("编号资料"));
    tabs->addTab(payload, uiText("完整请求"));
    layout->addWidget(tabs, 1);
    auto* scope = new QLabel;
    scope->setWordWrap(true);
    layout->addWidget(scope);
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Cancel);
    QPushButton* send = nullptr;
    if (canSend) {
        send = actions->addButton(uiText("仅发送这一次"), QDialogButtonBox::AcceptRole);
        send->setObjectName("tutorApprove");
        send->setAutoDefault(false);
        send->setDefault(false);
        actions->button(QDialogButtonBox::Cancel)->setDefault(true);
        QObject::connect(send, &QPushButton::clicked, &preview, &QDialog::accept);
    }
    layout->addWidget(actions);
    const auto refs = request.references;
    auto update = [&] {
        request.question = question->text().trimmed();
        request.references = refs;
        if (step->isChecked() && !optionalStep.isEmpty() && request.courses.isEmpty())
            request.references.append(optionalStep);
        request.port = number->value();
        request.model = name->text().trimmed();
        target->setText(request.url().toString());
        QStringList list;
        for (qsizetype i = 0; i < request.references.size(); ++i)
            list << "[" + QString::number(i + 1) + "]  " + request.references.at(i);
        sources->setPlainText(list.join("\n\n"));
        const auto body = request.body();
        payload->setPlainText(QString::fromUtf8(body));
        scope->setText(uiText("%1 字节。不会自动附上地图、日志、截图或历史对话。").arg(body.size()));
        if (!send) return;
        send->setEnabled(request.valid());
        if (!request.model.isEmpty() && !request.valid())
            scope->setText(uiText("请检查问题、模型名和资料长度，移除路径或密钥。"));
    };
    QObject::connect(question, &QLineEdit::textChanged, &preview, update);
    QObject::connect(name, &QLineEdit::textChanged, &preview, update);
    QObject::connect(number, &QSpinBox::valueChanged, &preview, update);
    QObject::connect(step, &QCheckBox::toggled, &preview, update);
    QObject::connect(actions, &QDialogButtonBox::rejected, &preview, &QDialog::reject);
    update();
    return preview.exec() == QDialog::Accepted && canSend && request.valid();
}
} // namespace gams
