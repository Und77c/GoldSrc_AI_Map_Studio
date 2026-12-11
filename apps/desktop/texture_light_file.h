#pragma once
#include "core/map_core/document.h"
#include "core/project/rad_bounces.h"
#include <QColor>
#include <QHash>
#include <QMap>
#include <QVector3D>

namespace gams {
bool validTextureLightName(const QString& name);
struct TextureLight {
    QColor color{Qt::white};
    double brightness{1000};
    QVector3D previewIntensity() const;
};
class TextureLightFile {
  public:
    static Result<TextureLightFile> open(const QString& path);
    const QMap<QString, TextureLight>& entries() const { return lights; }
    std::optional<int> bounces() const { return radBounceHeader(bytes); }
    Result<bool> save(const QMap<QString, TextureLight>& changes, std::optional<int> bounces = {}) const;

  private:
    QString path;
    QByteArray bytes;
    QMap<QString, TextureLight> lights;
    QHash<QString, QList<MapSpan>> values;
};
} // namespace gams
