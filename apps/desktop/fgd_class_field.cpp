#include "fgd_class_field.h"
#include "core/fgd/catalog.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QPainter>
#include <QScreen>
#include <QSet>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
namespace {
constexpr int sourceTipRole = Qt::UserRole + 1;

class SourceLabel final : public QLabel {
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().color(foregroundRole()));
        auto caption = text();
        const auto prefix = QStringLiteral("FGD · ");
        if (caption.startsWith(prefix) && fontMetrics().horizontalAdvance(caption) > contentsRect().width())
            caption.remove(0, prefix.size());
        painter.drawText(contentsRect(),Qt::AlignLeft | Qt::AlignVCenter,
                         fontMetrics().elidedText(caption,Qt::ElideMiddle,contentsRect().width()));
    }
};
} // namespace

void refreshFgdSources(QComboBox& classes, const FgdCatalog& catalog) {
    QMap<QString,QSet<QString>> paths;
    for (const auto& cls : catalog.classes())
        if (!cls.sourceFile.isEmpty())
            paths[QFileInfo(cls.sourceFile).fileName().toLower()].insert(cls.sourceFile);
    int widest = 0;
    const auto metrics = classes.fontMetrics();
    for (int row = 0; row < classes.count(); ++row) {
        const auto name = classes.itemText(row);
        const auto templateClass = classes.itemData(row, fgdClassNameRole);
        const auto it = catalog.classes().constFind((templateClass.isValid() ? templateClass.toString() : name).toLower());
        QString source, tip;
        if (it != catalog.classes().cend() && it->kind != "baseclass") {
            tip = it->description;
            if (!it->sourceFile.isEmpty()) {
                const QFileInfo file(it->sourceFile);
                source = file.fileName();
                if (paths.value(source.toLower()).size() > 1)
                    source = file.dir().dirName() + "/" + source;
                if (!tip.isEmpty()) tip += '\n';
                tip += "FGD · " + it->sourceFile;
            }
        }
        classes.setItemData(row,tip,sourceTipRole);
        classes.setItemData(row,source,Qt::AccessibleDescriptionRole);
        widest = std::max(widest, metrics.horizontalAdvance(name));
    }
    // Allow the popup to be wider than the dock, without expanding the dock itself.
    classes.view()->setMinimumWidth(std::min(widest + 48,classes.screen()->availableGeometry().width() * 3 / 4));
}

QLabel* fgdSourceLabel(const QString& name) {
    auto* source = new SourceLabel;
    source->setObjectName(name);
    source->setTextFormat(Qt::PlainText);
    source->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    return source;
}

QWidget* fgdClassField(QComboBox& classes, const FgdCatalog& catalog) {
    auto* field = new QWidget;
    auto* layout = new QVBoxLayout(field);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(2);
    layout->addWidget(&classes);
    auto* source = fgdSourceLabel(classes.objectName() + "Source");
    layout->addWidget(source);
    classes.setMaxVisibleItems(10);
    classes.setStyleSheet("QComboBox { combobox-popup: 0; }");
    classes.view()->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    refreshFgdSources(classes, catalog);
    const auto update = [&classes,source] {
        const int row = classes.isEditable() ? classes.findText(classes.currentText(),Qt::MatchFixedString)
                                             : classes.currentIndex();
        const auto name = classes.itemData(row,Qt::AccessibleDescriptionRole).toString();
        source->setText(name.isEmpty() ? QString() : "FGD · " + name);
        source->setToolTip(classes.itemData(row,sourceTipRole).toString());
        source->setVisible(!name.isEmpty());
    };
    QObject::connect(&classes,&QComboBox::currentTextChanged,source,update);
    QObject::connect(classes.model(),&QAbstractItemModel::dataChanged,source,
                     [&classes,update](const QModelIndex& first,const QModelIndex& last) {
        if (classes.currentIndex() >= first.row() && classes.currentIndex() <= last.row()) update();
    });
    update();
    return field;
}
} // namespace gams
