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

  private:
    QStackedWidget* pages;
    QMdiArea* area;
    bool switching{}, closing{}, firstShow{true};
    Window* documentFor(QMdiSubWindow* sub) const;
    void display(Window* document);
};
}
