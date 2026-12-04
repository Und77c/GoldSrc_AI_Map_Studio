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
