#pragma once
#include "core/map_core/entity_index.h"
#include <QColor>
#include <QLineF>
#include <QSet>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <utility>

namespace gams {
struct TargetLine {
    QVector3D from, to;
    enum Kind { Overview, Incoming, Outgoing, Both } kind{Overview};
    static QRgb colorFor(Kind kind) {
        if (kind==Both) return qRgb(75,255,127);
        return kind==Outgoing ? qRgb(255,196,54) : kind==Incoming ? qRgb(69,216,255) : qRgb(0,255,0);
    }
    QRgb color() const { return colorFor(kind); }
    // Aiming at the centre of a wide door buries the arrowhead inside it.
    // Terminate focused links at the box faces, retaining the centre line
    // when overlapping bounds leave no usable segment.
    void trimBrushEnds(QVector3D fromHalf, QVector3D toHalf) {
        const auto delta = to-from;
        auto exit = [&](QVector3D half) {
            if (half.isNull()) return 0.f;
            float t = 1;
            for (int i=0;i<3;++i)
                if (delta[i]!=0) t = std::min(t,half[i]/std::abs(delta[i]));
            return t;
        };
        const auto a = exit(fromHalf), b = exit(toHalf);
        if (a+b>=1) return;
        from += a*delta;
        to -= b*delta;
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
    QSet<int> destinations, origins, anchors;
    // BSP rows are stable. Editable MAPs translate rows to persistent draft IDs.
    // Keep the groups compact when only selection-based display is needed.
    void buildFocused(const EntityIndex& index, QHash<int,QVector3D> points,
                      const std::function<int(int)>& idForRow = {}) {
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
                    const int id = idForRow ? idForRow(field.entity) : field.entity;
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
    }
    void build(const MapDraft& draft, const EntityIndex& index, QHash<int,QVector3D> points) {
        buildFocused(index,std::move(points),[&](int row) { return draft.entityIdAt(row); });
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
    TargetLine::Kind relation(int id) const {
        if (destinations.contains(id)) return origins.contains(id) ? TargetLine::Both : TargetLine::Outgoing;
        return origins.contains(id) ? TargetLine::Incoming : TargetLine::Overview;
    }
    void select(const QSet<int>& ids, const std::function<QVector3D(int)>& brushHalf = {}) {
        destinations.clear();
        origins.clear();
        anchors.clear();
        visible = {};
        auto ordered = ids.values();
        std::sort(ordered.begin(),ordered.end());
        QSet<int> processed;
        for (int id : std::as_const(ordered)) {
            if (visible.size()>=limit) break;
            if (!positions.contains(id)) continue;
            processed.insert(id);
            const auto at = positions.value(id);
            const auto half = brushHalf ? brushHalf(id) : QVector3D{};
            // Only combine opposite edges of the same pair. Two selected
            // buttons can independently point to the same door.
            QHash<int,qsizetype> neighbours;
            for (int slot : outgoing.value(id)) {
                for (int other : groups.at(slot).targets) {
                    if (visible.size()>=limit) break;
                    if (processed.contains(other) || neighbours.contains(other)) continue;
                    neighbours.insert(other,visible.size());
                    destinations.insert(other);
                    visible.append(TargetLine{at,positions.value(other),TargetLine::Outgoing});
                    if (brushHalf) visible.last().trimBrushEnds(half,brushHalf(other));
                }
            }
            for (int slot : incoming.value(id)) {
                for (int other : groups.at(slot).sources) {
                    if (processed.contains(other)) continue;
                    const auto found = neighbours.constFind(other);
                    if (found!=neighbours.cend()) {
                        auto& line = visible[*found];
                        if (line.kind==TargetLine::Outgoing) {
                            line.kind = TargetLine::Both;
                            origins.insert(other);
                        }
                    } else if (visible.size()<limit) {
                        neighbours.insert(other,visible.size());
                        origins.insert(other);
                        visible.append(TargetLine{positions.value(other),at,TargetLine::Incoming});
                        if (brushHalf) visible.last().trimBrushEnds(brushHalf(other),half);
                    }
                }
            }
            if (!neighbours.isEmpty()) anchors.insert(id);
        }
        // World geometry and unconnected entities have no links to focus on.
        if (visible.isEmpty()) visible = overview;
    }
};
} // namespace gams
