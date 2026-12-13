#include "ui_language.h"
#include "map_review.h"
#include <QAbstractTableModel>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

namespace gams {
namespace {
class ChangeTable final : public QAbstractTableModel {
  public:
    ChangeTable(const MapDraft& draft, QObject* parent)
        : QAbstractTableModel(parent), original(draft.original()), current(draft.document()),
          changes(draft.changes()), utf8(original.originalBytes().isValidUtf8()) {}
    int rowCount(const QModelIndex& parent = {}) const override {
        return parent.isValid() ? 0 : int(changes.size());
    }
    int columnCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : 5; }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
            const QStringList labels{uiText("改动"), uiText("实体编号"), uiText("字段编号"), uiText("原字段和值"), uiText("草稿中的字段和值")};
            return labels.value(section);
        }
        return QAbstractTableModel::headerData(section, orientation, role);
    }
    QVariant data(const QModelIndex& idx, int role) const override {
        if (!idx.isValid() || (role != Qt::DisplayRole && role != Qt::ToolTipRole))
            return {};
        const auto& c = changes[idx.row()];
        switch (idx.column()) {
        case 0:
            if (c.originalRow < 0)
                return c.originalEntityRow < 0 ? uiText("新实体的字段") : uiText("已新增");
            return c.currentRow < 0 ? uiText("已删除") : uiText("已修改");
        case 1:
            return c.entityId;
        case 2:
            return c.pairId;
        default:
            const bool old = idx.column() == 3;
            const auto row = old ? c.originalRow : c.currentRow;
            if (row < 0)
                return {};
            const auto& doc = old ? original : current;
            const auto& p = doc.entities()[old ? c.originalEntityRow : c.entityRow].pairs[row];
            if (role == Qt::ToolTipRole)
                return QString(uiText("字节范围 [%1, %2)")).arg(p.span.begin).arg(p.span.end);
            const auto raw =
                '"' + doc.view(p.key).toByteArray() + "\" \"" + doc.view(p.value).toByteArray() + '"';
            return utf8 ? QString::fromUtf8(raw) : QString::fromLatin1(raw);
        }
    }

  private:
    MapDocument original, current;
    QList<FieldChange> changes;
    bool utf8;
};

// All changed bytes are inside these two ranges, including edits that affect trivia only.
QString byteRange(const QByteArray& from, const QByteArray& to) {
    qsizetype first = 0, left = from.size(), right = to.size();
    while (first < left && first < right && from[first] == to[first])
        ++first;
    if (first == left && first == right)
        return uiText("字节完全相同");
    while (left > first && right > first && from[left - 1] == to[right - 1]) {
        --left;
        --right;
    }
    auto excerpt = [first](const QByteArray& bytes, qsizetype end) {
        const auto count = end - first;
        const auto sample = bytes.mid(first, std::min<qsizetype>(count, 32)).toHex(' ');
        return QString("[%1, %2)  %3%4")
            .arg(first)
            .arg(end)
            .arg(QString::fromLatin1(sample), count > 32 ? " …" : "");
    };
    return excerpt(from, left) + "\n→ " + excerpt(to, right);
}
} // namespace
MapReview::MapReview(const MapDraft& draft, const Result<DiskSource>& disk, const QString& destination,
                     QWidget* parent)
    : QDialog(parent) {
    const bool exporting = !destination.isEmpty();
    setWindowTitle(exporting ? uiText("确认保存 MAP 副本") : uiText("查看草稿改动"));
    setObjectName("mapReview");
    resize(860, 560);
    auto* layout = new QVBoxLayout(this);
    auto label = [&](const QString& content) {
        auto* widget = new QLabel;
        widget->setTextFormat(Qt::PlainText);
        widget->setTextInteractionFlags(Qt::TextSelectableByMouse);
        widget->setWordWrap(true);
        widget->setText(content);
        layout->addWidget(widget);
        return widget;
    };
    label(uiText("源文件 %1\n打开时的 SHA256 %2\n草稿 r%3 · SHA256 %4")
              .arg(draft.sourcePath(), draft.original().sha256())
              .arg(draft.revision())
              .arg(draft.document().sha256()));
    auto* table = new QTableView;
    table->setObjectName("mapChangeTable");
    table->setModel(new ChangeTable(draft, table));
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    for (int column : {0, 1, 2})
        table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    layout->addWidget(table, 1);
    label(uiText("%1 处字段改动 · 原文件与草稿的字节差异\n%2")
              .arg(table->model()->rowCount())
              .arg(byteRange(draft.original().originalBytes(), draft.document().originalBytes())));
    const bool conflict = disk && disk.value().fingerprint != draft.original().sha256();
    if (conflict) {
        const auto& observed = disk.value();
        label(observed.fingerprint == "missing"
                  ? uiText("源文件已丢失，仍可保存当前草稿。")
                  : uiText("磁盘中的源文件已有改动 · SHA256 ") + observed.fingerprint +
                        uiText("\n草稿与磁盘文件的字节差异\n") +
                        byteRange(draft.document().originalBytes(), observed.bytes))
            ->setObjectName("mapSourceConflict");
    } else if (!disk) {
        label(disk.error().message);
    }
    if (exporting)
        label(uiText("新 MAP 文件 ") + destination);
    auto* buttons = new QDialogButtonBox(exporting ? QDialogButtonBox::Cancel : QDialogButtonBox::Close);
    if (exporting) {
        auto* save =
            buttons->addButton(conflict ? uiText("导出当前草稿") : uiText("保存副本"),
                               QDialogButtonBox::AcceptRole);
        save->setObjectName("confirmMapCopy");
        save->setEnabled(bool(disk));
        buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
        buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    } else {
        buttons->button(QDialogButtonBox::Close)->setText(uiText("关闭"));
    }
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}
} // namespace gams
