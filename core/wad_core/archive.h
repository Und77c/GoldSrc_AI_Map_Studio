#pragma once
#include "core/project/result.h"
#include <QByteArrayView>
#include <QHash>
#include <QImage>
#include <QSet>
#include <array>
namespace gams::wad {
constexpr qint64 maxBytes = 256LL * 1024 * 1024;
struct Miptex {
    int width{}, height{};
    std::array<int, 4> offsets{};
    int paletteOffset{};
};
struct Entry {
    QString name;
    int offset{}, diskSize{}, size{};
    quint8 type{}, compression{};
    bool rangeValid{};
    Miptex mip;
    QString problem;
    bool previewable() const { return problem.isEmpty(); }
};
// Locate a root-level WAD inside a read-only Quake PACK archive.
Result<QByteArray> readPackedWad(const QString& pak, const QString& name);
Result<Miptex> inspectMip(QByteArrayView bytes);
// GoldSrc BSP embedded textures use the same indexed miptex and palette as WAD3.
Result<QImage> decodeMip(QByteArrayView bytes, int level = 0, bool masked = true);
Result<QList<Entry>> directory(QByteArrayView bytes);
// Encode one editor image as a portable WAD3 with four mip levels and a shared palette.
QSize imageTextureSize(QSize source);
bool validImageTextureName(const QString& name);
struct WaterFog {
    QRgb color{qRgb(48, 96, 112)};
    quint8 density{32};
};
struct ImageTextureReport {
    QImage preview;
    bool reduced{};
};
Result<QByteArray> fromImage(const QImage& image, const QString& name, WaterFog fog = {},
                             ImageTextureReport* report = nullptr);

// Managed WAD3 packages retain the original indexed mip data without re-encoding it.
class ImagePack {
  public:
    Result<bool> append(QByteArrayView wad, const QString& omit = {}, bool skipIdentical = false);
    QByteArray finish();
    bool empty() const { return table_.isEmpty(); }
    static bool marked(QByteArrayView header);
    static bool verified(QByteArrayView bytes);
  private:
    QByteArray data_, table_;
    QHash<QString,QPair<qsizetype,qsizetype>> names_;
};

class Archive {
  public:
    static Result<Archive> open(const QString& path, qint64 budget = maxBytes);
    static Result<int> previewableCount(const QString& path);
    const QList<Entry>& entries() const { return items; }
    const QString& path() const { return source; }
    const QByteArray& sha256() const { return hash; }
    qsizetype byteSize() const { return bytes.size(); }
    bool isImagePack() const { return ImagePack::verified(bytes); }
    const QByteArray& contents() const { return bytes; }
    Result<QImage> image(int entry, int level, bool masked = true) const;
    QByteArray entryHash(int entry) const;

  private:
    static Result<Archive> readChecked(const QString& path, qint64 budget, bool hashSnapshot);
    QByteArray bytes, hash;
    QString source;
    QList<Entry> items;
};
} // namespace gams::wad
