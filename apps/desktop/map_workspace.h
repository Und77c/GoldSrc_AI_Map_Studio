#pragma once
#include "window.h"

class QMdiArea;
class QMdiSubWindow;
class QStackedWidget;
namespace gams {
class MapWorkspace final : public QMainWindow {
  public:
    MapWorkspace();
    ~MapWorkspace() override;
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
    QStackedWidget* pages;
    QMdiArea* area;
    QMenu* emptyFileMenu;
    bool switching{}, closing{}, firstShow{true};
    bool confirmingExit{}, exitApproved{};
    QDialog* activeDialog() const;
    Window* documentFor(QMdiSubWindow* sub) const;
    void display(Window* document);
};
}
