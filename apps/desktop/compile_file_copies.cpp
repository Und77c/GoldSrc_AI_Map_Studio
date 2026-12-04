#include "ui_language.h"
#include "compile_file_copies.h"
#include <QAbstractItemDelegate>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace gams {
QList<StageFileCopy> stageFileCopies(const QVariantList& rows) {
    QList<StageFileCopy> result;
    for (const auto& entry : rows) {
        const auto row = entry.toMap();
        result.append({row.value("source").toString(), row.value("destination").toString(),
                       row.value("enabled", true).toBool()});
    }
    return result;
}
std::optional<QVariantList> editStageFileCopies(QWidget* parent, Stage stage, const QVariantList& rows,
                                               const QString& defaultSource, bool addNew) {
    QDialog dialog(parent);
    const auto stageName = stageNames[int(stage)];
    dialog.setWindowTitle(stageName + uiText(" · 复制文件"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(uiText("勾选要复制的文件，双击修改名称。副本保存在本次构建的 exports/") + stageName + "/。"));
    auto* table = new QTableWidget(0, 2);
    table->setObjectName("copyFileRows");
    table->setHorizontalHeaderLabels({uiText("构建目录中的源文件"), uiText("副本名称")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table);
    auto append = [table](const StageFileCopy& copy) {
        const int row = table->rowCount();
        table->insertRow(row);
        auto* source = new QTableWidgetItem(copy.source);
        source->setFlags(source->flags() | Qt::ItemIsUserCheckable);
        source->setCheckState(copy.enabled ? Qt::Checked : Qt::Unchecked);
        table->setItem(row, 0, source);
        table->setItem(row, 1, new QTableWidgetItem(copy.destination));
        table->setCurrentCell(row, 0);
    };
    for (const auto& copy : stageFileCopies(rows)) append(copy);
    if (addNew) append({defaultSource, defaultSource});
    auto* actions = new QHBoxLayout;
    layout->addLayout(actions);
    auto button = [&](const QString& name, const QString& id) {
        auto* b = new QPushButton(name);
        b->setObjectName(id);
        b->setAutoDefault(false);
        actions->addWidget(b);
        return b;
    };
    auto* add = button(uiText("新建"), "addFileCopy");
    auto* remove = button(uiText("移除"), "removeFileCopy");
    auto* up = button(uiText("上移"), "moveFileCopyUp");
    auto* down = button(uiText("下移"), "moveFileCopyDown");
    auto sync = [=] {
        const int row = table->currentRow();
        remove->setEnabled(row >= 0);
        up->setEnabled(row > 0);
        down->setEnabled(row >= 0 && row + 1 < table->rowCount());
    };
    auto move = [=](int delta) {
        const int row = table->currentRow(), target = row + delta;
        if (row < 0 || target < 0 || target >= table->rowCount()) return;
        auto* source = table->takeItem(row, 0);
        auto* dest = table->takeItem(row, 1);
        table->removeRow(row);
        table->insertRow(target);
        table->setItem(target, 0, source);
        table->setItem(target, 1, dest);
        table->setCurrentCell(target, 0);
        sync();
    };
    QObject::connect(add, &QPushButton::clicked, &dialog, [=] {
        append({defaultSource, defaultSource});
        sync();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [=] { table->removeRow(table->currentRow()); sync(); });
    QObject::connect(up, &QPushButton::clicked, &dialog, [=] { move(-1); });
    QObject::connect(down, &QPushButton::clicked, &dialog, [=] { move(1); });
    QObject::connect(table, &QTableWidget::currentCellChanged, &dialog, sync);
    sync();
    auto* error = new QLabel;
    error->setTextFormat(Qt::PlainText);
    error->setVisible(false);
    layout->addWidget(error);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QVariantList result;
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        result.clear();
        for (int i = 0; i < table->rowCount(); ++i) {
            // OK can arrive while a cell editor still owns the most recent text.
            for (int column = 0; column < table->columnCount(); ++column) {
                const auto index = table->model()->index(i, column);
                if (auto* editor = table->indexWidget(index))
                    table->itemDelegateForIndex(index)->setModelData(editor, table->model(), index);
            }
            const auto* source = table->item(i, 0);
            result << QVariantMap{{"source", source->text().trimmed()},
                                  {"destination", table->item(i, 1)->text().trimmed()},
                                  {"enabled", source->checkState() == Qt::Checked}};
        }
        const auto issue = fileCopyError(stageFileCopies(result));
        if (issue.isEmpty()) dialog.accept();
        else { error->setText(issue); error->show(); }
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return {};
    return result;
}
}
