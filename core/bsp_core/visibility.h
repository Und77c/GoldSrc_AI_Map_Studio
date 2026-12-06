#pragma once
#include "bsp.h"
#include <QBitArray>
#include <QVector3D>
#include <optional>

namespace gams {
std::optional<QVector3D> parseBspOrigin(const QString& text);
// The root, nodes, plane references and tree must already be validated by inspectBsp.
int leafAtPoint(int root, const char* nodes, const char* planes, QVector3D point);
class BspWorld {
  public:
    static Result<BspWorld> load(const QByteArray&);
    static Result<BspWorld> loadVisibility(const QByteArray&);
    bool isWorldLeaf(int leaf) const { return pvs.isWorldLeaf(leaf); }
    QString sha256;
    int leafAt(QVector3D eye) const;
    Visibility visibility(int leaf) const { return pvs.visibility(leaf); }
    QList<QList<QVector3D>> polygons;

  private:
    QByteArray data;
    std::array<Lump, 15> lumps;
    WorldPvs pvs;
    int root{};
    const char* record(int lump, qsizetype offset = 0) const;
};
} // namespace gams
