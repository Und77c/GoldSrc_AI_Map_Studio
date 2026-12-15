#pragma once
#include "brush_reshape.h"
#include <QObject>

class QFrame;
class QLabel;
class QPushButton;
namespace gams {
class MapEditor;
struct TutorialAnswer;

// Half-open ranges in the *result* MAP. One target can produce several brushes.
struct CarveOutput {
    qsizetype begin{}, end{};
    QVector3D low, high;
    bool box{};
    // Original convex half-spaces and outward caps from this cutter only.
    QList<BrushPlane> limits;
    QList<decltype(MapFace::points)> caps;
    int first{}, last{};
};

struct CarveRepair {
    std::shared_ptr<MapDraft> prepared;
    QList<SceneBrush> pieces;
    QString description;
};

struct CarveMetrics {
    float depth{1000}, minArea{1000}, maxArea{}, shortest{1000}, clearance{1};
    int shortEdges{};
    bool sliver() const { return depth < .31f && minArea < .4f; }
    QString warning() const;
};
CarveMetrics measureCarve(const SceneBrush&, QList<int>* smallFaces = nullptr);

class CarveReview final : public QObject {
  public:
    explicit CarveReview(MapEditor&);
    void reset();
    void inspect(const QList<CarveOutput>&);
    void drawPreview();
    bool cancel();
    TutorialAnswer answer(const QString& request);
  private:
    struct Issue {
        QPair<int,int> key;
        QString text;
        CarveOutput source;
        bool urgent{};
    };
    bool current() const;
    void locate(int index);
    void focusPiece(QVector3D low, QVector3D high);
    void preview(bool findPair = false);
    void apply();
    void display(const QString& text);
    MapEditor& editor;
    QUuid document;
    quint64 version{};
    int count{}, index{};
    QList<Issue> issues;
    std::optional<CarveRepair> plan;
    QFrame* panel{};
    QLabel* message{};
    QPushButton *next{}, *showPreview{}, *confirm{}, *dismiss{};
};
} // namespace gams
