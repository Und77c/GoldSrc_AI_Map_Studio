#pragma once
#include <QDialog>
#include <QProcess>

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
namespace gams {
class McpServiceDialog final : public QDialog {
  public:
    explicit McpServiceDialog(QWidget* parent);
    ~McpServiceDialog() override;
  private:
    QProcess host;
    QSpinBox* port;
    QLineEdit* endpoint;
    QLabel* status;
    QPushButton *start, *stop, *copy;
    bool stopping{};
    void idle(const QString& message);
};
}
