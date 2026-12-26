#pragma once

#include <QWidget>
#include <QKeySequence>
#include <QMap>

class QKeySequenceEdit;
class QSettings;
class QTableWidget;
class QLabel;

namespace gams {
class Window;

void installEditorShortcuts(Window& window, const QSettings& settings);

class EditorShortcuts final : public QWidget {
  public:
    explicit EditorShortcuts(Window& window);
    bool valid();
    void apply(QSettings& settings);

  private:
    struct Binding {
        QString id, title;
        QKeySequence original, key;
    };
    QList<Binding> bindings;
    QMap<QKeySequence, QString> fixed;
    QTableWidget* table;
    QKeySequenceEdit* input;
    QLabel* current;
    QLabel* message;
    void selectRow();
    void updateKeys();
    QString conflict(int row) const;
};
}
