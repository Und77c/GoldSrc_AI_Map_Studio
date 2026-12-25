#pragma once
#include <QImage>
#include <QStringList>
#include <QVector3D>
#include <array>
namespace gams {
class EditorSky {
  public:
    void load(const QStringList& roots, const QString& name, const QString& faceDirectory = {});
    bool available() const { return !faces[0].isNull(); }
    const std::array<QImage, 6>& images() const { return faces; }
    QRgb sample(QVector3D direction) const;

  private:
    QStringList signature;
    std::array<QImage, 6> faces;
};
} // namespace gams
