#pragma once
#include "core/project/result.h"
#include "pvs.h"
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMap>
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
struct FaceLighting {
    int faceIndex;
    QString texture;
    qint64 rgbSamples;
};
struct FullLightStyles {
    int faceIndex;
    QString texture;
    std::array<quint8, 4> styles;
};
struct FaceGeometryIssue {
    int faceIndex;
    QString texture;
    bool zeroArea;
    double maxPlaneDistance; // Zero when all vertices are within float roundoff.
};
struct TJunction {
    int faceIndex; // World face whose edge lacks this vertex.
    std::array<double, 3> point;
};
struct EntityReference {
    qint64 entity;
    QString key, name;
};
struct SolidPlayerSpawn {
    int entity, leaf;
    QString origin;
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
    QList<FaceLighting> topLightFaces;
    QList<FullLightStyles> fullLightStyleFaces;
    QList<FaceGeometryIssue> faceGeometryIssues;
    QList<TJunction> tJunctions;
    bool tJunctionSearchComplete = true;
    QList<EntityReference> unresolvedTargets;
    QList<SolidPlayerSpawn> solidPlayerSpawns;
    QString sha256;
    QList<BspEntity> entityRecords;
    QHash<QString, QList<int>> targetDefinitions;
    std::array<Lump, 15> lumps{};
    QList<Texture> textures;
    QList<int> textureBySlot,faceTextureSlots;
    int firstWorldFace{}, worldFaceCount{};
    WorldPvs pvs;
    Result<QMap<QString, int>> worldFacesByTexture() const;
};
Result<Bsp> inspectBsp(const QByteArray& data);
bool isPlayerSpawn(const QString& classname);
Result<QByteArray> readBspBytes(const QString& path);
Result<Bsp> readBsp(const QString& path);
} // namespace gams
