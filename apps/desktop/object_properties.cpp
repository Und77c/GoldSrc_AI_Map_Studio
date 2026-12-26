#include "ui_language.h"
#include "assistant_questions.h"
#include "game_fgd_profiles.h"
#include "core/fgd/bundled_fields.h"
#include "fgd_class_field.h"
#include "entity_field_help.h"
#include "entity_guide.h"
#include "entity_kit_graph.h"
#include "entity_library.h"
#include "map_editor.h"
#include "door_lesson.h"
#include "door_motion.h"
#include "resource_file_dialog.h"
#include "sky_browser.h"
#include "sound_browser.h"
#include "window.h"
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProxyStyle>
#include <QScreen>
#include <QScopedValueRollback>
#include <QShortcut>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QWindow>
#include <QtMath>
#include <cmath>
#include <functional>

namespace gams {
namespace {
QString assetReference(const QFileInfo& file, const QStringList& roots, const QString& folder) {
    const auto path = file.canonicalFilePath();
    if (path.isEmpty() || !file.isFile())
        return {};
    QString conventional;
    auto dir = QFileInfo(path).dir();
    do {
        if (roots.contains(dir.path(), Qt::CaseInsensitive) || dir.exists("liblist.gam")) {
            if (folder == "sound" && dir.dirName().compare(folder, Qt::CaseInsensitive) == 0)
                return "sound/" + dir.relativeFilePath(path);
            return dir.relativeFilePath(path);
        }
        if (dir.dirName().compare(folder, Qt::CaseInsensitive) == 0)
            conventional = dir.dirName() + "/" + dir.relativeFilePath(path);
    } while (dir.cdUp());
    return conventional;
}

constexpr int implicitDefaultRole = Qt::UserRole + 2;
constexpr int legacyEmptyChoiceRole = Qt::UserRole + 3;

QString fieldSummary(const QString& key, const QString& label, const FgdField* field, bool chinese) {
    QStringList parts{key};
    if (!label.isEmpty() && label != key) parts << label;
    if (field && !field->ambiguous && field->defaultValue) {
        const auto& value = *field->defaultValue;
        parts << (chinese ? QStringLiteral("FGD 默认值：") : QStringLiteral("FGD default: "))
                     + (value.isEmpty() ? QStringLiteral("\"\"") : value);
    }
    return parts.join("  ·  ");
}

bool isLightColor(const QString& key) {
    return key.compare("_light", Qt::CaseInsensitive) == 0 ||
           key.compare("_diffuse_light", Qt::CaseInsensitive) == 0;
}

struct PropertyColor {
    QColor rgb;
    QString brightness;
};

PropertyColor propertyColor(const QString& key, const QString& value) {
    const auto parts = value.simplified().split(' ', Qt::SkipEmptyParts);
    // A single light value is white at the given intensity. Keep the original
    // intensity token outside QColor, including zero, decimals and values > 255.
    if (parts.size() == 1 && isLightColor(key)) {
        bool ok;
        const auto power = parts.first().toDouble(&ok);
        if (ok && std::isfinite(power)) return {QColor(Qt::white), parts.first()};
    }
    if (parts.size() != 3 && parts.size() != 4) return {};
    const auto brightness = parts.size() == 4 ? parts.last() : QString{};
    int rgb[3];
    for (int i = 0; i < 3; ++i) {
        bool ok;
        rgb[i] = parts[i].toInt(&ok);
        if (!ok || rgb[i] < 0 || rgb[i] > 255) return {QColor{}, brightness};
    }
    return {QColor(rgb[0], rgb[1], rgb[2]), brightness};
}

void updateColorSwatch(QToolButton& button, const QColor& color) {
    if (!color.isValid()) {
        button.setIcon({});
        return;
    }
    QPixmap swatch(16, 16);
    swatch.fill(button.palette().color(QPalette::ButtonText));
    QPainter painter(&swatch);
    painter.fillRect(1, 1, 14, 14, color);
    painter.end();
    button.setIcon(QIcon(swatch));
}

class RenderColorPlane final : public QWidget {
  public:
    RenderColorPlane() {
        setObjectName("renderColorPlane");
        setAccessibleName(uiText("饱和度") + " / " + uiText("亮度"));
        setMinimumWidth(270);
        setFixedHeight(152);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
    }

    std::function<void(QColor)> colorChanged;

    void setColor(const QColor& color) {
        if (color.hsvHue() >= 0) hue = color.hsvHue();
        saturation = color.hsvSaturationF();
        value = color.valueF();
        update();
    }

    int currentHue() const { return hue; }

    void setHue(int next) {
        hue = next;
        // Start with a visible color when the previous selection was black or gray.
        select(saturation > 0 ? saturation : 1, value > 0 ? value : 1);
    }

  private:
    int hue{};
    qreal saturation{}, value{};

    QRectF area() const { return QRectF(rect()).adjusted(1, 1, -1, -1); }

    void paintEvent(QPaintEvent*) override {
        const auto bounds = area();
        QPainter painter(this);
        QLinearGradient horizontal(bounds.topLeft(), bounds.topRight());
        horizontal.setColorAt(0, Qt::white);
        horizontal.setColorAt(1, QColor::fromHsv(hue, 255, 255));
        painter.fillRect(bounds, horizontal);
        QLinearGradient vertical(bounds.topLeft(), bounds.bottomLeft());
        vertical.setColorAt(0, QColor(0, 0, 0, 0));
        vertical.setColorAt(1, Qt::black);
        painter.fillRect(bounds, vertical);
        painter.setPen(palette().mid().color());
        painter.drawRect(bounds);

        const QPointF marker(bounds.left() + saturation * bounds.width(),
                             bounds.top() + (1 - value) * bounds.height());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(Qt::black, 3));
        painter.drawEllipse(marker, 5, 5);
        painter.setPen(QPen(Qt::white, 1.5));
        painter.drawEllipse(marker, 5, 5);
    }

    void select(qreal nextSaturation, qreal nextValue) {
        saturation = qBound(0., nextSaturation, 1.);
        value = qBound(0., nextValue, 1.);
        update();
        const auto color = QColor::fromHsvF(hue / 360., saturation, value);
        colorChanged(QColor::fromRgb(color.rgb()));
    }

    void selectAt(const QPointF& position) {
        const auto bounds = area();
        select((position.x() - bounds.left()) / bounds.width(), 1 - (position.y() - bounds.top()) / bounds.height());
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) selectAt(event->position());
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (event->buttons() & Qt::LeftButton) selectAt(event->position());
    }

    void keyPressEvent(QKeyEvent* event) override {
        constexpr qreal step = 0.02;
        switch (event->key()) {
            case Qt::Key_Left: select(saturation - step, value); break;
            case Qt::Key_Right: select(saturation + step, value); break;
            case Qt::Key_Up: select(saturation, value + step); break;
            case Qt::Key_Down: select(saturation, value - step); break;
            default: QWidget::keyPressEvent(event); break;
        }
    }
};

class HueSliderStyle final : public QProxyStyle {
  public:
    using QProxyStyle::QProxyStyle;

    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* result) const override {
        const int baseHint = QProxyStyle::styleHint(hint, option, widget, result);
        return hint == SH_Slider_AbsoluteSetButtons ? baseHint | Qt::LeftButton : baseHint;
    }
};

QColor selectRenderColor(QWidget& parent, const QColor& initial) {
    QDialog picker(&parent);
    picker.setObjectName("renderColorPicker");
    picker.setWindowTitle(uiText("选择调色板颜色"));
    QVBoxLayout layout(&picker);
    layout.setSizeConstraint(QLayout::SetFixedSize);
    RenderColorPlane plane;
    layout.addWidget(&plane);
    HueSliderStyle hueStyle(QApplication::style()->name());
    QSlider hue(Qt::Horizontal);
    hue.setStyle(&hueStyle);
    hue.setObjectName("renderColorHue");
    hue.setAccessibleName(uiText("色相"));
    hue.setRange(0, 359);
    hue.setStyleSheet(QStringLiteral(
        "QSlider::groove:horizontal { height: 10px; border-radius: 2px; "
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #f00, stop:0.167 #ff0, "
        "stop:0.334 #0f0, stop:0.501 #0ff, stop:0.668 #00f, stop:0.835 #f0f, stop:1 #f00); } "
        "QSlider::handle:horizontal { width: 9px; margin: -3px 0; border-radius: 2px; "
        "border: 1px solid #333; background: #fff; }"));
    layout.addWidget(&hue);

    QHBoxLayout valueRow;
    layout.addLayout(&valueRow);
    QFrame preview;
    preview.setObjectName("renderColorPreview");
    preview.setFrameShape(QFrame::Box);
    preview.setAutoFillBackground(true);
    preview.setFixedSize(34, 24);
    valueRow.addWidget(&preview);
    valueRow.addStretch();
    QLabel redLabel("R"), greenLabel("G"), blueLabel("B");
    QSpinBox red, green, blue;
    const auto addChannel = [&](QLabel& label, QSpinBox& input, const char* name) {
        input.setObjectName(name);
        input.setRange(0, 255);
        input.setButtonSymbols(QAbstractSpinBox::NoButtons);
        input.setAlignment(Qt::AlignCenter);
        input.setFixedWidth(input.fontMetrics().horizontalAdvance("000") + 16);
        label.setBuddy(&input);
        valueRow.addWidget(&label);
        valueRow.addWidget(&input);
    };
    addChannel(redLabel, red, "renderColorRed");
    addChannel(greenLabel, green, "renderColorGreen");
    addChannel(blueLabel, blue, "renderColorBlue");

    QDialogButtonBox actions(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    actions.button(QDialogButtonBox::Ok)->setText(uiText("确定"));
    actions.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&actions);

    QColor selected;
    const auto showPreview = [&](const QColor& color) {
        selected = color;
        auto colors = preview.palette();
        colors.setColor(QPalette::Window, color);
        preview.setPalette(colors);
    };
    const auto syncRgb = [&](const QColor& color) {
        const QSignalBlocker blockRed(red), blockGreen(green), blockBlue(blue);
        red.setValue(color.red());
        green.setValue(color.green());
        blue.setValue(color.blue());
    };
    const auto setColor = [&](const QColor& color) {
        plane.setColor(color);
        const QSignalBlocker block(hue);
        hue.setValue(plane.currentHue());
        showPreview(color);
    };
    setColor(initial.isValid() ? initial : QColor(Qt::black));
    syncRgb(selected);
    plane.colorChanged = [&](const QColor& color) {
        showPreview(color);
        syncRgb(color);
    };
    QObject::connect(&hue, &QSlider::valueChanged, &plane, &RenderColorPlane::setHue);
    const auto editRgb = [&] { setColor(QColor(red.value(), green.value(), blue.value())); };
    for (auto* input : {&red, &green, &blue})
        QObject::connect(input, &QSpinBox::valueChanged, &picker, editRgb);
    QObject::connect(&actions, &QDialogButtonBox::accepted, &picker, &QDialog::accept);
    QObject::connect(&actions, &QDialogButtonBox::rejected, &picker, &QDialog::reject);
    return picker.exec() == QDialog::Accepted ? selected : QColor{};
}

QString propertyDefault(const FgdField& field) {
    if (field.defaultValue) return *field.defaultValue;
    if (field.type == "flags") {
        quint32 bits = 0;
        for (const auto& option : field.options)
            if (option.checked) bits |= option.value.toUInt();
        return QString::number(bits);
    }
    if (field.key.compare("angles", Qt::CaseInsensitive) == 0) return "0 0 0";
    return {};
}

// Keep editable MAP keys intact even when the view displays FGD field labels.
QString displayOrigin(const QString& raw) {
    auto parts = raw.simplified().split(' ');
    if (parts.size() != 3) return raw;
    for (auto& part : parts) {
        bool ok;
        const double value = part.toDouble(&ok);
        if (!ok || !std::isfinite(value)) return raw;
        part = QString::number(value, 'f', 2);
        while (part.endsWith('0')) part.chop(1);
        if (part.endsWith('.')) part.chop(1);
        if (part == "-0") part = "0";
    }
    return parts.join(' ');
}

class PropertyChoice final : public QComboBox {
  public:
    PropertyChoice(QTableWidget& table, const QPersistentModelIndex& cell) : table(table), cell(cell) {}
    void showPopup() override {
        // A cell widget can receive the click before the table changes its current row.
        if (!cell.isValid() || table.cellWidget(cell.row(), cell.column()) != this) return;
        table.setCurrentCell(cell.row(), cell.column());
        QComboBox::showPopup();
    }
  private:
    QTableWidget& table;
    QPersistentModelIndex cell;
};

class PropertyDisplay final : public QStyledItemDelegate {
  public:
    PropertyDisplay(const FgdCatalog& schema, const QComboBox& classes) : schema(schema), classes(classes) {}
    std::function<void(QLineEdit*, const QModelIndex&)> watchValue;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        auto* widget = QStyledItemDelegate::createEditor(parent, option, index);
        if (watchValue && index.column() == 1)
            if (auto* input = qobject_cast<QLineEdit*>(widget)) watchValue(input, index);
        return widget;
    }
    bool smart{true};
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.column() == 0) {
            const auto label = index.data(Qt::UserRole + 1).toString();
            if (smart && !label.isEmpty()) option->text = label;
            return;
        }
        const auto key = index.siblingAtColumn(0);
        const auto implicit = key.data(implicitDefaultRole);
        if (implicit.isValid() && implicit.toString() == option->text)
            option->font.setItalic(true);
        if (!smart) return;
        if (index.column() == 1 && key.data().toString().compare("origin", Qt::CaseInsensitive) == 0) {
            option->text = displayOrigin(option->text);
            return;
        }
        const auto* field = schema.field(classes.currentText(), key.data().toString());
        if (field && field->type == "choices") {
            for (const auto& choice : field->options) {
                if (choice.value == option->text && !choice.label.isEmpty()) {
                    option->text = choice.label;
                    break;
                }
            }
        }
    }
  private:
    const FgdCatalog& schema;
    const QComboBox& classes;
};

class YawCompass final : public QWidget {
  public:
    explicit YawCompass(QDoubleSpinBox& value) : yaw(value) {
        setFixedSize(50, 50);
        setCursor(Qt::CrossCursor);
        connect(&yaw, &QDoubleSpinBox::valueChanged, this, [this] { update(); });
    }

  private:
    QDoubleSpinBox& yaw;
    void paintEvent(QPaintEvent*) override {
        QPainter pen(this);
        pen.setRenderHint(QPainter::Antialiasing);
        pen.translate(width() / 2., height() / 2.);
        pen.setBrush(Qt::black);
        pen.setPen(QPen(palette().mid().color(), 2));
        pen.drawEllipse(QPointF(), 22., 22.);
        pen.rotate(-yaw.value());
        pen.setPen(QPen(Qt::white, 2));
        pen.drawLine(0, 0, 19, 0);
    }
    void point(QPointF at) {
        const auto delta = at - QRectF(rect()).center();
        if (!delta.isNull())
            yaw.setValue((qRound(qRadiansToDegrees(std::atan2(-delta.y(), delta.x()))) + 360) % 360);
    }
    void mousePressEvent(QMouseEvent* ev) override {
        if (ev->button() == Qt::LeftButton)
            point(ev->position());
    }
    void mouseMoveEvent(QMouseEvent* ev) override {
        if (ev->buttons() & Qt::LeftButton)
            point(ev->position());
    }
};
Result<bool> applyKitFields(MapDraft& draft, quint64 revision, const QList<PairEdit>& edits) {
    auto trial = draft.forkForBrushEdit();
    const auto result = trial->apply(revision, edits);
    if (!result || !result.value()) return result;
    const auto checked = BrushClipboard::readAssembly(trial->document().originalBytes());
    if (!checked) return checked.error();
    return draft.commitBrushEdit(revision, *trial);
}

// Only map properties have a live editor. Kit IDs belong to a separate document.
struct PropertyForm {
    const FgdCatalog& catalog;
    bool chineseFgd;
    std::function<MapDraft*()> activeDraft;
    std::function<QStringList(bool sky)> resourceRoots;
    MapEditor* editor{};
    EntityStudio* studio{};
    QPointer<AssistantQuestions> assistant;
    bool exec(int id, QWidget* parent);
};

// Each page owns the controls and connections for one entity. A floating
// dialog swaps pages without entering a nested event loop.
struct PropertyPage : PropertyForm {
    QDialog& dialog;
    const int id;
    const QUuid document;
    const quint64 revision;
    const QString classname;
    const bool world;
    bool initiallyVisible = true;
    bool applied = false;
    QWidget root;
    QVBoxLayout layout{&root};
    QTabWidget pages;
    QWidget info, flags, groups;
    QVBoxLayout fields{&info};
    QHBoxLayout heading;
    QLabel classLabel{uiText("类")};
    QComboBox classes;
    QPushButton smart{uiText("智能")}, help{uiText("帮助")};
    QPushButton browseAsset;
    QHBoxLayout body;
    QVBoxLayout propertyList;
    QHBoxLayout tools;
    QLabel caption{uiText("属性")};
    QPushButton clear{uiText("清除")}, copy{uiText("复制")}, paste{uiText("粘贴")};
    QPushButton browseSound{uiText("声音浏览器")};
    QTableWidget table;
    PropertyDisplay labels{catalog, classes};
    QMap<PairId, QString> original;
    QPlainTextEdit fieldHelp;
    QLabel message;
    QString pickedPath, pickedReference;
    SkyChoice pickedSky;
    QVBoxLayout direction;
    QDoubleSpinBox yaw;
    QLabel yawLabel{"Yaw"};
    YawCompass compass{yaw};
    QHBoxLayout actions;
    QPushButton add{uiText("添加属性")}, remove{uiText("移除所选属性")};
    QComboBox schema;
    QVBoxLayout flagLayout{&flags};
    QScrollArea flagScroll;
    QWidget options;
    QGridLayout checks{&options};
    QVBoxLayout groupLayout{&groups};
    QCheckBox visible{uiText("在编辑器中显示此实体"), &groups};
    EntityHelp* reference = nullptr;
    QLabel fixTip;
    QDialogButtonBox buttons{QDialogButtonBox::Ok | QDialogButtonBox::Cancel};
    QTimer previewTimer;
    QPointer<QLineEdit> input;
    QPersistentModelIndex editing;
    QSize preferred;
    QObject bindings; // Disconnect callbacks before destroying the controls.

    PropertyPage(const PropertyForm& form, QDialog& owner, MapDraft& source, int entity);
    ~PropertyPage() { delete reference; }
    QList<PairEdit> changes() const;
    bool apply();
    void finish();
};

PropertyPage::PropertyPage(const PropertyForm& form, QDialog& owner, MapDraft& source, int entity)
    : PropertyForm(form), dialog(owner), id(entity), document(source.documentId()), revision(source.revision()),
      classname(source.firstValue(id, "classname")), world(classname.compare("worldspawn", Qt::CaseInsensitive) == 0) {
    auto* draft = &source;
    dialog.layout()->addWidget(&root);
    dialog.setWindowTitle(world ? uiText("地图属性 · worldspawn") : uiText("对象属性"));
    layout.addWidget(&pages);
    pages.addTab(&info, uiText("类信息"));
    pages.addTab(&flags, uiText("标志"));
    pages.addTab(&groups, uiText("可见组"));
    fields.addLayout(&heading);
    classes.setObjectName("objectClass");
    QStringList choices{classname};
    if (!world) {
        const bool point = draft->document().entities()[draft->rowOfEntity(id)].brushes.isEmpty();
        choices += point ? QStringList{"info_player_start", "info_player_deathmatch", "info_target", "light"} +
                               pointTriggerClasses()
                         : bindableBrushClasses();
        for (const auto& cls : catalog.classes())
            if (cls.kind == (point ? "pointclass" : "solidclass") &&
                cls.name.compare("worldspawn", Qt::CaseInsensitive))
                choices << cls.name;
    }
    choices.removeDuplicates();
    classes.addItems(choices);
    classes.setEnabled(!world);
    help.setObjectName("objectHelp");
    browseAsset.setObjectName("browseEntityAsset");
    smart.setObjectName("objectSmart");
    smart.setCheckable(true);
    smart.setChecked(!world);
    heading.addWidget(&classLabel);
    heading.addWidget(fgdClassField(classes, catalog), 1);
    heading.addWidget(&browseAsset);
    heading.addWidget(&smart);
    heading.addWidget(&help);
    fields.addLayout(&body, 1);
    body.addLayout(&propertyList, 1);
    propertyList.addLayout(&tools);
    tools.addWidget(&caption, 1);
    browseSound.setObjectName("browseEntitySound");
    tools.addWidget(&browseSound);
    for (auto* button : {&clear, &copy, &paste})
        tools.addWidget(button);
    table.setColumnCount(3);
    table.setHorizontalHeaderLabels({uiText("属性"), uiText("值"), uiText("浏览…")});
    table.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table.horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table.verticalHeader()->hide();
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setSelectionMode(QAbstractItemView::SingleSelection);
    table.setItemDelegate(&labels);
    table.setObjectName("mapFields");
    const auto& pairs = draft->document().entities()[draft->rowOfEntity(id)].pairs;
    auto append = [=, this](const QString& key, const QString& value, PairId pair) {
        const int row = table.rowCount();
        table.insertRow(row);
        auto* name = new QTableWidgetItem(key);
        name->setData(Qt::UserRole, QVariant::fromValue(pair));
        if (pair)
            name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        table.setItem(row, 0, name);
        auto* item = new QTableWidgetItem(value);
        if (key == "classname")
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        table.setItem(row, 1, item);
    };
    for (int i = 0; i < pairs.size(); ++i) {
        const auto pair = draft->pairId(id, i);
        const auto value = draft->display(pairs[i].value);
        original.insert(pair, value);
        append(draft->display(pairs[i].key), value, pair);
    }
    propertyList.addWidget(&table);
    fieldHelp.setObjectName("objectFieldHelp");
    fieldHelp.setAccessibleName(uiText("说明"));
    fieldHelp.setPlaceholderText(uiText("点击上方的属性查看说明。"));
    fieldHelp.setReadOnly(true);
    fieldHelp.setTabChangesFocus(true);
    fieldHelp.setFixedHeight(3 * fieldHelp.fontMetrics().lineSpacing() + 14);
    fields.addWidget(&fieldHelp);
    auto* fieldSource = fgdSourceLabel("objectFieldSource");
    const auto refreshFieldInfo = [=, this] {
        const auto* item = table.item(table.currentRow(), 0);
        const QString key = item ? item->text().trimmed() : QString{};
        const auto name = classes.currentText();
        const auto cls = catalog.classes().constFind(name.toLower());
        const auto* field = catalog.field(name, key);
        const auto* cell = table.item(table.currentRow(), 1);
        const auto value = cell ? cell->text() : QString{};
        QString path, text, meaning;
        auto summary = fieldSummary(key, field ? field->label : QString{}, field, chineseFgd);
        if (key.compare("classname", Qt::CaseInsensitive) == 0) {
            if (cls != catalog.classes().cend()) {
                path = cls->sourceFile;
                meaning = cls->description;
            }
        } else if (field) {
            if (field->ambiguous) {
                text = uiText("FGD 定义冲突，仅显示原值。");
            } else {
                path = field->sourceFile;
                meaning = field->helpText;
                if (meaning.isEmpty() && uiLanguage() == "zh-CN")
                    meaning = chineseFieldHelp(*cls, *field).meaning;
                if (field->type == "choices") {
                    for (const auto& option : field->options) {
                        if (option.value != value) continue;
                        summary += "  ·  " + uiText("当前选项") + " " +
                                   (value.isEmpty() ? uiText("空字符串") : value) + " = " + option.label;
                        break;
                    }
                }
            }
        }
        if (!key.isEmpty() && meaning.isEmpty() && text.isEmpty())
            meaning = uiLanguage() == "zh-CN" ? rawFieldHelp(name, key.toLower(), value).meaning
                                              : explainField(name.toLower(), key.toLower());
        fieldHelp.setPlainText(meaning.isEmpty() ? summary : summary + "\n" + meaning);
        if (!path.isEmpty())
            text = "FGD · " + QFileInfo(path).fileName();
        else if (text.isEmpty() && !key.isEmpty())
            text = uiText("当前 FGD 没有此字段定义。");
        fieldSource->setText(text);
        fieldSource->setToolTip(path);
    };
    QObject::connect(&table, &QTableWidget::currentCellChanged, &bindings, refreshFieldInfo);
    auto rowFor = [=, this](QString key) {
        for (int row = 0; row < table.rowCount(); ++row)
            if (table.item(row, 0)->text().compare(key, Qt::CaseInsensitive) == 0)
                return row;
        return -1;
    };
    auto addImplicit = [=, this](const QString& key, const QString& value) {
        append(key, value, 0);
        auto* name = table.item(table.rowCount() - 1, 0);
        name->setFlags(name->flags() & ~Qt::ItemIsEditable);
        name->setData(implicitDefaultRole, value);
    };
    auto resourceType = [=, this](const QString& key) -> QString {
        if (isLightColor(key) || key.compare("rendercolor", Qt::CaseInsensitive) == 0)
            return "color255";
        const auto* field = catalog.field(classes.currentText(), key);
        if (field && field->type != "string") return field->type;
        if (key.compare("message", Qt::CaseInsensitive) == 0 &&
            classes.currentText().compare("ambient_generic", Qt::CaseInsensitive) == 0)
            return "sound";
        if (key.compare("model", Qt::CaseInsensitive) == 0) {
            if (classes.currentText().compare("cycler", Qt::CaseInsensitive) == 0) return "studio";
            if (classes.currentText().compare("env_sprite", Qt::CaseInsensitive) == 0) return "sprite";
        }
        return {};
    };
    message.setTextFormat(Qt::PlainText);
    auto pickResource = [=, this](int row, const QString& type, bool previewSound = false) {
        const bool studioModel = type == "studio";
        const bool sound = type == "sound";
        const QString folder = studioModel ? "models" : sound ? "sound" : "sprites";
        const QString filter = studioModel ? QStringLiteral("MDL / SPR (*.mdl *.spr)") :
                               sound ? QStringLiteral("WAV (*.wav)") : uiText("GoldSrc 精灵 (*.spr)");
        QStringList roots;
        const auto directories = resourceRoots(false);
        for (const auto& directory : directories) {
            const QFileInfo info(directory);
            if (info.isDir()) roots << info.canonicalFilePath();
        }
        auto current = QDir::fromNativeSeparators(table.item(row, 1)->text());
        const bool streaming = sound && current.startsWith('*');
        if (streaming) current.remove(0, 1);
        if (sound && current.startsWith("sound/", Qt::CaseInsensitive)) current.remove(0, 6);
        const bool hasReference = !current.isEmpty() && QDir::isRelativePath(current) &&
                                  !current.contains(':') && !current.split('/').contains("..");
        QString start;
        QStringList soundDirs;
        for (const auto& root : roots) {
            const QDir dir(root);
            if (sound) {
                const auto sounds = dir.dirName().compare("sound", Qt::CaseInsensitive) == 0
                                        ? root : dir.filePath("sound");
                if (QFileInfo(sounds).isDir() && !soundDirs.contains(sounds, Qt::CaseInsensitive))
                    soundDirs << sounds;
                continue;
            }
            const auto existing = dir.filePath(current);
            if (hasReference && QFileInfo(existing).isFile()) { start = existing; break; }
            if (start.isEmpty() && QFileInfo(dir.filePath(folder)).isDir())
                start = dir.filePath(folder);
        }
        if (sound) {
            start = soundDirs.value(0);
            if (hasReference && current.endsWith(".wav", Qt::CaseInsensitive)) {
                for (const auto& folderPath : soundDirs) {
                    const auto candidate = QDir(folderPath).filePath(current);
                    if (QFileInfo(candidate).isFile()) { start = candidate; break; }
                }
            }
        }
        if (start.isEmpty()) start = roots.value(0);
        const auto path = previewSound ? SoundBrowser::chooseSound(&dialog, start, soundDirs)
                        : sound ? QFileDialog::getOpenFileName(&dialog, uiText("浏览…"), start, filter)
                                : chooseVisualResource(&dialog, start, filter);
        if (path.isEmpty()) return;
        const QFileInfo file(path);
        const auto ext = file.suffix().toLower();
        const bool supported = sound ? ext == "wav" : ext == "spr" || (studioModel && ext == "mdl");
        if (!supported) {
            message.setText(filter);
            return;
        }
        const QString selectedFolder = ext == "spr" ? QStringLiteral("sprites") : folder;
        auto relative = assetReference(file, roots, selectedFolder);
        if (sound && !relative.startsWith("sound/", Qt::CaseInsensitive)) relative.clear();
        if (relative.isEmpty()) {
            message.setText(uiText("无法生成游戏相对路径。请选择游戏或工程资源目录中的文件，或从 ") + selectedFolder + uiText(" 文件夹选择。"));
            return;
        }
        if (sound) relative = relative.sliced(selectedFolder.size() + 1);
        if (streaming) relative.prepend('*');
        table.item(row, 0)->setData(implicitDefaultRole, {});
        table.item(row, 1)->setText(relative);
        table.setCurrentCell(row, 1);
        if (table.item(row, 0)->text().compare("model", Qt::CaseInsensitive) == 0) {
            pickedPath = file.canonicalFilePath();
            pickedReference = relative;
        }
        message.clear();
    };
    auto pickColor = [=, this](const QPersistentModelIndex& target) {
        const auto initial = propertyColor(target.data().toString(), table.item(target.row(), 1)->text());
        const auto color = selectRenderColor(dialog, initial.rgb);
        if (!color.isValid() || !target.isValid()) return;
        if (color != initial.rgb) {
            auto result = QString("%1 %2 %3").arg(color.red()).arg(color.green()).arg(color.blue());
            if (!initial.brightness.isEmpty()) result += " " + initial.brightness;
            table.item(target.row(), 1)->setText(result);
        }
        table.setCurrentCell(target.row(), 1);
    };
    auto isSky = [=, this](const QString& key) { return world && key.compare("skyname", Qt::CaseInsensitive) == 0; };
    const auto skyFolders = world && editor ? skyDirectories(draft->sourcePath()) : QMap<QString, QString>{};
    auto pickSky = [=, this](const QPersistentModelIndex& target) {
        const auto roots = resourceRoots(true);
        const auto name = table.item(target.row(), 1)->text();
        const auto folder = name == pickedSky.name ? pickedSky.directory : skyFolders.value(name.toLower());
        const auto choice = chooseSkyBox(&dialog, roots, {name, folder});
        if (choice.name.isEmpty() || !target.isValid()) return;
        pickedSky = choice;
        table.item(target.row(), 1)->setText(choice.name);
        table.setCurrentCell(target.row(), 1);
        message.clear();
    };
    auto refreshPickerButton = [=, this](int row) {
        const auto* key = table.item(row, 0);
        const auto* value = table.item(row, 1);
        if (!key || !value) return;
        const auto type = resourceType(key->text());
        const bool color = type == "color255";
        const bool sky = isSky(key->text());
        if (!sky && !color && type != "studio" && type != "sprite" && type != "sound") {
            if (table.cellWidget(row, 2)) table.removeCellWidget(row, 2);
            if (table.columnSpan(row, 1) != 2) table.setSpan(row, 1, 1, 2);
            return;
        }
        if (table.columnSpan(row, 1) != 1) table.setSpan(row, 1, 1, 1);
        auto* button = qobject_cast<QToolButton*>(table.cellWidget(row, 2));
        if (!button) {
            button = new QToolButton;
            const QPersistentModelIndex target(table.model()->index(row, 0));
            table.setCellWidget(row, 2, button);
            QObject::connect(button, &QToolButton::clicked, &bindings, [=, this] {
                if (!target.isValid()) return;
                const auto key = target.data().toString();
                const auto pickerType = resourceType(key);
                if (isSky(key)) pickSky(target);
                else if (pickerType == "color255") pickColor(target);
                else pickResource(target.row(), pickerType);
            });
        }
        button->setObjectName(sky ? "browseSkybox" : "");
        button->setText(sky ? uiText("天空盒浏览…") : QStringLiteral("…"));
        if (!sky && type == "sound" && !button->menu()) {
            auto* menu = new QMenu(button);
            auto* action = menu->addAction(uiText("声音浏览器"));
            action->setObjectName("chooseEntitySound");
            const QPersistentModelIndex target(table.model()->index(row, 0));
            QObject::connect(action, &QAction::triggered, &bindings, [=, this] {
                if (target.isValid() && resourceType(target.data().toString()) == "sound")
                    pickResource(target.row(), "sound", true);
            });
            button->setPopupMode(QToolButton::MenuButtonPopup);
            button->setMenu(menu);
        } else if ((sky || type != "sound") && button->menu()) {
            delete button->menu();
            button->setPopupMode(QToolButton::DelayedPopup);
        }
        const auto label = key->data(Qt::UserRole + 1).toString();
        button->setToolTip(sky ? uiText("天空盒浏览…") : (color ? uiText("选择调色板颜色") : uiText("浏览…")) + " " +
                           (label.isEmpty() ? key->text() : label));
        button->setAccessibleName(button->toolTip());
        updateColorSwatch(*button, color ? propertyColor(key->text(), value->text()).rgb : QColor{});
    };
    auto soundRow = [=, this] {
        int only = -1;
        for (int row = 0; row < table.rowCount(); ++row) {
            const auto* key = table.item(row, 0);
            if (!key || resourceType(key->text()) != "sound") continue;
            if (row == table.currentRow()) return row;
            only = only == -1 ? row : -2;
        }
        return only;
    };
    auto refreshSound = [=, this] { browseSound.setVisible(soundRow() >= 0); };
    QObject::connect(&table, &QTableWidget::currentCellChanged, &bindings, refreshSound);
    QObject::connect(&browseSound, &QPushButton::clicked, &bindings, [=, this] {
        const int row = soundRow();
        if (row >= 0) pickResource(row, "sound", true);
    });
    auto syncChoice = [](QComboBox& box, const QString& value) {
        const QSignalBlocker block(box);
        int index = box.findData(value);
        if (index < 0 && value.isEmpty())
            index = box.findData(true, legacyEmptyChoiceRole);
        if (index < 0) {
            index = box.count();
            box.addItem(value, value);
        }
        box.setCurrentIndex(index);
    };
    auto refreshChoiceEditor = [=, this](int row) {
        const auto* key = table.item(row, 0);
        const auto* value = table.item(row, 1);
        const auto* field = key && smart.isChecked() ? catalog.field(classes.currentText(), key->text()) : nullptr;
        if (!value || !field || field->type != "choices" || !(value->flags() & Qt::ItemIsEditable)) {
            // During commit cellWidget can be the delegate's live line edit.
            // Let the view close it or the next cell cannot enter edit mode.
            if (qobject_cast<QComboBox*>(table.cellWidget(row, 1))) table.removeCellWidget(row, 1);
            return;
        }
        const QPersistentModelIndex target(table.model()->index(row, 1));
        auto* box = new PropertyChoice(table, target);
        box->setAccessibleName(field->label.isEmpty() ? key->text() : field->label);
        box->setToolTip(value->toolTip());
        for (const auto& option : field->options)
            box->addItem(option.label.isEmpty() ? option.value : option.label, option.value);
        // Older MAPs may use an empty string for choice zero even when the default is nonzero.
        const int empty = box->findData(QStringLiteral(""));
        if (empty >= 0) {
            const int zero = box->findData(QStringLiteral("0"));
            const int initial = box->findData(field->defaultValue.value_or(QString{}));
            for (int candidate : {initial, zero}) {
                if (candidate >= 0 && candidate != empty && box->itemText(candidate) == box->itemText(empty)) {
                    box->setItemData(candidate, true, legacyEmptyChoiceRole);
                    box->removeItem(empty);
                    break;
                }
            }
        }
        syncChoice(*box, value->text());
        table.setCellWidget(row, 1, box);
        QObject::connect(box, &QComboBox::activated, &bindings, [=, this](int index) {
            if (index < 0 || !target.isValid() || table.cellWidget(target.row(), 1) != box) return;
            table.item(target.row(), 1)->setText(box->itemData(index).toString());
            table.setCurrentCell(target.row(), 1);
        });
    };
    body.addLayout(&direction);
    yaw.setDecimals(0);
    yaw.setRange(-36000, 36000);
    yaw.setSuffix("°");
    yaw.setObjectName("objectYaw");
    for (auto* widget : QList<QWidget*>{&yawLabel, &compass, &yaw}) {
        direction.addWidget(widget, 0, Qt::AlignHCenter);
        widget->setVisible(!world);
    }
    direction.addStretch();
    auto angleRow = [=, this] {
        const int row = rowFor("angles");
        return row >= 0 ? row : rowFor("angle");
    };
    auto syncYaw = [=, this] {
        const int row = angleRow();
        const auto parts = row < 0 ? QStringList{} : table.item(row, 1)->text().simplified().split(' ');
        const bool triple = row >= 0 && table.item(row, 0)->text().compare("angles", Qt::CaseInsensitive) == 0;
        bool ok = false;
        const auto value = parts.value(triple ? 1 : 0).toDouble(&ok);
        const bool valid = ok && parts.size() == (triple ? 3 : 1);
        const QSignalBlocker block(yaw);
        yaw.setEnabled(valid);
        compass.setEnabled(valid);
        yaw.setValue(valid ? value : 0);
    };
    QObject::connect(&yaw, &QDoubleSpinBox::valueChanged, &bindings, [=, this](double value) {
        const int row = angleRow();
        if (row < 0)
            return;
        auto* item = table.item(row, 1);
        auto parts = item->text().simplified().split(' ');
        const int component = table.item(row, 0)->text().compare("angles", Qt::CaseInsensitive) == 0 ? 1 : 0;
        if (component < parts.size()) {
            parts[component] = QString::number(value, 'g', 12);
            item->setText(parts.join(' '));
        }
    });
    QObject::connect(&table, &QTableWidget::itemChanged, &bindings, [=, this](QTableWidgetItem* item) {
        if (item->row() == table.currentRow()) refreshFieldInfo();
        if (item->column() == 0) {
            refreshPickerButton(item->row());
            refreshChoiceEditor(item->row());
            refreshSound();
        } else if (item->column() == 1) {
            syncYaw();
            if (resourceType(table.item(item->row(), 0)->text()) == "color255")
                refreshPickerButton(item->row());
            if (auto* box = qobject_cast<QComboBox*>(table.cellWidget(item->row(), 1)))
                syncChoice(*box, item->text());
            else
                refreshChoiceEditor(item->row());
        }
    });
    auto selectedValue = [=, this]() { return table.item(table.currentRow(), 1); };
    QObject::connect(&clear, &QPushButton::clicked, &bindings, [=, this] {
        if (auto* value = selectedValue(); value && (value->flags() & Qt::ItemIsEditable))
            value->setText({});
    });
    QObject::connect(&copy, &QPushButton::clicked, &bindings, [=, this] {
        if (auto* value = selectedValue())
            QApplication::clipboard()->setText(value->text());
    });
    QObject::connect(&paste, &QPushButton::clicked, &bindings, [=, this] {
        if (auto* value = selectedValue(); value && (value->flags() & Qt::ItemIsEditable))
            value->setText(QApplication::clipboard()->text());
    });
    fields.addLayout(&actions);
    fields.addWidget(fieldSource);
    schema.setEditable(true);
    schema.setPlaceholderText(uiText("输入属性名或从 FGD 选择"));
    auto completeFields = [=, this] {
        const QSignalBlocker block(table);
        const auto cls = catalog.classes().constFind(classes.currentText().toLower());
        if (cls != catalog.classes().cend()) {
            for (const auto& field : cls->fields)
                if (rowFor(field.key) < 0)
                    addImplicit(field.key, propertyDefault(field));
        }
        if (world && rowFor("skyname") < 0) addImplicit("skyname", {});
        if (rowFor("model") < 0 && (resourceType("model") == "studio" || resourceType("model") == "sprite"))
            addImplicit("model", {});
        if (rowFor("message") < 0 && classes.currentText().compare("ambient_generic", Qt::CaseInsensitive) == 0)
            addImplicit("message", {});
        if (!world && rowFor("angles") < 0 && rowFor("angle") < 0)
            addImplicit("angles", "0 0 0");
    };
    auto refreshLabels = [=, this] {
        const bool model = classes.currentText().compare("cycler", Qt::CaseInsensitive) == 0;
        const bool sprite = classes.currentText().compare("env_sprite", Qt::CaseInsensitive) == 0;
        const auto type = resourceType("model");
        browseAsset.setVisible((model || sprite) && (type == "studio" || type == "sprite"));
        browseAsset.setText(model ? uiText("选择模型…") : uiText("选择精灵…"));
        labels.smart = smart.isChecked();
        table.horizontalHeader()->setVisible(!labels.smart);
        const QSignalBlocker block(table);
        schema.clear();
        const auto cls = catalog.classes().constFind(classes.currentText().toLower());
        classes.setToolTip(cls == catalog.classes().cend() ? QString() : cls->description);
        if (cls != catalog.classes().cend())
            schema.addItems(cls->fields.keys());
        schema.setCurrentIndex(-1);
        for (int row = 0; row < table.rowCount(); ++row) {
            auto* item = table.item(row, 0);
            const auto key = item->text();
            const auto* field = catalog.field(classes.currentText(), key);
            QString label = field ? field->label : QString{};
            if (chineseFgd && label.isEmpty()) {
                static const QMap<QString, QString> builtins{{"classname", "实体类名"}, {"origin", "原点坐标"},
                    {"angles", "俯仰、偏航、翻滚角（Y Z X）"}, {"spawnflags", "标志位"}};
                label = builtins.value(key.toLower());
            } else if (!field && key == "angles") {
                label = "Pitch Yaw Roll (Y Z X)";
            }
            item->setData(Qt::UserRole + 1, label);
            const auto brief = field && !field->options.isEmpty() ? key : fieldSummary(key, label, field, chineseFgd);
            const auto tip = table.fontMetrics().elidedText(brief.simplified(), Qt::ElideRight, 300);
            item->setToolTip(tip);
            table.item(row, 1)->setToolTip(tip);
            refreshChoiceEditor(row);
            refreshPickerButton(row);
        }
        table.viewport()->update();
        refreshFieldInfo();
        refreshSound();
        syncYaw();
    };
    QObject::connect(&browseAsset, &QPushButton::clicked, &bindings, [=, this] {
        const int row = rowFor("model");
        if (row >= 0) pickResource(row, resourceType("model"));
    });
    QObject::connect(&smart, &QPushButton::toggled, &bindings, refreshLabels);
    QObject::connect(&classes, &QComboBox::currentTextChanged, &bindings, [=, this](const QString& value) {
        // Keep MAP keys and staged edits. Rebuild untouched defaults for the new class.
        for (int row = table.rowCount() - 1; row >= 0; --row) {
            auto* key = table.item(row, 0);
            const auto implicit = key->data(implicitDefaultRole);
            if (!implicit.isValid()) continue;
            if (table.item(row, 1)->text() == implicit.toString())
                table.removeRow(row);
            else
                key->setData(implicitDefaultRole, {});
        }
        if (const int row = rowFor("classname"); row >= 0)
            table.item(row, 1)->setText(value);
        completeFields();
        refreshLabels();
    });
    completeFields();
    refreshLabels();
    if (auto* lesson = editor ? static_cast<DoorLesson*>(editor->findChild<QDialog*>("doorLesson")) : nullptr;
        lesson && lesson->guidingBeginner()) {
        const auto* room = lesson->roomProgress();
        const auto* issue = room ? room->current() : nullptr;
        if (issue && issue->id == id) {
            const bool brightness = issue->step == FirstMapProgress::Brightness;
            const int row = rowFor(brightness ? "_light" : "origin");
            if (row >= 0) {
                table.setCurrentCell(row, 1);
                table.scrollToItem(table.item(row, 1));
                message.setText(brightness ? uiText("本课用红、绿、蓝、亮度四个数，例如 255 240 200 150。")
                                           : lesson->helpText());
            }
        }
    }
    actions.addWidget(&schema, 1);
    actions.addWidget(&add);
    actions.addWidget(&remove);
    QObject::connect(&add, &QPushButton::clicked, &bindings, [=, this] {
        const auto key = schema.currentText().trimmed();
        const auto* field = catalog.field(classes.currentText(), key);
        int row = field ? rowFor(key) : -1;
        if (row < 0) {
            append(key, {}, 0);
            row = table.rowCount() - 1;
        } else {
            // Explicitly adding a suggested property also accepts its current default.
            table.item(row, 0)->setData(implicitDefaultRole, {});
        }
        table.setCurrentCell(row, key.isEmpty() ? 0 : 1);
        if (auto* box = qobject_cast<QComboBox*>(table.cellWidget(row, table.currentColumn())))
            box->showPopup();
        else
            table.editItem(table.currentItem());
    });
    QObject::connect(&remove, &QPushButton::clicked, &bindings, [=, this] {
        const int row = table.currentRow();
        if (row >= 0 && table.item(row, 0)->text() != "classname")
            table.removeRow(row);
        completeFields();
        refreshLabels();
    });
    flagScroll.setFrameShape(QFrame::NoFrame);
    flagScroll.setWidgetResizable(true);
    flagLayout.addWidget(&flagScroll);
    flagScroll.setWidget(&options);
    options.setAutoFillBackground(false);
    flagScroll.viewport()->setAutoFillBackground(false);
    options.setStyleSheet(QStringLiteral("QCheckBox::indicator:unchecked { width: 12px; height: 12px; "
                                         "border: 1px solid palette(window-text); background: transparent; }"));
    checks.setAlignment(Qt::AlignTop);
    checks.setContentsMargins(2, 2, 2, 2);
    checks.setVerticalSpacing(3);
    for (int column = 0; column < 3; ++column) checks.setColumnStretch(column, 1);
    auto flagBits = [=, this](bool* ok) {
        const int row = rowFor("spawnflags");
        const auto text = row < 0 ? QString{} : table.item(row, 1)->text().trimmed();
        if (!text.isEmpty()) {
            if (text.startsWith('-')) return quint32(text.toInt(ok));
            return text.toUInt(ok);
        }
        *ok = true;
        return 0u;
    };
    auto syncChecks = [=, this](quint32 bits, bool ok) {
        for (auto* check : options.findChildren<QCheckBox*>()) {
            const QSignalBlocker block(check);
            const auto bit = check->property("mask").toUInt();
            check->setEnabled(ok);
            check->setChecked(ok && (bits & bit) == bit);
        }
    };
    auto refreshFlags = [=, this] {
        qDeleteAll(options.findChildren<QCheckBox*>());
        bool valid;
        const auto bits = flagBits(&valid);
        QMap<quint32, QString> labelsByMask;
        const auto* field = catalog.field(classes.currentText(), "spawnflags");
        if (field && field->type == "flags")
            for (const auto& option : field->options) {
                const auto mask = option.value.toUInt();
                if (mask) labelsByMask.insert(mask, option.label);
            }
        QList<quint32> masks;
        for (int bit = 0; bit < 32; ++bit) {
            const auto mask = quint32(1) << bit;
            if (bit < 24 || (bits & mask) || labelsByMask.contains(mask)) masks.append(mask);
        }
        // Keep compound FGD choices accessible after the individual flag bits.
        for (auto mask : labelsByMask.keys())
            if (mask & (mask - 1)) masks.append(mask);
        for (int i = 0; i < masks.size(); ++i) {
            const auto mask = masks[i];
            const auto label = labelsByMask.value(mask);
            auto* check = new QCheckBox(label, &options);
            check->setObjectName(QString("spawnFlag%1").arg(mask));
            const auto description = label.isEmpty() ? QString("spawnflags %1").arg(mask)
                                                     : QString("%1 (%2)").arg(label).arg(mask);
            check->setAccessibleName(description);
            check->setToolTip(description);
            check->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
            check->setMinimumHeight(18);
            check->setProperty("mask", mask);
            const int row = i < 24 ? i % 8 : 8 + (i - 24) / 3;
            const int column = i < 24 ? i / 8 : (i - 24) % 3;
            checks.addWidget(check, row, column);
            QObject::connect(check, &QCheckBox::toggled, &bindings, [=, this](bool on) {
                bool ok;
                const auto old = flagBits(&ok);
                if (!ok) return;
                const auto updated = on ? old | mask : old & ~mask;
                int row = rowFor("spawnflags");
                if (row < 0) {
                    row = table.rowCount();
                    addImplicit("spawnflags", "0");
                }
                table.item(row, 1)->setText(QString::number(updated));
                syncChecks(updated, true);
            });
        }
        syncChecks(bits, valid);
    };
    QObject::connect(&pages, &QTabWidget::currentChanged, &bindings, [=, this](int index) {
        if (index == 1)
            refreshFlags();
        if (index == 0)
            refreshLabels();
    });
    if (editor) {
        groupLayout.addWidget(new QLabel(editor->visibilityGroupText(id)));
        initiallyVisible = !editor->isEntityHidden(id);
        visible.setChecked(initiallyVisible);
        visible.setEnabled(!world);
        groupLayout.addWidget(&visible);
    } else {
        visible.hide();
        auto* note = new QLabel(uiText("组合放置到地图后，可在对象属性中设置可见组。"));
        note->setWordWrap(true);
        groupLayout.addWidget(note);
    }
    groupLayout.addStretch();
    const auto showReference = [=, this] {
        if (!reference) reference = new EntityHelp(&dialog);
        QStringList keys;
        for (int row = 0; row < table.rowCount(); ++row)
            keys << table.item(row, 0)->text().trimmed();
        const auto* key = table.item(table.currentRow(), 0);
        reference->present(catalog, classes.currentText(), keys, key ? key->text().trimmed() : QString{});
    };
    QObject::connect(&help, &QPushButton::clicked, &bindings, [=, this] {
        showReference();
        reference->raise();
        reference->activateWindow();
    });
    QObject::connect(&classes, &QComboBox::currentTextChanged, &bindings, [=, this] {
        if (reference && reference->isVisible()) showReference();
    });
    message.setWordWrap(true);
    layout.addWidget(&message);
    fixTip.setObjectName("fixPropertyTip");
    fixTip.hide();
    layout.addWidget(&fixTip);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("确定"));
    buttons.button(QDialogButtonBox::Ok)->setDefault(true);
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    if (editor && !dialog.isModal() && dialog.parentWidget() == editor) {
        auto* footer = new QHBoxLayout;
        auto* hint = new QLabel(uiText("切换实体时自动应用，Ctrl+Z 撤销"));
        hint->setWordWrap(true);
        footer->addWidget(hint, 1);
        footer->addWidget(&buttons);
        layout.addLayout(footer);
    } else {
        layout.addWidget(&buttons);
    }
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &bindings, [this] {
        if (apply()) dialog.accept();
    });
    if (assistant)
        assistant->guideProperties(id, table, schema, add, *buttons.button(QDialogButtonBox::Ok), fixTip);
    const int extraRows = qBound(0, table.rowCount() - 5, 10);
    preferred = QSize(560, 390 + fieldSource->fontMetrics().height() + fields.spacing()
                                  + extraRows * table.verticalHeader()->defaultSectionSize());
    // The delegate owns uncommitted text. Keep it out of the table so Esc still
    // cancels one cell and the dialog remains a single undoable edit.
    const bool previewDoor = editor && (classname.compare("func_door", Qt::CaseInsensitive) == 0 ||
                                      classname.compare("func_door_rotating", Qt::CaseInsensitive) == 0);
    if (previewDoor) {
        previewTimer.setSingleShot(true);
        auto schedule = [this] {
            if (!previewTimer.isActive()) previewTimer.start(16);
        };
        labels.watchValue = [=, this](QLineEdit* line, const QModelIndex& index) {
            input = line;
            editing = index;
            QObject::connect(line, &QLineEdit::textEdited, &bindings, schedule);
        };
        QObject::connect(&labels, &QAbstractItemDelegate::closeEditor, &bindings, [=, this](QWidget* widget) {
            if (widget == input) {
                input.clear();
                schedule();
            }
        });
        QObject::connect(&table, &QTableWidget::itemChanged, &bindings, schedule);
        QObject::connect(table.model(), &QAbstractItemModel::rowsRemoved, &bindings, schedule);
        QObject::connect(&classes, &QComboBox::currentTextChanged, &bindings, schedule);
        QObject::connect(&previewTimer, &QTimer::timeout, &bindings, [=, this] {
            const auto* current = activeDraft();
            if (!current || current->documentId() != document || current->revision() != revision ||
                classes.currentText().compare(classname, Qt::CaseInsensitive) != 0) {
                editor->previewDoorMotion(id, nullptr);
                return;
            }
            bool complete = true;
            auto field = [&](const QString& key, int components = 1) -> QString {
                const int row = rowFor(key);
                if (row < 0) return {};
                const bool typing = input && editing.isValid() && editing.row() == row;
                const auto value = typing ? input->text() : table.item(row, 1)->text();
                if (typing) {
                    // Keep the last valid position through a lone minus or a partial vector.
                    const auto parts = value.simplified().split(' ');
                    if (parts.size() != components) complete = false;
                    for (const auto& part : parts) {
                        bool ok;
                        const float number = part.toFloat(&ok);
                        if (!ok || !std::isfinite(number)) complete = false;
                    }
                }
                const auto implicit = table.item(row, 0)->data(implicitDefaultRole);
                return implicit.isValid() && implicit.toString() == value ? QString{} : value;
            };
            DoorFields fields;
            fields.angles = field("angles", 3);
            fields.angle = field("angle");
            fields.lip = field("lip");
            fields.distance = field("distance");
            fields.origin = field("origin", 3);
            fields.flags = field("spawnflags").toInt();
            if (complete) editor->previewDoorMotion(id, &fields);
        });
    }
}

QList<PairEdit> PropertyPage::changes() const {
    QList<PairEdit> edits;
    auto removed = original;
    // A click in a viewport may change selection before the delegate receives FocusOut.
    const auto* inputCell = table.currentItem();
    const auto* line = inputCell ? qobject_cast<QLineEdit*>(table.cellWidget(inputCell->row(), inputCell->column()))
                                 : nullptr;
    for (int row = 0; row < table.rowCount(); ++row) {
        const auto* name = table.item(row, 0);
        const auto pair = name->data(Qt::UserRole).value<PairId>();
        const auto* cell = table.item(row, 1);
        const auto key = line && inputCell == name ? line->text() : name->text();
        const auto value = line && inputCell == cell ? line->text() : cell->text();
        // For HLTools, a missing option inherits, but an empty numeric value can mean zero.
        // Leave a cleared pair in 'removed' without rewriting pre-existing empty values.
        if (value.isEmpty() && (!pair || !original.value(pair).isEmpty()) &&
            classes.currentText().compare("info_compile_parameters", Qt::CaseInsensitive) == 0) {
            const auto* field = catalog.field(classes.currentText(), key);
            if (field && isBundledHLTools(field->sourceFile)) continue;
        }
        removed.remove(pair);
        if (!pair && name->data(implicitDefaultRole).isValid() &&
            name->data(implicitDefaultRole).toString() == value)
            continue;
        if (!pair || original.value(pair) != value)
            edits.append({pair ? PairAction::Set : PairAction::Append, id, pair, key, value});
    }
    for (auto pair : removed.keys())
        edits.append({PairAction::Remove, id, pair, {}, {}});
    return edits;
}

bool PropertyPage::apply() {
    yaw.interpretText();
    auto* current = activeDraft();
    if (!current || current->documentId() != document || current->revision() != revision) {
        message.setText(editor ? uiText("地图已变更，请重新打开属性。") : uiText("草稿已变化，请重新执行操作。"));
        return false;
    }
    const auto edits = changes();
    for (const auto& edit : edits) {
        if (edit.key.compare("spawnflags", Qt::CaseInsensitive) != 0) continue;
        bool valid = false;
        edit.value.toUInt(&valid);
        if (!valid) {
            message.setText(uiText("spawnflags 需要填写无符号十进制整数。"));
            return false;
        }
    }
    if (!edits.isEmpty()) {
        auto saved = editor ? current->apply(revision, edits) : applyKitFields(*current, revision, edits);
        if (!saved) {
            message.setText(saved.error().message);
            return false;
        }
        applied = saved.value();
    }
    if (editor && !pickedPath.isEmpty() && current->firstValue(id, "model") == pickedReference)
        editor->rememberPickedAsset(id, pickedReference, pickedPath);
    const bool skyPicked = editor && !pickedSky.name.isEmpty() &&
        current->firstValue(id, "skyname").compare(pickedSky.name, Qt::CaseInsensitive) == 0;
    if (skyPicked) rememberSkyDirectory(current->sourcePath(), pickedSky);
    if ((applied || skyPicked) && studio) studio->refreshDraft();
    if (editor && !world && visible.isChecked() != initiallyVisible)
        editor->setEntityHidden(id, !visible.isChecked());
    return true;
}

void PropertyPage::finish() {
    previewTimer.stop();
    if (editor && (classname.compare("func_door", Qt::CaseInsensitive) == 0 ||
                   classname.compare("func_door_rotating", Qt::CaseInsensitive) == 0))
        editor->previewDoorMotion(id, nullptr);
    if (assistant && !fixTip.isHidden()) assistant->sync();
}

bool PropertyForm::exec(int id, QWidget* parent) {
    auto* draft = activeDraft();
    if (!draft || draft->rowOfEntity(id) < 0 || (editor && editor->walkingPosition()))
        return false;
    QDialog dialog(parent);
    dialog.setObjectName("objectProperties");
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(0, 0, 0, 0);
    PropertyPage page(*this, dialog, *draft, id);
    dialog.resize(page.preferred.boundedTo(dialog.screen()->availableGeometry().size() - QSize(24, 64)));
    dialog.exec();
    page.finish();
    return page.applied;
}

class SelectionProperties final : public QDialog {
  public:
    explicit SelectionProperties(const PropertyForm& context)
        : QDialog(context.editor), form(context) {
        setObjectName("objectProperties");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        empty = new QLabel(uiText("在地图上选择一个实体查看属性。"));
        empty->setObjectName("emptyProperties");
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        layout->addWidget(empty);
        refresh.setSingleShot(true);
        connect(&refresh, &QTimer::timeout, this, [this] {
            if (isVisible()) synchronize(std::exchange(returnedToMap, false) &&
                                          qApp->focusWindow() == form.editor->window()->windowHandle());
        });
        // Wait for FocusOut and the viewport's selection gesture to finish.
        connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow* window) {
            if (!isVisible() || !window) return;
            if (window == windowHandle()) {
                focused = true;
                returnedToMap = false;
            } else if (focused && window == form.editor->window()->windowHandle()) {
                focused = false;
                returnedToMap = true;
                refresh.start(0);
            }
        });
        connect(this, &QDialog::finished, this, [this] {
            refresh.stop();
            if (page) {
                page->finish();
                delete std::exchange(page->reference, nullptr);
            }
            // A button on the page may still be emitting clicked().
            QTimer::singleShot(0, this, [this] { if (!isVisible()) page.reset(); });
        });
        new QShortcut(QKeySequence::Undo, this, [this] { form.editor->undo(false); });
        new QShortcut(QKeySequence::Redo, this, [this] { form.editor->undo(true); });
        form.editor->installEventFilter(this);
    }
    void present() {
        if (!isVisible()) {
            page.reset();
            focused = returnedToMap = rebuildPage = false;
        }
        synchronize(false);
        if (!isVisible() && page && !testAttribute(Qt::WA_Resized)) {
            const auto area = form.editor->screen()->availableGeometry().adjusted(12, 12, -12, -52);
            resize(page->preferred.boundedTo(area.size()));
            const auto owner = form.editor->window()->frameGeometry();
            move(qBound(area.left(), owner.right() - width() - 12, area.right() - width() + 1),
                 qBound(area.top(), owner.top() + 40, area.bottom() - height() + 1));
        }
        show();
        raise();
        activateWindow();
    }
    void schedule(bool rebuild) {
        if (!isVisible() || updating) return;
        rebuildPage |= rebuild;
        refresh.start(0);
    }
    bool pending() const {
        return page && (!page->changes().isEmpty() || page->visible.isChecked() != page->initiallyVisible);
    }
    bool keepSelection() const {
        if (!isVisible()) return false;
        const auto* draft = form.activeDraft();
        return updating || (draft && (draft->revisionReason() == "undo" || draft->revisionReason() == "redo"));
    }
    bool synchronize(bool commit) {
        if (updating) return true;
        QScopedValueRollback guard(updating, true);
        auto* draft = form.activeDraft();
        auto selection = [&] {
            const int id = form.editor->propertyEntity();
            if (!draft || draft->rowOfEntity(id) < 0 ||
                draft->firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0)
                return -1;
            return id;
        };
        int id = selection();
        const bool current = page && draft && page->document == draft->documentId() &&
                             page->revision == draft->revision();
        if (current) {
            if (!commit && id == page->id && !rebuildPage) return true;
            if (!page->apply()) {
                if (id != page->id) form.editor->locateEntity(page->id, false);
                return false;
            }
            id = selection();
            if (!page->applied && id == page->id && !rebuildPage) return true;
        } else if (page && draft && page->document == draft->documentId() && pending()) {
            // Do not silently replace uncommitted text after an unrelated edit.
            page->message.setText(uiText("地图已变更，请重新打开属性。"));
            return false;
        } else if (!page && id < 0) {
            return true;
        }
        rebuildPage = false;
        const bool smart = !page || page->smart.isChecked();
        if (page) page->finish();
        page.reset();
        empty->setVisible(id < 0);
        if (id >= 0) {
            form.chineseFgd = form.studio->gameFgdPaths().contains(csFgdChinese);
            page = std::make_unique<PropertyPage>(form, *this, *draft, id);
            page->smart.setChecked(smart);
            page->root.show();
        }
        return true;
    }
  private:
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == form.editor && !event->spontaneous()) {
            if (event->type() == QEvent::Hide && isVisible()) {
                resume = true;
                hide();
            } else if (event->type() == QEvent::Show && resume) {
                resume = false;
                show();
                schedule(false);
            }
        }
        return QDialog::eventFilter(object, event);
    }
    PropertyForm form;
    std::unique_ptr<PropertyPage> page;
    QLabel* empty;
    QTimer refresh;
    bool updating{}, focused{}, returnedToMap{}, rebuildPage{}, resume{};
};

SelectionProperties* propertyWindow(const MapEditor* editor) {
    return dynamic_cast<SelectionProperties*>(editor->findChild<QDialog*>("objectProperties", Qt::FindDirectChildrenOnly));
}
} // namespace

void MapEditor::syncPropertyWindow(bool rebuild) {
    if (auto* dialog = propertyWindow(this)) dialog->schedule(rebuild);
}
bool MapEditor::flushPropertyWindow() {
    auto* dialog = propertyWindow(this);
    return !dialog || !dialog->isVisible() || dialog->synchronize(true);
}
bool MapEditor::keepPropertySelection() const {
    const auto* dialog = propertyWindow(this);
    return dialog && dialog->keepSelection();
}
QDialog* MapEditor::pendingPropertyWindow() const {
    auto* dialog = propertyWindow(this);
    return dialog && dialog->isVisible() && dialog->pending() ? dialog : nullptr;
}

bool Window::showMapProperties(int id, QWidget* parent) {
    PropertyForm form{studio.catalog(), studio.gameFgdPaths().contains(csFgdChinese),
        [this] { return studio.activeDraft(); },
        [this](bool sky) {
            auto roots = editorAssetRoots;
            if (roots.isEmpty()) roots << editorAssetProject().root;
            const auto directory = QFileInfo(studio.openedPath()).absolutePath();
            if (!sky) roots.prepend(directory);
            else if (editorAssetRoots.isEmpty()) roots.append(directory);
            return roots;
        }, editor, &studio, static_cast<AssistantQuestions*>(findChild<QDockWidget*>("assistantQuestions"))};
    auto* draft = studio.activeDraft();
    if (!parent && draft && draft->rowOfEntity(id) >= 0 && !editor->walkingPosition() &&
        draft->firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) != 0) {
        auto* dialog = propertyWindow(editor);
        if (!dialog) dialog = new SelectionProperties(form);
        dialog->present();
        return true;
    }
    return form.exec(id, parent ? parent : this);
}

bool KitGraph::editProperties(QDialog& parent, int id, const FgdCatalog& catalog, const KitPropertyContext& context) {
    if (!draft || id <= 0 || !draft->editable(id)) return false;
    PropertyForm form{catalog, context.chineseFgd, [&] { return draft.get(); },
                      [&](bool) { return context.assetRoots; }};
    return form.exec(id, &parent);
}

} // namespace gams
