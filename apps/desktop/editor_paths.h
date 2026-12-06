#pragma once
#include "core/map_core/draft.h"

namespace gams {
enum class PathCommand { Duplicate, Reverse, Split, Merge };
struct CornerPath {
    QList<int> nodes;
    bool loop{};
};
class EditorPaths {
  public:
    explicit EditorPaths(MapDraft&);
    Result<CornerPath> chain(int selected) const;
    QStringList mergeHeads(int selected) const;
    Result<int> edit(PathCommand command, int selected, QString secondHead = {},
                     std::array<double,3> offset = {16,0,0});
  private:
    struct Node {
        QString name, target;
        PairId targetField{};
        bool valid{true};
    };
    MapDraft& draft;
    quint64 revision;
    QHash<int,Node> nodes;
    QHash<QString,QList<int>> definitions, incoming;
    QSet<QString> reserved;
};
} // namespace gams
