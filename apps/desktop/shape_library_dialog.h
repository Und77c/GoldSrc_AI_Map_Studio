#pragma once
#include "shape_library.h"
#include <functional>
#include <QWidget>

class QComboBox;
namespace gams {
class QuickShapePanel final : public QWidget {
  public:
    static constexpr int itemValue = -3;
    QuickShapePanel(const ShapeLibrary&, QComboBox*, std::function<void(BrushClipboard)> place);
    void reloadFavorites();
    void showCurrent(bool box);
    std::optional<BrushClipboard> selection() const;

  private:
    ShapeLibrary library_;
    QComboBox* combo_;
    QList<ShapeEntry> entries_;
    class State;
    State* state_;
    QString activeKey_;
};
std::optional<BrushClipboard> chooseLibraryShape(QWidget*, const ShapeLibrary&,
                                                 const std::function<Result<BrushClipboard>()>& capture);
} // namespace gams
