#pragma once
#include "ui_language.h"
#include "core/map_core/entity_index.h"
#include "core/map_core/map_copy.h"
#include "core/assets/index.h"
#include "services/ai/repair_history.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <optional>
#include "map_import.h"

namespace gams {
class EntityStudio final : public QWidget {
  public:
    explicit EntityStudio(QWidget* parent = nullptr);
    MapDraft* activeDraft() { return draft_ ? &*draft_ : nullptr; }
    bool takeOpeningScene(BrushScene& scene, BrushMeshCache& cache);
    void refreshDraft();
    void refreshTranslation(const QSet<int>& points, quint64 previous);
    void refreshPointOrigin(int id);
    const EntityIndex& entityIndex() const { return index_; }
    void refreshLanguageLabels();
    void selectEntity(int id);
    void inspectEntities(QList<int> ids);
    std::function<void()> documentChanged;
    std::function<void()> fgdChanged;
    std::function<void()> chooseMaps;
    bool openMap(const QString& path, const QString& filter = {});
    const QString& openedPath() const { return path_; }
    const QString& openError() const { return openError_; }
    bool isImported() const { return bool(importDirectory_); }
    bool importFgd(const QString& path);
    bool importFgds(const QStringList& paths);
    bool importFgds(const QStringList& paths, const QStringList& compilerFgds);
    const QStringList& gameFgdPaths() const { return gameFgds_; }
    const QStringList& fgdPaths() const { return fgdPaths_; }
    bool reviewMapCopy(const QString& newPath = {});
    Result<std::shared_ptr<PendingMapCopy>> prepareMapCopy(const MapDraft& draft, quint64 revision,
                                                           const QString& path, MapSaveMode mode = MapSaveMode::Copy);
    void adoptSavedMap();
    bool backupOnSave{};
    bool allowDiscard(QWidget* promptParent = nullptr);
    const std::optional<MapDraft>& draft() const { return draft_; }
    const FgdCatalog& catalog() const {return fgd_;}
    void placeAsset(const QString& relativeName);
    std::function<std::optional<assets::Index>()> assetEvidence;

  private:
    struct Row {
        QString key, value;
        QList<FieldLocation> fields;
        bool mixed{};
    };
    void rebuild(const QList<int>& retain);
    void publishDraft();
    void properties();
    void selectRow();
    void updateHint();
    void showLinks();
    void navigate(FieldLocation location);
    void apply(PairAction action);
    void templateDialog();
    void captureTemplate();
    void historyStep(bool forward);
    void popout();
    QList<int> selected() const;
    void feedback(const Error& err);
    PreparedMapScene* openingScene_{};
    std::optional<MapDraft> draft_;
    ai::RepairHistory repairHistory_;
    FgdCatalog fgd_;
    QStringList fgdPaths_;
    QStringList gameFgds_;
    QStringList compilerFgds_;
    using TemplateFields = QList<QPair<QString, QString>>;
    QMap<QString, TemplateFields> savedTemplates_;
    EntityIndex index_;
    QString path_, openError_;
    std::shared_ptr<QTemporaryDir> importDirectory_;
    QList<Row> rows_;
    QList<int> selection_;
    quint64 shownRevision_{};
    QTreeWidget tree_;
    QLineEdit search_, value_;
    QComboBox kind_, key_;
    QCheckBox group_{uiText("按实体类分组")};
    QCheckBox replaceMixed_{uiText("覆盖不同的值（可填空值）")};
    QLabel identity_, message_, hint_, selectionLabel_, schema_;
    QTableWidget table_;
    QListWidget links_;
    QWidget* panel_{};
    QVBoxLayout* panelHost_{};
    QPushButton set_{uiText("应用修改")}, add_{uiText("添加字段")}, remove_{uiText("删除字段")}, templates_{uiText("用模板创建点实体…")};
    QPushButton capture_{uiText("将所选实体存为模板…")};
    QPushButton undo_{uiText("撤销")}, redo_{uiText("重做")}, diff_{uiText("查看改动…")}, saveCopy_{uiText("另存 MAP 副本…")};
};
} // namespace gams
