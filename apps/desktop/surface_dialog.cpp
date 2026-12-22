#include "ui_language.h"
#include "user_preferences.h"
#include "editor_materials.h"
#include "imported_texture.h"
#include "zhlt_texture_help.h"
#include "editor_render.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "surface_mapping.h"
#include "texture_replace_dialog.h"
#include <QCryptographicHash>
#include <QActionGroup>
#include <QCheckBox>
#include <QKeyEvent>
#include <QMenu>
#include <QStyle>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPainter>
#include <QTabWidget>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStringListModel>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <utility>

namespace gams {
namespace {
bool sameProperties(const EditableSurface& a, const EditableSurface& b) {
    return a.texture == b.texture && a.face.shift == b.face.shift && a.face.scale == b.face.scale &&
           a.face.rotation == b.face.rotation && a.face.axes == b.face.axes;
}
FaceMapping sampleMapping(MapFace face, QVector3D normal) {
    FaceMapping mapping{face.shift, face.scale, face.rotation};
    face.scale = {1, 1};
    mapping.axes = textureVectors(face, normal);
    return mapping;
}
class PanelButton final : public QPushButton {
  public:
    explicit PanelButton(const QString& text) : QPushButton(text) {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    QSize minimumSizeHint() const override {
        return {fontMetrics().size(Qt::TextShowMnemonic, text()).width() + 16, sizeHint().height()};
    }
};
class TextureNameList final : public QStringListModel {
  public:
    explicit TextureNameList(EditorMaterials& source) : materials(source) {}
    QVariant data(const QModelIndex& index, int role) const override {
        if (role == Qt::DecorationRole) {
            const auto name = QStringListModel::data(index, Qt::DisplayRole).toString();
            return QIcon(materials.previewImage(name));
        }
        return QStringListModel::data(index, role);
    }
  private:
    EditorMaterials& materials;
};
class FaceTextureCombo final : public QComboBox {
  public:
    FaceTextureCombo() {
        setIconSize({22, 22});
        auto* list = new QListView;
        list->setUniformItemSizes(true);
        setView(list);
    }
    std::function<void()> refreshItems;
    void showPopup() override {
        refreshItems();
        QComboBox::showPopup();
        view()->scrollToTop();
    }
};
class TexturePreview final : public QFrame {
  public:
    QPixmap image;

  protected:
    void paintEvent(QPaintEvent* event) override {
        QFrame::paintEvent(event);
        if (image.isNull()) return;
        const auto area = contentsRect().adjusted(3, 3, -3, -3);
        const QSize size = image.size().scaled(area.size(), Qt::KeepAspectRatio);
        QRect target(QPoint{}, size);
        target.moveCenter(area.center());
        QPainter painter(this);
        painter.drawPixmap(target, image);
    }
};
class MappingSpinBox final : public QDoubleSpinBox {
  public:
    int minimumDecimals{};
  protected:
    QString textFromValue(double value) const override {
        QString text = QDoubleSpinBox::textFromValue(value);
        const auto decimal = locale().decimalPoint();
        if (text.contains(decimal)) {
            while (text.size() - text.indexOf(decimal) - decimal.size() > minimumDecimals &&
                   text.endsWith(locale().zeroDigit()))
                text.chop(locale().zeroDigit().size());
            if (text.endsWith(decimal))
                text.chop(decimal.size());
        }
        return text;
    }
};
} // namespace

class SurfacePanel final : public QGroupBox {
  public:
    SurfacePanel(MapEditor& editor, QWidget* parent);
    void followSelection(bool reload = false);
    bool hasPreviewStep(bool forward) const { return forward ? !undonePreview.empty() : !pending.empty(); }
    void stepPreview(bool forward);
    bool finishEdits();
    void updateHistory(const QUuid&, const QHash<QString, int>&);
    void recordTextureUses(const QStringList& oldestFirst);
    Result<bool> detachTexture(const QString& path, const QString& texture);
    void clearEdits();
    bool modeKey(QEvent*);
    void clickFace(FaceKey, const BrushSurface&, const EditorCamera&);
    void replaceTextures(QString from, const QString& to);

  protected:
    bool eventFilter(QObject* input, QEvent* event) override {
        if (!keys.isEmpty() && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo)) {
                event->accept();
                if (event->type() == QEvent::KeyPress) editor.undo(key->matches(QKeySequence::Redo));
                return true;
            }
        }
        return QGroupBox::eventFilter(input, event);
    }
    bool event(QEvent* e) override {
        if (modeKey(e)) return true;
        return QGroupBox::event(e);
    }

  private:
    enum class Mode { LiftSelect, Lift, Select, Texture, Values, Axes, NullFace, NullOtherFaces, View };
    Mode mode{Mode::LiftSelect};
    QPushButton modeButton;
    QActionGroup modeActions{this};
    FaceMapping lifted{{0, 0}, {1, 1}, 0};
    std::optional<FaceKey> liftedKey;
    QUuid liftedDocument;
    quint64 liftedRevision{};
    void addModes();
    MapEditor& editor;
    EditorMaterials* materials;
    QUuid doc;
    quint64 expected{};
    bool committing{};
    QList<FaceKey> keys;
    QList<EditableSurface> faces, applied;
    std::map<FaceKey, EditableSurface> pending;
    std::map<FaceKey, EditableSurface> undonePreview;
    QTabWidget tabs;
    TextureNameList textureNames;
    QUuid historyDocument;
    QHash<QString, quint64> lastUse;
    quint64 useOrder{};
    std::array<MappingSpinBox, 5> fields;
    QComboBox packs;
    FaceTextureCombo names;
    QLineEdit& name;
    QAction* textureIcon;
    TexturePreview preview;
    QLabel details, textureHelp, message;
    QCheckBox together{uiText("视为一体")}, worldAlign{uiText("固体")}, faceAlign{uiText("面")};
    QPushButton hide{uiText("隐藏遮罩")};
    QPushButton replace{uiText("替换…")};
    QDialogButtonBox buttons{QDialogButtonBox::Apply | QDialogButtonBox::Cancel};
    void showSelection();
    void populate();
    void refreshPreview();
    void refreshSurfacePreview();
    void refreshFields();
    void refreshAlignment();
    void orient(bool alongFace, bool reset);
    MapDraft* current();
    bool apply(bool allPending = false);
};

SurfacePanel::SurfacePanel(MapEditor& owner, QWidget* parent)
    : QGroupBox(parent), editor(owner), materials(owner.materials), textureNames(*materials), name(*new QLineEdit) {
    names.setModel(&textureNames);
    names.refreshItems = [this] { populate(); };
    names.setEditable(true);
    names.setLineEdit(&name);
    name.installEventFilter(this);
    textureIcon = name.addAction(QIcon{}, QLineEdit::LeadingPosition);
    setObjectName("faceMappingPanel");
    auto& outer = *new QVBoxLayout(this);
    outer.setContentsMargins(5, 6, 5, 5);
    auto* body = new QWidget(this);
    auto& layout = *new QVBoxLayout(body);
    layout.setContentsMargins(0, 0, 0, 0);
    outer.addWidget(body);
    layout.setSpacing(4);
    auto* page = new QWidget;
    tabs.addTab(page, uiText("面"));
    layout.addWidget(&tabs);
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->setContentsMargins(5, 7, 5, 7);
    auto& form = *new QGridLayout;
    form.setHorizontalSpacing(3);
    pageLayout->addLayout(&form);
    form.addWidget(new QLabel(uiText("尺度")), 0, 1);
    form.addWidget(new QLabel(uiText("移动")), 0, 3);
    form.addWidget(new QLabel(uiText("旋转角度")), 0, 4);
    for (int col : {1, 3, 4}) form.setColumnStretch(col, 1);
    for (int col : {0, 2}) {
        form.addWidget(new QLabel("X"), 1, col);
        form.addWidget(new QLabel("Y"), 2, col);
    }
    const QStringList labels{uiText("水平偏移"), uiText("垂直偏移"), uiText("水平比例"), uiText("垂直比例"), uiText("旋转角度")};
    for (int i = 0; i < 5; ++i) {
        auto& field = fields[i];
        field.installEventFilter(this);
        field.findChild<QLineEdit*>()->installEventFilter(this);
        field.setObjectName(QString("faceMapping%1").arg(i));
        field.setRange(-1e12, 1e12);
        field.setDecimals(8);
        field.minimumDecimals = i == 4 ? 2 : i >= 2 ? 3 : 0;
        field.setToolTip(labels[i]);
        field.setAccessibleName(labels[i]);
        field.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        field.setMinimumWidth(45);
        form.addWidget(&field, i == 4 ? 1 : 1 + i % 2, i == 4 ? 4 : i < 2 ? 3 : 1);
        connect(&field, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
            if (v == fields[i].minimum() && !fields[i].specialValueText().isEmpty())
                return;
            for (auto& s : faces) {
                if (i < 2)
                    s.face.shift[i] = v;
                else if (i < 4)
                    s.face.scale[i - 2] = v;
                else
                    rotateTexture(s, v);
            }
            refreshSurfacePreview();
        });
    }
    auto* middle = new QHBoxLayout;
    pageLayout->addLayout(middle);
    auto* directions = new QVBoxLayout;
    middle->addLayout(directions);
    directions->addWidget(new QLabel(uiText("对齐方式")));
    auto& alignment = *new QGridLayout;
    alignment.setSpacing(3);
    directions->addLayout(&alignment);
    auto* alignOptions = new QVBoxLayout;
    middle->addLayout(alignOptions);
    together.setObjectName("faceAlignTogether");
    together.setToolTip(uiText("按全部所选面的范围对齐"));
    alignOptions->addWidget(&together);
    alignOptions->addWidget(new QLabel(uiText("对齐")));
    auto* orientation = new QHBoxLayout;
    alignOptions->addLayout(orientation);
    for (auto* check : {&worldAlign, &faceAlign}) orientation->addWidget(check);
    alignOptions->addStretch();
    middle->addStretch();
    pageLayout->addWidget(new QLabel(uiText("旋转")));
    auto& angles = *new QHBoxLayout;
    angles.setSpacing(3);
    pageLayout->addLayout(&angles);
    packs.setObjectName("faceMaterialPack");
    auto reloadPacks = [this] {
        const auto previous = userPreferences::store().value("editor/surface/pack", packs.currentData());
        const QSignalBlocker block(packs);
        packs.clear();
        packs.addItem(style()->standardIcon(QStyle::SP_DirOpenIcon), uiText("所有纹理"));
        for (const auto& path : materials->sourcePaths())
            packs.addItem(QFileInfo(path).fileName(), path);
        packs.setCurrentIndex(qMax(0, packs.findData(previous)));
        populate();
        refreshPreview();
    };
    names.setInsertPolicy(QComboBox::NoInsert);
    for (auto* combo : std::array<QComboBox*, 2>{&packs, &names}) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(8);
    }

    name.setMaxLength(15);
    name.setObjectName("faceMaterialName");
    reloadPacks();
    connect(materials, &QAbstractItemModel::modelReset, this, reloadPacks);
    connect(&packs, &QComboBox::currentIndexChanged, this, &SurfacePanel::populate);
    connect(&packs, &QComboBox::activated, this, [this] {
        userPreferences::store().setValue("editor/surface/pack", packs.currentData());
    });
    layout.addWidget(new QLabel(uiText("纹理组")));
    layout.addWidget(&packs);
    layout.addWidget(new QLabel(uiText("当前纹理")));
    names.setToolTip(uiText("所选面的纹理"));
    layout.addWidget(&names);
    auto& materialLayout = *new QGridLayout;
    layout.addLayout(&materialLayout);
    auto& browse = *new QPushButton(uiText("浏览…"));
    browse.setObjectName("surfaceBrowseMaterial");
    preview.setMinimumHeight(174);
    preview.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    preview.setFrameShape(QFrame::StyledPanel);
    materialLayout.addWidget(&preview, 0, 0, 6, 1);
    materialLayout.setColumnStretch(0, 1);
    materialLayout.addWidget(&browse, 0, 1);
    materialLayout.addWidget(&replace, 1, 1);
    buttons.setOrientation(Qt::Vertical);
    materialLayout.addWidget(&buttons, 2, 1);
    materialLayout.setRowStretch(3, 1);
    details.setAlignment(Qt::AlignCenter);
    materialLayout.addWidget(&details, 4, 1);
    textureHelp.setObjectName("faceMaterialHelp");
    textureHelp.setTextFormat(Qt::PlainText);
    textureHelp.setWordWrap(true);
    materialLayout.addWidget(&textureHelp, 6, 0, 1, 2);

    hide.setObjectName("hideFaceMask");
    hide.setCheckable(true);
    hide.setToolTip(uiText("切换所选面的红色遮罩，保留纹理坐标箭头"));
    hide.setChecked(editor.hideFaceMask);
    materialLayout.addWidget(&hide, 5, 1);
    addModes();
    outer.addWidget(&modeButton);
    connect(&hide, &QPushButton::toggled, this, [this](bool checked) {
        editor.hideFaceMask = checked;
        editor.updateViews();
    });
    userPreferences::remember(hide, "editor/surface/hideMask");
    userPreferences::remember(together, "editor/surface/together");
    message.setWordWrap(true);
    message.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    outer.addWidget(&message);
    connect(&name, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (faces.isEmpty()) editor.material->setText(text);
        const auto order = ++useOrder;
        for (auto& s : faces) {
            s.texture = text.trimmed();
            s.textureChoiceOrder = order;
            s.size = materials->textureSize(s.texture);
        }
        refreshPreview();
        refreshSurfacePreview();
    });
    connect(editor.material, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (!faces.isEmpty() || name.text() == text) return;
        const QSignalBlocker block(name);
        names.setCurrentIndex(names.findText(text, Qt::MatchFixedString));
        names.setEditText(text);
        refreshPreview();
    });
    connect(&browse, &QPushButton::clicked, this, [this] {
        auto import = [&](QWidget* parent) -> QString {
            if (!editor.addTextureImage) return {};
            QString added;
            {
                QScopedValueRollback guard(committing,true);
                added=editor.addTextureImage(parent);
            }
            auto* draft=editor.studio.activeDraft();
            if (!added.isEmpty() && draft && draft->documentId()==doc && draft->revision()==expected+1) {
                // Adding a WAD changes only worldspawn fields. Keep the pending edits on these faces.
                expected=draft->revision();
                editor.textureFaces=keys;
            }
            followSelection(false);
            return added;
        };
        auto removeImage = [&](const QString& path,const QString& texture) -> Result<bool> {
            auto* draft = editor.studio.activeDraft();
            if (!draft || draft->documentId()!=doc || draft->revision()!=expected)
                return Error{"wad.detach",uiText("草稿已改变，请重新选择纹理。"),path};
            return detachTexture(path,texture);
        };
        if (auto choice = materials->pick(this, name.text(), false, packs.currentIndex() - 1,false,import,removeImage)) {
            if (packs.currentIndex())
                packs.setCurrentIndex(
                    materials->index(materials->find(choice->name)).data(EditorMaterials::SourceRole).toInt() +
                    1);
            name.setText(choice->name);
        }
    });
    worldAlign.setToolTip(uiText("按世界轴对齐"));
    faceAlign.setToolTip(uiText("面对齐"));
    connect(&worldAlign, &QCheckBox::clicked, this, [this] { orient(false, false); refreshAlignment(); });
    connect(&faceAlign, &QCheckBox::clicked, this, [this] { orient(true, false); refreshAlignment(); });
    auto* reset = new PanelButton(uiText("重置"));
    form.addWidget(reset, 2, 4);
    connect(reset, &QPushButton::clicked, this, [this] { orient(false, true); });
    for (int degrees : {45, 60, 90}) {
        auto* rotate = new PanelButton(QString::number(degrees));
        rotate->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        rotate->setFixedWidth(rotate->minimumSizeHint().width());
        rotate->setToolTip(uiText("旋转 +%1°").arg(degrees));
        angles.addWidget(rotate);
        connect(rotate, &QPushButton::clicked, this, [this, degrees] {
            for (auto& s : faces)
                rotateTexture(s, std::remainder(s.face.rotation + degrees, 360.));
            refreshFields();
        });
    }
    angles.addStretch();
    const QStringList edges{"Fit", "L", "R", "T", "B", "C"};
    const QStringList edgeNames{uiText("铺满"), uiText("左对齐"), uiText("右对齐"), uiText("上对齐"), uiText("下对齐"), uiText("居中")};
    const std::array ops{TextureJustify::Fit, TextureJustify::Left, TextureJustify::Right,
                         TextureJustify::Top, TextureJustify::Bottom, TextureJustify::Center};
    const std::array<int, 6> rows{0, 1, 1, 0, 2, 1}, cols{0, 0, 2, 1, 1, 1};
    for (int i = 0; i < edges.size(); ++i) {
        auto* edge = new PanelButton(edges[i]);
        edge->setToolTip(edgeNames[i]);
        edge->setAccessibleName(edgeNames[i]);
        alignment.addWidget(edge, rows[i], cols[i]);
        connect(edge, &QPushButton::clicked, this, [this, op = ops[i]] {
            auto result = justifyTextures(faces, op, together.isChecked());
            if (!result) {
                message.setText(result.error().message);
                return;
            }
            message.clear();
            refreshFields();
        });
    }
    replace.setObjectName("surfaceReplaceTexture");
    connect(&replace, &QPushButton::clicked, this, [this] { replaceTextures(name.text(), {}); });
    buttons.button(QDialogButtonBox::Apply)->setText(uiText("应用"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));

    connect(&buttons, &QDialogButtonBox::rejected, this, [this] {
        clearEdits();
        followSelection();
    });
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, buttons.button(QDialogButtonBox::Cancel), &QPushButton::click);
    connect(buttons.button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { apply(); });
    showSelection();
}

void SurfacePanel::addModes() {
    modeButton.setObjectName("facePaintMode");
    auto* menu = new QMenu(&modeButton);
    modeButton.setMenu(menu);
    const QStringList labels{uiText("提升+选择"), uiText("提升"), uiText("选择"), uiText("应用(仅纹理)"), uiText("应用(纹理+值)"),
                             uiText("应用(纹理+轴+值)"), uiText("将点击面设为 NULL"), uiText("将该固体的其他面设为 NULL"), uiText("对齐到视图")};
    for (int i = 0; i < labels.size(); ++i) {
        if (i == 3 || i == 6 || i == 8) menu->addSeparator();
        auto* action = menu->addAction(labels[i]);
        action->setShortcut(QKeySequence(Qt::SHIFT | (Qt::Key_F1 + i)));
        action->setCheckable(true);
        modeActions.addAction(action);
        connect(action, &QAction::triggered, this, [this, action, i] {
            mode = static_cast<Mode>(i);
            modeButton.setText(uiText("模式：") + action->text());
        });
    }
    const int saved = userPreferences::index("editor/surface/mode", modeActions.actions().size(), 0);
    modeActions.actions().at(saved)->trigger();
    connect(&modeActions, &QActionGroup::triggered, this, [this](QAction* action) {
        userPreferences::store().setValue("editor/surface/mode", int(modeActions.actions().indexOf(action)));
    });
}
bool SurfacePanel::modeKey(QEvent* event) {
    if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) return false;
    const auto* key = static_cast<QKeyEvent*>(event);
    if (key->modifiers() != Qt::ShiftModifier || key->key() < Qt::Key_F1 || key->key() > Qt::Key_F9) return false;
    if (event->type() == QEvent::KeyPress)
        modeActions.actions().at(key->key() - Qt::Key_F1)->trigger();
    event->accept();
    return true;
}
void SurfacePanel::clickFace(FaceKey key, const BrushSurface& surface, const EditorCamera& camera) {
    auto* draft = editor.studio.activeDraft();
    const auto [id, brush, face] = key;
    const auto& target = draft->document().entities()[draft->rowOfEntity(id)].brushes[brush];
    const auto& targetFace = target.faces[face];
    if (mode == Mode::LiftSelect || mode == Mode::Lift || mode == Mode::Select) {
        if (mode != Mode::Select) {
            const auto staged = pending.find(key);
            auto sample = staged == pending.end() ? targetFace : staged->second.face;
            const auto texture = staged == pending.end() ? draft->display(targetFace.texture) : staged->second.texture;
            if (!sample.scale[0] || !sample.scale[1] || !validBrushTexture(texture)) {
                editor.hint->setText(uiText("此面的纹理或比例无效。"));
                return;
            }
            lifted = sampleMapping(sample, surface.inward);
            liftedKey = key;
            liftedDocument = draft->documentId();
            liftedRevision = draft->revision();
            editor.material->setText(texture);
            editor.hint->setText(uiText("已吸取 ") + texture + uiText(" 的纹理和参数。"));
        }
        if (mode != Mode::Lift) {
            editor.textureFaces = {key};
            editor.choose(id, brush);
        }
        return;
    }
    const bool nullMode = mode == Mode::NullFace || mode == Mode::NullOtherFaces;
    const QString texture = nullMode ? QStringLiteral("NULL") : editor.material->text().trimmed();
    QList<SurfaceEdit> edits;
    if (mode == Mode::NullOtherFaces) {
        for (int f = 0; f < target.faces.size(); ++f)
            if (f != face) edits.append({{id, brush, f}, texture, {}});
    } else {
        std::optional<FaceMapping> mapping;
        if (mode == Mode::Values || mode == Mode::Axes || mode == Mode::View) {
            auto source = lifted;
            if (liftedKey && liftedDocument == draft->documentId() && liftedRevision == draft->revision()) {
                const auto staged = pending.find(*liftedKey);
                if (staged != pending.end()) {
                    auto sample = staged->second.face;
                    if (!sample.scale[0] || !sample.scale[1]) {
                        editor.hint->setText(uiText("纹理比例不能为零。"));
                        return;
                    }
                    lifted = sampleMapping(sample, staged->second.surface.inward);
                    source = lifted;
                }
            }
            if (mode == Mode::Values) source.axes.reset();
            if (mode == Mode::View) {
                const auto right = camera.right();
                const auto down = QVector3D::crossProduct(camera.forward(), right);
                source.axes = FaceAxes{{{right.x(), right.y(), right.z()}, {down.x(), down.y(), down.z()}}};
                source.rotation = 0;
                source.shift[0] -= QVector3D::dotProduct(camera.eye, right) / source.scale[0];
                source.shift[1] -= QVector3D::dotProduct(camera.eye, down) / source.scale[1];
            }
            const auto projected = projectTextureMapping(source, targetFace.projection, surface, surface.vertices.first());
            if (!projected) { editor.hint->setText(projected.error().message); return; }
            mapping = projected.value();
        }
        edits.append({key, texture, mapping});
    }
    const auto attached = editor.attachMaterial(texture);
    if (!attached) { editor.hint->setText(attached.error().message); return; }
    const auto result = draft->paintFaces(draft->revision(), edits);
    editor.changed(result);
    if (result) recordTextureUses({texture});
}

bool MapEditor::surfaceModeKey(QEvent* event) { return surfacePanel->modeKey(event); }
void MapEditor::clickSurface(FaceKey key, const BrushSurface& surface, const EditorCamera& camera) {
    surfacePanel->clickFace(key, surface, camera);
}

Result<bool> SurfacePanel::detachTexture(const QString& path, const QString& texture) {
    auto* draft = editor.studio.activeDraft();
    if (!draft) return Error{"wad.detach",uiText("草稿已改变，请重新选择纹理。"),path};
    for (const auto& [key,surface] : pending)
        if (!surface.texture.compare(texture,Qt::CaseInsensitive))
            return Error{"wad.in_use",uiText("地图正在使用此纹理，请先替换后再移除。"),texture};
    const bool keepFaces = doc == draft->documentId() && expected == draft->revision();
    auto result = importedTexture::detach(*draft,editor.studio.openedPath(),path,texture);
    if (!result) return result;
    {
        // Only the worldspawn WAD field changed. Keep unrelated face previews.
        QScopedValueRollback guard(committing,true);
        lastUse.remove(texture.toUpper());
        editor.studio.refreshDraft();
        if (keepFaces) {
            expected = draft->revision();
            editor.textureFaces = keys;
        }
    }
    if (!editor.material->text().compare(texture,Qt::CaseInsensitive))
        editor.selectMaterial(materials->rowCount() ? materials->nameAt(0) : QStringLiteral("GRID"));
    followSelection(false);
    populate();
    return result;
}
Result<bool> MapEditor::removeImportedTexture(const QString& path, const QString& name) {
    return surfacePanel->detachTexture(path,name);
}
void SurfacePanel::updateHistory(const QUuid& document, const QHash<QString, int>& counts) {
    const bool fresh = historyDocument != document;
    if (fresh) {
        historyDocument = document;
        lastUse.clear();
        useOrder = 0;
    }
    const auto previous = lastUse.size();
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        if (!lastUse.contains(it.key())) lastUse.insert(it.key(), 0);
    if (fresh || previous != lastUse.size()) populate();
}
void SurfacePanel::recordTextureUses(const QStringList& oldestFirst) {
    for (const auto& texture : oldestFirst) lastUse.insert(texture.toUpper(), ++useOrder);
    populate();
}
void SurfacePanel::populate() {
    const auto text = name.text();
    const QSignalBlocker block(name);
    QStringList used, others;
    auto order = lastUse;
    if (historyDocument == doc) {
        for (const auto& [key, surface] : pending) {
            if (!surface.textureChoiceOrder || !editor.surfacePreview.contains(key)) continue;
            auto& rank = order[surface.texture.toUpper()];
            rank = std::max(rank, surface.textureChoiceOrder);
        }
    }
    if (!packs.currentIndex()) {
        for (auto it = order.cbegin(); it != order.cend(); ++it)
            if (materials->find(it.key()) < 0) used.append(it.key());
    }
    for (int row = 0; row < materials->rowCount(); ++row) {
        const auto ix = materials->index(row);
        if (!ix.data(EditorMaterials::EffectiveRole).toBool())
            continue;
        if (packs.currentIndex() && ix.data(EditorMaterials::SourceRole).toInt() != packs.currentIndex() - 1)
            continue;
        const auto label = ix.data().toString();
        (order.contains(label.toUpper()) ? used : others).append(label);
    }
    std::sort(used.begin(), used.end(), [&](const QString& a, const QString& b) {
        const auto left = order.value(a.toUpper()), right = order.value(b.toUpper());
        return left == right ? a.compare(b, Qt::CaseInsensitive) < 0 : left > right;
    });
    const auto items = used + others;
    if (textureNames.stringList() != items) textureNames.setStringList(items);
    names.setCurrentIndex(names.findText(text, Qt::MatchFixedString));
    names.setEditText(text);
}
void SurfacePanel::refreshPreview() {
    QSize size;
    preview.image = materials->previewImage(name.text(), QSize(192, 192), &size);
    preview.update();
    textureIcon->setIcon(QIcon(preview.image));
    textureIcon->setVisible(!preview.image.isNull());
    details.setText(!size.isEmpty() ? QString("%1 × %2").arg(size.width()).arg(size.height()) : QString{});
    const auto path = materials->sourcePath(name.text());
    preview.setToolTip(path);
    const auto help = zhltTextureHelp(path, name.text());
    textureHelp.setText(help);
    textureHelp.setVisible(!help.isEmpty());
}
void SurfacePanel::refreshSurfacePreview() {
    for (qsizetype i = 0; i < faces.size(); ++i) {
        const auto& s = faces.at(i);
        if (sameProperties(s, applied.at(i)))
            pending.erase(s.key);
        else {
            undonePreview.clear();
            pending.insert_or_assign(s.key, s);
        }
    }
    const bool hadPreview = !editor.surfacePreview.empty();
    editor.surfacePreview.clear();
    QSet<QString> textures;
    for (const auto& [key, s] : pending) {
        if (!s.face.scale[0] || !s.face.scale[1] || !validBrushTexture(s.texture)) continue;
        auto surface = s.surface;
        textures.insert(s.texture.toUpper());
        surface.texture = s.texture;
        surface.setTextureMapping(s.face);
        editor.surfacePreview.emplace(key, std::move(surface));
    }
    materials->setPreviewTextures(std::move(textures));
    if (hadPreview || !editor.surfacePreview.empty()) editor.repaintSurfaceViews();
}
void SurfacePanel::refreshAlignment() {
    bool world = !faces.isEmpty(), alongFace = world;
    for (const auto& s : faces) {
        const auto normal = s.surface.inward;
        const auto basis = classicTextureBasis(normal);
        auto uv = s.surface;
        uv.setTextureMapping(s.face);
        const auto uvNormal = QVector3D::crossProduct(uv.u.normalized(), uv.v.normalized()).normalized();
        world &= std::abs(QVector3D::dotProduct(uvNormal, QVector3D::crossProduct(basis[0], basis[1]))) > 0.99999f;
        alongFace &= std::abs(QVector3D::dotProduct(uvNormal, normal)) > 0.99999f;
    }
    worldAlign.setChecked(world);
    faceAlign.setChecked(alongFace);
}
void SurfacePanel::refreshFields() {
    refreshAlignment();
    for (int i = 0; i < 5; ++i) {
        const auto get = [i](const EditableSurface& s) {
            return i < 2 ? s.face.shift[i] : i < 4 ? s.face.scale[i - 2] : s.face.rotation;
        };
        auto& field = fields[i];
        const QSignalBlocker block(field);
        const auto value = get(faces.first());
        const bool mixed = std::any_of(faces.cbegin(), faces.cend(),
                                       [&](const EditableSurface& s) { return get(s) != value; });
        field.setSpecialValueText(mixed ? uiText("多个值") : "");
        field.setMinimum(mixed ? -1e13 : -1e12);
        field.setValue(mixed ? field.minimum() : value);
    }
    const QSignalBlocker block(name);
    const auto first = faces.first().texture;
    const bool mixed =
        std::any_of(faces.cbegin(), faces.cend(), [&](const EditableSurface& s) { return s.texture != first; });
    name.setPlaceholderText(mixed ? uiText("多种纹理") : uiText("纹理名"));
    const auto text = mixed ? QString{} : first;
    names.setCurrentIndex(names.findText(text, Qt::MatchFixedString));
    names.setEditText(text);
    refreshPreview();
    refreshSurfacePreview();
}
void SurfacePanel::orient(bool alongFace, bool reset) {
    auto staged = faces;
    for (auto& s : staged) {
        if (reset) {
            s.face.shift = {0, 0};
            s.face.scale = {1, 1};
        }
        if (!s.face.scale[0] || !s.face.scale[1]) {
            message.setText(uiText("纹理比例不能为零。"));
            return;
        }
        auto result = orientTexture(s, alongFace);
        if (!result) {
            message.setText(result.error().message);
            return;
        }
    }
    faces = std::move(staged);
    message.clear();
    refreshFields();
}
MapDraft* SurfacePanel::current() {
    auto* d = editor.studio.activeDraft();
    if (!keys.isEmpty() && d && d->documentId() == doc && d->revision() == expected)
        return d;
    message.setText(uiText("草稿已改变，请重新选面。"));
    return nullptr;
}
bool SurfacePanel::finishEdits() {
    return committing || pending.empty() || apply(true);
}
bool SurfacePanel::apply(bool allPending) {
    auto* d = editor.studio.activeDraft();
    if (!d || d->documentId() != doc || d->revision() != expected || (!allPending && keys.isEmpty())) {
        message.setText(uiText("草稿已改变，请重新选面。"));
        return false;
    }
    QScopedValueRollback guard(committing, true);
    QList<const EditableSurface*> targets;
    if (allPending) {
        for (const auto& [key, surface] : pending) targets.append(&surface);
    } else {
        for (const auto& s : faces) targets.append(&s);
    }
    std::stable_sort(targets.begin(), targets.end(), [](const auto* a, const auto* b) {
        return a->textureChoiceOrder < b->textureChoiceOrder;
    });
    QList<SurfaceEdit> edits;
    QStringList textures;
    for (const auto* target : targets) {
        const auto edit = target->edit();
        if (!validBrushTexture(edit.texture) || !edit.mapping->scale[0] || !edit.mapping->scale[1]) {
            message.setText(uiText("请检查纹理名和非零比例，修改尚未保存。"));
            return false;
        }
        edits.append(edit);
        const auto texture = edit.texture.toUpper();
        textures.removeAll(texture);
        textures.append(texture);
    }
    for (const auto& texture : textures) {
        const auto attached = editor.attachMaterial(texture);
        if (!attached) {
            message.setText(attached.error().message);
            return false;
        }
        expected = d->revision();
    }
    auto result = d->paintFaces(expected, edits);
    if (!result) {
        message.setText(result.error().message);
        return false;
    }
    expected = d->revision();
    editor.changed(result);
    editor.textureFaces = keys;
    if (!allPending) editor.choose(keys.first()[0], keys.first()[1]);
    if (liftedDocument == doc && liftedKey) {
        const auto index = keys.indexOf(*liftedKey);
        if (index >= 0) {
            const auto& sample = faces[index];
            lifted = sampleMapping(sample.face, sample.surface.inward);
            liftedRevision = expected;
        }
    }
    if (allPending) pending.clear();
    applied = faces;
    showSelection();
    recordTextureUses(textures);
    if (!name.text().isEmpty())
        editor.material->setText(name.text());
    message.setText(uiText("已应用到所选面。"));
    return true;
}
void MapEditor::openTextureReplacement(const QString& find, const QString& replacement) {
    surfacePanel->replaceTextures(find, replacement);
}

void SurfacePanel::replaceTextures(QString from, const QString& to) {
    auto* draft = editor.studio.activeDraft();
    if (!draft) return;
    followSelection();
    const auto document = draft->documentId();
    const auto revision = draft->revision();
    BrushKeys selected = editor.solids;
    for (const auto& key : editor.textureFaces) selected.insert({key[0], key[1]});
    BrushKeys visible;
    for (const auto& brush : editor.scene.brushes)
        if (!(brush.displayGroups & editor.viewportHiddenGroups())) visible.insert({brush.entity, brush.index});

    // The browser supplies the destination. Prefer a texture actually present in the map as its source.
    if (!to.isEmpty()) {
        QStringList used;
        QSet<QString> namesInMap;
        for (const auto& owner : draft->document().entities())
            for (const auto& brush : owner.brushes)
                for (const auto& face : brush.faces) namesInMap.insert(draft->display(face.texture).toUpper());
        namesInMap.remove(to.toUpper());
        if (!namesInMap.contains(from.toUpper())) {
            used = namesInMap.values();
            used.sort(Qt::CaseInsensitive);
            from = used.value(0);
        }
    }
    showTextureReplacement(&editor, *materials, from, to, !selected.isEmpty(), [&](const TextureReplacement& op) -> QString {
        auto* live = editor.studio.activeDraft();
        if (!live || live->documentId() != document || live->revision() != revision)
            return uiText("草稿已改变，请重新选择纹理。");
        QList<SurfaceEdit> edits;
        QList<FaceKey> matches;
        BrushKeys objects;
        QStringList textures, sources;
        const auto& entities = live->document().entities();
        for (int row = 0; row < entities.size(); ++row) {
            const int owner = live->entityIdAt(row);
            const auto& brushes = entities[row].brushes;
            for (int b = 0; b < brushes.size(); ++b) {
                const QPair<int,int> brush{owner, b};
                if ((op.selectedOnly && !selected.contains(brush)) || (!op.includeHidden && !visible.contains(brush)))
                    continue;
                for (int f = 0; f < brushes[b].faces.size(); ++f) {
                    const FaceKey key{owner, b, f};
                    const auto& face = brushes[b].faces[f];
                    const auto staged = pending.find(key);
                    const auto current = staged == pending.end() ? live->display(face.texture) : staged->second.texture;
                    const bool match = op.match == TextureMatch::Exact ? !current.compare(op.from, Qt::CaseInsensitive)
                                                                       : current.contains(op.from, Qt::CaseInsensitive);
                    if (!match) continue;
                    objects.insert(brush);
                    matches.append(key);
                    if (op.markOnly) continue;
                    QString result = op.to;
                    if (op.match == TextureMatch::Substitute) {
                        result = current;
                        result.replace(op.from, op.to, Qt::CaseInsensitive);
                    }
                    if (!validBrushTexture(result))
                        return uiText("无效的替换结果：%1（纹理名限 1–15 个有效字符）").arg(result);
                    if (result == current && op.scaleFactor == 1.) continue;
                    // Keep the visible mapping of each matching face, including its outstanding preview.
                    SurfaceEdit edit = staged == pending.end() ? SurfaceEdit{key, result, {}} : staged->second.edit();
                    edit.texture = result;
                    if (op.scaleFactor != 1.) {
                        if (!edit.mapping) edit.mapping = FaceMapping{face.shift, face.scale, face.rotation};
                        for (auto& scale : edit.mapping->scale) scale *= op.scaleFactor;
                    }
                    edits.append(std::move(edit));
                    if (!textures.contains(result)) textures.append(result);
                }
            }
        }
        if (op.markOnly) {
            if (matches.isEmpty()) return uiText("没有匹配的面。");
            editor.textureFaces = matches;
            editor.textureFaces.removeIf([&](const FaceKey& key) { return !visible.contains({key[0], key[1]}); });
            editor.setSelection(objects);
            followSelection(true);
            editor.updateViews();
            editor.hint->setText(uiText("已标记 %1 个固体、%2 个面。").arg(objects.size()).arg(matches.size()));
            return {};
        }
        if (edits.isEmpty()) return uiText("没有需要替换的面。");
        for (const auto& texture : textures) {
            const auto path = materials->sourcePath(texture);
            if (!path.isEmpty() && !sources.contains(path)) sources.append(path);
        }
        const auto oldSelection = editor.solids;
        const auto oldFaces = editor.textureFaces;
        const int oldEntity = editor.entity;
        {
            QScopedValueRollback guard(committing, true);
            const auto result = editor.paintWithMaterialSources ? editor.paintWithMaterialSources(sources, edits)
                                                               : live->paintFaces(revision, edits);
            if (!result) return result.error().message;
            for (const auto& edit : edits) pending.erase(edit.key);
            undonePreview.clear();
            // Indices are stable in this texture-only edit. Keep hidden brushes hidden across the scene reload.
            for (const auto& brush : objects) {
                if (!editor.hiddenBrushIdentity.contains(brush)) continue;
                const auto& source = live->document().entities()[live->rowOfEntity(brush.first)].brushes[brush.second];
                editor.hiddenBrushIdentity[brush] = QCryptographicHash::hash(live->document().view(source.span),
                                                                            QCryptographicHash::Sha256);
            }
            expected = live->revision();
            doc = document;
            editor.studio.refreshDraft();
            editor.textureFaces = oldFaces;
            editor.setSelection(oldSelection, oldSelection.isEmpty() ? oldEntity : -1);
        }
        followSelection(true);
        recordTextureUses(textures);
        editor.updateViews();
        editor.hint->setText(uiText("已替换 %1 个面的纹理 · Ctrl+Z 可整次撤销").arg(edits.size()));
        return {};
    });
}

void SurfacePanel::stepPreview(bool forward) {
    if (forward) pending = std::exchange(undonePreview, {});
    else undonePreview = std::exchange(pending, {});
    followSelection(true);
    message.setText(forward ? uiText("已重做纹理预览。") : uiText("已撤销纹理预览。"));
}
void SurfacePanel::followSelection(bool reload) {
    if (committing)
        return;
    auto* draft = editor.studio.activeDraft();
    if (!draft) {
        clearEdits();
        return;
    }
    if (!reload && doc == draft->documentId() && expected == draft->revision() && keys == editor.textureFaces)
        return;
    if (doc != draft->documentId() || expected != draft->revision()) {
        pending.clear();
        undonePreview.clear();
    }
    doc = draft->documentId();
    expected = draft->revision();
    keys = editor.textureFaces;
    faces.clear();
    applied.clear();
    QHash<QPair<int,int>, const SceneBrush*> byNumber;
    if (!keys.isEmpty())
        for (const auto& brush : std::as_const(editor.scene.brushes)) byNumber.insert({brush.entity, brush.index}, &brush);
    for (const auto& key : std::as_const(keys)) {
        const auto [id, index, f] = key;
        const auto* it = byNumber.value({id, index});
        const int row = draft->rowOfEntity(id);
        if (!it || row < 0 || index < 0 ||
            index >= draft->document().entities()[row].brushes.size() || f < 0 || f >= it->faces.size() ||
            f >= draft->document().entities()[row].brushes[index].faces.size()) {
            clearEdits();
            return;
        }
        const auto& face = draft->document().entities()[row].brushes[index].faces[f];
        const auto texture = draft->display(face.texture);
        applied.append({key, face, it->faces[f], texture, materials->textureSize(texture)});
        auto staged = pending.find(key);
        faces.append(staged != pending.end() ? staged->second : applied.last());
    }
    showSelection();
}

void SurfacePanel::showSelection() {
    tabs.setVisible(!faces.isEmpty());
    replace.setEnabled(editor.studio.activeDraft() != nullptr);
    buttons.setVisible(!faces.isEmpty());
    buttons.button(QDialogButtonBox::Apply)->setEnabled(!faces.isEmpty());
    together.setEnabled(faces.size() > 1);
    setTitle(faces.isEmpty() ? uiText("表面特性") : uiText("表面特性 · %1 个面").arg(faces.size()));
    message.setText(faces.isEmpty() ? uiText("请在 3D 视图中选择面。") : QString{});
    if (!faces.isEmpty())
        refreshFields();
    else {
        const QSignalBlocker block(name);
        const auto text = editor.material->text();
        names.setCurrentIndex(names.findText(text, Qt::MatchFixedString));
        names.setEditText(text);
        refreshPreview();
        refreshSurfacePreview();
    }
}

void SurfacePanel::clearEdits() {
    if (doc.isNull()) return;
    keys.clear();
    faces.clear();
    applied.clear();
    pending.clear();
    undonePreview.clear();
    doc = {};
    showSelection();
}

QWidget* MapEditor::createSurfacePanel(QWidget* parent) {
    surfacePanel = new SurfacePanel(*this, parent);
    return surfacePanel;
}

void MapEditor::syncSurfaceProperties() {
    surfacePanel->followSelection();
}
bool MapEditor::finishSurfaceEdits() {
    return surfacePanel->finishEdits();
}
bool MapEditor::hasSurfacePreviewStep(bool forward) const {
    return surfacePanel && surfacePanel->hasPreviewStep(forward);
}
void MapEditor::stepSurfacePreview(bool forward) {
    surfacePanel->stepPreview(forward);
}
void MapEditor::updateSurfaceTextureHistory(const QUuid& doc, const QHash<QString, int>& counts) {
    surfacePanel->updateHistory(doc, counts);
}
void MapEditor::recordTextureUse(const QString& texture) {
    surfacePanel->recordTextureUses({texture});
}

void MapEditor::openSurfaceProperties(FaceKey picked) {
    if (!studio.activeDraft())
        return;
    if (!textureFaces.contains(picked))
        textureFaces = {picked};
    propertiesDock->show();
    propertiesDock->raise();
    updateViews();
    textureToolScroll->ensureVisible(0, surfacePanel->y(), 0, 4);
}
} // namespace gams
