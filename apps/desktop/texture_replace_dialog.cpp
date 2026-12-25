#include "texture_replace_dialog.h"
#include "editor_materials.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace gams {
Result<TextureChanges> planTextureReplacement(const MapDraft& draft, const TextureReplacement& op,
    const BrushKeys& selected, const BrushKeys& visible, const std::map<FaceKey, EditableSurface>& pending,
    bool trackHidden, qsizetype reserve) {
    TextureChanges plan;
    auto& [edits, matches, objects, textures, namesOnly] = plan;
    const auto& entities = draft.document().entities();
    const bool substitute = op.match == TextureMatch::Substitute;
    const bool validTarget = !substitute && validBrushTexture(op.to);
    namesOnly = !op.markOnly && !substitute && op.scaleFactor==1. && pending.empty();
    const bool collectObjects = op.markOnly || trackHidden;
    if (namesOnly) edits.reserve(reserve);
    QByteArrayView lastToken;
    QString decoded;
    bool lastMatch = false;
    const auto matchesName = [&](const QString& value) {
        return op.match==TextureMatch::Exact ? !value.compare(op.from,Qt::CaseInsensitive)
                                              : value.contains(op.from,Qt::CaseInsensitive);
    };
    for (int row = 0; row < entities.size(); ++row) {
        const int owner = draft.entityIdAt(row);
        const auto& brushes = entities[row].brushes;
        for (int b = 0; b < brushes.size(); ++b) {
            const QPair<int,int> brush{owner, b};
            if ((op.selectedOnly && !selected.contains(brush)) || (!op.includeHidden && !visible.contains(brush)))
                continue;
            bool matchedBrush = false;
            for (int f = 0; f < brushes[b].faces.size(); ++f) {
                const FaceKey key{owner, b, f};
                const auto& face = brushes[b].faces[f];
                const auto staged = pending.find(key);
                if (staged==pending.end()) {
                    const auto token = draft.document().view(face.texture);
                    if (token!=lastToken) {
                        lastToken = token;
                        decoded = draft.display(face.texture);
                        lastMatch = matchesName(decoded);
                    }
                }
                const auto& current = staged==pending.end() ? decoded : staged->second.texture;
                const bool match = staged==pending.end() ? lastMatch : matchesName(current);
                if (!match) continue;
                if (collectObjects && !matchedBrush) objects.insert(brush);
                matchedBrush = true;
                if (namesOnly && validTarget) {
                    if (current!=op.to) edits.emplaceBack(key,op.to,std::nullopt);
                    continue;
                }
                if (op.markOnly) {
                    matches.append(key);
                    continue;
                }
                QString result = op.to;
                if (substitute) {
                    result = current;
                    result.replace(op.from, op.to, Qt::CaseInsensitive);
                }
                if (substitute ? !validBrushTexture(result) : !validTarget)
                    return Error{"texture.replace", uiText("无效的替换结果：%1（纹理名限 1–15 个有效字符）").arg(result), {}};
                if (result == current && op.scaleFactor == 1.) continue;
                // Keep the visible mapping of each matching face, including its outstanding preview.
                SurfaceEdit edit = staged == pending.end() ? SurfaceEdit{key, result, {}} : staged->second.edit();
                edit.texture = result;
                if (op.scaleFactor != 1.) {
                    if (!edit.mapping) edit.mapping = FaceMapping{face.shift, face.scale, face.rotation};
                    for (auto& scale : edit.mapping->scale) scale *= op.scaleFactor;
                }
                edits.append(std::move(edit));
                if (textures.isEmpty() || (substitute && !textures.contains(result))) textures.append(result);
            }
        }
    }
    if (namesOnly && !edits.isEmpty()) textures.append(op.to);
    return plan;
}

void showTextureReplacement(QWidget* parent, EditorMaterials& materials, const QString& from, const QString& to,
                            bool hasSelection, const std::function<QString(const TextureReplacement&)>& submit) {
    QDialog dialog(parent);
    dialog.setObjectName("replaceTextureDialog");
    dialog.setWindowTitle(uiText("替换纹理"));
    QGridLayout layout(&dialog);
    auto slot = [&](int column, const QString& title, const QString& initial, const char* id) {
        auto* group = new QGroupBox(title);
        auto* grid = new QGridLayout(group);
        auto* input = new QLineEdit(initial);
        input->setObjectName(id);
        auto* browse = new QPushButton(uiText("浏览…"));
        auto* image = new QLabel;
        image->setAlignment(Qt::AlignCenter);
        image->setMinimumSize(140, 108);
        auto preview = [&, input, image] {
            image->setPixmap(materials.previewImage(input->text().trimmed(), QSize(140, 108)));
        };
        QObject::connect(input, &QLineEdit::textChanged, &dialog, preview);
        QObject::connect(browse, &QPushButton::clicked, &dialog, [&, input] {
            if (auto picked = materials.pick(&dialog, input->text(), false)) input->setText(picked->name);
        });
        preview();
        grid->addWidget(input, 0, 0);
        grid->addWidget(browse, 0, 1);
        grid->addWidget(image, 1, 0, 1, 2);
        layout.addWidget(group, 0, column);
        return input;
    };
    auto* source = slot(0, uiText("查找"), from, "replaceTextureFrom");
    auto* target = slot(1, uiText("替换为"), to, "replaceTextureTo");
    QGroupBox scope(uiText("范围")), action(uiText("匹配方式"));
    QVBoxLayout scopes(&scope), modes(&action);
    QRadioButton selected(uiText("选中的固体")), all(uiText("全部"));
    QCheckBox hidden(uiText("包含隐藏对象")), mark(uiText("只标记匹配对象")), rescale(uiText("按系数修改纹理比例"));
    QRadioButton exact(uiText("完全匹配")), contains(uiText("包含时替换整个名称")), substitute(uiText("只替换匹配的部分"));
    selected.setObjectName("replaceSelectedOnly");
    hidden.setObjectName("replaceIncludeHidden");
    mark.setObjectName("replaceMarkOnly");
    contains.setObjectName("replaceContains");
    substitute.setObjectName("replaceSubstring");
    rescale.setObjectName("replaceRescale");
    scopes.addWidget(&selected);
    scopes.addWidget(&all);
    scopes.addWidget(&hidden);
    modes.addWidget(&exact);
    modes.addWidget(&contains);
    modes.addWidget(&substitute);
    all.setChecked(true);
    exact.setChecked(true);
    selected.setEnabled(hasSelection);
    QDoubleSpinBox factor;
    factor.setObjectName("replaceScaleFactor");
    factor.setDecimals(4);
    factor.setRange(.0001, 10000);
    factor.setValue(1);
    layout.addWidget(&scope, 1, 0);
    layout.addWidget(&action, 1, 1);
    layout.addWidget(&mark, 2, 0, 1, 2);
    layout.addWidget(&rescale, 3, 0);
    layout.addWidget(&factor, 3, 1);
    QLabel error;
    error.setTextFormat(Qt::PlainText);
    error.setWordWrap(true);
    layout.addWidget(&error, 4, 0, 1, 2);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addWidget(&buttons, 5, 0, 1, 2);
    auto update = [&] {
        target->parentWidget()->setEnabled(!mark.isChecked());
        rescale.setEnabled(!mark.isChecked());
        factor.setEnabled(rescale.isEnabled() && rescale.isChecked());
        buttons.button(QDialogButtonBox::Ok)->setEnabled(!source->text().trimmed().isEmpty() &&
            (mark.isChecked() || substitute.isChecked() || !target->text().trimmed().isEmpty()));
        error.clear();
    };
    for (auto* field : {source, target}) QObject::connect(field, &QLineEdit::textChanged, &dialog, update);
    for (QAbstractButton* toggle : QList<QAbstractButton*>{&mark, &rescale, &substitute})
        QObject::connect(toggle, &QAbstractButton::toggled, &dialog, update);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto mode = exact.isChecked() ? TextureMatch::Exact :
                          contains.isChecked() ? TextureMatch::Contains : TextureMatch::Substitute;
        const auto reason = submit({source->text().trimmed(), target->text().trimmed(), mode, selected.isChecked(),
                                    hidden.isChecked(), mark.isChecked(), factor.isEnabled() ? factor.value() : 1.});
        if (reason.isEmpty()) dialog.accept();
        else error.setText(reason);
    });
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    update();
    source->setFocus();
    dialog.exec();
}
}
