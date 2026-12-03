#pragma once
#include "core/project/result.h"
#include <QImage>
#include <QMatrix4x4>
#include <QStringList>
#include <array>

namespace gams::mdl {
struct Bounds {
    QVector3D min, max;
};
struct Bone {
    QString name;
    int parent;
    std::array<float, 6> base, scale;
};
struct Run {
    int endFrame;
    QList<qint16> values;
};
using Channels = std::array<QList<Run>, 6>;
struct Sequence {
    QString name, unavailable;
    float fps;
    int frames, flags, group, motionType, motionBone;
    Bounds bounds;
    QList<QList<Channels>> blends;
};
struct Texture {
    QString name;
    int flags;
    QImage image;
};
struct Corner {
    int vertex, s, t;
};
struct Triangle {
    std::array<Corner, 3> corners;
    int skinRef;
};
struct PartModel {
    QString name;
    int meshes;
    QList<QVector3D> vertices;
    QList<int> bones;
    QList<Triangle> triangles;
};
struct BodyPart {
    QString name;
    QList<PartModel> models;
};
struct Model {
    QString name, source, sha256;
    Bounds hull, bounds;
    QList<Bone> bones;
    QList<int> boneOrder;
    QList<BodyPart> parts;
    QList<Sequence> sequences;
    QList<Texture> textures;
    QList<QList<int>> skins;
    QStringList dependencies;
    QStringList companionNames, missingCompanions;
};
// Read-only snapshot. Only conventional siblings of the selected file may be loaded.
Result<Model> open(const QString& path);
QList<QMatrix4x4> pose(const Model& model, int sequence, float frame, int blend = 0);
} // namespace gams::mdl
