#pragma once
#include "window.h"

class QMdiArea;
class QMdiSubWindow;
class QStackedWidget;
class QTabBar;
class QToolButton;
namespace gams {
class BspPage;
class ViewportLayout;
class MapWorkspace final : public QMainWindow {
  public:
    enum class Start { Blank, Choose };
    explicit MapWorkspace(Start start = Start::Blank);
    ~MapWorkspace() override;
    void offerBeginnerGuide();
    void openStartupMaps(const QStringList& paths);
    Window* activeDocument() const;
    BspPage* activeBsp() const;
    Result<BspPage*> openBsp(const QString& path);
    QList<Window*> documents() const;
    Result<Window*> open(const std::function<Result<bool>(Window&)>& load);
    void activate(Window* document);
    void requestClose(Window* document);

  protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
#endif

  private:
    friend class Window;
    QStackedWidget* pages;
    QMdiArea* area;
    QTabBar* tabs;
    QToolButton* mapList;
    QMenu* emptyFileMenu;
    QAction* createMapAction;
    QAction* loadMapAction;
    QWidget* welcome{};
    void updateTitleBar();
    void showStartPage();
    void openFiles(const QStringList& paths, const QString& filter = {});
    bool switching{}, closing{}, firstShow{true};
    bool confirmingExit{}, exitApproved{};
    QDialog* activeDialog() const;
    QMainWindow* pageAt(int index) const;
    QMainWindow* documentFor(QMdiSubWindow* sub) const;
    static ViewportLayout* views(QMainWindow* page);
    static QString pagePath(QMainWindow* page);
    void populateMapMenu(QMenu* menu);
    void addPage(QMainWindow* page);
    void activatePage(QMainWindow* page);
    void closePage(QMainWindow* page);
    Window* findDocument(const QString& path, const QString& projectRoot = {}) const;
    void refreshTabs();
    void updateBspLayout();
    void reuse(Window* document, const Project& requested = {});
    void display(QMainWindow* page);
};
}
