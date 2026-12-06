#pragma once
#include "core/map_core/entity_index.h"
#include "viewport_diagnostics.h"
#include <QDialog>

class QComboBox;
class QLabel;
class QListWidget;
class QLineEdit;
class QSpinBox;
class QTableWidget;
namespace gams::lab {
class LabCanvas;
class ViewportLab final : public QDialog {
  public:
    ViewportLab(const MapDraft&, const FgdCatalog&, const BrushScene&, const QHash<QString, QImage>&,
                EditorCamera, QWidget* parent = nullptr);
    Result<bool> loadFile(const QString& path);
    EditorCamera camera() const;
    std::optional<FaceKey> editFace;

  private:
    const MapDraft& draft;
    const BrushScene& scene;
    LabCanvas* canvas;
    QListWidget *hits, *issues;
    QTableWidget* fields;
    QComboBox *mode, *bookmarks;
    QLabel *surface, *files;
    QWidget* portalControls;
    QSpinBox *portalRegion, *portalDestination;
    QLineEdit* portalSummary;
    Overlay portalData;
    QList<Candidate> candidates;
    QList<FieldLocation> problems;
    QString bspPath, portalPath, leakPath, settingsKey;
    void pick(QPoint pixel);
    void updatePortalSelection();
    void selectHit(int row);
    void showFields(int entity, int row);
    void locateIssue(int index);
    void saveCamera();
    void restoreCamera();
    void persistCameras();
};
} // namespace gams::lab
