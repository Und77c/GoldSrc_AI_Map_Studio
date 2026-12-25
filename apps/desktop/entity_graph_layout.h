#pragma once
#include "core/map_core/draft.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace gams::graph_layout {
struct Camera {
    double zoom{1.};
    QPointF pan;
    bool operator==(const Camera&) const = default;
};
struct Group {
    QString name, note;
    QList<int> ids;
    int color{};
    bool folded{};
    bool operator==(const Group&) const = default;
};
struct Layout {
    QMap<QString, QPointF> positions;
    Camera focus, all;
    bool overview{};
    QList<Group> groups;
    QSet<int> locked;
    Camera& camera() { return overview ? all : focus; }
    const Camera& camera() const { return overview ? all : focus; }
    bool operator==(const Layout&) const = default;
};
struct Preferences {
    Layout layout;
    QList<int> pins;
    int focus{-1};
    bool snap{};
    int mapSelection{-1};
};

// Save only view data, outside the MAP and the document undo log. In-memory
// IDs stay stable across edits. A newly opened file uses on-disk row numbers.
inline QString key(const MapDraft& draft) {
    const auto path = draft.sourcePath();
    return "editor/entityGraph/layout2/" + (path.isEmpty() ? draft.documentId().toString()
        : QString::fromLatin1(QCryptographicHash::hash(QDir::cleanPath(path).toLower().toUtf8(),
                                                      QCryptographicHash::Sha256).toHex()));
}

template<class RowOf>
QJsonObject encodeRows(const Preferences& prefs, RowOf rowOf) {
    QJsonObject positions, rows;
    auto keep = [&](int id) {
        const auto row = rowOf(id);
        if (row >= 0) rows.insert(QString::number(id), row);
        return row >= 0;
    };
    for (auto it = prefs.layout.positions.cbegin(); it != prefs.layout.positions.cend(); ++it) {
        const auto parts = it.key().split('/');
        if (!keep(parts.at(1).toInt()) || (parts.size() > 2 && !keep(parts.at(2).toInt()))) continue;
        positions.insert(it.key(), QJsonArray{it->x(), it->y()});
    }
    QJsonArray groups, locked;
    for (int id : prefs.layout.locked) if (keep(id)) locked.append(id);
    for (const auto& group : prefs.layout.groups) {
        QJsonArray ids;
        for (int id : group.ids) if (keep(id)) ids.append(id);
        if (!ids.isEmpty()) groups.append(QJsonObject{{"ids",ids},{"name",group.name},{"note",group.note},
            {"color",group.color},{"folded",group.folded}});
    }
    QJsonArray pins;
    for (int id : prefs.pins) if (keep(id)) pins.append(id);
    keep(prefs.focus);
    keep(prefs.mapSelection);
    auto camera = [](const Camera& c) { return QJsonArray{c.zoom, c.pan.x(), c.pan.y()}; };
    return {{"overview", prefs.layout.overview}, {"snap", prefs.snap}, {"focus", prefs.focus}, {"pins", pins},
        {"selection", prefs.mapSelection}, {"groups",groups}, {"locked",locked},
        {"positions", positions}, {"rows", rows}, {"local", camera(prefs.layout.focus)}, {"all", camera(prefs.layout.all)}};
}
inline QByteArray encode(const Preferences& prefs, const MapDraft& draft) {
    auto object = encodeRows(prefs,[&](int id) { return draft.rowOfEntity(id); });
    object.insert("document",draft.documentId().toString());
    object.insert("digest",draft.document().sha256());
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

template<class Restore>
Preferences decodeRows(const QJsonObject& object, Restore restore) {
    Preferences prefs;
    prefs.snap = object.value("snap").toBool();
    prefs.layout.overview = object.value("overview").toBool();
    prefs.focus = restore(object.value("focus").toInt(-1));
    prefs.mapSelection = restore(object.value("selection").toInt(-1));
    for (const auto& pin : object.value("pins").toArray()) {
        const int id = restore(pin.toInt(-1));
        if (id >= 0) prefs.pins << id;
    }
    for (const auto& value : object.value("locked").toArray()) {
        const int id = restore(value.toInt(-1));
        if (id >= 0) prefs.layout.locked.insert(id);
    }
    QSet<int> assigned;
    for (const auto& value : object.value("groups").toArray()) {
        const auto record = value.toObject();
        Group group;
        group.name = record.value("name").toString().left(64);
        group.note = record.value("note").toString().left(256);
        group.color = std::clamp(record.value("color").toInt(),0,3);
        group.folded = record.value("folded").toBool();
        for (const auto& member : record.value("ids").toArray()) {
            const int id = restore(member.toInt(-1));
            if (id < 0 || assigned.contains(id)) continue;
            group.ids.append(id);
            assigned.insert(id);
        }
        if (!group.ids.isEmpty()) prefs.layout.groups.append(group);
    }
    auto camera = [](const QJsonArray& v) {
        if (v.size() != 3 || v.at(0).toDouble() < .0001 || v.at(0).toDouble() > 3 ||
            std::abs(v.at(1).toDouble()) > 1e7 || std::abs(v.at(2).toDouble()) > 1e7) return Camera{};
        return Camera{v.at(0).toDouble(), {v.at(1).toDouble(), v.at(2).toDouble()}};
    };
    prefs.layout.focus = camera(object.value("local").toArray());
    prefs.layout.all = camera(object.value("all").toArray());
    const auto positions = object.value("positions").toObject();
    for (auto it = positions.begin(); it != positions.end(); ++it) {
        auto parts = it.key().split('/');
        const auto xy = it.value().toArray();
        if (parts.size() < 2 || xy.size() != 2 || std::abs(xy.at(0).toDouble()) > 1e7 ||
            std::abs(xy.at(1).toDouble()) > 1e7) continue;
        bool valid = true;
        for (int i = 1; i <= 2 && i < parts.size(); ++i) {
            bool ok{};
            const auto id = restore(parts[i].toInt(&ok));
            if (!ok || id < 0) { valid = false; break; }
            parts[i] = QString::number(id);
        }
        if (valid) prefs.layout.positions.insert(parts.join('/'), {xy.at(0).toDouble(), xy.at(1).toDouble()});
    }
    return prefs;
}
inline Preferences decode(const QByteArray& bytes, const MapDraft& draft) {
    const auto object = QJsonDocument::fromJson(bytes).object();
    const bool same = object.value("document").toString() == draft.documentId().toString();
    if (!same && object.value("digest").toString() != draft.document().sha256()) return {};
    const auto rows = object.value("rows").toObject();
    return decodeRows(object,[&](int id) {
        if (same) return draft.rowOfEntity(id) >= 0 ? id : -1;
        const auto row = rows.value(QString::number(id)).toInt(-1);
        return row >= 0 && row < draft.document().entities().size() ? draft.entityIdAt(row) : -1;
    });
}
} // namespace gams::graph_layout
