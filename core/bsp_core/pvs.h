#pragma once
#include <QBitArray>
#include <QByteArray>
#include <QList>
#include <QString>
#include <optional>

namespace gams {
struct Visibility {
    int leaf = -1, visibleLeaves{};
    QBitArray leaves; // Bit zero represents world leaf 1.
    QBitArray faces;  // Indices relative to the first world face.
    QString unavailable;
};
struct LeafVisibilityCount {
    int leaf, visibleLeaves, candidateFaces;
};

// Only the validated lumps needed for PVS queries are retained by a BSP inspection.
struct WorldPvs {
    QByteArray compressed, leaves, marks;
    int visLeaves{}, firstFace{}, faceCount{};
    bool isWorldLeaf(int leaf) const;
    Visibility visibility(int leaf) const;
    std::optional<QList<LeafVisibilityCount>> topLeaves() const;

  private:
    Visibility decodeVisibility(int leaf, const Visibility* previous) const;
};
} // namespace gams
