#pragma once
#include <QHash>
#include <QSet>
#include <QStringList>

namespace gams {
class MapDraft;
namespace map_analysis {
// Only built on an explicit question. Row numbers are local to this snapshot,
// while every ID shown to the user must survive deletion and undo.
struct Node {
    int id;
    QString type, name;
    bool ambiguous{};
    QString problem;
    QString label() const { return type.left(48) + " #" + QString::number(id); }
};
struct Link {
    int row;
    QString key, name, rawValue;
    bool master{};
    bool dynamic() const { return name.startsWith('!') || name.contains('*') || name.contains('?'); }
};
inline QString shortName(const QString& text) {
    return text.size() <= 64 ? text : text.left(63) + "…";
}
struct Overview {
    QList<Node> nodes;
    QList<Link> links;
    QHash<QString, QList<int>> owners, senders;
    QStringList problems;
    int brushes{}, faces{}, worlds{}, spawns{}, lights{}, buttons{}, doors{}, sites{};
    bool complexBrush{};
    bool geometryTooLarge() const { return sites > 32 || brushes > 512 || faces > 4096 || complexBrush; }

    QString read(const MapDraft& d);
    QString connection(const Link& link) const;
    QString trace(int row, bool upstream) const;
    void checkSites(const MapDraft& d);
};
struct ChainScope {
    QSet<int> rows, links;
    int loop = -1;
    bool truncated{};
};
ChainScope chainScope(const MapDraft& draft, const Overview& map, int row);
} // namespace map_analysis
} // namespace gams
