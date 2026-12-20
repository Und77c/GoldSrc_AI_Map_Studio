#pragma once
#include "core/map_core/entity_index.h"
#include <QColor>
#include <QLineF>
#include <QSet>
#include <QVector3D>
#include <algorithm>
#include <optional>
#include <utility>

namespace gams {
struct TargetLine {
    QVector3D from, to;
    enum Kind { Overview, Incoming, Outgoing } kind{Overview};
    QRgb color() const {
        return kind==Outgoing ? qRgb(255,196,54) : kind==Incoming ? qRgb(69,216,255) : qRgb(0,255,0);
    }
    // Leave the target marker visible. The two wings point from the tip back towards the source.
    struct Arrow { QPointF tip, left, right; double fraction; };
    static std::optional<Arrow> arrow(QPointF a, QPointF b) {
        const auto length = QLineF(a,b).length();
        if (length<14.) return {};
        const auto direction = (b-a)/length;
        const auto wing = std::min(9.,length*.25);
        const auto normal = QPointF(-direction.y(),direction.x())*(wing*.58);
        const double fraction = 1.-std::clamp(length*.25,6.,24.)/length;
        const auto tip = a+(b-a)*fraction, base = tip-direction*wing;
        return Arrow{tip,base+normal,base-normal,fraction};
    }
};

// Keep the two sides of a target name separate. A shared name can denote
// millions of pairs, but clicking one endpoint only needs its neighbours.
class TargetLinks {
    struct Group { QList<int> sources, targets; };
    QList<Group> groups;
    QHash<int,QVector3D> positions;
    QHash<int,QList<int>> outgoing, incoming;
    QList<TargetLine> overview;
  public:
    static constexpr int limit = 8192;
    QList<TargetLine> visible;
    QSet<int> destinations, origins;
    void build(const MapDraft& draft, const EntityIndex& index, QHash<int,QVector3D> points) {
        *this = {};
        positions = std::move(points);
        auto names = index.references.keys();
        names.sort();
        for (const auto& name : names) {
            const auto defs = index.definitions.constFind(name);
            if (defs==index.definitions.cend()) continue;
            auto ids = [&](const QList<FieldLocation>& fields) {
                QList<int> result;
                // EntityIndex visits all fields of an entity consecutively.
                for (const auto& field : fields) {
                    const int id = draft.entityIdAt(field.entity);
                    if (positions.contains(id) && (result.isEmpty() || result.last()!=id)) result.append(id);
                }
                return result;
            };
            Group group{ids(index.references.value(name)),ids(*defs)};
            if (group.sources.isEmpty() || group.targets.isEmpty()) continue;
            const int slot = int(groups.size());
            for (int id : group.sources) outgoing[id].append(slot);
            for (int id : group.targets) incoming[id].append(slot);
            groups.append(std::move(group));
        }
        QSet<QPair<int,int>> seen;
        for (const auto& group : std::as_const(groups)) {
            for (int source : group.sources) {
                for (int target : group.targets) {
                    if (overview.size()>=limit) return;
                    if (source==target || seen.contains({source,target})) continue;
                    seen.insert({source,target});
                    overview.append(TargetLine{positions.value(source),positions.value(target)});
                }
            }
        }
    }
    void select(int id) {
        destinations.clear();
        origins.clear();
        visible = {};
        if (id<0) { visible = overview; return; }
        const auto at = positions.value(id);
        for (int slot : outgoing.value(id))
            for (int other : groups.at(slot).targets) {
                if (visible.size()>=limit) return;
                if (other==id || destinations.contains(other)) continue;
                destinations.insert(other);
                visible.append(TargetLine{at,positions.value(other),TargetLine::Outgoing});
            }
        for (int slot : incoming.value(id))
            for (int other : groups.at(slot).sources) {
                if (visible.size()>=limit) return;
                if (other==id || origins.contains(other)) continue;
                origins.insert(other);
                visible.append(TargetLine{positions.value(other),at,TargetLine::Incoming});
            }
    }
};
} // namespace gams
