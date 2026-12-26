#include "editor_shortcuts.h"
#include "ui_language.h"
#include "window.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
namespace {
constexpr auto defaults = "editorShortcutDefault";
constexpr auto setting = "editor/shortcuts";

QString display(const QKeySequence& key) {
    return key.isEmpty() ? QStringLiteral("—") : key.toString(QKeySequence::NativeText);
}

QString commandName(const QAction& action) {
    if (action.objectName() == "smallerGrid") return uiText("减小吸附间距");
    if (action.objectName() == "largerGrid") return uiText("增大吸附间距");
    return action.text();
}

// Only expose commands that belong to the map. Tool dialogs have independent bindings.
bool editable(const QAction& action) {
    static const QSet<QString> commands{
        "centerSelection3D", "centerSelection2D", "frameWholeMap", "maximizeView", "equalizeViews",
        "fullScreenLayout", "newViewWindow", "saveViewLayout", "loadViewLayout", "resetViewLayout",
        "newEditorMap", "openEditorMap", "saveEditorMap", "saveEditorMapAs", "repeatMapExport",
        "compileEditorDraft", "editorBuildOptions", "exportCompileMessages", "openQuestions", "openEntityGuide",
        "measureDistance", "toggleGridLines", "smallerGrid", "largerGrid",
        "toggle_mapFilterDock", "toggle_mapTextureDock", "toggle_mapPropertiesDock", "toggle_editorMessages"
    };
    return commands.contains(action.objectName()) ||
           (action.shortcutContext() == Qt::WidgetShortcut && !action.objectName().isEmpty() &&
            action.shortcuts().size() == 1);
}

void setBinding(Window& window, QAction& action, const QVariantMap& overrides) {
    const auto id = action.objectName();
    const auto original = action.property(defaults).value<QKeySequence>();
    auto key = original;
    if (overrides.contains(id)) {
        const auto text = overrides.value(id).toString();
        const auto saved = QKeySequence::fromString(text, QKeySequence::PortableText);
        if (text.isEmpty() || (saved.count() == 1 && saved[0].key() != Qt::Key_unknown)) key = saved;
    }
    if (key == action.shortcut()) return;
    action.setShortcut(key);
    const auto tip = key.isEmpty() ? commandName(action) : QString("%1 (%2)").arg(commandName(action), display(key));
    if (id == "toggleGridLines") {
        if (auto* line = window.findChild<QToolButton*>("showGridLines")) line->setToolTip(tip);
    } else if (action.actionGroup() || id == "smallerGrid" || id == "largerGrid") {
        action.setToolTip(tip);
    }
}
}

void installEditorShortcuts(Window& window, const QSettings& settings) {
    const auto overrides = settings.value(setting).toMap();
    for (const auto* id : {"mapFilterDock", "mapTextureDock", "mapPropertiesDock", "editorMessages"}) {
        if (auto* dock = window.findChild<QDockWidget*>(id))
            dock->toggleViewAction()->setObjectName("toggle_" + dock->objectName());
    }
    for (auto* action : window.findChildren<QAction*>()) {
        if (!editable(*action)) continue;
        action->setProperty(defaults, QVariant::fromValue(action->shortcut()));
        setBinding(window, *action, overrides);
    }
}

EditorShortcuts::EditorShortcuts(Window& window) {
    setObjectName("editorShortcuts");
    for (auto* action : window.findChildren<QAction*>()) {
        const auto original = action->property(defaults);
        if (original.isValid()) {
            bindings.append({action->objectName(), commandName(*action), original.value<QKeySequence>(), action->shortcut()});
        } else {
            for (const auto& key : action->shortcuts()) fixed.insert(key, action->text());
        }
    }
    const QStringList first{"frameWholeMap", "centerSelection2D", "centerSelection3D"};
    std::stable_sort(bindings.begin(), bindings.end(), [&](const auto& a, const auto& b) {
        return first.indexOf(a.id) > first.indexOf(b.id);
    });
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* search = new QLineEdit;
    search->setObjectName("shortcutSearch");
    search->setPlaceholderText(uiText("搜索命令或快捷键"));
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    table = new QTableWidget(bindings.size(), 3);
    table->setObjectName("shortcutTable");
    table->setHorizontalHeaderLabels({uiText("命令"), uiText("快捷键"), uiText("默认值")});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int col : {1, 2}) table->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setMinimumHeight(175);
    layout->addWidget(table, 1);
    for (int i = 0; i < bindings.size(); ++i) {
        const auto& binding = bindings.at(i);
        auto* name = new QTableWidgetItem(binding.title);
        name->setData(Qt::UserRole, binding.id);
        name->setToolTip(binding.title);
        table->setItem(i, 0, name);
        table->setItem(i, 1, new QTableWidgetItem);
        table->setItem(i, 2, new QTableWidgetItem(display(binding.original)));
    }
    current = new QLabel;
    current->setTextFormat(Qt::PlainText);
    current->setWordWrap(true);
    layout->addWidget(current);
    auto* line = new QHBoxLayout;
    layout->addLayout(line);
    input = new QKeySequenceEdit;
    input->setObjectName("shortcutInput");
    input->setMaximumSequenceLength(1);
    input->setAccessibleName(uiText("快捷键"));
    line->addWidget(input, 1);
    auto button = [&](const char* id, const char* label) {
        auto* b = new QPushButton(uiText(label));
        b->setObjectName(id);
        b->setAutoDefault(false);
        line->addWidget(b);
        return b;
    };
    auto* clear = button("clearShortcut", "清除");
    auto* reset = button("resetShortcut", "恢复默认");
    auto* resetAll = button("resetAllShortcuts", "全部恢复默认");
    message = new QLabel;
    message->setObjectName("shortcutStatus");
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    message->setMinimumHeight(2 * fontMetrics().lineSpacing());
    layout->addWidget(message);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& query) {
        int firstMatch = -1;
        for (int i = 0; i < bindings.size(); ++i) {
            const auto& b = bindings.at(i);
            const bool match = (b.title + " " + display(b.key) + " " + display(b.original))
                               .contains(query.trimmed(), Qt::CaseInsensitive);
            table->setRowHidden(i, !match);
            if (match && firstMatch < 0) firstMatch = i;
        }
        table->setCurrentCell(firstMatch, 0);
    });
    connect(table, &QTableWidget::currentCellChanged, this, [=, this] {
        const bool selected = table->currentRow() >= 0;
        for (auto* b : {clear, reset}) b->setEnabled(selected);
        input->setEnabled(selected);
        selectRow();
    });
    connect(table, &QTableWidget::cellDoubleClicked, input, [this] { input->setFocus(); });
    connect(input, &QKeySequenceEdit::keySequenceChanged, this, [this](const QKeySequence& key) {
        const int row = table->currentRow();
        if (row < 0) return;
        bindings[row].key = key;
        updateKeys();
    });
    connect(clear, &QPushButton::clicked, input, &QKeySequenceEdit::clear);
    connect(reset, &QPushButton::clicked, this, [this] {
        input->setKeySequence(bindings.at(table->currentRow()).original);
    });
    connect(resetAll, &QPushButton::clicked, this, [this] {
        for (auto& binding : bindings) binding.key = binding.original;
        updateKeys();
        selectRow();
    });
    table->setCurrentCell(0, 0);
    updateKeys();
}

void EditorShortcuts::selectRow() {
    const QSignalBlocker block(input);
    const auto binding = bindings.value(table->currentRow());
    current->setText(binding.title.isEmpty() ? uiText("没有匹配的命令") : binding.title);
    input->setKeySequence(binding.key);
    valid();
}

void EditorShortcuts::updateKeys() {
    for (int i = 0; i < bindings.size(); ++i) {
        auto* item = table->item(i, 1);
        item->setText(display(bindings.at(i).key));
        auto font = item->font();
        font.setBold(bindings.at(i).key != bindings.at(i).original);
        item->setFont(font);
    }
    valid();
}

QString EditorShortcuts::conflict(int row) const {
    const auto& b = bindings.at(row);
    if (b.key.isEmpty() || b.key == b.original) return {};
    auto used = [&](const QString& name) {
        return uiText("%1 与「%2」冲突，请更换快捷键。").arg(display(b.key), name);
    };
    for (const auto& other : bindings)
        if (b.id != other.id && b.key == other.key) return used(other.title);
    if (fixed.contains(b.key)) return used(fixed.value(b.key));
    const auto combo = b.key[0];
    const auto key = combo.key();
    const auto mods = combo.keyboardModifiers() & ~Qt::KeypadModifier;
    if (key >= Qt::Key_0 && key <= Qt::Key_4 &&
        (mods == Qt::ControlModifier || (key != Qt::Key_0 && mods == (Qt::ControlModifier | Qt::ShiftModifier))))
        return used(uiText("编号组"));
    if (key == Qt::Key_Escape || key == Qt::Key_Tab || key == Qt::Key_Backtab ||
        (!mods && (key == Qt::Key_F3 || key == Qt::Key_G || key == Qt::Key_R ||
                   key == Qt::Key_Space || key == Qt::Key_Return || key == Qt::Key_Enter ||
                   key == Qt::Key_W || key == Qt::Key_A || key == Qt::Key_S || key == Qt::Key_D ||
                   (key >= Qt::Key_Left && key <= Qt::Key_Down))) ||
        (mods == (Qt::ControlModifier | Qt::AltModifier) &&
         (key == Qt::Key_BracketLeft || key == Qt::Key_BracketRight)) ||
        (mods == Qt::AltModifier && key == Qt::Key_F4))
        return used(uiText("视口或窗口操作"));
    return {};
}

bool EditorShortcuts::valid() {
    for (int i = 0; i < bindings.size(); ++i) {
        const auto problem = conflict(i);
        if (problem.isEmpty()) continue;
        message->setText(bindings.at(i).title + " · " + problem);
        return false;
    }
    const auto key = bindings.value(table->currentRow()).key;
    message->setText(key == QKeySequence("Ctrl+3") || key == QKeySequence("Ctrl+4")
        ? uiText("已设置同号编号组时，视口优先切换分组。可在上方输入框改用其他按键。")
        : uiText("选择命令，在输入框按下新快捷键。点击「应用」后生效。"));
    return true;
}

void EditorShortcuts::apply(QSettings& settings) {
    QVariantMap overrides;
    for (const auto& b : bindings)
        if (b.key != b.original) overrides.insert(b.id, b.key.toString(QKeySequence::PortableText));
    if (overrides == settings.value(setting).toMap()) return;
    if (overrides.isEmpty()) settings.remove(setting);
    else settings.setValue(setting, overrides);
    for (auto* widget : QApplication::allWidgets()) {
        if (auto* window = dynamic_cast<Window*>(widget))
            for (auto* action : window->findChildren<QAction*>())
                if (action->property(defaults).isValid()) setBinding(*window, *action, overrides);
    }
}
}
