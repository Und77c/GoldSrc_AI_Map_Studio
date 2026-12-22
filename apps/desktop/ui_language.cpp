#include "ui_language.h"

#include <QAbstractButton>
#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QFile>
#include <QGroupBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QAbstractItemModel>
#include <QTreeWidgetItemIterator>
#include <QMenu>
#include <QPointer>
#include <QSettings>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QTranslator>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <array>
#include <atomic>

namespace gams {
QString studioTitle() {
    // Keep the machine-readable version for diagnostics, update checks and filenames.
    const auto version = QCoreApplication::applicationVersion();
    const auto title = QStringLiteral("GoldSrc AI Map Studio");
    if (version.isEmpty()) return title;
    static const QRegularExpression beta(R"(^0\.1\.0-beta\.([1-9]\d*)(?:-fix\.([1-9]\d*))?$)");
    const auto match = beta.match(version);
    if (match.hasMatch()) {
        const auto label = match.captured(2).isEmpty()
            ? uiText("Beta版 %1").arg(match.captured(1))
            : uiText("Beta版 %1 Fix %2").arg(match.captured(1), match.captured(2));
        return title + ' ' + label;
    }
    return title + ' ' + version;
}

namespace {
struct Language { const char* code; const char* name; };
constexpr std::array languages{Language{"zh-CN", "简体中文"}, Language{"en", "English"},
                               Language{"ru", "Русский"}, Language{"ja", "日本語"}, Language{"ko", "한국어"}};
std::atomic<int> active{0};

int languageIndex(const QString& code) {
    for (int i = 0; i < int(languages.size()); ++i)
        if (code == languages[i].code) return i;
    return 0;
}

struct Catalog {
    using Labels = std::array<QString, languages.size()>;
    QHash<QByteArray, Labels> entries;
    QHash<const QChar*, QByteArray> sources;

    Catalog() {
        for (int i = 1; i < int(languages.size()); ++i) {
            QFile file(QString(":/i18n/%1.json").arg(languages[i].code));
            if (!file.open(QIODevice::ReadOnly)) continue;
            const auto json = QJsonDocument::fromJson(file.readAll()).object();
            for (auto it = json.begin(); it != json.end(); ++it) {
                const auto key = it.key().toUtf8();
                auto& labels = entries[key];
                if (labels[0].isEmpty()) labels[0] = QString::fromUtf8(key);
                labels[i] = it.value().toString();
            }
        }
        // Widget properties share QString storage with these immutable labels. This
        // identifies application text without matching user input, names or file paths.
        for (auto it = entries.cbegin(); it != entries.cend(); ++it)
            for (const auto& label : it.value())
                if (!label.isEmpty()) sources.insert(label.constData(), it.key());
    }

    QString lookup(const QByteArray& key) const {
        const auto it = entries.constFind(key);
        if (it == entries.cend()) return QString::fromUtf8(key);
        const auto& labels = it.value();
        const auto& selected = labels[active.load()];
        return selected.isEmpty() ? labels[0] : selected;
    }

    QString replacement(const QString& old) const {
        const auto it = sources.constFind(old.constData());
        return it == sources.cend() ? QString() : lookup(it.value());
    }
};
const Catalog& catalog() {
    static const Catalog instance;
    return instance;
}

// Standard Qt buttons also appear in message boxes and input dialogs created after a switch.
class StandardButtons final : public QTranslator {
  public:
    using QTranslator::QTranslator;
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* source, const char*, int) const override {
        if (qstrcmp(context, "QPlatformTheme") && qstrcmp(context, "QDialogButtonBox")
            && qstrcmp(context, "QMessageBox")) return {};
        static const QHash<QByteArray, const char*> labels{
            {"OK","确定"}, {"Cancel","取消"}, {"Close","关闭"}, {"Apply","应用"}, {"Help","帮助"},
            {"Yes","是"}, {"No","否"}, {"Open","打开"}, {"Save","保存"}, {"Discard","放弃更改"},
            {"Retry","重试"}, {"Restore Defaults","恢复默认值"}, {"Reset","重置"}};
        const auto* label = labels.value(QByteArray(source).replace("&", ""));
        return label ? uiText(label) : QString();
    }
};

void updateProperty(QObject& object, const char* property) {
    const auto old = object.property(property).toString();
    const auto next = catalog().replacement(old);
    if (!next.isNull() && next.constData() != old.constData()) object.setProperty(property, next);
}

void updateItems(QWidget* widget) {
    if (auto* tabs = qobject_cast<QTabWidget*>(widget)) {
        for (int i = 0; i < tabs->count(); ++i) {
            const auto next = catalog().replacement(tabs->tabText(i));
            if (!next.isNull()) tabs->setTabText(i, next);
        }
    } else if (auto* combo = qobject_cast<QComboBox*>(widget)) {
        const QSignalBlocker block(combo);
        for (int i = 0; i < combo->count(); ++i) {
            const auto next = catalog().replacement(combo->itemText(i));
            if (!next.isNull()) combo->setItemText(i, next);
            const auto tip = catalog().replacement(combo->itemData(i, Qt::ToolTipRole).toString());
            if (!tip.isNull()) combo->setItemData(i, tip, Qt::ToolTipRole);
        }
        updateProperty(*combo, "placeholderText");
        if (combo->objectName() == "viewportModePicker") combo->adjustSize();
    } else if (auto* table = qobject_cast<QTableWidget*>(widget)) {
        const QSignalBlocker block(table);
        for (int i = 0; i < table->columnCount(); ++i) {
            if (auto* item = table->horizontalHeaderItem(i)) {
                const auto next = catalog().replacement(item->text());
                if (!next.isNull()) item->setText(next);
            }
        }
        for (int row = 0; row < table->rowCount(); ++row)
            for (int col = 0; col < table->columnCount(); ++col)
                if (auto* item = table->item(row, col)) {
                    const auto next = catalog().replacement(item->text());
                    if (!next.isNull()) item->setText(next);
                }
    } else if (auto* tree = qobject_cast<QTreeWidget*>(widget)) {
        const QSignalBlocker block(tree);
        for (int i = 0; i < tree->columnCount(); ++i) {
            const auto next = catalog().replacement(tree->headerItem()->text(i));
            if (!next.isNull()) tree->headerItem()->setText(i, next);
        }
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            for (int col = 0; col < (*it)->columnCount(); ++col) {
                const auto next = catalog().replacement((*it)->text(col));
                if (!next.isNull()) (*it)->setText(col, next);
            }
    } else if (auto* list = qobject_cast<QListWidget*>(widget)) {
        const QSignalBlocker block(list);
        for (int i = 0; i < list->count(); ++i) {
            auto* item = list->item(i);
            const auto next = catalog().replacement(item->text());
            if (!next.isNull()) item->setText(next);
        }
    } else if (auto* view = qobject_cast<QTableView*>(widget); view && view->model()) {
        const auto* model = view->model();
        if (model->columnCount())
            view->model()->headerDataChanged(Qt::Horizontal, 0, model->columnCount() - 1);
    }
}

void updateWidget(QWidget& widget) {
    for (const auto* name : {"windowTitle", "toolTip", "statusTip", "accessibleName", "accessibleDescription"})
        updateProperty(widget, name);
    if (qobject_cast<QAbstractButton*>(&widget) || qobject_cast<QLabel*>(&widget)) updateProperty(widget, "text");
    if (qobject_cast<QGroupBox*>(&widget) || qobject_cast<QMenu*>(&widget)) updateProperty(widget, "title");
    if (qobject_cast<QLineEdit*>(&widget) || qobject_cast<QPlainTextEdit*>(&widget) || qobject_cast<QTextEdit*>(&widget))
        updateProperty(widget, "placeholderText");
    if (qobject_cast<QAbstractSpinBox*>(&widget)) {
        updateProperty(widget, "specialValueText");
        if (qobject_cast<QSpinBox*>(&widget) || qobject_cast<QDoubleSpinBox*>(&widget)) {
            updateProperty(widget, "prefix");
            updateProperty(widget, "suffix");
        }
    }
    updateItems(&widget);
    if (auto* layout = widget.layout()) layout->invalidate();
    widget.updateGeometry();
    widget.update();
}
}

void loadUiLanguage(const QSettings& settings) {
    active = languageIndex(settings.value(languageSetting).toString());
    static QPointer<StandardButtons> buttons;
    if (!buttons && QCoreApplication::instance()) {
        buttons = new StandardButtons(QCoreApplication::instance());
        QCoreApplication::installTranslator(buttons);
    }
}

bool switchUiLanguage(const QString& code, QWidget& window) {
    const int next = languageIndex(code);
    if (active.exchange(next) == next) return false;
    for (auto* action : window.findChildren<QAction*>())
        for (const auto* name : {"text", "iconText", "toolTip", "statusTip", "whatsThis"}) updateProperty(*action, name);
    updateWidget(window);
    for (auto* widget : window.findChildren<QWidget*>()) updateWidget(*widget);
    return true;
}

void populateLanguageChoice(QComboBox& choice, const QSettings& settings) {
    for (const auto& language : languages) choice.addItem(QString::fromUtf8(language.name), language.code);
    choice.setCurrentIndex(languageIndex(settings.value(languageSetting).toString()));
}

QString uiLanguage() { return QString::fromLatin1(languages[active.load()].code); }
QString uiText(const char* source) {
    return catalog().lookup(QByteArray::fromRawData(source, qstrlen(source)));
}
QString manualSource(const QString& filename) {
    const auto language = uiLanguage();
    return language == "zh-CN" ? "qrc:/manual/" + filename : "qrc:/manual/" + language + '/' + filename;
}
} // namespace gams
