#include "editor_layers.h"
#include "brush_selection.h"
#include "ui_language.h"
#include "core/map_core/visibility_members.h"
#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

namespace gams {
namespace {
constexpr QByteArrayView headerPrefix("// GAMS-LAYERS-1 ");
constexpr qsizetype imageLimit = 16 * 1024 * 1024;
Error invalid(const char* message) { return {"editor.layers", uiText(message), "MAP"}; }

bool supportedSize(QSize size) {
    return !size.isEmpty() && qint64(size.width()) * size.height() <= 16 * 1024 * 1024;
}
qsizetype headerStart(QByteArrayView raw) { return raw.startsWith("\xef\xbb\xbf") ? 3 : 0; }
qsizetype headerEnd(QByteArrayView raw, qsizetype start) {
    auto at = start;
    while (raw.sliced(at).startsWith(headerPrefix)) {
        auto newline = raw.sliced(at).indexOf('\n');
        if (newline < 0) break;
        at += newline + 1;
    }
    return at;
}
QByteArray writeHeader(const EditorLayers& state) {
    QJsonObject groups, planes;
    for (auto it = state.groups.begin(); it != state.groups.end(); ++it)
        groups.insert(it.key(), it.value());
    for (auto it = state.underlays.begin(); it != state.underlays.end(); ++it) {
        const auto& u = it.value();
        planes.insert(QString::number(it.key()), QJsonObject{{"name", u.filename}, {"x", u.anchor.x()},
            {"y", u.anchor.y()}, {"scale", u.unitsPerPixel}, {"light", u.brightness},
            {"png", QString::fromLatin1(u.png.toBase64())}});
    }
    if (groups.isEmpty() && planes.isEmpty()) return {};
    const auto json = QJsonDocument(QJsonObject{{"groups", groups}, {"planes", planes}}).toJson(QJsonDocument::Compact);
    // Short comment lines also work in MAP readers with bounded line buffers.
    QByteArray bytes;
    const auto encoded = json.toBase64();
    for (qsizetype i = 0; i < encoded.size(); i += 240)
        bytes.append(headerPrefix).append(QByteArrayView(encoded).sliced(i, std::min<qsizetype>(240, encoded.size()-i))).append('\n');
    return bytes;
}
QStringList readMembers(QByteArrayView raw) {
    const auto line = visibilityMemberLine(raw);
    if (line.begin == line.end) return {};
    const auto text = raw.sliced(line.begin, line.end-line.begin).trimmed();
    QStringList names;
    const auto array = QJsonDocument::fromJson(text.sliced(visibilityMemberPrefix.size()-1).toByteArray()).array();
    for (const auto& value : array)
        if (value.isString() && !names.contains(value.toString())) names << value.toString();
    return names;
}
}
Result<GridUnderlay> GridUnderlay::load(const QString& path) {
    QImageReader reader(path);
    const auto format = reader.format().toLower();
    if ((format != "png" && format != "bmp") || !supportedSize(reader.size()))
        return invalid("请选择不超过 1600 万像素的 PNG 或 BMP。");
    GridUnderlay u;
    u.image = reader.read();
    QBuffer buffer(&u.png);
    buffer.open(QIODevice::WriteOnly);
    if (u.image.isNull() || !u.image.save(&buffer, "PNG") || u.png.size() > imageLimit)
        return invalid("无法读取底图，或转为 PNG 后超过 16 MiB。");
    u.filename = QFileInfo(path).fileName();
    return u;
}
EditorLayers EditorLayers::read(const MapDraft& d, const EditorLayers* previous) {
    EditorLayers state;
    const auto bytes = d.document().originalBytes();
    const auto start = headerStart(bytes), end = headerEnd(bytes, start);
    const auto raw = QByteArrayView(bytes).sliced(start, end-start);
    if (previous && previous->header == raw) {
        state.header = previous->header;
        state.groups = previous->savedGroups;
        state.underlays = previous->underlays;
    } else if (!raw.empty()) {
        state.header = raw.toByteArray();
        QByteArray encoded;
        for (qsizetype i = 0; i < raw.size();) {
            const auto eol = raw.indexOf('\n', i);
            encoded.append(raw.sliced(i + headerPrefix.size(), eol-i-headerPrefix.size()).trimmed());
            i = eol + 1;
        }
        const auto obj = QJsonDocument::fromJson(QByteArray::fromBase64(encoded)).object();
        const auto groups = obj["groups"].toObject();
        for (auto it = groups.begin(); it != groups.end(); ++it) state.groups.insert(it.key(), it.value().toBool(true));
        const auto planes = obj["planes"].toObject();
        for (int plane = 1; plane <= 3; ++plane) {
            const auto p = planes.value(QString::number(plane)).toObject();
            if (p.isEmpty()) continue;
            GridUnderlay u;
            u.filename = p["name"].toString();
            u.anchor = {p["x"].toDouble(), p["y"].toDouble()};
            u.unitsPerPixel = p["scale"].toDouble(1);
            u.brightness = std::clamp(p["light"].toInt(60), 0, 100);
            const auto data = p["png"].toString();
            if (u.unitsPerPixel <= 0 || data.size() > (imageLimit+2)/3*4) continue;
            u.png = QByteArray::fromBase64(data.toLatin1());
            QBuffer buffer(&u.png);
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer, "PNG");
            if (supportedSize(reader.size())) u.image = reader.read();
            if (!u.image.isNull()) state.underlays.insert(plane, u);
        }
    }
    state.savedGroups = state.groups;
    for (int row = 0; row < d.document().entities().size(); ++row) {
        const auto& owner = d.document().entities()[row];
        auto add = [&](int index, MapSpan span) {
            auto members = readMembers(d.document().view(span));
            if (!members.isEmpty()) {
                for (const auto& name : members)
                    if (!state.groups.contains(name)) state.groups.insert(name, true);
                state.memberships.insert({d.entityIdAt(row), index}, members);
            }
        };
        if (owner.brushes.isEmpty()) add(-1, owner.span);
        for (int i = 0; i < owner.brushes.size(); ++i) add(i, owner.brushes[i].span);
    }
    return state;
}
bool EditorLayers::hidden(int owner, int brush) const {
    const auto at = memberships.constFind({owner, brush});
    if (at == memberships.cend()) return false;
    return std::any_of(at->begin(), at->end(), [&](const QString& name) { return !groups.value(name, true); });
}
Result<bool> EditorLayers::save(MapDraft& d, quint64 revision, const EditorLayers& previous) const {
    if (revision != d.revision()) return invalid("草稿已改变，请重新打开设置。");
    MapReplacements edits;
    const auto bytes = d.document().originalBytes();
    const auto start = headerStart(bytes);
    const auto nextHeader = writeHeader(*this);
    if (nextHeader != previous.header)
        edits.insert(start, {{start, headerEnd(bytes, start)}, nextHeader});
    auto update = [&](QPair<int,int> key, const QStringList& names) {
        const auto [owner,index] = key;
        if (!d.editable(owner)) return false;
        const auto& ent = d.document().entities()[d.rowOfEntity(owner)];
        if (index < -1 || index >= ent.brushes.size() || (index == -1 && !ent.brushes.isEmpty())) return false;
        const auto span = index < 0 ? ent.span : ent.brushes[index].span;
        const auto line = visibilityMemberLine(d.document().view(span));
        QByteArray replacement;
        if (!names.isEmpty()) replacement = visibilityMemberPrefix.toByteArray() + QJsonDocument(QJsonArray::fromStringList(names)).toJson(QJsonDocument::Compact) + "\n";
        const MapSpan target{span.begin + line.begin, span.begin + line.end};
        edits.insert(target.begin, {target, replacement});
        return true;
    };
    for (auto it = memberships.begin(); it != memberships.end(); ++it)
        if (it.value() != previous.memberships.value(it.key()) && !update(it.key(), it.value()))
            return invalid("选中对象已变化。");
    for (auto it = previous.memberships.begin(); it != previous.memberships.end(); ++it)
        if (!memberships.contains(it.key()) && !update(it.key(), {})) return invalid("对象已变化。");
    return BrushSelection::commit(d, edits, "editor_layers");
}
} // namespace gams
