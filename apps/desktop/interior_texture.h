#pragma once
#include "brush_selection.h"
#include <QObject>

class QFrame;
class QLabel;
class QPushButton;
class QComboBox;
namespace gams {
class MapEditor;
struct TutorialAnswer;

class InteriorTexture final : public QObject {
  public:
    explicit InteriorTexture(MapEditor&);
    static bool matches(const QString&);
    TutorialAnswer answer(const QString&);
    static Result<QByteArray> practiceMap(MapEditor&);
    static void demonstrate(MapEditor&, const QString&);
    void drawPreview();
    void reset();
    bool cancel();
  private:
    bool current() const;
    void preview();
    void apply();
    MapEditor& editor;
    QFrame* panel{};
    QLabel* message{};
    QComboBox* texture{};
    QPushButton *confirm{}, *dismiss{};
    QUuid document;
    quint64 revision{}, ticket{};
    BrushKeys selection;
    QList<SurfaceEdit> edits;
    QList<QPair<QVector3D,QVector3D>> edges;
};
} // namespace gams
