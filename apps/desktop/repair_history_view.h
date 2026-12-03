#pragma once
#include "services/ai/repair_history.h"
#include <QDialog>

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
namespace gams {
class RepairHistoryDialog final : public QDialog {
  public:
    RepairHistoryDialog(const ai::RepairHistory& history, const MapDraft& draft, QWidget* parent = nullptr);
    bool exportSelected(const QString& destination = {});

  private:
    void refresh();
    const MapDraft& draft_;
    QList<QJsonObject> records_;
    QTableWidget* table_{};
    QTableWidget* fields_{};
    QLabel* result_{};
    QPlainTextEdit* preview_{};
    QLabel* status_{};
    QPushButton* export_{};
    QByteArray reviewed_;
};
} // namespace gams
