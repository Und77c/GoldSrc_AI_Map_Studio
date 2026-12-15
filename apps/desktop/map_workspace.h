#pragma once
#include "window.h"

class QMdiArea;
class QMdiSubWindow;
class QStackedWidget;
class QTabBar;
class QToolButton;
namespace gams {
class MapWorkspace final : public QMainWindow {
  public:
    MapWorkspace();
    ~MapWorkspace() override;
    void offerBeginnerGuide();
    Window* activeDocument() const;
    QList<Window*> documents() const;
    Result<Window*> open(const std::function<Result<bool>(Window&)>& load);
    void activate(Window* document);
    void requestClose(Window* document);

  protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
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
    bool switching{}, closing{}, firstShow{true};
    bool confirmingExit{}, exitApproved{};
    QDialog* activeDialog() const;
    Window* documentFor(QMdiSubWindow* sub) const;
    Window* findDocument(const QString& path, const QString& projectRoot = {}) const;
    void refreshTabs();
    void reuse(Window* document, const Project& requested = {});
    void display(Window* document);
};
}
