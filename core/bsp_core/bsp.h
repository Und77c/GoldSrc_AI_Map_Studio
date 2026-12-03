#pragma once
#include "core/project/result.h"
#include <QByteArray>
#include <QHash>
#include <QList>
#include <array>
namespace gams {
inline constexpr std::array<const char*, 15> lumpNames{
    "Entities", "Planes",    "Textures", "Vertices",     "Visibility", "Nodes",     "Texinfo", "Faces",
    "Lighting", "Clipnodes", "Leaves",   "Marksurfaces", "Edges",      "Surfedges", "Models"};
struct Lump {
    qint64 offset{}, length{}, count{};
};
struct Texture {
    QString name;
    quint32 width, height;
    bool embedded;
};
struct EntityReference {
    qint64 entity;
    QString key, name;
};
struct EntityField {
    QString key, value;
    bool isReference() const {
        return !value.isEmpty() && (key == "target" || key == "master" || key == "killtarget");
    }
};
struct BspEntity {
    QString classname;
    QList<EntityField> fields;
};
namespace entityBudget {
inline constexpr int bytes = 2 * 1024 * 1024, entities = 8192, pairs = 32768, perEntity = 1024,
                     tokenBytes = 16384, references = 8192;
}
struct Bsp {
    int version{};
    qint64 size{}, entities{}, textureSlots{}, emptyTextureSlots{}, litFaces{}, faceLightSamples{},
        largestFaceSamples{}, largestLightmapAxis{}, faceLuxels{}, missingTextureFaces{}, facesWithEmptyLightSpan{};
    QList<EntityReference> unresolvedTargets;
    QString sha256;
    QList<BspEntity> entityRecords;
    QHash<QString, QList<int>> targetDefinitions;
    std::array<Lump, 15> lumps{};
    QList<Texture> textures;
    QList<int> textureBySlot,faceTextureSlots;
};
Result<Bsp> inspectBsp(const QByteArray& data);
Result<Bsp> readBsp(const QString& path);
} // namespace gams
