#pragma once
#include <QVariantMap>
#include <QWidget>

class QTableWidget;
class QSlider;
class QDoubleSpinBox;
class QPushButton;
namespace gams {
class GameTextures final : public QWidget {
  public:
    GameTextures();
    QVariantMap values() const;
    void restore(const QVariantMap&);
    void addFiles(const QStringList&);

  protected:
    void showEvent(QShowEvent*) override;

  private:
    QTableWidget* table;
    QSlider* brightness;
    QDoubleSpinBox* scale;
    QPushButton *remove, *up, *down;
    void updateRow(int row);
    void updateButtons();
    void move(int offset);
};
} // namespace gams
