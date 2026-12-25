#pragma once
#include "core/assets/index.h"
#include "core/fgd/catalog.h"
#include <QWidget>
#include <functional>
class QTableView;
class QComboBox;
class QLabel;
class QPushButton;
class QLineEdit;
class QPlainTextEdit;
class QSortFilterProxyModel;
namespace gams {
class AssetTable;
class AssetManager final : public QWidget {
  public:
    explicit AssetManager(QWidget* parent = nullptr);
    void setContext(Project p, QString buildId = {}, QHash<QString, QString> fingerprints = {},
                    QString archive = {});
    void refresh();
    void setLiveContext(Project, bool entireProject, bool canSwitch);
    std::function<void(bool)> switchScope;
    std::optional<assets::Index> evidence() const;
    std::function<std::optional<MapDocument>(const QString&)> currentDraft;
    std::function<FgdCatalog()> currentFgd;
    std::function<bool(const QString&, const QString&, int, const QString&)> openFile;
    std::function<bool(const QString&)> revealFile;
    std::function<void(const QString&)> place;
    std::function<void(const Project&)> rootsChanged;
    static QStringList configuredRoots(const Project&);
    QString placementMap() const { return project.map; }

  protected:
    void showEvent(QShowEvent* event) override;

  private:
    void selected();
    void openSelected();
    QString selectedPath() const;
    void revealSelected();
    void applyFilter();
    QString logicalForPlacement() const;
    Project project;
    QString buildId;
    QString archivePath;
    QHash<QString, QString> frozenHashes;
    quint64 generation = 0;
    bool pending = false, dirty = true;
    AssetTable* model;
    QSortFilterProxyModel* proxy;
    QComboBox *scope, *mode, *candidates;
    QLineEdit* search;
    QTableView* table;
    QPushButton *open, *placeButton, *scan, *exportButton, *reveal, *copyPath;
    QLabel* status;
    QPlainTextEdit* detail;
};
} // namespace gams
