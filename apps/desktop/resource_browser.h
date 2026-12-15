#pragma once
#include <QVariantMap>
#include <QWidget>

class QComboBox;
class QTabWidget;

namespace gams {
class ModelBrowser;
class SpriteBrowser;
class SoundBrowser;

class ResourceBrowser final : public QWidget {
  public:
    explicit ResourceBrowser(QWidget* parent);
    void setRoots(const QString& profile, const QVariantMap& resources,
                  const QStringList& projectRoots, const QStringList& installed);
    bool openFile(const QString& path, const QString& type, const QString& sha);

  private:
    void loadRoot();
    void addFiles(QWidget* preview, const QString& title, const QString& type, const QString& directory);
    QStringList configured;
    QString profile;
    QComboBox* roots;
    QTabWidget* tabs;
    ModelBrowser* models{};
    SpriteBrowser* sprites{};
    SoundBrowser* sounds{};
};
} // namespace gams
