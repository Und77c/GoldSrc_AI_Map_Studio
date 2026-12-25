#include "ui_language.h"
#include "hardware_profile.h"
#include "release_updates.h"
#ifdef GAMS_GEMINI_ASSISTANT
#include "gemini_settings.h"
#endif
#include "user_preferences.h"
#include "window.h"
#include "map_editor.h"
#include "game_textures.h"
#include "game_fgd_profiles.h"
#include "fgd_class_field.h"
#include "installed_game_models.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QScreen>
#include <QTabBar>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QStandardPaths>
#include <QMenu>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionButton>
#include <QToolButton>
#include <QWidgetAction>
#include <QtConcurrentRun>

namespace gams {
namespace {
// Qt's content width can omit the inset on full-width glyphs. Keep room
// on both sides even after a live language or font change.
class ThemeChoice final : public QComboBox {
  public:
    QSize sizeHint() const override { return QComboBox::sizeHint() + QSize(4, 0); }
    QSize minimumSizeHint() const override { return QComboBox::minimumSizeHint() + QSize(4, 0); }
};
constexpr auto themeSetting = "appearance/theme";
constexpr struct {
    const char* key;
    const char* label;
    Qt::ColorScheme scheme;
} themes[] = {{"system", "跟随系统", Qt::ColorScheme::Unknown},
              {"light", "浅色", Qt::ColorScheme::Light},
              {"dark", "深色", Qt::ColorScheme::Dark}};

class WalkBindingButton : public QToolButton {
  public:
    explicit WalkBindingButton(int action) {
        setObjectName("walkKey_" + QString(WalkControls::ids[action]));
        setAccessibleName(uiText(WalkControls::labels[action]));
        setPopupMode(QToolButton::InstantPopup);
        auto* popup = new QMenu(this);
        auto* panelAction = new QWidgetAction(popup);
        auto* panel = new QWidget;
        auto* grid = new QGridLayout(panel);
        for (int key : WalkControls::choices()) {
            auto* check = new QCheckBox(WalkControls::keyName(key));
            grid->addWidget(check, inputs.size() / 4, inputs.size() % 4);
            inputs.append({key, check});
            connect(check, &QCheckBox::toggled, this, [this] { refreshText(); });
        }
        panelAction->setDefaultWidget(panel);
        popup->addAction(panelAction);
        setMenu(popup);
    }
    QList<int> selectedKeys() const {
        QList<int> result;
        for (auto [key, check] : inputs)
            if (check->isChecked()) result.append(key);
        return result;
    }
    void setKeys(const QList<int>& keys) {
        for (auto [key, check] : inputs) check->setChecked(keys.contains(key));
        refreshText();
    }
    void refreshText() {
        const auto keys = selectedKeys();
        const auto full = WalkControls::names(keys);
        setText(keys.size() > 1 ? uiText("%1 等 %2 键").arg(WalkControls::keyName(keys.first())).arg(keys.size()) : full);
        setAccessibleDescription(full);
        setToolTip(full);
    }
  private:
    QList<QPair<int,QCheckBox*>> inputs;
};

// Keep each page usable with large system fonts and on a short display.
QVBoxLayout* tab(QTabWidget& book, const QString& title) {
    auto* body = new QWidget;
    body->setAutoFillBackground(true);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(9, 8, 9, 9);
    layout->setSpacing(5);
    auto* scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    body->setBackgroundRole(QPalette::Base);
    book.addTab(scroll, title);
    return layout;
}
QVBoxLayout* group(QVBoxLayout* page, const QString& title, int stretch = 0) {
    auto* box = new QGroupBox(title);
    page->addWidget(box, stretch);
    auto* layout = new QVBoxLayout(box);
    layout->setContentsMargins(9, 5, 9, 7);
    layout->setSpacing(2);
    return layout;
}
QHBoxLayout* row(QVBoxLayout* page, const QString& label = {}) {
    auto* line = new QHBoxLayout;
    line->setSpacing(6);
    if (!label.isEmpty()) {
        auto* caption = new QLabel(label);
        caption->setWordWrap(true);
        line->addWidget(caption);
    }
    page->addLayout(line);
    return line;
}
void unavailable(QWidget* control) {
    control->setEnabled(false);
    control->setToolTip(uiText("当前版本尚未提供此项设置"));
}
class WrappingCheckBox final : public QCheckBox {
  public:
    explicit WrappingCheckBox(const QString& caption) : QCheckBox(caption) {
        auto policy = sizePolicy();
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }
    QSize minimumSizeHint() const override {
        return QSize(qMin(100, sizeHint().width()), sizeHint().height());
    }
    int heightForWidth(int width) const override {
        if (width >= sizeHint().width()) return sizeHint().height();
        QStyleOptionButton option;
        initStyleOption(&option);
        option.rect.setWidth(width);
        const auto content = style()->subElementRect(QStyle::SE_CheckBoxContents, &option, this);
        const auto wrapped = fontMetrics().boundingRect(QRect(0, 0, qMax(1, content.width()), 0),
                                                        Qt::TextWordWrap | Qt::TextShowMnemonic, text());
        return qMax(sizeHint().height(), wrapped.height() + 4);
    }
  protected:
    void paintEvent(QPaintEvent* event) override {
        if (width() >= sizeHint().width()) { QCheckBox::paintEvent(event); return; }
        QStyleOptionButton option;
        initStyleOption(&option);
        const auto content = style()->subElementRect(QStyle::SE_CheckBoxContents, &option, this);
        option.text.clear();
        QPainter painter(this);
        style()->drawControl(QStyle::CE_CheckBox, &option, &painter, this);
        style()->drawItemText(&painter, content, Qt::AlignLeading | Qt::AlignVCenter | Qt::TextWordWrap | Qt::TextShowMnemonic,
                              palette(), isEnabled(), text(), QPalette::WindowText);
    }
    bool hitButton(const QPoint& point) const override {
        return width() < sizeHint().width() ? rect().contains(point) : QCheckBox::hitButton(point);
    }
};
QCheckBox* check(QBoxLayout* layout, const QString& title, bool enabled = false, bool checked = false) {
    auto* box = new WrappingCheckBox(title);
    box->setChecked(checked);
    if (!enabled) unavailable(box);
    layout->addWidget(box);
    return box;
}
QSpinBox* sliderField(QVBoxLayout* page, const QString& title, const QString& key, int low, int high,
                      int value, const QString& unit = {}) {
    auto* line = row(page);
    auto* caption = new QLabel(title);
    caption->setWordWrap(true);
    caption->setMinimumWidth(140);
    line->addWidget(caption);
    auto* bar = new QSlider(Qt::Horizontal);
    bar->setObjectName(key);
    bar->setAccessibleName(title);
    bar->setRange(low, high);
    bar->setValue(value);
    line->addWidget(bar, 1);
    auto* field = new QSpinBox;
    field->setObjectName(key + "Input");
    field->setRange(low, high);
    field->setValue(bar->value());
    field->setSuffix(unit);
    field->setAlignment(Qt::AlignRight);
    field->setMinimumWidth(60);
    field->setButtonSymbols(QAbstractSpinBox::NoButtons);
    caption->setBuddy(field);
    line->addWidget(field);
    QObject::connect(bar, &QSlider::valueChanged, field, [field](int value) {
        if (field->value() != value) field->setValue(value);
    });
    QObject::connect(field, &QSpinBox::valueChanged, bar, &QSlider::setValue);
    return field;
}
void copyChoices(QComboBox& copy, const QComboBox& original) {
    copy.clear();
    for (int i = 0; i < original.count(); ++i) copy.addItem(original.itemText(i), original.itemData(i));
    copy.setCurrentIndex(original.currentIndex());
}
QComboBox* choices(const QComboBox& original) {
    auto* copy = new QComboBox;
    copyChoices(*copy, original);
    return copy;
}
QLineEdit* pathField(QVBoxLayout* page, const QString& title, const QString& path, bool directory,
                     bool inlineLabel = false, const QString& filter = {}) {
    if (!inlineLabel) page->addWidget(new QLabel(title));
    auto* line = row(page, inlineLabel ? title : QString());
    if (inlineLabel)
        line->itemAt(0)->widget()->setMinimumWidth(page->parentWidget()->fontMetrics().horizontalAdvance("LIGHT（RAD）"));
    auto* field = new QLineEdit(path);
    line->addWidget(field);
    auto* browse = new QPushButton("…");
    browse->setFixedWidth(26);
    browse->setAccessibleName(uiText("浏览 · ") + title);
    line->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, field, [field, directory, filter] {
        const QString path = directory ? QFileDialog::getExistingDirectory(field, uiText("选择目录"), field->text())
                                       : QFileDialog::getOpenFileName(field, filter.isEmpty() ? uiText("选择程序") : filter,
                                                                      field->text(), filter);
        if (!path.isEmpty()) field->setText(path);
    });
    return field;
}

QComboBox* architectureField(QVBoxLayout* page, QComboBox* family, int initial) {
    auto* line = row(page, uiText("主工具组架构"));
    auto* choice = new QComboBox;
    choice->setObjectName("compilerArchitecture");
    line->addWidget(choice);
    auto populate = [=] {
        const auto selected = Family(family->currentIndex());
        choice->clear();
        choice->addItem(uiText("自动"), int(ToolArchitecture::Auto));
        const bool supported = selected == Family::SDHLT || selected == Family::UnifiedHLTools;
        if (supported) choice->addItem("x64", int(ToolArchitecture::X64));
        if (selected == Family::SDHLT) choice->addItem("x86", int(ToolArchitecture::X86));
        for (int i = 0; i < line->count(); ++i) line->itemAt(i)->widget()->setVisible(supported);
    };
    populate();
    choice->setCurrentIndex(qMax(0, choice->findData(initial)));
    QObject::connect(family, &QComboBox::currentIndexChanged, choice, populate);
    return choice;
}

struct CompilerSelection {
    Family family;
    QString directory;
    int architecture;
};

Result<QStringList> probeUpdateDirectory(const std::shared_ptr<CompilerAdapter>& adapter, const QString& path) {
    QStringList lines;
    const auto error = probeCompilerStages(*adapter, path, [&](Stage stage, const Result<Probe>& probe) -> std::optional<Error> {
        const auto& name = stageNames.at(int(stage));
        if (!probe) {
            auto failure = probe.error();
            failure.message = name + " · " + failure.message;
            return failure;
        }
        lines << name + " · " + probe.value().version + "\n" + probe.value().program;
        return {};
    });
    if (error) return *error;
    return lines;
}

std::optional<CompilerSelection> selectCompilerUpdate(QWidget* parent, const QComboBox& currentFamily,
                                                               const QString& currentDirectory, int currentArchitecture) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("选择本地编译器…"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* selection = new QGroupBox(uiText("主工具组"));
    auto* fields = new QVBoxLayout(selection);
    auto* family = choices(currentFamily);
    fields->addWidget(family);
    auto* directory = pathField(fields, uiText("已解压的编译器目录"), currentDirectory, true);
    auto* architecture = architectureField(fields, family, currentArchitecture);
    layout->addWidget(selection);
    auto* check = new QPushButton(uiText("检测编译器"));
    check->setObjectName("probeCompilerUpdate");
    layout->addWidget(check);
    auto* report = new QPlainTextEdit;
    report->setReadOnly(true);
    layout->addWidget(report);
    auto* note = new QLabel(uiText("使用后，四个阶段都将跟随所选工具组。点设置页的「应用」或「确定」保存。"));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* use = buttons->button(QDialogButtonBox::Ok);
    use->setText(uiText("使用此工具组"));
    buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout->addWidget(buttons);
    check->setDefault(true);
    QString verifiedDirectory;
    auto invalidate = [&] {
        verifiedDirectory.clear();
        use->setEnabled(false);
        check->setEnabled(!directory->text().trimmed().isEmpty());
        report->clear();
    };
    QObject::connect(directory, &QLineEdit::textChanged, &dialog, invalidate);
    QObject::connect(family, &QComboBox::currentIndexChanged, &dialog, invalidate);
    QObject::connect(architecture, &QComboBox::currentIndexChanged, &dialog, invalidate);
    invalidate();

    std::shared_ptr<CompilerAdapter> adapter;
    QObject::connect(check, &QPushButton::clicked, &dialog, [&] {
        const QString path = QFileInfo(directory->text().trimmed()).absoluteFilePath();
        adapter = adapterFor(Family(family->currentIndex()));
        adapter->architecture = ToolArchitecture(architecture->currentData().toInt());
        invalidate();
        selection->setEnabled(false);
        check->setEnabled(false);
        report->setPlainText(uiText("正在检测编译器…"));
        auto* watcher = new QFutureWatcher<Result<QStringList>>(&dialog);
        QObject::connect(watcher, &QFutureWatcherBase::finished, &dialog, [&, watcher, path] {
            const auto result = watcher->result();
            watcher->deleteLater();
            selection->setEnabled(true);
            check->setEnabled(true);
            if (result) {
                verifiedDirectory = path;
                use->setEnabled(true);
                report->setPlainText(result.value().join("\n\n"));
            } else {
                report->setPlainText(result.error().message + "\n" + result.error().location);
            }
        });
        watcher->setFuture(QtConcurrent::run(probeUpdateDirectory, adapter, path));
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const int result = dialog.exec();
    if (adapter) adapter->cancel();
    if (result == QDialog::Accepted && !verifiedDirectory.isEmpty())
        return CompilerSelection{Family(family->currentIndex()), verifiedDirectory, architecture->currentData().toInt()};
    return std::nullopt;
}
// Edits stay in the dialog until Apply/OK, including values on hidden tabs.
struct PreferenceEdits {
    QSettings& settings;
    QList<std::function<void()>> writes;
    QCheckBox* toggle(QBoxLayout* layout, const QString& title, const QString& key, bool initial = false) {
        auto* widget = check(layout, title, true, settings.value(key, initial).toBool());
        widget->setObjectName(key);
        writes.append([this, key, widget] { settings.setValue(key, widget->isChecked()); });
        return widget;
    }
    QSpinBox* integer(QBoxLayout* layout, const QString& key, int initial, int low, int high, const QString& units = {}) {
        auto* widget = new QSpinBox;
        widget->setObjectName(key);
        widget->setRange(low, high);
        widget->setValue(settings.value(key, initial).toInt());
        widget->setSuffix(units);
        widget->setMinimumWidth(68);
        layout->addWidget(widget);
        layout->addStretch();
        writes.append([this, key, widget] { settings.setValue(key, widget->value()); });
        return widget;
    }
    QSpinBox* range(QVBoxLayout* page, const QString& title, const QString& key, int initial, int low, int high) {
        auto* widget = sliderField(page, title, key, low, high, settings.value(key, initial).toInt());
        writes.append([this, key, widget] {
            widget->interpretText();
            settings.setValue(key, widget->value());
        });
        return widget;
    }
};
std::function<bool()> miscPage(QVBoxLayout* page, PreferenceEdits& edits) {
    auto* backup = group(page, uiText("备份"));
    backup->setContentsMargins(19, 9, 19, 17);
    backup->setSpacing(3);
    auto* mapRow = row(backup, uiText("MAP 备份保留数量"));
    auto* wadRow = row(backup, uiText("WAD 备份保留数量"));
    auto* mapKeep = edits.integer(mapRow, "editor/backup/mapKeep", 5, 0, 10000, uiText(" 份"));
    auto* wadKeep = edits.integer(wadRow, "editor/backup/wadKeep", 5, 0, 10000, uiText(" 份"));
    const auto width = qMax(144, qMax(mapRow->itemAt(0)->widget()->sizeHint().width(),
                                     wadRow->itemAt(0)->widget()->sizeHint().width()));
    for (auto* line : {mapRow,wadRow}) line->itemAt(0)->widget()->setMinimumWidth(width);
    auto* note = new QLabel(uiText("每个文件单独计数。保存成功后清理最早的备份，0 表示无限制。"));
    note->setWordWrap(true);
    backup->addWidget(note);
    backup->addSpacing(6);
    edits.toggle(backup, uiText("保存副本时备份源 MAP"), "editor/backup/onSave");
    auto* enabled = edits.toggle(backup, uiText("启用自动保存"), "editor/backup/enabled");
    auto* options = group(backup, "");
    options->setContentsMargins(17, 6, 17, 12);
    edits.toggle(options, uiText("仅自动保存修改的文件"), "editor/backup/modifiedOnly", true);
    edits.toggle(options, uiText("成功自动保存时播放提示音"), "editor/backup/beep");
    auto* beside = edits.toggle(options, uiText("使用当前文件的目录"), "editor/backup/beside", true);
    options->addSpacing(10);
    auto* picker = new QWidget;
    auto* pickerLayout = new QVBoxLayout(picker);
    pickerLayout->setContentsMargins(0,0,0,0);
    options->addWidget(picker);
    auto* path = pathField(pickerLayout, uiText("自动保存目录"), edits.settings.value("editor/backup/directory").toString(), true);
    path->setObjectName("autosaveDirectory");
    edits.writes.append([&edits, path] { edits.settings.setValue("editor/backup/directory", path->text().trimmed()); });
    options->addSpacing(12);
    auto* interval = row(options, uiText("自动保存间隔"));
    auto* keep = row(options, uiText("保留最新"));
    auto* unlimited = row(options);
    const int labelWidth = qMax(144, enabled->fontMetrics().horizontalAdvance(uiText("自动保存间隔")));
    for (auto* line : {interval, keep}) line->itemAt(0)->widget()->setMinimumWidth(labelWidth);
    auto* minutes = edits.integer(interval, "editor/backup/minutes", 5, 1, 1440, uiText(" 分钟"));
    auto* copies = edits.integer(keep, "editor/backup/keep", 5, 0, 10000, uiText(" 文件"));
    const int fieldWidth = qMax(mapKeep->sizeHint().width(),qMax(minutes->sizeHint().width(), copies->sizeHint().width()));
    for (auto* field : {minutes, copies, mapKeep, wadKeep}) field->setMinimumWidth(fieldWidth);
    unlimited->addSpacing(labelWidth + keep->spacing());
    unlimited->addWidget(new QLabel(uiText("0 表示无限制")));
    unlimited->addStretch();
    options->parentWidget()->setEnabled(enabled->isChecked());
    QObject::connect(enabled, &QCheckBox::toggled, options->parentWidget(), &QWidget::setEnabled);
    picker->setDisabled(beside->isChecked());
    QObject::connect(beside, &QCheckBox::toggled, picker, &QWidget::setDisabled);
    page->addStretch();
    return [=] {
        if (!enabled->isChecked() || beside->isChecked()) return true;
        const QFileInfo folder(path->text().trimmed());
        return folder.isDir() && folder.isWritable() && !gameTree(folder.canonicalFilePath());
    };
}
} // namespace

QVariantMap Window::compilerUpdateContext() const {
    QVariantMap context{{"profile", activeGameProfile(settings)},
                        {"family", family.currentData()}, {"tools", toolDir.text()},
                        {"architecture", settings.value("editor/compiler/architecture").toInt()},
                        {"programs", settings.value("editor/compiler/programs").toMap()}};
    for (int i = 0; i < stageNames.size(); ++i) {
        context.insert(stageNames[i], stageFamilies[i].currentData());
        context.insert(stageNames[i] + "Dir", stageDirectories[i].text());
    }
    return context;
}

bool Window::activateCompilerUpdate(const QVariantMap& context, Family next, const QString& path, bool preserveOverrides) {
    if (context != compilerUpdateContext() || QApplication::activeModalWidget()) return false;
    QList<Window*> windows;
    for (auto* widget : QApplication::allWidgets())
        if (auto* w = dynamic_cast<Window*>(widget)) {
            if (w->busy()) return false;
            windows << w;
        }
    auto profiles = gameProfiles(settings);
    const auto name = context.value("profile").toString();
    auto profile = profiles.value(name).toMap();
    profile.insert("family", familyNames[int(next)]);
    profile.insert("tools", path);
    for (auto* w : windows) {
        w->family.setCurrentIndex(int(next));
        w->toolDir.setText(path);
        if (!preserveOverrides)
            for (int i = 0; i < stageNames.size(); ++i) {
                w->stageFamilies[i].setCurrentIndex(0);
                w->stageDirectories[i].clear();
            }
    }
    for (int i = 0; i < stageNames.size(); ++i) {
        profile.insert(stageNames[i].toLower(), stageFamilies[i].currentData());
        profile.insert(stageNames[i].toLower() + "Dir", stageDirectories[i].text());
    }
    const auto programs = preserveOverrides ? context.value("programs").toMap() : QVariantMap{};
    const auto architecture = context.value("family") == familyNames[int(next)] ? context.value("architecture").toInt() : 0;
    profile.insert("architecture", architecture);
    settings.setValue("editor/compiler/architecture", architecture);
    profile.insert("programs", programs);
    profiles.insert(name, profile);
    settings.setValue("editor/game/profiles", profiles);
    settings.setValue("editor/compiler/programs", programs);
    settings.setValue("family", int(next));
    settings.setValue("toolDir", path);
    return true;
}

void Window::updateAppearanceStyle() {
    static const auto defaultStyle = QApplication::style()->name();
    // Qt's Windows Vista style replaces the dark palette with a light one.
    if (defaultStyle != "windowsvista") return;
    const auto scheme = QApplication::styleHints()->colorScheme();
    const auto style = scheme == Qt::ColorScheme::Dark ? QStringLiteral("fusion") : defaultStyle;
    if (QApplication::style()->name() != style)
        QApplication::setStyle(style);
}

void Window::applyAppearance(const QSettings& preferences) {
    const auto key = preferences.value(themeSetting).toString();
    auto scheme = Qt::ColorScheme::Unknown;
    for (const auto& theme : themes)
        if (key == theme.key) scheme = theme.scheme;
    QApplication::styleHints()->setColorScheme(scheme);
    updateAppearanceStyle();
}

void Window::showConfiguration(bool compilerPage, const QString& toolPage) {
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("配置 GAMS"));
    dialog.setObjectName("studioConfiguration");
    dialog.setStyleSheet(
        "QGroupBox { border: 1px solid palette(midlight); margin-top: 0.6em; padding-top: 0.4em; }"
        "QGroupBox::title { subcontrol-origin: margin; left: 7px; padding: 0 3px; }");
    auto* outer = new QVBoxLayout(&dialog);
    auto* pages = new QTabWidget;
    PreferenceEdits edits{settings, {}};
    pages->setObjectName("configurationTabs");
    outer->addWidget(pages, 1);

    auto* general = tab(*pages, uiText("常规"));
    auto* appearanceGroup = group(general, uiText("外观"));
    auto* languageRow = row(appearanceGroup, uiText("语言 / Language"));
    auto* language = new QComboBox;
    language->setObjectName(languageSetting);
    populateLanguageChoice(*language, settings);
    qobject_cast<QLabel*>(languageRow->itemAt(0)->widget())->setBuddy(language);
    languageRow->addWidget(language);
    connect(language, &QComboBox::currentIndexChanged, &dialog, [this, language] {
        changeDisplayLanguage(language->currentData().toString());
    });
    languageRow->addStretch();
    edits.writes.append([this, language] { settings.setValue(languageSetting, language->currentData()); });
    auto* appearance = row(appearanceGroup, uiText("主题"));
    auto* themeChoice = new ThemeChoice;
    themeChoice->setObjectName(themeSetting);
    themeChoice->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    for (const auto& theme : themes)
        themeChoice->addItem(uiText(theme.label), QString::fromLatin1(theme.key));
    themeChoice->setCurrentIndex(qMax(0, themeChoice->findData(settings.value(themeSetting).toString())));
    qobject_cast<QLabel*>(appearance->itemAt(0)->widget())->setBuddy(themeChoice);
    appearance->addWidget(themeChoice);
    appearance->addStretch();
    auto* windows = group(general, uiText("编辑器窗口"));
    auto* layoutAction = findChild<QAction*>("independentLayout");
    auto* restoreAction = findChild<QAction*>("autoViewLayout");
    auto* independent = check(windows, uiText("使用独立的窗口配置"), true, layoutAction->isChecked());
    auto* restore = check(windows, uiText("在新地图中还原窗口的位置"), true, restoreAction->isChecked());
    auto* display = group(general, uiText("显示与纹理"));
    auto* world = row(display, uiText("二维工作区尺寸（地图单位）"));
    edits.integer(world, "editor/grid/worldSize", 262144, 64, 1048576);
    edits.toggle(display, uiText("按需缓存 WAD 纹理"), "editor/textures/onDemand", true);
    edits.toggle(display, uiText("从 PAK 文件加载 WAD 纹理"), "editor/textures/pak");
    edits.toggle(display, uiText("使用大型地图工具栏图标"), "editor/tools/large", true);
    edits.toggle(display, uiText("在视图中限制到裁剪区域（Cordon）"), "editor/cordon/views", true);
    auto* editing = group(general, uiText("选择与编辑"));
    edits.toggle(editing, uiText("旋转时调整点实体的朝向"), "editor/clone/rotatePointAngles", true);
    edits.toggle(editing, uiText("拖动时将所选内容对齐到网格"), "editor/selection/snap", true);
    edits.toggle(editing, uiText("保留基本体顶点的小数坐标"), "editor/primitive/fractional", true);
    check(editing, uiText("拉伸拱形以适应最初画出的矩形"));
    edits.toggle(editing, uiText("保留克隆实体中的内部连接"), "editor/clone/relink");
    edits.toggle(editing, uiText("实体未填写朝向时，保留空缺"), "editor/clone/preserveMissingAngles");
    edits.toggle(editing, uiText("未粘贴时恢复剪切的对象"), "editor/clipboard/restoreCut");
    edits.toggle(editing, uiText("精确选择模型"), "editor/models/precise");
    edits.toggle(editing, uiText("按住 Alt 拖动可缩放模型"), "editor/models/dragScale");
    edits.toggle(editing, uiText("按 Esc 取消选择"), "editor/selection/escape");
    auto* memory = group(general, uiText("内存使用量"));
    memory->setContentsMargins(19, 7, 19, 9);
    memory->setSpacing(13);
    auto* budget = row(memory, uiText("低内存消耗"));
    budget->itemAt(0)->widget()->setMinimumWidth(73);
    auto* memoryScale = new QSlider(Qt::Horizontal);
    memoryScale->setRange(1, 128);
    memoryScale->setValue(settings.value("editor/textures/budgetMiB", 64).toInt());
    memoryScale->setToolTip(uiText("地图视图纹理缓存上限（MiB）"));
    edits.writes.append([&, memoryScale] { settings.setValue("editor/textures/budgetMiB", memoryScale->value()); });
    budget->addWidget(memoryScale, 1);
    budget->addWidget(new QLabel(uiText("高纹理质量")));
    auto* undoLevel = row(memory, uiText("可撤销次数"));
    edits.integer(undoLevel, "editor/history/levels", 64, 0, 256);
    general->addStretch();

    auto* two = tab(*pages, uiText("2D视图"));
    auto* opts = group(two, uiText("选项"), 1);
    opts->setSpacing(1);
    edits.toggle(opts, uiText("十字线光标"), "editor/grid/crosshair");
    edits.toggle(opts, uiText("3D 旋转环使用固定角度"), "editor/grid/fixedRotation");
    edits.toggle(opts, uiText("显示滚动条"), "editor/grid/scrollbars");
    edits.toggle(opts, uiText("绘制顶点"), "editor/grid/vertices");
    edits.toggle(opts, uiText("绘制相机"), "editor/grid/camera", true);
    edits.toggle(opts, uiText("绘制模型"), "editor/grid/models");
    auto* dimensions = check(opts, uiText("绘制尺寸信息"), true, settings.value("editor/grid/dimensions", true).toBool());
    edits.toggle(opts, uiText("三维相机移动后，将二维视图对准相机"), "editor/grid/followCamera");
    edits.toggle(opts, uiText("对对象使用可见组颜色"), "editor/grid/groupColors");
    check(opts, uiText("克隆拖动时保留可见组"));
    edits.toggle(opts, uiText("方向键也可移动顶点"), "editor/grid/nudge");
    edits.toggle(opts, uiText("在 2D 创建后重新调整对象"), "editor/grid/resizeAfterCreate");
    edits.toggle(opts, uiText("在 2D 视图中自动确认选择"), "editor/grid/autoConfirm", true);
    edits.toggle(opts, uiText("仅选中中心点在框内的对象"), "editor/grid/marqueeCenterOnly");
    opts->addStretch();
    auto* rotation = row(opts, uiText("3D 旋转步长"));
    rotation->itemAt(0)->widget()->setMinimumWidth(210);
    edits.integer(rotation, "editor/grid/rotationStep", 15, 1, 180, uiText(" 度"));
    auto* zoom = row(opts, uiText("实体名和方向开始显示的缩放比例"));
    auto* nameZoom = edits.integer(zoom,"editor/grid/entityNameZoom",10,0,200,"%");
    nameZoom->setSpecialValueText(uiText("始终显示"));
    auto* grid = group(two, uiText("网格"));
    grid->setContentsMargins(9, 7, 9, 9);
    grid->setSpacing(3);
    auto* gridSize = choices(*editor->findChild<QComboBox*>("editorGrid"));
    gridSize->setCurrentText(settings.value("editor/grid/size", gridSize->currentText()).toString());
    gridSize->setObjectName("configGridSize");
    gridSize->setMinimumWidth(90);
    auto* sizes = row(grid, uiText("尺寸"));
    sizes->itemAt(0)->widget()->setMinimumWidth(45);
    sizes->addWidget(gridSize);
    sizes->addStretch();
    auto* major = row(grid);
    auto* highlight = check(major, uiText("高亮显示每"), true, settings.value("editor/grid/highlight").toBool());
    highlight->setMinimumWidth(144);
    auto* interval = new QSpinBox;
    interval->setMinimumWidth(52);
    interval->setRange(2, 64);
    interval->setValue(settings.value("editor/grid/interval", 8).toInt());
    interval->setEnabled(highlight->isChecked());
    connect(highlight, &QCheckBox::toggled, interval, &QWidget::setEnabled);
    major->addWidget(interval);
    major->addWidget(new QLabel(uiText("条网格线")));
    major->addStretch();
    auto* hideSmall = check(grid, uiText("隐藏小网格"), true, settings.value("editor/grid/hideSmall", true).toBool());
    auto* dashed = check(grid, uiText("虚线网格"), true, settings.value("editor/grid/dashed").toBool());

    auto* three = tab(*pages, uiText("3D视图"));
    auto* walking = group(three, uiText("F5 行走预览"));
    edits.toggle(walking, uiText("鼠标直接转向（关闭后按住右键转向）"), "editor/navigation/walkMouseLook", true);
    const auto bindings = WalkControls::load(settings);
    auto* speedRow = row(walking, uiText("最大速度（地图单位/秒）"));
    auto* walkSpeed = new QComboBox;
    walkSpeed->setObjectName("walkMaxSpeed");
    walkSpeed->setAccessibleName(uiText("行走预览最大速度"));
    speedRow->addWidget(walkSpeed);
    auto* walkGameLabel = new QLabel;
    speedRow->addWidget(walkGameLabel);
    speedRow->addStretch();
    auto* airRow = row(walking, uiText("空中加速"));
    auto* airAcceleration = new QComboBox;
    airAcceleration->setObjectName("walkAirAcceleration");
    airAcceleration->setAccessibleName(uiText("行走预览空中加速"));
    airAcceleration->addItem("10AA", 10);
    airAcceleration->addItem("100AA", 100);
    airAcceleration->setCurrentIndex(airAcceleration->findData(bindings.airAcceleration));
    airRow->addWidget(airAcceleration);
    airRow->addStretch();
    std::array<WalkBindingButton*, WalkControls::Count> keyBoxes;
    auto* keyGrid = new QGridLayout;
    walking->addLayout(keyGrid);
    for (int i = 0; i < WalkControls::Count; ++i) {
        auto* box = new WalkBindingButton(i);
        keyBoxes[i] = box;
        box->setKeys(bindings.keys[i]);
        connect(language, &QComboBox::currentIndexChanged, box, &WalkBindingButton::refreshText);
        keyGrid->addWidget(new QLabel(uiText(WalkControls::labels[i])), i / 2, 2 * (i % 2));
        keyGrid->addWidget(box, i / 2, 2 * (i % 2) + 1);
    }
    auto* resetKeys = new QPushButton(uiText("恢复默认按键"));
    keyGrid->addWidget(resetKeys, (WalkControls::Count + 1) / 2, 2, 1, 2);
    connect(resetKeys, &QPushButton::clicked, &dialog, [keyBoxes] {
        for (int i = 0; i < WalkControls::Count; ++i)
            keyBoxes[i]->setKeys(WalkControls::defaults[i]);
    });
    auto* perf = group(three, uiText("性能表现"), 5);
    edits.toggle(perf, uiText("选中时显示三轴移动手柄"), "editor/render/moveAxes", true);
    edits.toggle(perf, uiText("选中模型或精灵时显示缩放手柄"), "editor/render/scaleHandle", false);
    auto* farField = edits.range(perf, uiText("剪裁距离（0 为无限）"), "editor/render/farClip", 0, 0, 50000);
    auto* options = row(perf);
    auto* distances = new QComboBox;
    distances->setObjectName("renderDistancePreset");
    distances->addItem(uiText("自定义"),-1);
    distances->addItem(uiText("无限"),0);
    for (int i=512; i<=32768; i*=2) distances->addItem(QString::number(i),i);
    options->addWidget(distances);
    auto syncDistance = [distances](int v) { distances->setCurrentIndex(std::max(0,distances->findData(v))); };
    syncDistance(farField->value());
    connect(farField,&QSpinBox::valueChanged,distances,syncDistance);
    connect(distances,&QComboBox::activated,farField,[=](int i) {
        if (i) farField->setValue(distances->itemData(i).toInt());
        else farField->setFocus();
    });
    auto* large = edits.toggle(options,uiText("大地图缓存"),"editor/render/largeCache",true);
    auto* culling = row(perf);
    auto* batch = edits.toggle(culling,uiText("纹理合批"),"editor/render/batchTextures",true);
    auto* spatial = edits.toggle(culling,uiText("空间剔除"),"editor/render/spatialCulling",true);
    large->setToolTip(uiText("Vulkan 静态几何上限从 16 提高到 48 MiB"));
    batch->setToolTip(uiText("Vulkan 按原顺序合并最多 8 种纹理"));
    spatial->setToolTip(uiText("按三维包围盒筛选绘制分块和点选候选"));
    auto* presetLine = row(perf);
    auto* preset = new QComboBox;
    preset->setObjectName("performancePreset");
    preset->addItems({uiText("兼容"),uiText("性能"),uiText("均衡"),uiText("高画质"),uiText("自定义")});
    presetLine->addWidget(preset);
    auto* resetPerformance = new QPushButton(uiText("恢复默认值"));
    resetPerformance->setAutoDefault(false);
    presetLine->addWidget(resetPerformance);
    auto* info = new QLabel(uiText("3D 窗口按 F3 查看性能"));
    info->setToolTip(uiText("显卡由 Qt 自动选择。离屏渲染无法单独设置垂直同步或呈现模式。当前不支持 MSAA、遮挡剔除和各向异性过滤。"));
    info->setWordWrap(true);
    perf->addWidget(info);
    perf->addSpacing(10);
    auto* textures = row(perf);
    auto* filtering = edits.toggle(textures, uiText("纹理过滤"), "editor/render/filter");
    edits.toggle(textures, uiText("动画纹理"), "editor/render/animateTextures");
    auto* models = row(perf);
    edits.toggle(models, uiText("Alpha 透明纹理"), "editor/render/alpha", true);
    edits.toggle(models, uiText("动画模型"), "editor/render/animateModels");
    perf->addSpacing(18);
    edits.range(perf, uiText("模型渲染距离（0 为无限）"), "editor/render/modelDistance", 500, 0, 5000);
    perf->addStretch();
    auto* quality = row(perf);
    edits.toggle(quality, uiText("节能模式"), "editor/render/powerSaving");
    auto* native = edits.toggle(quality, uiText("原生分辨率"), "editor/render/nativePixels",true);
    native->setToolTip(uiText("按视口尺寸渲染，单边上限 4096。节能模式优先。高分辨率会增加显存占用。"));
#ifdef Q_OS_WIN
    auto* direct = edits.toggle(row(perf), uiText("Vulkan 直接呈现（测试）"), "editor/render/directPresent",true);
    direct->setToolTip(uiText("原生分辨率下让显卡直接显示 MAP 浏览画面。需要绘制编辑辅助线或使用超采样时，自动恢复常规合成。"));
#endif
    auto* aa = edits.toggle(row(perf), uiText("2×2 超采样抗锯齿"), "editor/render/antialias");
    preset->setCurrentIndex(qBound(0,settings.value("editor/render/preset",
        farField->value() == 0 && large->isChecked() && batch->isChecked() && spatial->isChecked() && !aa->isChecked() && !filtering->isChecked() ? 2 : 4).toInt(),4));
    edits.writes.append([this,preset] { settings.setValue("editor/render/preset",preset->currentIndex()); });
    for (auto* box : {large,batch,spatial,filtering,aa})
        connect(box,&QCheckBox::clicked,preset,[preset]{ preset->setCurrentIndex(4); });
    auto applyPerformance = [=](int index) {
        if (index == 4) return;
        large->setChecked(index != 0);
        batch->setChecked(index != 0);
        spatial->setChecked(index != 0);
        aa->setChecked(index == 3);
        filtering->setChecked(index == 3);
        if (index == 1) farField->setValue(8192);
        else farField->setValue(0);
        preset->setCurrentIndex(index);
    };
    connect(farField,&QSpinBox::valueChanged,preset,[preset]{ preset->setCurrentIndex(4); });
    connect(preset,&QComboBox::activated,&dialog,applyPerformance);
    connect(resetPerformance,&QPushButton::clicked,&dialog,[applyPerformance]{ applyPerformance(2); });
#if defined(Q_OS_WIN) && !defined(GAMS_VIEWPORT_LAB)
    auto* assess=new QPushButton(uiText("检测硬件并推荐设置"));
    assess->setObjectName("assessHardware");
    assess->setAutoDefault(false);
    perf->addWidget(assess);
    const int first=settings.value("editor/render/initialRecommendation",-1).toInt();
    if (first>=hardware::Performance && first<=hardware::Quality) {
        auto* hint=new QLabel(uiText("首次评估建议「%1」，初始采用「%2」。")
            .arg(preset->itemText(first),preset->itemText(std::min(first,int(hardware::Balanced)))));
        hint->setWordWrap(true);
        perf->addWidget(hint);
    }
    connect(assess,&QPushButton::clicked,&dialog,[&dialog,applyPerformance,preset] {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const auto result=hardware::measure(dialog.screen());
        QApplication::restoreOverrideCursor();
        if (!result.valid()) {
            QMessageBox::information(&dialog,uiText("硬件评估"),hardware::summary(result));
            return;
        }
        const auto level=hardware::recommend(result);
        QString text=hardware::summary(result)+"\n\n"+uiText("推荐使用「%1」。").arg(preset->itemText(level));
        if (level==hardware::Quality) text+="\n"+uiText("高画质将开启 2×2 超采样，大地图可能变慢。");
        if (level==hardware::Performance) text+="\n"+uiText("性能模式将剪裁距离设为 8192。");
        text+="\n"+uiText("这是离屏小场景测试，耗时包含回读。应用后请在设置中确认保存。");
        QMessageBox box(QMessageBox::Information,uiText("硬件评估"),text,
                        QMessageBox::Apply|QMessageBox::Cancel,&dialog);
        box.setObjectName("hardwareRecommendation");
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec()==QMessageBox::Apply) applyPerformance(level);
    });
#endif
    auto* fps = row(perf);
    auto* limit = edits.toggle(fps, uiText("限制帧率"), "editor/render/limitFps");
    limit->setMinimumWidth(194);
    auto* rate = edits.integer(fps, "editor/render/fps", 60, 5, 240, " fps");
    rate->setEnabled(limit->isChecked());
    connect(limit, &QCheckBox::toggled, rate, &QWidget::setEnabled);
    edits.toggle(perf, uiText("拖动时绘制选区"), "editor/render/dragSelection", true);
    auto* camera = group(three, uiText("相机"));
    camera->parentWidget()->setMinimumHeight(54);
    auto* fov = sliderField(camera, uiText("相机 FOV"), "editor/camera/fov", 30, 120,
                            settings.value("editor/camera/fov", 73).toInt(), "°");
    auto* navigation = group(three, uiText("导航"), 4);
    edits.range(navigation, uiText("鼠标灵敏度"), "editor/navigation/sensitivity", 10, 1, 40);
    edits.toggle(navigation, uiText("使用鼠标导航"), "editor/navigation/mouse", true);
    auto* invert = check(navigation, uiText("反转鼠标的 Y 轴"), true, settings.value("editor/navigation/invertY").toBool());
    edits.toggle(navigation, uiText("为平板电脑启用“笔”模式支持"), "editor/navigation/tablet");
    navigation->addStretch();
    edits.range(navigation, uiText("前进速度（单位／秒）"), "editor/navigation/speed", 1000, 0, 5000);
    edits.range(navigation, uiText("加速时间（毫秒）"), "editor/navigation/acceleration", 500, 0, 2000);

    auto* game = tab(*pages, uiText("游戏配置"));
    auto* profileHeader = new QVBoxLayout;
    profileHeader->setContentsMargins(10, 0, 10, 0);
    profileHeader->setSpacing(2);
    game->addLayout(profileHeader);
    profileHeader->addWidget(new QLabel(uiText("配置")));
    auto* profiles = row(profileHeader);
    auto* profile = new QComboBox;
    profile->setObjectName("gameProfiles");
    auto profilesByName = gameProfiles(settings);
    auto currentProfile = activeGameProfile(settings);
    profilesByName.insert(currentProfile, profilesByName.value(currentProfile));
    profile->addItems(profilesByName.keys());
    profile->setCurrentText(currentProfile);
    profiles->addWidget(profile, 1);
    auto* editProfile = new QPushButton(uiText("编辑…"));
    editProfile->setObjectName("manageGameProfiles");
    profiles->addWidget(editProfile);
    auto* sections = new QTabWidget;
    sections->setObjectName("gameConfigurationTabs");
    group(game, uiText("配置设置"), 1)->addWidget(sections);
    auto* defs = tab(*sections, uiText("游戏"));
    defs->addWidget(new QLabel(uiText("游戏数据文件（.fgd）")));
    auto* files = row(defs);
    auto* fgds = new QListWidget;
    fgds->setObjectName("configurationFgdFiles");
    fgds->setMaximumHeight(114);
    auto savedFiles = activeGameFgds(settings);
    fgds->addItems(studio.gameFgdPaths().isEmpty() ? savedFiles : studio.gameFgdPaths());
    if (fgds->count()) fgds->setCurrentRow(0);
    files->addWidget(fgds, 1);
    auto* fgdStatus = new QLabel(uiText("已配置的 FGD 尚未载入。可更换文件，或恢复文件后点「应用」重试。"));
    fgdStatus->setWordWrap(true);
    defs->addWidget(fgdStatus);
    fgdStatus->setVisible(!savedFiles.isEmpty() && studio.gameFgdPaths().isEmpty());
    auto* fileButtons = new QVBoxLayout;
    files->addLayout(fileButtons);
    auto* add = new QPushButton(uiText("添加…"));
    auto* replace = new QPushButton(uiText("更换…"));
    auto* remove = new QPushButton(uiText("删除"));
    auto* useBundled = new QPushButton(uiText("使用内置 FGD"));
    useBundled->setObjectName("useBundledFgd");
    for (auto* b : {add, replace, remove, useBundled}) fileButtons->addWidget(b);
    fileButtons->addStretch();
    auto* edition = new QComboBox;
    edition->setObjectName("configurationFgdEdition");
    edition->addItems({uiText("原版 FGD"), uiText("简体中文 FGD")});
    defs->addWidget(edition);
    auto updateFiles = [=] {
        const bool chinese = !fgds->findItems(csFgdChinese, Qt::MatchExactly).isEmpty();
        const bool original = !fgds->findItems(csFgdOriginal, Qt::MatchExactly).isEmpty();
        const QSignalBlocker block(edition);
        edition->setVisible(profile->currentText() == "Counter-Strike" || original || chinese);
        edition->setCurrentIndex(chinese ? 1 : 0);
        add->setEnabled(true);
        replace->setEnabled(fgds->count() != 0);
        remove->setEnabled(fgds->count() != 0);
        useBundled->setEnabled(!bundledGameFgds(profile->currentText()).isEmpty());
    };
    connect(edition, &QComboBox::currentIndexChanged, &dialog, [=](int index) {
        const auto& selected = index == 1 ? csFgdChinese : csFgdOriginal;
        const auto& other = index == 1 ? csFgdOriginal : csFgdChinese;
        const auto previous = fgds->findItems(other, Qt::MatchExactly);
        if (!previous.isEmpty() && fgds->findItems(selected, Qt::MatchExactly).isEmpty())
            previous.first()->setText(selected);
        for (auto* item : fgds->findItems(other, Qt::MatchExactly))
            delete fgds->takeItem(fgds->row(item));
        if (fgds->findItems(selected, Qt::MatchExactly).isEmpty()) fgds->addItem(selected);
        updateFiles();
    });
    connect(useBundled, &QPushButton::clicked, &dialog, [=] {
        fgds->clear();
        fgds->addItems(edition->currentIndex() == 1 && profile->currentText() == "Counter-Strike"
                           ? QStringList{csFgdChinese} : bundledGameFgds(profile->currentText()));
        fgds->setCurrentRow(0);
        updateFiles();
    });
    connect(add, &QPushButton::clicked, &dialog, [=] {
        for (const auto& name : QFileDialog::getOpenFileNames(fgds, uiText("添加游戏数据文件"), {}, "FGD (*.fgd)"))
            if (fgds->findItems(name, Qt::MatchExactly).isEmpty()) fgds->addItem(name);
        if (fgds->currentRow() < 0 && fgds->count()) fgds->setCurrentRow(0);
        updateFiles();
    });
    connect(replace, &QPushButton::clicked, &dialog, [=] {
        const QString name = QFileDialog::getOpenFileName(fgds, uiText("更换游戏数据文件"), {}, "FGD (*.fgd)");
        if (!name.isEmpty() && fgds->count() && fgds->findItems(name, Qt::MatchExactly).isEmpty())
            fgds->item(qMax(0,fgds->currentRow()))->setText(name);
        updateFiles();
    });
    connect(remove, &QPushButton::clicked, &dialog, [=] {
        delete fgds->takeItem(qMax(0,fgds->currentRow()));
        updateFiles();
    });
    auto fgdList = [fgds] {
        QStringList result;
        for (int row = 0; row < fgds->count(); ++row) result << fgds->item(row)->text();
        return result;
    };
    updateFiles();
    auto* formats = new QGridLayout;
    formats->setHorizontalSpacing(22);
    formats->setVerticalSpacing(3);
    formats->setColumnStretch(0, 1);
    formats->setColumnStretch(1, 1);
    defs->addSpacing(8);
    defs->addLayout(formats);
    auto* editorPoint = editor->findChild<QComboBox*>("editorPointClass");
    auto* point = choices(*editorPoint);
    point->setObjectName("configurationPointClass");
    point->setCurrentText(settings.value("editor/defaultPointClass", point->currentText()).toString());
    auto* editorBrush = editor->findChild<QComboBox*>("editorBrushClass");
    auto* brush = choices(*editorBrush);
    brush->setObjectName("configurationBrushClass");
    brush->setCurrentText(settings.value("editor/defaultBrushClass", brush->currentText()).toString());
    auto* textureFormat = new QComboBox;
    textureFormat->addItem("WAD3");
    auto* mapType = new QComboBox;
    mapType->addItem("Half-Life / GoldSrc");
    formats->addWidget(new QLabel(uiText("纹理格式")), 0, 0);
    formats->addWidget(new QLabel(uiText("地图类型")), 0, 1);
    formats->addWidget(textureFormat, 1, 0);
    formats->addWidget(mapType, 1, 1);
    formats->addWidget(new QLabel(uiText("默认点实体类")), 2, 0);
    formats->addWidget(new QLabel(uiText("默认固体实体类")), 2, 1);
    formats->addWidget(fgdClassField(*point,studio.catalog()), 3, 0);
    formats->addWidget(fgdClassField(*brush,studio.catalog()), 3, 1);
    edits.toggle(defs, uiText("反转模型的俯仰（SQB）"), "editor/models/invertPitch");
    defs->addStretch();
    auto* active = check(defs, uiText("启用此配置的地图编译"), true, settings.value("editor/game/enabled",true).toBool());
    auto* directories = tab(*sections, uiText("目录"));
    const auto activeResources = settings.value("editor/game/resources").toMap();
    QMap<QString, QLineEdit*> directoriesByKey;
    for (const auto& [key, title] : {std::pair{"gameExe", uiText("游戏执行文件")}, {"baseDir", uiText("游戏主目录")},
                                     {"modDir", uiText("Mod 目录")}, {"mapDir", uiText("地图源文件夹")}, {"modelViewer", uiText("模型浏览器")}}) {
        const bool directory = QString(key).endsWith("Dir");
        auto* field = pathField(directories, title, activeResources.value(key).toString(), directory);
        field->setObjectName(QString("profile_") + key);
        directoriesByKey.insert(key, field);
    }
    // Keep unapplied selections when switching games in this dialog.
    QMap<WalkGame, int> pendingSpeeds;
    auto walkGame = bindings.game;
    auto refreshWalkSpeed = [&] {
        const auto next = WalkControls::gameFor(profile->currentText(), directoriesByKey.value("modDir")->text());
        if (walkSpeed->count() && next == walkGame) return;
        walkGame = next;
        const QSignalBlocker block(walkSpeed);
        walkSpeed->clear();
        const bool hl = walkGame == WalkGame::HalfLife;
        walkGameLabel->setText(hl ? "Half-Life" : "CS 1.6");
        for (int speed : WalkControls::speedChoices(walkGame)) walkSpeed->addItem(QString::number(speed), speed);
        const int speed = pendingSpeeds.value(walkGame, WalkControls::savedSpeed(settings, walkGame));
        walkSpeed->setCurrentIndex(walkSpeed->findData(speed));
    };
    refreshWalkSpeed();
    connect(walkSpeed, &QComboBox::currentIndexChanged, &dialog, [&] {
        pendingSpeeds.insert(walkGame, walkSpeed->currentData().toInt());
    });
    connect(profile, &QComboBox::currentTextChanged, &dialog, refreshWalkSpeed);
    connect(directoriesByKey.value("modDir"), &QLineEdit::textChanged, &dialog, refreshWalkSpeed);
    auto* modelDirectories = new QLabel;
    modelDirectories->setObjectName("detectedModelDirectories");
    modelDirectories->setTextFormat(Qt::PlainText);
    modelDirectories->setWordWrap(true);
    modelDirectories->setTextInteractionFlags(Qt::TextSelectableByMouse);
    directories->addWidget(modelDirectories);
    auto showModelDirectories = [&] {
        QVariantMap paths;
        for (auto it = directoriesByKey.cbegin(); it != directoriesByKey.cend(); ++it)
            paths.insert(it.key(), it.value()->text().trimmed());
        const auto found = installedModelRoots(currentProfile, fgdList(), paths, localSteamRoot());
        modelDirectories->setText(found.isEmpty() ? uiText("尚未找到本机模型和精灵目录") :
            uiText("本机模型和精灵目录（按搜索顺序）") + "\n" + found.join("\n"));
    };
    for (auto* field : directoriesByKey)
        connect(field, &QLineEdit::editingFinished, &dialog, showModelDirectories);
    showModelDirectories();
    directories->addStretch();
    auto* texturePage = tab(*sections, uiText("纹理"));
    auto* gameTextures = new GameTextures;
    texturePage->addWidget(gameTextures);
    gameTextures->restore(activeResources);
    auto* showLoaded = new QPushButton;
    showLoaded->setCheckable(true);
    auto* loadedWads = new QListWidget;
    loadedWads->setObjectName("loadedMapWads");
    loadedWads->setMaximumHeight(82);
    texturePage->addWidget(showLoaded);
    texturePage->addWidget(loadedWads);
    loadedWads->hide();
    connect(showLoaded, &QPushButton::toggled, loadedWads, &QWidget::setVisible);
    userPreferences::remember(*showLoaded, "editor/configuration/showLoadedWads");
    auto refreshLoaded = [&] {
        showLoaded->setText(uiText("当前地图已载入的 WAD（%1）").arg(editorWads.size()));
        loadedWads->clear();
        loadedWads->addItems(editorWads);
    };
    refreshLoaded();
    auto resourceValues = [&] {
        auto value = gameTextures->values();
        for (auto it = directoriesByKey.cbegin(); it != directoriesByKey.cend(); ++it)
            value.insert(it.key(), it.value()->text().trimmed());
        return value;
    };
    auto* compiler = tab(*sections, uiText("编译器"));
    compiler->parentWidget()->setEnabled(!busy_);
    auto* mainTools = group(compiler, uiText("主工具组"));
    auto* mainFamily = choices(family);
    mainFamily->setObjectName("configurationMainFamily");
    mainTools->addWidget(mainFamily);
    auto* mainDir = pathField(mainTools, uiText("可执行文件目录"), toolDir.text(), true);
    mainDir->setObjectName("configurationToolDirectory");
    auto* architecture = architectureField(mainTools, mainFamily, settings.value("editor/compiler/architecture").toInt());
    auto* useBundledCompiler = new QPushButton(uiText("使用内置工具组"));
    useBundledCompiler->setObjectName("useBundledCompiler");
    mainTools->addWidget(useBundledCompiler);
    auto* companions = new QLabel;
    companions->setObjectName("configurationCompilerResources");
    companions->setTextFormat(Qt::PlainText);
    companions->setWordWrap(true);
    mainTools->addWidget(companions);
    auto showCompanions = [=] {
        const auto selected = Family(mainFamily->currentIndex());
        const auto targetArchitecture = ToolArchitecture(architecture->currentData().toInt());
        const auto bundled = bundledCompilerDirectory(selected, targetArchitecture);
        mainDir->setPlaceholderText(bundled);
        useBundledCompiler->setEnabled(!bundled.isEmpty());
        const auto resources = compilerResources(selected, mainDir->text(), targetArchitecture);
        const auto files = resources.fgds + resources.wads;
        companions->setText(files.isEmpty()
            ? uiText("未找到配套的 FGD 或 WAD。共享资源目录") + "\n" + sharedCompilerResourceDirectory()
            : uiText("随编译器自动加载的文件") + "\n" + files.join('\n'));
    };
    connect(mainDir, &QLineEdit::textChanged, &dialog, showCompanions);
    connect(mainFamily, &QComboBox::currentIndexChanged, &dialog, showCompanions);
    connect(architecture, &QComboBox::currentIndexChanged, &dialog, showCompanions);
    showCompanions();
    auto* online = new QPushButton(uiText("在线更新编译器…"));
    online->setObjectName("updateBundledCompilers");
    mainTools->addWidget(online);
    connect(online, &QPushButton::clicked, &dialog, [&] {
        showCompilerUpdates(&dialog);
        showCompanions();
    });
    auto* update = new QPushButton(uiText("选择本地编译器…"));
    update->setObjectName("updateCompiler");
    mainTools->addWidget(update);
    auto* advanced = new QPushButton(uiText("高级工具组设置…"));
    advanced->setObjectName("advancedCompilerSettings");
    advanced->setCheckable(true);
    compiler->addWidget(advanced);
    auto* advancedPanel = new QWidget;
    auto* advancedTools = new QVBoxLayout(advancedPanel);
    compiler->addWidget(advancedPanel);
    advancedPanel->hide();
    connect(advanced, &QPushButton::toggled, advancedPanel, &QWidget::setVisible);
    const auto activePrograms = settings.value("editor/compiler/programs").toMap();
    QMap<QString, QLineEdit*> programFields;
    std::array<QComboBox*, 4> familyFields;
    std::array<QLineEdit*, 4> directoryFields;
    for (int i = 0; i < stageNames.size(); ++i) {
        const auto& name = stageNames[i];
        auto* box = group(advancedTools, name == "RAD" ? QString("LIGHT（RAD）") : name);
        auto* choice = choices(stageFamilies[i]);
        familyFields[i] = choice;
        choice->setObjectName("configurationFamily" + name);
        box->addWidget(choice);
        auto* field = pathField(box, uiText("目录"), stageDirectories[i].text(), true, true);
        directoryFields[i] = field;
        field->setObjectName("configurationDirectory" + name);
        auto* picker = box->itemAt(box->count() - 1)->layout();
        auto enable = [picker](int index) {
            for (int n = 0; n < picker->count(); ++n) picker->itemAt(n)->widget()->setEnabled(index > 0);
        };
        enable(choice->currentIndex());
        connect(choice, &QComboBox::currentIndexChanged, &dialog, enable);
        auto* program = pathField(box, uiText("执行文件"), activePrograms.value(name).toString(), false, true);
        program->setObjectName("programPath" + name);
        program->setPlaceholderText(uiText("留空时使用工具组目录"));
        programFields.insert(name, program);
        // A pinned executable belongs to the old family. Profile restoration fills it again below.
        connect(choice, &QComboBox::currentIndexChanged, program, &QLineEdit::clear);
        connect(mainFamily, &QComboBox::currentIndexChanged, program, [choice, program] {
            if (!choice->currentIndex()) program->clear();
        });
    }
    auto* detect = new QPushButton(uiText("检测编译器"));
    detect->setObjectName("probeConfiguredCompilers");
    compiler->addWidget(detect, 0, Qt::AlignLeft);
    auto* results = new QPlainTextEdit;
    results->setReadOnly(true);
    results->setObjectName("configurationProbeResults");
    results->setAccessibleName(uiText("检测结果"));
    results->setMinimumHeight(110);
    results->setMaximumHeight(175);
    results->setPlainText(uiText("尚未检测，请点击「检测编译器」。"));
    detect->setEnabled(!busy_);
    const auto invalidateProbe = [results] {
        results->setPlainText(uiText("编译程序已更改，请重新检测。"));
    };
    for (auto* choice : {mainFamily, architecture})
        connect(choice, &QComboBox::currentIndexChanged, results, invalidateProbe);
    connect(mainDir, &QLineEdit::textChanged, results, invalidateProbe);
    for (auto* choice : familyFields)
        connect(choice, &QComboBox::currentIndexChanged, results, invalidateProbe);
    for (auto* field : directoryFields)
        connect(field, &QLineEdit::textChanged, results, invalidateProbe);
    for (auto* field : programFields)
        connect(field, &QLineEdit::textChanged, results, invalidateProbe);
    compiler->addWidget(results);
    connect(detect, &QPushButton::clicked, &dialog, [&] {
        if (busy_) return;
        QMap<Stage, StageBackend> backends;
        QMap<Stage, QString> programs;
        for (int i = 0; i < stageNames.size(); ++i) {
            const int index = familyFields[i]->currentIndex();
            if (index > 0) backends.insert(Stage(i), {Family(index - 1), directoryFields[i]->text().trimmed()});
            const auto path = programFields.value(stageNames[i])->text().trimmed();
            if (!path.isEmpty()) programs.insert(Stage(i), path);
        }
        detect->setEnabled(false);
        results->setPlainText(uiText("正在检测编译器…"));
        const auto revision = results->document()->revision();
        connect(&watcher, &QFutureWatcherBase::finished, results, [this, results, revision] {
            if (results->document()->revision() == revision)
                results->setPlainText(watcher.result().details);
        }, Qt::SingleShotConnection);
        probeCompilers(Family(mainFamily->currentIndex()), ToolArchitecture(architecture->currentData().toInt()),
                       mainDir->text().trimmed(), backends, programs);
    });
    connect(&watcher, &QFutureWatcherBase::finished, detect, [detect] { detect->setEnabled(true); });
    connect(useBundledCompiler, &QPushButton::clicked, &dialog, [=] {
        mainDir->clear();
        for (int i = 0; i < stageNames.size(); ++i)
            if (!familyFields[i]->currentIndex()) programFields.value(stageNames[i])->clear();
    });
    connect(update, &QPushButton::clicked, &dialog, [&] {
        const auto selected = selectCompilerUpdate(&dialog, *mainFamily, mainDir->text(), architecture->currentData().toInt());
        if (!selected) return;
        mainFamily->setCurrentIndex(int(selected->family));
        mainDir->setText(selected->directory);
        architecture->setCurrentIndex(architecture->findData(selected->architecture));
        for (int i = 0; i < stageNames.size(); ++i) {
            familyFields[i]->setCurrentIndex(0);
            directoryFields[i]->clear();
            programFields.value(stageNames[i])->clear();
        }
    });
    auto programValues = [&] {
        QVariantMap values;
        for (auto it = programFields.cbegin(); it != programFields.cend(); ++it) {
            const auto path = it.value()->text().trimmed();
            if (!path.isEmpty()) values.insert(it.key(), path);
        }
        return values;
    };
    auto profileValues = [&] {
        QVariantMap values{{"fgds", fgdList()}, {"resources", resourceValues()},
            {"point", point->currentText()}, {"solid", brush->currentText()},
            {"enabled", active->isChecked()}, {"family", mainFamily->currentData()}, {"tools", mainDir->text()},
            {"programs", programValues()}, {"architecture", architecture->currentData()}};
        for (int i = 0; i < stageNames.size(); ++i) {
            const auto key = stageNames[i].toLower();
            values.insert(key, familyFields[i]->currentData());
            values.insert(key + "Dir", directoryFields[i]->text());
        }
        return values;
    };
    connect(profile, &QComboBox::currentTextChanged, &dialog, [&](const QString& name) {
        if (name.isEmpty() || name == currentProfile) return;
        profilesByName.insert(currentProfile, profileValues());
        const auto saved = profilesByName.value(name).toMap();
        currentProfile = name;
        const auto resources = saved.value("resources").toMap();
        gameTextures->restore(resources);
        for (auto it = directoriesByKey.cbegin(); it != directoriesByKey.cend(); ++it)
            it.value()->setText(resources.value(it.key()).toString());
        fgds->clear();
        fgds->addItems(saved.value("fgds", saved.value("fgd")).toStringList());
        showModelDirectories();
        if (fgds->count()) fgds->setCurrentRow(0);
        updateFiles();
        const auto savedPoint = saved.value("point").toString();
        copyChoices(*point, *editorPoint);
        refreshFgdSources(*point,studio.catalog());
        if (!savedPoint.isEmpty() && point->findText(savedPoint) < 0)
            point->addItem(savedPoint);
        point->setCurrentText(savedPoint);
        brush->setCurrentText(saved.value("solid").toString());
        active->setChecked(saved.value("enabled", true).toBool());
        auto restoreStageFamily = [&](QComboBox* choice, const QString& field) {
            auto key = saved.value(field).toString();
            // Earlier profiles stored the Chinese display label.
            if (key == "合成测试编译器") key = familyNames[int(Family::Mock)];
            if (key == "HLTools（统一命令行）") key = familyNames[int(Family::UnifiedHLTools)];
            if (key == "跟随主工具组") key = "inherit";
            const int index = choice->findData(key);
            choice->setCurrentIndex(qMax(0, index));
        };
        mainFamily->setCurrentIndex(int(profileCompilerFamily(name, saved)));
        mainDir->setText(saved.value("tools").toString());
        architecture->setCurrentIndex(qMax(0, architecture->findData(saved.value("architecture").toInt())));
        for (int i = 0; i < stageNames.size(); ++i) {
            const auto key = stageNames[i].toLower();
            restoreStageFamily(familyFields[i], key);
            directoryFields[i]->setText(saved.value(key + "Dir").toString());
        }
        const auto programs = saved.value("programs").toMap();
        for (auto it = programFields.cbegin(); it != programFields.cend(); ++it)
            it.value()->setText(programs.value(it.key()).toString());
    });
    connect(editProfile, &QPushButton::clicked, &dialog, [&] {
        QStringList actions{uiText("复制为新配置"), uiText("重命名")};
        if (profile->count() > 1) actions << uiText("删除");
        bool ok = false;
        auto op = QInputDialog::getItem(&dialog, uiText("管理游戏配置"), currentProfile, actions, 0, false, &ok);
        if (!ok) return;
        const auto old = currentProfile;
        if (op == uiText("删除")) {
            profile->removeItem(profile->currentIndex());
            profilesByName.remove(old);
            return;
        }
        const auto name = QInputDialog::getText(&dialog, op, uiText("配置名"), QLineEdit::Normal,
                                                 op == uiText("重命名") ? old : QString(), &ok).trimmed();
        if (!ok || name.isEmpty() || name == old) return;
        if (profilesByName.contains(name)) {
            QMessageBox::warning(&dialog, uiText("游戏配置"), uiText("此名称已存在。"));
            return;
        }
        profilesByName.insert(name, profileValues());
        profile->addItem(name);
        profile->setCurrentText(name);
        if (op == uiText("重命名")) {
            profile->removeItem(profile->findText(old));
            profilesByName.remove(old);
        }
    });
    compiler->addStretch();
    const auto validBackup = miscPage(tab(*pages, uiText("杂项")), edits);
#ifdef GAMS_GEMINI_ASSISTANT
    auto* aiPage = tab(*pages, uiText("AI 接口"));
    const int aiIndex = pages->count() - 1;
    auto* gemini = new GeminiSettings;
    aiPage->addWidget(gemini);
    aiPage->addStretch();
#endif
    int initialTab = compilerPage ? 3 : userPreferences::index("editor/configuration/tab", pages->count(), 0);
    if (toolPage == "playtest") initialTab = 3;
    pages->setCurrentIndex(initialTab);
    sections->setCurrentIndex(compilerPage ? 3 : userPreferences::index("editor/configuration/gameTab", sections->count(), 0));
    if (toolPage == "playtest") sections->setCurrentIndex(1);
    connect(pages, &QTabWidget::currentChanged, &dialog, [this](int i) { settings.setValue("editor/configuration/tab", i); });
    connect(sections, &QTabWidget::currentChanged, &dialog, [this](int i) { settings.setValue("editor/configuration/gameTab", i); });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, &dialog);
    outer->addWidget(buttons);
    buttons->button(QDialogButtonBox::Ok)->setText(uiText("确定"));
    buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    buttons->button(QDialogButtonBox::Apply)->setText(uiText("应用"));
    for (auto* button : buttons->buttons())
        button->setMinimumWidth(73);
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);
    // QScrollArea intentionally hides its content's minimum width from the tab book.
    // Allow for both frames and vertical scroll bars on the nested game pages.
    const auto fitPages = [&dialog, pages, sections] {
        const int gutter = dialog.style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 24;
        int width = qMax(500, pages->tabBar()->sizeHint().width() + 32);
        for (auto* book : {pages, sections}) {
            const int margins = 28 + (book == pages ? gutter : 2 * gutter + 24);
            for (int i = 0; i < book->count(); ++i) {
                auto* scroll = qobject_cast<QScrollArea*>(book->widget(i));
                if (scroll) width = qMax(width, scroll->widget()->minimumSizeHint().width() + margins);
            }
        }
        const auto available = dialog.screen()->availableGeometry().size() - QSize(24, 64);
        dialog.resize(QSize(width, 640).expandedTo(dialog.size()).boundedTo(available));
    };
    dialog.resize(500, 640);
    fitPages();
    connect(language, &QComboBox::currentIndexChanged, &dialog, fitPages, Qt::QueuedConnection);
    auto apply = [&] {
#ifdef GAMS_GEMINI_ASSISTANT
        if (!gemini->ready()) {
            pages->setCurrentIndex(aiIndex);
            return false;
        }
#endif
        QVariantMap walkKeys{{"_version", WalkControls::bindingVersion}};
        QSet<int> usedKeys;
        for (int i = 0; i < WalkControls::Count; ++i) {
            QVariantList values;
            for (int key : keyBoxes[i]->selectedKeys()) {
                if (usedKeys.contains(key)) {
                    pages->setCurrentIndex(2);
                    keyBoxes[i]->setFocus();
                    QMessageBox::warning(&dialog, uiText("行走按键重复"),
                        uiText("%1 已分配给其他动作，请重新选择。").arg(WalkControls::keyName(key)));
                    return false;
                }
                usedKeys.insert(key);
                values.append(key);
            }
            walkKeys.insert(WalkControls::ids[i], values);
        }
        if (!validBackup()) {
            pages->setCurrentIndex(4);
            QMessageBox::warning(&dialog, uiText("自动保存目录"), uiText("请选择已有、可写的非游戏目录。"));
            return false;
        }
        const auto paths = fgdList();
        auto selectedResources = compilerResources(Family(mainFamily->currentIndex()), mainDir->text(),
                ToolArchitecture(architecture->currentData().toInt()));
        if (paths != studio.gameFgdPaths() || selectedResources.fgds != toolResources.fgds ||
            std::any_of(selectedResources.fgds.cbegin(), selectedResources.fgds.cend(),
                        [&](const QString& path) { return !studio.fgdPaths().contains(path); })) {
            const bool imported = studio.importFgds(paths, selectedResources.fgds);
            if (!imported && (paths != savedFiles || !studio.gameFgdPaths().isEmpty())) {
                pages->setCurrentIndex(3);
                sections->setCurrentIndex(0);
                QMessageBox::warning(&dialog, uiText("游戏数据文件"), uiText("无法载入所选 FGD，请重新选择文件。"));
                return false;
            }
        }
        fgdStatus->setVisible(!paths.isEmpty() && studio.gameFgdPaths().isEmpty());
        const auto preferredPoint = point->currentText();
        copyChoices(*point, *editorPoint);
        point->setCurrentText(preferredPoint);
        const auto preferredBrush = brush->currentText();
        copyChoices(*brush, *editorBrush);
        refreshFgdSources(*point,studio.catalog());
        refreshFgdSources(*brush,studio.catalog());
        brush->setCurrentText(preferredBrush);
        savedFiles = paths;
        settings.setValue("editor/game/fgds", paths);
        settings.remove("editor/game/fgd");
        profilesByName.insert(currentProfile, profileValues());
        settings.setValue("editor/game/profiles", profilesByName);
        settings.setValue("editor/game/twhlProfilesAdded", true);
        const auto programs = programValues();
        const bool gameChanged = activeGameProfile(settings) != currentProfile;
        settings.setValue("editor/game/profile", currentProfile);
        settings.setValue("editor/game/enabled", active->isChecked());
        if (independent->isChecked() != layoutAction->isChecked()) layoutAction->trigger();
        settings.setValue("editor/layout/independentPreference", independent->isChecked());
        if (restore->isChecked() != restoreAction->isChecked()) restoreAction->trigger();
        settings.setValue("editor/grid/size", gridSize->currentText());
        settings.setValue("editor/grid/dashed", dashed->isChecked());
        settings.setValue("editor/grid/hideSmall", hideSmall->isChecked());
        settings.setValue("editor/grid/highlight", highlight->isChecked());
        settings.setValue("editor/grid/interval", interval->value());
        settings.setValue("editor/grid/dimensions", dimensions->isChecked());
        fov->interpretText();
        if (fov->value() != settings.value("editor/camera/fov", 73).toInt()) settings.setValue("editor/camera/fov", fov->value());
        settings.setValue("editor/navigation/invertY", invert->isChecked());
        settings.setValue("editor/navigation/walkKeys", walkKeys);
        for (const auto& [gameMode, speed] : pendingSpeeds.asKeyValueRange())
            settings.setValue(WalkControls::speedKey(gameMode), speed);
        settings.setValue(WalkControls::airAccelerationSetting, airAcceleration->currentData());
        settings.setValue("editor/defaultPointClass", point->currentText());
        settings.setValue("editor/defaultBrushClass", brush->currentText());
        const auto nextResources = resourceValues();
        const auto previousResources = settings.value("editor/game/resources").toMap();
        settings.setValue("editor/game/resources", nextResources);
        const bool wasPacked = settings.value("editor/textures/pak",false).toBool();
        for (const auto& write : edits.writes) write();
        const auto rootsChanged = [&] {
            for (const auto* key : {"baseDir", "modDir", "gameExe"})
                if (previousResources.value(key).toString() != nextResources.value(key).toString()) return true;
            return false;
        }();
        showModelDirectories();
        if (rootsChanged || gameChanged) {
            for (auto* document : mapWindows())
                document->refreshEditorRoots();
        }
        if (rootsChanged || wasPacked != settings.value("editor/textures/pak").toBool() ||
            previousResources.value("wads").toStringList() != nextResources.value("wads").toStringList()) {
            syncEditorWads(true);
            refreshLoaded();
        }
        configureAutosave();
        editor->restoreConfiguration(settings);
        family.setCurrentIndex(mainFamily->currentIndex());
        settings.setValue("editor/compiler/architecture", architecture->currentData());
        settings.setValue("family", family.currentIndex());
        toolDir.setText(mainDir->text());
        refreshCompilerResources();
        refreshLoaded();
        for (int i = 0; i < stageNames.size(); ++i) {
            stageFamilies[i].setCurrentIndex(familyFields[i]->currentIndex());
            stageDirectories[i].setText(directoryFields[i]->text());
        }
        settings.setValue("editor/compiler/programs", programs);
        if (settings.value(themeSetting).toString() != themeChoice->currentData().toString()) {
            settings.setValue(themeSetting, themeChoice->currentData());
            applyAppearance(settings);
        }
#ifdef GAMS_GEMINI_ASSISTANT
        gemini->apply();
#endif
        return true;
    };
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, apply);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] { if (apply()) dialog.accept(); });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        changeDisplayLanguage(settings.value(languageSetting).toString());
}
} // namespace gams
