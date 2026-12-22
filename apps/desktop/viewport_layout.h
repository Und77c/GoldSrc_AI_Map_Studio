#pragma once
#include <QMainWindow>
#include <QSettings>
#include <functional>

class QMdiArea;
class QActionGroup;
class QMdiSubWindow;
class QSplitter;
class QStackedWidget;
namespace gams {
// The editor supplies live map views. This widget owns their arrangement and window state.
class ViewportLayout final : public QMainWindow {
  public:
    using Factory = std::function<QWidget*(int)>;
    using ChangeMode = std::function<void(QWidget*, int)>;
    ViewportLayout(QWidget* singleView, QWidget* parent);
    ViewportLayout(Factory create, ChangeMode changeMode, QWidget* parent);
    QList<QWidget*> allViews() const;
    QWidget* activeView() const;
    void focused(QWidget* view);
    void installMenu(QMenu* menu, QSettings& settings, QMainWindow* outer);
    void documentOpened();
    void setDocumentTitle(const QString& title, bool modified);
    void revealDocument();
    QMdiSubWindow* mapWindow() const { return documentWindow; }
    void attachMapArea(QMdiArea* area);
    void displayMapArea();
    void detachMapArea();
    void showFourViews() { if (independent && !previewing) setIndependent(false); }
    void showPracticeGrid() { showFourViews(); equalize(); }
    void toggleMapWindow();
    std::function<void()> closeMap;
    void saveSession();
    void previewCamera(bool start);
    void setEditorActive(bool active);
    static constexpr int traditionalMode = 9, rayMode = 10;
    static QString rayToolTip(bool available);
    void setRayAvailable(bool available);
    bool rayAvailable() const { return rayEnabled; }
    static const QList<int>& perspectiveModes();
    static QString modeTitle(int mode);
    static QString modeMenuTitle(int mode);

  private:
    Factory create;
    ChangeMode changeMode;
    QWidget* gridPage;
    QMdiArea* mapArea;
    QMdiSubWindow* documentWindow;
    QStackedWidget* pages;
    QSplitter *rows{}, *upper{}, *lower{};
    QMdiArea* mdi;
    QList<QWidget*> fixed;
    int current{}, solo{-1}, priorSolo{-1}, priorCurrent{}, priorMode{};
    bool independent{}, previewing{}, seeded{};
    bool pendingDefault{}, pendingSession{};
    QSettings* prefs{};
    QMainWindow* mainFrame{};
    QAction *independentAction{}, *loadAction{}, *autoLoad{}, *fullScreenAction{};
    QActionGroup* mapCommands{};
    QAction *rayAction{}, *newRayAction{};
    bool rayEnabled{};
    bool editorActive{true};
    QByteArray originalChrome, originalOuter;
    QList<QByteArray> divided;
    QList<QByteArray> splits() const;
    void restoreSplits(const QList<QByteArray>& state);
    void maximizeGrid(int index);
    void selectView(QWidget* pane);
    void cycleView(int direction);
    QList<QWidget*> selectableViews() const;
    void setIndependent(bool on);
    QMdiSubWindow* addWindow(int mode);
    void setupDocument(QWidget* content);
    void equalize();
    void tileInDirection(Qt::Orientation direction);
    QVariantMap layoutState() const;
    void applyLayout(const QVariantMap& state);
    void saveDefault();
    void loadDefault();
    void reset();
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
};
} // namespace gams
