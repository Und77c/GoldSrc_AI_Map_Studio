#include "offline_run.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <algorithm>
#include <cmath>

namespace gams::ai {
QString offlinePython() { return QStringLiteral(GAMS_PYTHON_EXECUTABLE); }
QString offlineScript() { return QCoreApplication::applicationDirPath() + "/ai/offline_provider.py"; }
OfflineRun::OfflineRun(Broker& broker, QString python, QString script, QObject* parent)
    : QObject(parent), broker_(broker), python_(std::move(python)), script_(std::move(script)) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] { fail("TIMEOUT"); });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] { read(); });
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        received_ += process_.readAllStandardError().size();
        if (received_ > 262144)
            fail("LIMIT_EXCEEDED");
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (!ended_)
            fail("PROVIDER_UNAVAILABLE");
    });
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        read();
        if (ended_)
            return;
        if (status != QProcess::NormalExit || code != 0 || pending_.isEmpty() || !buffer_.isEmpty() ||
            broker_.proposal(pending_).contains("error")) {
            fail("PROVIDER_UNAVAILABLE");
            return;
        }
        ended_ = true;
        timer_.stop();
        if (finished)
            finished(true, pending_);
    });
}
OfflineRun::~OfflineRun() {
    finished = {};
    if (!ended_)
        cancel();
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(1000);
    }
}
void OfflineRun::start(double deltaZ, int timeoutMs) {
    if (started_ || ended_)
        return;
    started_ = true;
    if (!broker_.valid() || !std::isfinite(deltaZ) || deltaZ == 0 || std::abs(deltaZ) > 1024 ||
        !work_.isValid() || !QFileInfo(python_).isFile() || !QFileInfo(script_).isFile()) {
        fail("PROVIDER_UNAVAILABLE");
        return;
    }
    QProcessEnvironment env;
    for (const auto& key : {"SystemRoot", "WINDIR", "TEMP", "TMP"})
        if (qEnvironmentVariableIsSet(key))
            env.insert(key, qEnvironmentVariable(key));
    process_.setProcessEnvironment(env);
    process_.setWorkingDirectory(work_.path());
    QJsonArray ids;
    for (const auto& entity : broker_.context())
        ids.append(entity.toObject().value("entityId"));
    connect(&process_, &QProcess::started, this, [this, deltaZ, ids] {
        send({{"seed", broker_.envelope("seed", "entity.get")}, {"entityIds", ids}, {"deltaZ", deltaZ}});
    });
    timer_.start(std::clamp(timeoutMs, 1, 30000));
    // Fixed built-in provider. -I/-S ignore user packages, PYTHONPATH and site hooks.
    process_.start(python_, {"-I", "-S", script_});
}
bool OfflineRun::send(const QJsonObject& frame) {
    if (ended_)
        return false;
    const auto bytes = QJsonDocument(frame).toJson(QJsonDocument::Compact) + '\n';
    sent_ += bytes.size();
    if (bytes.size() > 65537 || sent_ > 262144 || process_.write(bytes) != bytes.size()) {
        fail("LIMIT_EXCEEDED");
        return false;
    }
    return true;
}
void OfflineRun::read() {
    if (ended_)
        return;
    const auto bytes = process_.readAllStandardOutput();
    received_ += bytes.size();
    buffer_ += bytes;
    if (received_ > 262144 || buffer_.size() > 65537) {
        fail("LIMIT_EXCEEDED");
        return;
    }
    while (buffer_.contains('\n') && !ended_) {
        const auto end = buffer_.indexOf('\n');
        const auto line = buffer_.first(end);
        buffer_.remove(0, end + 1);
        if (++messages_ > 32 || line.size() > 65536 || !pending_.isEmpty()) {
            fail("PROTOCOL_ERROR");
            return;
        }
        QJsonParseError error;
        const auto json = QJsonDocument::fromJson(line, &error);
        if (error.error != QJsonParseError::NoError || !json.isObject()) {
            fail("PROTOCOL_ERROR");
            return;
        }
        const auto frame = json.object();
        if (frame.value("type") == "tool" && frame.size() == 2 && frame.value("request").isObject()) {
            const auto request = frame.value("request").toObject();
            const auto reply = broker_.dispatch(request);
            if (reply.contains("error")) {
                fail(reply.value("error").toObject().value("code").toString());
                return;
            }
            if (request.value("method") == "map.propose")
                lastProposal_ = reply.value("result").toObject().value("proposalId").toString();
            send(reply);
        } else if (frame.value("type") == "done" && frame.size() == 2 && frame.value("proposalId").isString() &&
                   !lastProposal_.isEmpty() && frame.value("proposalId").toString() == lastProposal_) {
            pending_ = lastProposal_;
            process_.closeWriteChannel();
        } else {
            fail(frame.value("type") == "failed" ? "NO_SUPPORTED_ORIGIN" : "PROTOCOL_ERROR");
        }
    }
}
void OfflineRun::fail(const QString& code) {
    if (ended_)
        return;
    ended_ = true;
    timer_.stop();
    broker_.revoke();
    process_.kill();
    if (finished)
        finished(false, code);
}
void OfflineRun::cancel() { fail("CANCELLED"); }
} // namespace gams::ai
