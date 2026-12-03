#pragma once
#include <QStringList>
#include <QWidget>
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QScrollArea;
class QSortFilterProxyModel;
class QTableView;
namespace gams {
class WadTable;
class WadCanvas;
class WadPalette;
class WadBrowser final : public QWidget {
  public:
    explicit WadBrowser(QWidget* parent = nullptr);
    bool openWads(const QStringList& paths,const QString& expectedHash={},int entry=-1);

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void selectEntry();
    void updateMip();
    void resizeCanvas();
    void inspectPixel(QPoint p);
    void inspectColor(int index, const QString& prefix = {});
    int sourceRow() const;
    WadTable* catalog;
    QSortFilterProxyModel* proxy;
    QTableView* table;
    QLineEdit* filter;
    QComboBox *mip, *zoom;
    QCheckBox* mask;
    QLabel *title, *details, *sample, *notice, *count;
    QScrollArea* scroll;
    WadCanvas* canvas;
    WadPalette* palette;
};
} // namespace gams
