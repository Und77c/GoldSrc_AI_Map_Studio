#pragma once
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QLineEdit>
#include <QTimer>

namespace gams::testImport {
// Drive the same image selection, validation and conversion as the texture browser.
inline Result<QString> importTexture(Window& window, const QString& path, const QString& name) {
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    QTimer::singleShot(0, &window, [path, name] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit*>("textureImagePath")->setText(path);
        dialog->findChild<QLineEdit*>("textureImageName")->setText(name);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        if (dialog->isVisible()) dialog->reject();
    });
    const auto added = editor->addTextureImage(&window);
    if (added.isEmpty()) return Error{"fixture.image", "Texture import failed", path};
    editor->selectMaterial(added);
    const auto* draft = studio->activeDraft();
    const auto ref = draft->firstValue(draft->entityIdAt(0), "wad").section(';', -1);
    return QFileInfo(studio->openedPath()).absoluteDir().absoluteFilePath(ref);
}
} // namespace gams::testImport
