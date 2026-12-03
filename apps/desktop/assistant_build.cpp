#include "assistant_build.h"
#include "services/ai/chatgpt_run.h"
#include <QDesktopServices>
#include "services/ai/https_profile.h"
#include "ui_language.h"
#include <QComboBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace gams {
namespace {
QJsonArray coordinates(QVector3D v) { return {v.x(), v.y(), v.z()}; }
QString triple(const QJsonArray& a) {
    return QString("(%1, %2, %3)").arg(a[0].toDouble()).arg(a[1].toDouble()).arg(a[2].toDouble());
}
Error invalid() { return {"INVALID_BUILD_PLAN", uiText("模型返回的形状或参数无效，请调整要求后再试。"), {}}; }
using MapPosition = std::array<double, 3>;
std::optional<MapPosition> mapPosition(const QJsonValue& value) {
    const auto coordinates = value.toArray();
    if (coordinates.size() != 3) return {};
    MapPosition p{};
    for (int i = 0; i < 3; ++i) {
        p[i] = coordinates[i].toDouble();
        if (!coordinates[i].isDouble() || std::trunc(p[i]) != p[i] || std::abs(p[i]) > 32768) return {};
    }
    return p;
}
Result<LayoutPiece> layoutPiece(const QJsonObject& json, int axis) {
    static const QMap<QString, BrushPrimitive> shapes{{"block", BrushPrimitive::Block},
                                               {"wedge", BrushPrimitive::Wedge},
                                               {"cylinder", BrushPrimitive::Cylinder},
                                               {"arch", BrushPrimitive::Arch}, {"cone", BrushPrimitive::Cone},
                                               {"sphere", BrushPrimitive::Sphere}, {"rock", BrushPrimitive::Rock},
                                               {"house", BrushPrimitive::House},
                                               {"arched_bridge", BrushPrimitive::ArchedBridge}};
    const auto name = json.value("shape").toString();
    if (!shapes.contains(name))
        return invalid();
    const auto low = mapPosition(json.value("low")), high = mapPosition(json.value("high"));
    if (!low || !high) return invalid();
    for (int i = 0; i < 3; ++i)
        if ((*low)[i] >= (*high)[i]) return invalid();
    return LayoutPiece{shapes.value(name), *low, *high, axis, 12};
}

Result<AssistantBuildPreview> previewLayout(const AssistantBuildContext& context, const QJsonObject& json) {
    const auto entries = json.value("parts").toArray(), entities = json.value("points").toArray();
    if (json.size() != 4 || entries.isEmpty() || entries.size() > 48 ||
        !json.value("points").isArray() || entities.size() > 8) return invalid();
    QList<LayoutPiece> parts;
    for (const auto& entry : entries) {
        const auto item = entry.toObject();
        const int axis = item.value("axis").toInt(-1);
        if (item.size() != 4 || axis < 0 || axis > 2) return invalid();
        const auto part = layoutPiece(item, axis);
        if (!part) return part.error();
        parts.append(part.value());
    }
    QList<PointFields> points;
    std::optional<QVector3D> spawn;
    for (const auto& entry : entities) {
        const auto item = entry.toObject();
        const auto position = mapPosition(item.value("origin"));
        const auto kind = item.value("kind").toString();
        if (item.size() != 2 || !position || (kind != "info_player_start" && kind != "light")) return invalid();
        if (kind == "info_player_start") {
            if (spawn) return invalid();
            for (int row = 0; row < context.draft->document().entities().size(); ++row)
                if (context.draft->firstValue(context.draft->entityIdAt(row), "classname") == kind)
                    return Error{"DUPLICATE_SPAWN", uiText("地图已有出生点，请保留已有出生点并重新生成。"), {}};
            spawn = QVector3D((*position)[0], (*position)[1], (*position)[2]);
        }
        const auto& v = *position;
        PointFields fields{{"classname", kind}, {"origin", QString("%1 %2 %3").arg(v[0]).arg(v[1]).arg(v[2])}};
        if (kind == "light") fields.emplaceBack("_light", "255 244 224 300");
        points.append(fields);
    }
    auto apply = [parts, points, texture = context.texture](MapDraft& draft) {
        return draft.addLayout(parts, texture, points);
    };
    MapDraft scratch(context.draft->document());
    const auto staged = apply(scratch);
    if (!staged) return staged.error();
    if (spawn) {
        const auto scene = BrushScene::build(scratch);
        for (const auto& brush : scene.brushes)
            if (brush.overlapsWalker(*spawn))
                return Error{"BLOCKED_SPAWN", uiText("出生点与固体重叠，请调整出生点后重新生成。"), {}};
    }
    auto countBrushes = [](const MapDocument& document) {
        qsizetype count = 0;
        for (const auto& entity : document.entities()) count += entity.brushes.size();
        return count;
    };
    const auto count = countBrushes(scratch.document()) - countBrushes(context.draft->document());
    return AssistantBuildPreview{uiText("组合地图 · %1 个部件，%2 个固体，%3 个点实体\n%4")
        .arg(parts.size()).arg(count).arg(points.size()).arg(json.value("reason").toString()), apply};
}
} // namespace
QJsonObject AssistantBuildContext::geometry() const {
    QJsonObject context{{"texture", texture}};
    if (draft) {
        bool hasStart = false;
        for (int row = 0; row < draft->document().entities().size(); ++row)
            if (draft->firstValue(draft->entityIdAt(row), "classname") == "info_player_start") { hasStart = true; break; }
        context.insert("hasPlayerStart", hasStart);
    }
    if (brush)
        context.insert("selection", QJsonObject{{"owner", brush->entity},
                                                {"index", brush->index},
                                                {"box", brush->axisAlignedBox},
                                                {"low", coordinates(brush->low)},
                                                {"high", coordinates(brush->high)}});
    return context;
}
Result<AssistantBuildPreview> previewAssistantBuild(const AssistantBuildContext& context,
                                                    const QJsonObject& json) {
    const auto reason = json.value("reason").toString().trimmed();
    const auto action = json.value("action").toString();
    if (reason.isEmpty() || reason.size() > 4096)
        return invalid();
    if (action == "explain" && json.size() == 2)
        return AssistantBuildPreview{reason, {}};
    if (!context.draft)
        return Error{"NO_DRAFT", uiText("请先新建或打开地图草稿，再发送构建要求。"), {}};
    if (action == "compose") return previewLayout(context, json);
    if (action == "ramp" && json.size() == 3 && context.brush && context.brush->axisAlignedBox) {
        const auto rise = json.value("rise").toString();
        if (!QStringList{"+X", "-X", "+Y", "-Y"}.contains(rise))
            return invalid();
        const auto& b = *context.brush;
        int axis = rise.endsWith('X') ? 0 : 1;
        const int sign = rise.startsWith('+') ? 1 : -1;
        auto start = b.low, end = b.low;
        start[axis] = sign > 0 ? b.low[axis] : b.high[axis];
        end[axis] = sign > 0 ? b.high[axis] : b.low[axis];
        end.setZ(b.high.z());
        QVector3D extrusion;
        extrusion[1 - axis] = float(axis == 0 ? -sign : sign);
        auto cut = BrushReshape::cut(*context.draft, b, start, end, extrusion, ClipSide::Arrow);
        if (!cut)
            return cut.error();
        return AssistantBuildPreview{uiText("斜坡 · 朝 %1 升高 · 固体 %2/%3\n范围 %4 → %5\n")
                                             .arg(rise)
                                             .arg(b.entity)
                                             .arg(b.index)
                                             .arg(triple(coordinates(b.low)), triple(coordinates(b.high))) +
                                         reason,
                                     [shape = cut.value()](MapDraft& draft) { return shape.commit(draft); }};
    }
    if (action != "create" || json.size() != 5)
        return invalid();
    const auto parsed = layoutPiece(json, 2);
    if (!parsed) return parsed.error();
    const auto part = parsed.value();
    const auto name = json.value("shape").toString();
    const auto low = json.value("low").toArray(), high = json.value("high").toArray();
    auto create = [part, texture = context.texture](MapDraft& draft) {
        return draft.addPrimitive(part.shape, part.low, part.high, part.depthAxis, part.sides, texture);
    };
    MapDraft scratch(context.draft->document());
    auto checked = create(scratch);
    if (!checked)
        return checked.error();
    QString label = name;
    if (name == "house") label = uiText("平顶房子（含地板、四面墙、屋顶及门洞）");
    if (name == "arched_bridge") label = uiText("拱形桥面（12 段，沿较长的水平边跨越）");
    return AssistantBuildPreview{
        uiText("新建 %1 · 纹理 %2\n范围 %3 → %4\n").arg(label, context.texture, triple(low), triple(high)) +
            reason,
        create};
}

bool configureAssistantProvider(QWidget* parent, std::optional<ai::LocalConfig>& current, QString& profileId) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setFallbacksEnabled(false);
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("对话模型设置"));
    auto* form = new QFormLayout(&dialog);
    QComboBox provider;
    provider.setObjectName("assistantProviderChoice");
    provider.addItem(uiText("使用 ChatGPT 账号登录"), ai::chatGptProfile);
    provider.addItem(uiText("OpenAI API Key"), "openai");
    provider.addItem("DeepSeek", "deepseek");
    provider.addItem(uiText("自定义兼容接口"), "custom");
    provider.addItem(uiText("本地查询"), "local");
    for (const auto& p : ai::httpsProfiles(prefs)) provider.addItem(p.name, p.id);
    QLineEdit endpoint, model, key;
    endpoint.setObjectName("assistantBuildEndpoint");
    model.setObjectName("assistantBuildModel");
    key.setObjectName("assistantBuildKey");
    key.setEchoMode(QLineEdit::Password);
    QCheckBox remember(uiText("在此电脑加密保存接口"));
    QLabel note;
    note.setTextFormat(Qt::PlainText);
    note.setWordWrap(true);
    form->addRow(uiText("服务商"), &provider);
    form->addRow(uiText("HTTPS 地址"), &endpoint);
    form->addRow(uiText("模型 ID"), &model);
    form->addRow("API Key", &key);
    form->addRow(&remember);
    form->addRow(&note);
    QPushButton logout(uiText("退出此助手的 ChatGPT 账号"));
    form->addRow(&logout);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(&buttons);
    QObject::connect(&endpoint, &QLineEdit::textChanged, &key, &QLineEdit::clear);
    std::unique_ptr<ai::ChatGptRun> accountRun;
    auto load = [&] {
        const QString id = provider.currentData().toString();
        const bool account = id == ai::chatGptProfile;
        const bool online = id != "local" && !account;
        for (auto* field : {&endpoint, &model, &key}) form->setRowVisible(field, online);
        form->setRowVisible(&remember, online);
        form->setRowVisible(&logout, account && profileId == ai::chatGptProfile);
        buttons.button(QDialogButtonBox::Ok)->setText(account ? uiText("登录并使用 ChatGPT") : uiText("确定"));
        for (auto* field : {&endpoint, &model, &key}) field->setEnabled(online);
        remember.setEnabled(online);
        endpoint.clear(); model.clear(); key.clear();
        const bool saved = provider.currentIndex() >= 5;
        remember.setChecked(saved);
        note.setText(online ? uiText("发送时会共享本条消息、同一对话的近期问答、地图概况、选区摘要和匹配的教程摘录。") : QString{});
        if (account) note.setText(uiText("登录后可在聊天框选择此账号的 Codex 模型，或使用账号默认模型。发送时会共享当前问题、近期问答、地图与选区摘要及相关教程。"));
        if (saved) {
            const auto cfg = ai::loadHttpsProfile(prefs, id);
            if (!cfg) { note.setText(cfg.error().message); return; }
            endpoint.setText(cfg.value().endpoint); model.setText(cfg.value().model); key.setText(cfg.value().apiKey);
        } else if (id == "openai") {
            endpoint.setText("https://api.openai.com/v1/chat/completions"); model.setText("gpt-4.1-mini");
        } else if (id == "deepseek") {
            endpoint.setText("https://api.deepseek.com/chat/completions"); model.setText("deepseek-flash");
        }
    };
    const int selected = provider.findData(profileId);
    provider.setCurrentIndex(selected < 0 ? 0 : selected);
    load();
    if (current && current->service != ai::ModelService::ChatGptAccount) {
        endpoint.setText(current->endpoint); model.setText(current->model); key.setText(current->apiKey);
    }
    QObject::connect(&provider, &QComboBox::currentIndexChanged, &dialog, load);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto accountAction = [&](ai::ChatGptRun::Mode mode) {
        provider.setEnabled(false);
        buttons.button(QDialogButtonBox::Ok)->setEnabled(false);
        logout.setEnabled(false);
        note.setText(mode == ai::ChatGptRun::Mode::Logout ? uiText("正在退出…") : uiText("正在检查账号，如需登录将在默认浏览器中打开 OpenAI 登录页。"));
        accountRun = std::make_unique<ai::ChatGptRun>();
        accountRun->openLogin = [](const QUrl& url) { return QDesktopServices::openUrl(url); };
        accountRun->finished = [&, mode](bool ok, const QString& status, QJsonObject) {
            provider.setEnabled(true);
            buttons.button(QDialogButtonBox::Ok)->setEnabled(true);
            logout.setEnabled(true);
            if (!ok) {
                note.setText(status == "CODEX_NOT_FOUND" ? uiText("请安装官方 Codex CLI 或 Codex 桌面版，然后重试。") :
                    uiText("ChatGPT 登录未完成，可重试。") + " " + status);
                return;
            }
            if (mode == ai::ChatGptRun::Mode::Logout) {
                current.reset(); profileId = "local"; prefs.remove("ai/chatProfile");
            } else {
                ai::LocalConfig config;
                config.service = ai::ModelService::ChatGptAccount;
                config.model = "ChatGPT";
                current = config; profileId = ai::chatGptProfile; prefs.setValue("ai/chatProfile", profileId);
            }
            dialog.accept();
        };
        accountRun->start(mode);
    };
    QObject::connect(&logout, &QPushButton::clicked, &dialog, [&] { accountAction(ai::ChatGptRun::Mode::Logout); });
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QString id = provider.currentData().toString();
        if (id == ai::chatGptProfile) { accountAction(ai::ChatGptRun::Mode::Login); return; }
        if (id == "local") {
            current.reset();
        } else {
            ai::LocalConfig cfg{endpoint.text().trimmed(), model.text().trimmed(), {}};
            cfg.service = ai::ModelService::HttpsApi; cfg.apiKey = key.text().trimmed();
            if (!ai::prepareConnectionTest(cfg).problem.isEmpty()) {
                note.setText(uiText("请检查完整 HTTPS 地址、模型 ID 和 API Key。")); return;
            }
            if (remember.isChecked()) {
                const bool existing = provider.currentIndex() >= 5;
                id = existing ? id : QUuid::createUuid().toString(QUuid::WithoutBraces);
                const QString name = existing ? provider.currentText() : provider.currentText() + " · " + cfg.model;
                const auto saved = ai::saveHttpsProfile(prefs, cfg, id, name);
                if (!saved) { note.setText(saved.error().message); return; }
            }
            current = cfg;
        }
        profileId = id;
        if (current && remember.isChecked()) prefs.setValue("ai/chatProfile", id);
        else prefs.remove("ai/chatProfile");
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}
} // namespace gams
