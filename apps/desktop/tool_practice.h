#pragma once
#include <QObject>
#include <QEvent>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUuid>

class QAction;
class QLabel;
class QProgressBar;
class QPushButton;
class QToolBar;
class QWidget;

namespace gams {
namespace editorTools {
enum Tool {
    Select,
    Box,
    PointEntity,
    ClipBrush,
    Vertex,
    FacePaint,
    SampleTexture,
    Decal,
    Path,
    Magnify,
    CameraTool
};
}

class MapEditor;
class PracticeMark;

// One instance belongs to one synthetic document. Only successful editor operations
// can advance the course. Input events are used to diagnose misses and show previews.
class ToolPractice final : public QObject {
  public:
    explicit ToolPractice(MapEditor& editor);
    static constexpr int allTools = -1;
    static void demonstrate(MapEditor& editor, int tool);
    void passed(editorTools::Tool tool);
    void pause();
    void resume();
    bool isPaused() const { return paused; }
    void end();

  private:
    bool eventFilter(QObject*, QEvent*) override;
    void refresh();
    void retry();
    void pointAtMaterial();
    void showMark(QWidget* target, QRect area);
    void afterAttempt(int attempted, int nodes, bool confirm);
    void playFrame();
    void togglePlayback();
    void finishDemo(const QString& error = {});
    void sendMouse(QEvent::Type type, QPoint position);
    enum class Phase { Choose, Prepare, Press, Drag, Confirm, Verify, Done };
    Phase phase = Phase::Choose;
    QTimer playback;
    QUuid demoDocument;
    quint64 demoRevision{};
    int firstStep{}, lastStep{}, frame{};
    bool demonstrating{}, suspended{}, sending{}, succeeded{};
    QPoint start, finish;
    QAction* action(int step) const;
    MapEditor& e;
    QToolBar* rail;
    QPointer<QWidget> card;
    QPointer<PracticeMark> mark;
    QLabel *title, *description, *instruction, *feedback, *icon;
    QPushButton *exitButton, *recover, *pauseButton;
    QProgressBar* progress;
    int step{}, nodesBefore{};
    QString sampled;
    QPointer<QWidget> pane;
    bool ready{}, waiting{}, blocked{}, ended{}, paused{}, dragging{};
};
} // namespace gams
