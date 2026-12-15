#include "diagnostics.h"
#include "ui_language.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QSettings>
#include <QSslConfiguration>
#include <QSysInfo>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QTreeWidget>
#include <mutex>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace gams::diagnostics {
namespace {
std::mutex gpuMutex;
QJsonObject gpu{{"renderer", "unknown"}, {"gpu", "unknown"}, {"vulkan", "0.0.0"}, {"driver", 0}};

QString model(QString value) {
    value = value.simplified();
    static const QRegularExpression allowed(R"(\A[a-zA-Z0-9 ()._+@-]{1,128}\z)");
    return allowed.match(value).hasMatch() ? value : QStringLiteral("unknown");
}

QString build() {
    const auto version = QCoreApplication::applicationVersion();
    return (version.isEmpty() ? QStringLiteral("0.0.0") : version) + (sizeof(void*) == 8 ? " x64" : " x86");
}

QDialog* panel(QWidget* parent, const QString& title) {
    auto* dialog = new QDialog(parent);
    dialog->setWindowTitle(title);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->resize(580, 540);
    return dialog;
}

QLabel* note(QDialog* dialog, const QString& text = {}) {
    auto* label = new QLabel(text, dialog);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QPlainTextEdit* previewBox(QDialog* dialog) {
    auto* preview = new QPlainTextEdit(dialog);
    preview->setObjectName("diagnosticPreview");
    preview->setReadOnly(true);
    preview->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    return preview;
}

QHBoxLayout* localActions(QDialog* dialog, QPlainTextEdit* preview, QLabel* status) {
    auto* row = new QHBoxLayout;
    auto* copy = new QPushButton(uiText("复制报告"), dialog);
    auto* save = new QPushButton(uiText("导出报告…"), dialog);
    row->addWidget(copy);
    row->addWidget(save);
    QObject::connect(copy, &QPushButton::clicked, dialog, [=] {
        QApplication::clipboard()->setText(preview->toPlainText());
        status->setText(uiText("已复制到剪贴板。"));
    });
    QObject::connect(save, &QPushButton::clicked, dialog, [=] {
        const auto path = QFileDialog::getSaveFileName(dialog, uiText("导出报告…"), "GAMS-report.json", "JSON (*.json)");
        if (path.isEmpty()) return;
        if (QFileInfo(path).suffix().compare("json", Qt::CaseInsensitive) != 0) {
            status->setText(uiText("无法保存报告。") + " (*.json)");
            return;
        }
        QSaveFile file(path);
        const auto bytes = preview->toPlainText().toUtf8();
        const bool ok = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
        status->setText(ok ? uiText("已导出报告。") : uiText("无法保存报告。"));
    });
    return row;
}
} // namespace

void recordRenderer(bool ready, const QString& name, quint32 api, quint32 driver) {
    const std::lock_guard guard(gpuMutex);
    gpu = {{"renderer", ready ? "ready" : "failed"}, {"gpu", model(name)},
           {"vulkan", QString("%1.%2.%3").arg((api >> 22) & 127).arg((api >> 12) & 1023).arg(api & 4095)},
           {"driver", qint64(driver)}};
}

QJsonObject systemInfo(QWidget* parent) {
    QJsonObject result;
    {
        const std::lock_guard guard(gpuMutex);
        result = gpu;
    }
    QString cpu;
    qint64 ram = 0;
#ifdef Q_OS_WIN
    cpu = QSettings(R"(HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0)", QSettings::NativeFormat)
              .value("ProcessorNameString").toString();
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) ram = qRound64(double(memory.ullTotalPhys) / 1073741824.0);
#endif
    const auto* screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const auto scale = screen ? screen->devicePixelRatio() : 1.0;
    const auto size = screen ? screen->size() * scale : QSize(0, 0);
    result["cpu"] = model(cpu);
    result["os"] = model(QSysInfo::prettyProductName() + " " + QSysInfo::kernelVersion());
    result["ramGiB"] = ram;
    result["threads"] = qMax(0, QThread::idealThreadCount());
    result["screen"] = QString("%1x%2").arg(size.width()).arg(size.height());
    result["scale"] = qRound(scale * 100);
    result["hz"] = screen ? qRound(screen->refreshRate()) : 0;
    return result;
}

bool safeDescription(const QString& text) {
    static const QRegularExpression priv(
        R"([@\\/]|[0-9]{7}|(?:[0-9]{1,3}\.){3}[0-9]{1,3}|\.(?:map|rmf|jmf|vmf|bsp|wad)\b|https?:|password|token|密码|密钥|[\p{C}\p{Zl}\p{Zp}])",
        QRegularExpression::CaseInsensitiveOption);
    return text.size() <= 240 && !priv.match(QString(text).remove('\n')).hasMatch();
}

QNetworkRequest domesticRequest() {
    QNetworkRequest request(QUrl("https://114.55.10.104/gams/feedback/v1"));
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setCaCertificates(QSslCertificate::fromPath(":/feedback/ca.pem"));
    tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
    tls.setProtocol(QSsl::TlsV1_2OrLater);
    request.setSslConfiguration(tls);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(12000);
    request.setRawHeader("Content-Type", "application/json");
    request.setRawHeader("X-GAMS-Region", "CN");
    return request;
}

void showSystemInfo(QWidget* parent) {
    auto* dialog = panel(parent, uiText("系统信息…"));
    auto* layout = new QVBoxLayout(dialog);
    auto* preview = previewBox(dialog);
    const auto device = systemInfo(parent);
    const QJsonObject info{{"build", build()}, {"device", device}};
    preview->setPlainText(QString::fromUtf8(QJsonDocument(info).toJson()));
    auto* status = note(dialog);
    layout->addWidget(note(dialog, uiText("仅在本机显示。打开地图后可查看 Vulkan 设备、驱动编号和初始化状态。")));
    auto* tabs = new QTabWidget(dialog);
    auto* table = new QTreeWidget(tabs);
    table->setColumnCount(2);
    table->setHeaderHidden(true);
    table->setRootIsDecorated(false);
    table->setAlternatingRowColors(true);
    auto add = [table](QString name, QString value) {
        auto* item = new QTreeWidgetItem(table, {name, value});
        item->setToolTip(1, value.toHtmlEscaped());
    };
    const auto value = [&](const char* key) { return device.value(key).toVariant().toString(); };
    add("GAMS", build());
    add(uiText("操作系统"), value("os"));
    add("CPU", value("cpu"));
    add(uiText("逻辑线程"), value("threads"));
    add(uiText("物理内存"), value("ramGiB") + " GiB");
    add(uiText("显示器"), value("screen") + " · " + value("hz") + " Hz · " + value("scale") + "%");
    const auto state = value("renderer");
    add("Vulkan", state == "ready" ? value("vulkan") :
        state == "failed" ? uiText("初始化失败") : uiText("尚未初始化"));
    if (value("gpu") != "unknown") {
        add("GPU", value("gpu"));
        add(uiText("驱动编号"), value("driver"));
    }
    table->resizeColumnToContents(0);
    tabs->addTab(table, uiText("系统信息"));
    tabs->addTab(preview, "JSON");
    layout->addWidget(tabs, 1);
    layout->addWidget(status);
    auto* row = localActions(dialog, preview, status);
    auto* feedback = new QPushButton(uiText("诊断反馈…"), dialog);
    row->addWidget(feedback);
    layout->addLayout(row);
    QObject::connect(feedback, &QPushButton::clicked, dialog, [=] {
        dialog->accept();
        showReport(parent);
    });
    dialog->open();
}

void showReport(QWidget* parent, const QJsonObject& incident, int category) {
    const bool crashed = !incident.isEmpty();
    auto* dialog = panel(parent, crashed ? uiText("上次意外退出") : uiText("诊断反馈…"));
    auto* layout = new QVBoxLayout(dialog);
    if (crashed)
        layout->addWidget(note(dialog, uiText("上次未正常退出，可能是崩溃、断电或强制关闭。关闭此窗口即丢弃记录。")));
    auto* region = new QComboBox(dialog);
    region->setObjectName("reportRegion");
    region->addItems({uiText("选择所在地区"), uiText("中国大陆"), uiText("其他地区 · GitHub")});
    layout->addWidget(region);
    auto* notice = note(dialog);
    layout->addWidget(notice);
    auto* direct = new QCheckBox(uiText("本次直连服务器（不使用系统代理）"), dialog);
    direct->setObjectName("reportDirect");
    layout->addWidget(direct);
    auto* text = new QPlainTextEdit(dialog);
    text->setObjectName("reportDescription");
    text->setMaximumHeight(85);
    text->setPlaceholderText(uiText("请简述问题（最多 240 字）。请勿填写个人信息、路径、地图名或密钥。"));
    layout->addWidget(text);
    auto* attach = new QCheckBox(uiText("附上当前系统信息"), dialog);
    attach->setObjectName("attachDevice");
    layout->addWidget(attach);
    auto* preview = previewBox(dialog);
    layout->addWidget(preview, 1);
    auto* status = note(dialog);
    layout->addWidget(status);
    auto* row = localActions(dialog, preview, status);
    auto* submit = new QPushButton(dialog);
    submit->setObjectName("submitReport");
    auto* cancel = new QPushButton(uiText("取消"), dialog);
    row->addWidget(cancel);
    row->addWidget(submit);
    layout->addLayout(row);
    for (auto* button : dialog->findChildren<QPushButton*>()) button->setAutoDefault(false);
    QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
    const auto refresh = [=] {
        const auto description = text->toPlainText().trimmed();
        QJsonObject report = incident;
        const QStringList kinds{"compiler", "bug", "idea", "other"};
        report["kind"] = crashed ? QStringLiteral("interruption") : kinds.value(category, "other");
        report["build"] = build();
        report["description"] = description;
        if (attach->isChecked()) report["device"] = systemInfo(parent);
        preview->setPlainText(QString::fromUtf8(QJsonDocument(report).toJson()));
        const int target = region->currentIndex();
        direct->setVisible(target == 1);
        if (target != 1) direct->setChecked(false);
        notice->setText(target == 1 ? uiText("仅点击发送后，将预览内容通过 HTTPS 发送至 114.55.10.104。保留 30 天。")
                        : target == 2 ? uiText("预览内容将进入 GitHub 草稿网址和浏览器历史。提交后公开可见。")
                                      : uiText("请核对下方预览。不会自动发送。"));
        submit->setText(target == 2 ? uiText("打开 GitHub 草稿") : uiText("发送报告"));
        const bool safe = safeDescription(description);
        status->setText(safe ? QString{} : uiText("请缩短描述并移除敏感信息。"));
        submit->setEnabled(target > 0 && safe && (crashed || !description.isEmpty()));
    };
    QObject::connect(region, &QComboBox::currentIndexChanged, dialog, refresh);
    QObject::connect(text, &QPlainTextEdit::textChanged, dialog, refresh);
    QObject::connect(attach, &QCheckBox::toggled, dialog, refresh);
    refresh();
    QObject::connect(submit, &QPushButton::clicked, dialog, [=] {
        const auto body = preview->toPlainText().toUtf8();
        if (region->currentIndex() == 2) {
            QUrl url("https://github.com/Und77c/GoldSrc_AI_Map_Studio/issues/new");
            url.setQuery("title=GAMS%20" + QString(crashed ? "crash" : "feedback") +
                         "&body=" + QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(body))));
            if (QDesktopServices::openUrl(url)) dialog->accept();
            else status->setText(uiText("无法打开 GitHub。请复制报告。"));
            return;
        }
        if (region->currentIndex() != 1) return;
        auto* network = new QNetworkAccessManager(dialog);
        if (direct->isChecked()) network->setProxy(QNetworkProxy::NoProxy);
        const auto request = domesticRequest();
        if (request.sslConfiguration().caCertificates().size() != 1) {
            status->setText(uiText("发送失败。可复制或导出报告，稍后重试。"));
            network->deleteLater();
            return;
        }
        submit->setEnabled(false);
        region->setEnabled(false);
        direct->setEnabled(false);
        attach->setEnabled(false);
        text->setReadOnly(true);
        status->setText(uiText("正在发送…"));
        auto* reply = network->post(request, body);
        reply->setReadBufferSize(4096);
        QTimer::singleShot(15000, reply, &QNetworkReply::abort);
        QObject::connect(reply, &QNetworkReply::finished, dialog, [=] {
            const bool ok = reply->error() == QNetworkReply::NoError &&
                            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 201;
            network->deleteLater();
            if (ok) {
                status->setText(uiText("报告已收到，谢谢！"));
                cancel->setText(uiText("关闭"));
            } else {
                status->setText(uiText("发送失败。可复制或导出报告，稍后重试。"));
                region->setEnabled(true);
                direct->setEnabled(true);
                attach->setEnabled(true);
                text->setReadOnly(false);
                submit->setEnabled(true);
            }
        });
    });
    dialog->open();
}
} // namespace gams::diagnostics
