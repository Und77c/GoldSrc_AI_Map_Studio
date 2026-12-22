#pragma once
#include "core/wad_core/archive.h"
#include <QAbstractListModel>
#include <QCache>
#include <QDateTime>
#include <QFileInfo>
#include <QFontMetrics>
#include <QPixmap>
#include <QSet>
#include <optional>
#include <functional>

class QLineEdit;
namespace gams {
class EditorMaterials final : public QAbstractListModel {
  public:
    explicit EditorMaterials(QObject* parent = nullptr, int archiveKiB = wad::maxBytes / 1024)
        : QAbstractListModel(parent), archives(qBound(1, archiveKiB, int(wad::maxBytes / 1024))) {}
    enum Role { UsedRole = Qt::UserRole + 1, SourceRole, SizeRole, EffectiveRole };
    enum class Action { Use, Brush, Mark, Replace, Load };
    struct Choice {
        QString name;
        Action action;
    };
    void setBrightness(int percent);
    QString sourcePath(const QString& name) const;
    QStringList load(const QStringList& paths, bool reuseArchives = false);
    bool currentSource(const QString& path) const;
    void updateUsed(QHash<QString, int> counts);
    void setPreviewTextures(QSet<QString> names);
    void setCacheOptions(int megabytes, bool onDemand, bool animate);
    const QHash<QString, QImage>& renderImages() const { return textures; }
    QSize textureSize(const QString& name) const { const int row = find(name); return row < 0 ? QSize{} : rows[row].size; }
    int find(const QString& name) const;
    QImage originalImage(const QString& name) const;
    const QString& nameAt(int row) const { return rows.at(row).name; }
    int captionWidth(int row, const QFontMetrics& metrics) const;
    QStringList unavailableUsedTextures() const;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex&, int role) const override;
    std::optional<Choice> pick(QWidget* parent, const QString& current, bool brushSelected, std::optional<int> group = {},
                               bool mapActions = false, const std::function<QString(QWidget*)>& addImage = {});
    using RemoveImage = std::function<Result<bool>(const QString& path, const QString& name)>;
    std::optional<Choice> pick(QWidget* parent, const QString& current, bool brushSelected, std::optional<int> group,
                               bool mapActions, const std::function<QString(QWidget*)>& addImage,
                               const RemoveImage& removeImage);
    QStringList sourcePaths() const;
    QPixmap galleryImage(int row, QSize target, int frame = 0) const;
    void prefetchGallery(const QList<int>& requestedRows);
    bool prefetchPending() const { return prefetching; }
    QWidget* createPalette(QWidget* parent, QLineEdit* active);
    QPixmap thumbnail(int row) const;
    QPixmap previewImage(const QString& name, QSize target = {}, QSize* textureDimensions = nullptr) const;

  private:
    struct Source {
        QString path;
        QByteArray digest;
        qint64 bytes;
        QDateTime modified;
        bool imagePack{};
        bool matches(const QFileInfo& file) const;
    };
    struct Material {
        QString name;
        QSize size;
        int source, entry;
        bool effective;
    };
    QHash<QString, QImage> textures;
    int budgetMiB{64}, brightness_{100};
    bool onDemand_{true}, animate_{};
    QList<Source> sources;
    QList<Material> rows;
    QHash<QString, int> names, uses;
    QSet<QString> previewTextures;
    // Keep directory identity after eviction; a reopened WAD must still match its original contents.
    mutable QCache<int, wad::Archive> archives;
    bool prefetching{};
    mutable QCache<int, QPixmap> thumbs{192};
    mutable QCache<int, QPixmap> gallery{32768};
    mutable std::optional<QFontMetrics> captionMetrics;
    mutable QList<int> captionWidths;
    QImage image(int row, int mip, bool original = false) const;
};
} // namespace gams
