#include "mcp_service_dialog.h"
#include "ui_language.h"
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

namespace gams {
McpServiceDialog::McpServiceDialog(QWidget* parent) : QDialog(parent) {
    setObjectName("mcpServiceDialog");
    setWindowTitle(uiText("MCP 服务"));
    resize(480, 260);
    auto* layout = new QVBoxLayout(this);
    auto* help = new QLabel(uiText("让本机支持 MCP 的 AI 客户端检查已保存的地图、测试预览性能和查阅教程。"));
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* form = new QFormLayout;
    port = new QSpinBox;
    port->setObjectName("mcpPort");
    port->setRange(1,65535);
    QSettings preferences(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    port->setValue(preferences.value("extensions/mcp/port", 38765).toInt());
    form->addRow(uiText("本机端口"), port);
    endpoint = new QLineEdit;
    endpoint->setObjectName("mcpEndpoint");
    endpoint->setReadOnly(true);
    form->addRow(uiText("Streamable HTTP 地址"), endpoint);
    layout->addLayout(form);
    auto* row = new QHBoxLayout;
    start = new QPushButton(uiText("启动服务"));
    start->setObjectName("mcpStart");
    stop = new QPushButton(uiText("停止服务"));
    stop->setObjectName("mcpStop");
    copy = new QPushButton(uiText("复制地址"));
    row->addWidget(start);
    row->addWidget(stop);
    row->addWidget(copy);
    layout->addLayout(row);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(endpoint->text()); });
    status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setObjectName("mcpStatus");
    layout->addWidget(status);
    const QDir dir(QCoreApplication::applicationDirPath());
    const auto worker = dir.filePath("gams_mcp.exe");
    const auto program = dir.filePath("mcp-http/Gams.McpHost.exe");
    auto* stdio = new QPushButton(uiText("复制 stdio 客户端配置"));
    stdio->setObjectName("mcpStdio");
    stdio->setEnabled(QFileInfo(worker).isFile());
    layout->addWidget(stdio);
    connect(stdio, &QPushButton::clicked, this, [worker] {
        QJsonObject entry{{"command", QDir::toNativeSeparators(worker)}, {"args", QJsonArray{}}};
        QJsonObject config{{"mcpServers", QJsonObject{{"gams-map-studio", entry}}}};
        QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(config).toJson()));
    });
    connect(start, &QPushButton::clicked, this, [this, program] {
        stopping = false;
        port->setEnabled(false);
        start->setEnabled(false);
        status->setText(uiText("正在启动…"));
        host.start(program, {QString::number(port->value())});
    });
    connect(&host, &QProcess::readyReadStandardOutput, this, [this] {
        while (host.canReadLine()) {
            const auto url = QString::fromUtf8(host.readLine()).trimmed();
            if (url != QString("http://127.0.0.1:%1/mcp").arg(port->value()) || stopping) continue;
            endpoint->setText(url);
            QSettings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio")
                .setValue("extensions/mcp/port", port->value());
            copy->setEnabled(true);
            stop->setEnabled(true);
            status->setText(uiText("运行中。将地址填入 AI 客户端的 MCP 服务设置。关闭此窗口后服务继续运行。"));
        }
    });
    connect(stop, &QPushButton::clicked, this, [this] {
        stopping = true;
        copy->setEnabled(false);
        stop->setEnabled(false);
        status->setText(uiText("正在停止…"));
        host.closeWriteChannel();
    });
    connect(&host, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) idle(uiText("启动失败：") + host.errorString());
    });
    connect(&host, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exitStatus) {
        if (stopping || (code == 0 && exitStatus == QProcess::NormalExit)) idle(uiText("已停止"));
        else idle(uiText("服务启动或运行失败。请检查端口和 ASP.NET Core 8 运行时。") + "\n" +
                  QString::fromUtf8(host.readAllStandardError()).trimmed().left(320));
    });
    idle(uiText("已停止"));
}

void McpServiceDialog::idle(const QString& message) {
    port->setEnabled(true);
    start->setEnabled(true);
    stop->setEnabled(false);
    endpoint->clear();
    copy->setEnabled(false);
    status->setText(message);
}

McpServiceDialog::~McpServiceDialog() {
    host.disconnect(this);
    if (host.state() == QProcess::NotRunning) return;
    host.closeWriteChannel();
    if (!host.waitForFinished(2000)) { host.kill(); host.waitForFinished(1000); }
}
} // namespace gams
