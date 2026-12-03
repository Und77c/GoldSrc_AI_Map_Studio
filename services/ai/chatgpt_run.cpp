#include "chatgpt_run.h"
#include <QDir>
#include <QJsonDocument>
#include <QStandardPaths>

namespace gams::ai {
namespace {
QString codexExecutable() {
    auto path = QStandardPaths::findExecutable("codex.exe");
    if (!path.isEmpty()) return path;
    QDir bin(qEnvironmentVariable("LOCALAPPDATA") + "/OpenAI/Codex/bin");
    for (const auto& version : bin.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
        QFileInfo exe(version.absoluteFilePath() + "/codex.exe");
        if (exe.isFile()) return exe.absoluteFilePath();
    }
    return {};
}
bool loginUrl(const QUrl& url) {
    const auto host = url.host().toLower();
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty() && url.port(443) == 443 &&
           (host == "openai.com" || host.endsWith(".openai.com") || host == "chatgpt.com" || host.endsWith(".chatgpt.com"));
}
QString turnFailure(const QJsonObject& error) {
    const auto info = error.value("codexErrorInfo");
    if (info == "unauthorized") return "API_ACCESS_DENIED";
    if (info == "usageLimitExceeded" || info == "rateLimitExceeded") return "API_RATE_LIMITED";
    const auto details = info.toObject();
    for (const auto& key : details.keys()) {
        const auto status = details.value(key).toObject().value("httpStatusCode").toInt();
        if (status == 401 || status == 403) return "API_ACCESS_DENIED";
        if (status == 429) return "API_RATE_LIMITED";
        if (key == "httpConnectionFailed" || key == "responseStreamConnectionFailed" ||
            key == "responseStreamDisconnected" || key == "responseTooManyFailedAttempts")
            return "CHATGPT_NETWORK_ERROR";
    }
    return "CHATGPT_TURN_FAILED";
}
QJsonObject outputSchema() {
    const QJsonObject text{{"type","string"}};
    const QJsonObject corner{{"type","array"},{"items",QJsonObject{{"type","integer"}}}};
    auto operation = [&](const QString& action, QJsonObject fields) {
        fields.insert("action",QJsonObject{{"type","string"},{"enum",QJsonArray{action}}});
        fields.insert("reason",text);
        return QJsonObject{{"type","object"},{"properties",fields},{"additionalProperties",false},
                           {"required",QJsonArray::fromStringList(fields.keys())}};
    };
    const QJsonObject shape{{"type", "string"}, {"enum", QJsonArray{"block", "wedge", "cylinder", "arch", "house", "arched_bridge", "sphere", "cone", "rock"}}};
    auto objectArray = [](const QJsonObject& fields, int minimum, int maximum) {
        const QJsonObject item{{"type","object"}, {"properties",fields}, {"required",QJsonArray::fromStringList(fields.keys())},
                               {"additionalProperties",false}};
        return QJsonObject{{"type","array"}, {"items",item}, {"minItems",minimum}, {"maxItems",maximum}};
    };
    const auto parts = objectArray({{"shape",shape}, {"low",corner}, {"high",corner},
        {"axis", QJsonObject{{"type","integer"},{"enum",QJsonArray{0,1,2}}}}}, 1, 48);
    const auto points = objectArray({{"kind",QJsonObject{{"type","string"},{"enum",QJsonArray{"info_player_start","light"}}}},
                                      {"origin",corner}}, 0, 8);
    QJsonArray variants{operation("create", {{"shape",shape},{"low",corner},{"high",corner}}),
                        operation("compose", {{"parts",parts},{"points",points}}), operation("ramp", {{"rise",text}}), operation("explain",{})};
    return {{"type","object"},{"properties",QJsonObject{{"proposal",QJsonObject{{"anyOf",variants}}}}},
            {"required",QJsonArray{"proposal"}},{"additionalProperties",false}};
}

}
ChatGptRun::ChatGptRun() : ChatGptRun(codexExecutable(), {}, QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/chatgpt-codex") {}
ChatGptRun::ChatGptRun(QString executable, QStringList prefix, QString authHome)
    : executable_(std::move(executable)), home_(std::move(authHome)), prefix_(std::move(prefix)) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] { finish(false, "TIMEOUT"); });
    connect(&process_, &QProcess::started, this, [this] {
        request(1, "initialize", {{"clientInfo", QJsonObject{{"name","gams_map_studio"},{"version","1.0"}}},
                                  {"capabilities", QJsonObject{{"experimentalApi", true}}}});
    });
    connect(&process_, &QProcess::readyReadStandardOutput, this, &ChatGptRun::read);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        finish(false, error == QProcess::FailedToStart ? "CODEX_NOT_FOUND" : "CODEX_PROCESS_ERROR");
    });
    connect(&process_, &QProcess::finished, this, [this] { read(); finish(false, "CODEX_PROCESS_EXITED"); });
}
ChatGptRun::~ChatGptRun() {
    finished = {}; cancel();
    process_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) { process_.kill(); process_.waitForFinished(1000); }
}
void ChatGptRun::start(Mode mode, QJsonArray messages, QString model) {
    if (started_) return;
    started_ = true;
    mode_ = mode;
    messages_ = std::move(messages);
    model_ = std::move(model);
    if (mode == Mode::Chat && (messages_.size() != 2 || messages_[0].toObject().value("content").toString().isEmpty() ||
        messages_[1].toObject().value("content").toString().isEmpty())) { finish(false,"INVALID_MODEL_OR_TASK"); return; }
    if (executable_.isEmpty()) { finish(false,"CODEX_NOT_FOUND"); return; }
    if (!workspace_.isValid() || !QDir().mkpath(home_)) { finish(false,"CODEX_WORKSPACE_FAILED"); return; }
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto& name : env.keys()) {
        if (name.startsWith("CODEX_", Qt::CaseInsensitive) || name.startsWith("OPENAI_", Qt::CaseInsensitive) ||
            name.startsWith("CHATGPT_", Qt::CaseInsensitive)) env.remove(name);
    }
    env.insert("CODEX_HOME", home_);
    process_.setProcessEnvironment(env);
    process_.setWorkingDirectory(workspace_.path());
    process_.setStandardErrorFile(QProcess::nullDevice());
    timer_.start(mode == Mode::Login ? 300000 : 120000);
    process_.start(executable_, prefix_ + QStringList{"app-server","--listen","stdio://",
        "-c","forced_login_method=\"chatgpt\"","-c","web_search=\"disabled\"","-c","features.apps=false","-c","features.respect_system_proxy=true"});
}
void ChatGptRun::send(const QJsonObject& packet) {
    process_.write(QJsonDocument(packet).toJson(QJsonDocument::Compact) + '\n');
}
void ChatGptRun::request(int id, const QString& method, const QJsonObject& params) {
    send({{"id",id},{"method",method},{"params",params}});
}
void ChatGptRun::read() {
    constexpr qint64 limit = 2 * 1024 * 1024;
    while (!done_ && process_.canReadLine()) {
        const auto line = process_.readLine(limit + 1);
        if (!line.endsWith('\n')) { finish(false,"PROTOCOL_ERROR"); return; }
        auto doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) { finish(false,"PROTOCOL_ERROR"); return; }
        handle(doc.object());
    }
    if (!done_ && process_.bytesAvailable() > limit) finish(false,"PROTOCOL_ERROR");
}
void ChatGptRun::handle(const QJsonObject& packet) {
    const auto method = packet.value("method").toString();
    const auto params = packet.value("params").toObject();
    if (method.isEmpty()) {
        const auto result = packet.value("result").toObject();
        const int id = packet.value("id").toInt();
        if (packet.contains("error")) { finish(false, mode_ == Mode::Chat ? "CODEX_REQUEST_REJECTED" : "CODEX_LOGIN_FAILED"); return; }
        switch (id) {
        case 1:
            send({{"method","initialized"}});
            request(2,"account/read",{{"refreshToken",false}});
            break;
        case 2: {
            const bool signedIn = result.value("account").toObject().value("type") == "chatgpt";
            if (mode_ == Mode::Logout) { request(6,"account/logout",{}); break; }
            if (!signedIn && mode_ == Mode::Login) { request(3,"account/login/start",{{"type","chatgpt"}}); break; }
            if (!signedIn) { finish(false,"CHATGPT_LOGIN_REQUIRED"); break; }
            if (mode_ == Mode::Models) {
                request(7, "model/list", {{"includeHidden", false}, {"limit", 100}, {"modelProvider", "openai"}});
                break;
            }
            if (mode_ != Mode::Chat) { finish(true,"SIGNED_IN"); break; }
            QJsonObject thread{{"ephemeral",true},{"cwd",workspace_.path()},{"environments",QJsonArray{}},
                {"sandbox","read-only"},{"approvalPolicy","never"},{"modelProvider","openai"},
                {"baseInstructions",messages_.at(0).toObject().value("content").toString() +
                    " Answer only from the supplied text. Do not call tools. Return the requested operation in the proposal field of the supplied JSON schema."}};
            if (!model_.isEmpty()) thread.insert("model", model_);
            if (progress) progress(Progress::StartingSession, 0);
            request(4, "thread/start", thread);
            break;
        }
        case 3:
            loginId_ = result.value("loginId").toString();
            if (loginId_.isEmpty() || !loginUrl(QUrl(result.value("authUrl").toString())) ||
                !openLogin || !openLogin(QUrl(result.value("authUrl").toString()))) finish(false,"CHATGPT_BROWSER_FAILED");
            break;
        case 4:
            threadId_ = result.value("thread").toObject().value("id").toString();
            if (threadId_.isEmpty()) { finish(false,"PROTOCOL_ERROR"); break; }
            request(5,"turn/start",{{"threadId",threadId_},{"environments",QJsonArray{}},{"outputSchema",outputSchema()},
                {"input",QJsonArray{QJsonObject{{"type","text"},{"text",messages_.at(1).toObject().value("content")}}}}});
            break;
        case 5:
            turnId_ = result.value("turn").toObject().value("id").toString();
            if (turnId_.isEmpty()) finish(false,"PROTOCOL_ERROR");
            else if (progress) progress(Progress::AwaitingModel, 0);
            break;
        case 6: finish(true,"SIGNED_OUT"); break;
        case 7: {
            if (!result.value("data").isArray()) { finish(false, "PROTOCOL_ERROR"); break; }
            for (const auto& item : result.value("data").toArray()) {
                const auto entry = item.toObject();
                const QString slug = entry.value("model").toString();
                if (entry.value("hidden").toBool() || slug.isEmpty() || modelIds_.contains(slug)) continue;
                modelIds_.insert(slug);
                const QString label = entry.value("displayName").toString();
                models_.append(QJsonObject{{"model", slug}, {"displayName", label.isEmpty() ? slug : label}});
            }
            const QString cursor = result.value("nextCursor").toString();
            if (cursor.isEmpty()) finish(true, "OK", {{"models", models_}});
            else if (cursors_.contains(cursor) || cursors_.size() >= 64) finish(false, "PROTOCOL_ERROR");
            else {
                cursors_.insert(cursor);
                request(7, "model/list", {{"includeHidden", false}, {"limit", 100}, {"modelProvider", "openai"}, {"cursor", cursor}});
            }
            break;
        }
        }
        return;
    }
    if (packet.contains("id")) {
        send({{"id",packet.value("id")},{"error",QJsonObject{{"code",-32601},{"message","Unsupported by GAMS"}}}});
        return;
    }
    if (method == "account/login/completed" && !loginId_.isEmpty() && params.value("loginId") == loginId_) {
        if (!params.value("success").toBool()) finish(false,"CHATGPT_LOGIN_FAILED");
        else { mode_ = Mode::Status; request(2,"account/read",{{"refreshToken",false}}); }
        return;
    }
    if (threadId_.isEmpty() || params.value("threadId") != threadId_) return;
    if (method == "error" && !turnId_.isEmpty() && params.value("turnId") == turnId_) {
        if (params.value("willRetry").toBool()) {
            ++retries_;
            if (progress) progress(Progress::Retrying, retries_);
        } else finish(false, turnFailure(params.value("error").toObject()));
        return;
    }
    if (method == "item/completed" && params.value("turnId") == turnId_) {
        const auto item = params.value("item").toObject();
        if (item.value("type") == "agentMessage" && item.value("phase") != "commentary")
            answer_ = item.value("text").toString();
    } else if (method == "turn/completed") {
        const auto turn = params.value("turn").toObject();
        if (turn.value("id") != turnId_) return;
        if (turn.value("status") != "completed") { finish(false,turnFailure(turn.value("error").toObject())); return; }
        const auto doc = QJsonDocument::fromJson(answer_.trimmed().toUtf8());
        const auto proposal = doc.object().value("proposal");
        if (!proposal.isObject()) finish(false,"PROTOCOL_ERROR");
        else finish(true,"OK",proposal.toObject());
    }
}
void ChatGptRun::finish(bool ok, const QString& status, QJsonObject reply) {
    if (done_) return;
    done_ = true;
    timer_.stop();
    if (process_.state() != QProcess::NotRunning) process_.kill();
    if (finished) finished(ok,status,std::move(reply));
}
void ChatGptRun::cancel() { finish(false,"CANCELLED"); }
} // namespace gams::ai
