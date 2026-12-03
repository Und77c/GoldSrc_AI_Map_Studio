#include "preview.h"
#include "core/bsp_core/scene.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUuid>
#include <QVersionNumber>
#include <QtEndian>

namespace gams {
namespace {
constexpr int frameLimit = 1024 * 1024;
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString hash(const QByteArray& b) {
    return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex());
}
QJsonArray capabilities() { return {"bsp_scene_v1", "static_lightmap", "hull_slice", "hull_shell_v1", "kz_motion_v1"}; }
bool sendFrame(QTcpSocket* socket, const QJsonObject& o) {
    auto b = QJsonDocument(o).toJson(QJsonDocument::Compact);
    if (b.size() > frameLimit) return false;
    char header[4];
    qToBigEndian(quint32(b.size()), header);
    socket->write(header, 4);
    socket->write(b);
    return true;
}
void discard(const QString& file) {
    QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QFile::remove(file);
}
} // namespace
PreviewSession::PreviewSession(QObject* parent) : QObject(parent) {
    connect(&server, &QTcpServer::newConnection, this, &PreviewSession::accept);
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) {
        stop(stopping ? "Preview closed"
                      : QString("DISCONNECTED: viewer exited (%1, %2). Reconnect to reopen snapshot.")
                            .arg(code)
                            .arg(how == QProcess::CrashExit ? "crash" : "window closed"));
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            stop(process.errorString());
    });
    clock.setInterval(1000);
    connect(&clock, &QTimer::timeout, this, [this] {
        if (activity.elapsed() > (opening.isEmpty() ? 15000 : 120000)) {
            stop("DISCONNECTED: preview timed out");
            return;
        }
        if (authenticated && pingId.isEmpty() && opening.isEmpty())
            pingId = request("ping");
    });
}
PreviewSession::~PreviewSession() {
    status = {};
    observed = {};
    if (process.state() != QProcess::NotRunning) {
        shutdown();
        if (!process.waitForFinished(800)) {
            process.kill();
            process.waitForFinished(2000);
        }
    }
    releaseFiles();
}
void PreviewSession::tell(QString s) {
    if (status)
        status(std::move(s));
}
void PreviewSession::releaseFiles() {
    for (const auto& path : std::as_const(leases))
        discard(path);
    leases.clear();
}
void PreviewSession::prune() {
    for (auto it = leases.begin(); it != leases.end();) {
        if (it.key() != desired && it.key() != active && !pending.contains(it.key())) {
            discard(it.value());
            it = leases.erase(it);
        } else
            ++it;
    }
}
void PreviewSession::stop(QString why) {
    clock.stop();
    server.close();
    authenticated = false;
    if (peer) {
        disconnect(peer, nullptr, this, nullptr);
        peer->abort();
        peer->deleteLater();
        peer = nullptr;
    }
    pending.clear();
    opening.clear();
    closing.clear();
    pingId.clear();
    active.clear();
    loading = {};
    loadingBytes.clear();
    if (process.state() != QProcess::NotRunning) {
        process.kill();
    } else
        releaseFiles();
    tell(why);
}
Result<bool> PreviewSession::launch(const QString& godot, bool headless) {
    if (process.state() != QProcess::NotRunning)
        return Error{"BUSY", "Preview process is running", {}};
    if (!QFileInfo(godot).isFile() || !root.isValid())
        return Error{"PREVIEW_CONFIG", "Choose a Godot 4 executable", godot};
    if (!server.listen(QHostAddress::LocalHost, 0))
        return Error{"IPC_LISTEN", server.errorString(), {}};
    session = uuid();
    nonce = uuid();
    eventSeq = 0;
    stopping = false;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GAMS_PREVIEW_PORT", QString::number(server.serverPort()));
    env.insert("GAMS_PREVIEW_NONCE", nonce);
    env.insert("GAMS_PREVIEW_ROOT", QDir::fromNativeSeparators(root.path()));
    process.setProcessEnvironment(env);
    QStringList args;
    if (headless)
        args << "--headless";
    args << "--path" << QCoreApplication::applicationDirPath() + "/godot_preview";
    // Logs and engine user data are independent of input assets.
    args << "--log-file" << root.filePath("viewer.log");
    process.start(godot, args);
    activity.start();
    clock.start();
    tell("Launching Godot");
    return true;
}
void PreviewSession::accept() {
    while (server.hasPendingConnections()) {
        auto* s = server.nextPendingConnection();
        s->setReadBufferSize(frameLimit + 4);
        connect(s, &QTcpSocket::readyRead, this, [this, s] { receive(s); });
        connect(s, &QTcpSocket::disconnected, this, [this, s] {
            if (peer == s && !stopping)
                stop("DISCONNECTED: connection closed");
            s->deleteLater();
        });
        QTimer::singleShot(4000, s, [this, s] {
            if (peer != s)
                s->abort();
        });
        receive(s);
    }
}
void PreviewSession::receive(QTcpSocket* s) {
    while (s->bytesAvailable() >= 4) {
        auto prefix = s->peek(4);
        auto n = qFromBigEndian<quint32>(prefix.constData());
        if (!n || n > frameLimit) {
            s->abort();
            return;
        }
        if (s->bytesAvailable() < 4 + n)
            return;
        s->read(4);
        const auto doc = QJsonDocument::fromJson(s->read(n));
        if (!doc.isObject()) {
            s->abort();
            return;
        }
        message(s, doc.object());
        if (s->state() != QAbstractSocket::ConnectedState)
            return;
    }
}
void PreviewSession::message(QTcpSocket* s, const QJsonObject& o) {
    QString type = o["type"].toString(), id = o["request_id"].toString();
    if (!authenticated) {
        if (type != "hello" || nonce.isEmpty() || o["nonce"] != nonce) {
            s->abort();
            return;
        }
        auto caps = o["capabilities"].toArray();
        auto minimum = QVersionNumber::fromString(o["min_version"].toString());
        auto maximum = QVersionNumber::fromString(o["max_version"].toString());
        const QVersionNumber supported(1, 0);
        if (o["protocol_version"].toString().section('.', 0, 0) != "1" || minimum.isNull() ||
            minimum > supported || maximum < supported || !caps.contains("bsp_scene_v1")) {
            sendFrame(s, {{"type", "error"},
                          {"code", "UNSUPPORTED_VERSION"},
                          {"message", "BSP v1 capability required"}});
            s->disconnectFromHost();
            return;
        }
        nonce.clear();
        peer = s;
        authenticated = true;
        server.close();
        activity.restart();
        QJsonArray common;
        for (auto c : capabilities())
            if (caps.contains(c))
                common.append(c);
        sendFrame(s, {{"type", "welcome"},
                      {"session_id", session},
                      {"request_id", id},
                      {"protocol_version", "1.0"},
                      {"max_frame", frameLimit},
                      {"heartbeat_ms", 1000},
                      {"capabilities", common}});
        tell("Preview ready");
        if (!frozen.isEmpty())
            publish();
        return;
    }
    if (s != peer || o["session_id"] != session || o["protocol_version"] != "1.0") {
        s->abort();
        return;
    }
    QString snap = o["snapshot_id"].toString();
    if (type == "response") {
        if (id == pingId) {
            activity.restart();
            pingId.clear();
        }
        if (!closing.isEmpty() && id == closing) {
            active.clear();
            closing.clear();
            prune();
            tell("Scene closed");
        }
    } else if (type == "event") {
        auto seq = o["event_seq"].toInteger();
        if (seq <= qint64(eventSeq))
            return;
        eventSeq = quint64(seq);
        QString event = o["event"].toString();
        if ((event == "trajectory_ready" || event == "trajectory_failed" || event == "collision_ready" ||
             event == "collision_failed") && (snap != active || snap != desired))
            return;
        if (event == "scene_ready" || event == "scene_failed") {
            pending.remove(snap);
            if (id == opening && snap == loading["snapshot_id"].toString()) {
                opening.clear();
                activity.restart();
                if (event == "scene_ready") {
                    active = snap;
                    previous = loading;
                    previousBytes = loadingBytes;
                    if (snap == desired)
                        tell(QString("Active · %1 faces · BSP %2")
                                 .arg(o["faces"].toInt())
                                 .arg(selected["source_sha256"].toString()));
                } else if (snap == desired) {
                    desired = active;
                    selected = previous;
                    frozen = previousBytes;
                    tell(o["code"].toString() + " · " + o["message"].toString());
                }
                loading = {};
                loadingBytes.clear();
                if (!desired.isEmpty() && desired != active && desired != snap)
                    publish();
            }
            prune();
        }
    } else if (type == "error") {
        tell(o["code"].toString() + " · " + o["message"].toString());
    }
    if (observed)
        observed(o);
}
QString PreviewSession::request(QString method, QJsonObject params) {
    if (!authenticated || !peer)
        return {};
    QString id = QString("q%1").arg(++serial);
    if (!sendFrame(peer, {{"type", "request"},
                     {"protocol_version", "1.0"},
                     {"session_id", session},
                     {"request_id", id},
                     {"method", method},
                     {"params", params}})) {
        tell("Preview request exceeds the 1 MiB frame limit");
        return {};
    }
    return id;
}
Result<bool> PreviewSession::open(const QString& path, const QStringList& wads) {
    auto bytes = readPreviewInput(path);
    if (!bytes)
        return bytes.error();
    auto result = importScene(bytes.value(), wads);
    if (!result)
        return result.error();
    auto payload = QJsonDocument(result.value()).toJson(QJsonDocument::Compact);
    if (payload.size() > 128 * 1024 * 1024)
        return Error{"INVALID_SNAPSHOT", "Scene package exceeds 128 MiB", path};
    desired = uuid();
    selected = {{"snapshot_id", desired},
                {"source", "bsp"},
                {"path", desired + ".json"},
                {"size", payload.size()},
                {"format_version", 1},
                {"assets", QJsonArray{}},
                {"source_sha256", result.value()["source_sha256"]},
                {"sha256", hash(payload)}};
    const QFileInfo source(path);
    QFile manifest(source.dir().filePath("manifest.json"));
    if (manifest.open(QIODevice::ReadOnly) && manifest.size() <= 2 * 1024 * 1024) {
        const auto build = QJsonDocument::fromJson(manifest.read(2 * 1024 * 1024)).object();
        if (build["artifacts"].toObject()[source.fileName()] == selected["source_sha256"] &&
            !QUuid(build["build_id"].toString()).isNull())
            selected["build_id"] = build["build_id"];
    }
    frozen = std::move(payload);
    if (authenticated)
        publish();
    return true;
}
void PreviewSession::publish() {
    if (!opening.isEmpty())
        return;
    if (!leases.contains(desired)) {
        auto path = root.filePath(selected["path"].toString());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            tell("Failed to create snapshot");
            return;
        }
        if (file.write(frozen) != frozen.size() || !file.flush()) {
            file.close();
            discard(path);
            tell("Failed to write complete snapshot");
            return;
        }
        file.close();
        if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::ReadUser)) {
            discard(path);
            tell("Failed to protect snapshot");
            return;
        }
        leases.insert(desired, path);
    }
    loading = selected;
    loadingBytes = frozen;
    pending.insert(desired);
    opening = request("open_snapshot", selected);
    activity.restart();
}
void PreviewSession::command(const QString& method, QJsonObject params) {
    if (active.isEmpty())
        return;
    params["snapshot_id"] = active;
    request(method, params);
}
void PreviewSession::closeScene() {
    QString target = opening.isEmpty() ? active : loading["snapshot_id"].toString();
    desired.clear();
    opening.clear();
    loading = {};
    loadingBytes.clear();
    frozen.clear();
    selected = {};
    previous = {};
    previousBytes.clear();
    if (authenticated)
        closing = request("close_snapshot", {{"snapshot_id", target}});
    else {
        active.clear();
        prune();
    }
}
void PreviewSession::shutdown() {
    stopping = true;
    if (authenticated)
        request("shutdown");
    auto pid = process.processId();
    QTimer::singleShot(1200, this, [this, pid] {
        if (stopping && process.processId() == pid && pid)
            process.kill();
    });
}
} // namespace gams
