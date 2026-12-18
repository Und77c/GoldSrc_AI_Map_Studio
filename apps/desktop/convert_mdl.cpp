#include "brush_mdl.h"
#include "brush_selection.h"
#include "core/mdl_core/model.h"
#include "core/project/project.h"
#include "editor_materials.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "services/compiler/snapshot.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QVBoxLayout>

namespace gams {
Result<QStringList> convertBrushesToMdl(MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                        const QString& root, const QString& stem, bool separate,
                                        const MdlTextureLoader& load) {
    auto error = [](const QString& why) { return Error{"mdl.convert", why, {}}; };
    static const QRegularExpression validName("^[A-Za-z0-9_-]{1,40}$");
    if (!validName.match(stem).hasMatch() || !validBuildFileName(stem + ".mdl"))
        return error(uiText("模型名请用 1 到 40 个英文字母、数字、下划线或短横线。"));
    if (root.isEmpty() || !QFileInfo(root).isDir() || gameTree(QFileInfo(root).canonicalFilePath()))
        return error(uiText("请先在游戏目录外保存地图或打开 GAMS 工程。"));
    QList<const SceneBrush*> selected;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (b.sourceDigest != draft.document().sha256() || !draft.editable(b.entity))
            return error(uiText("草稿已改变，请重新选择固体。"));
        selected.append(&b);
    }
    if (selected.isEmpty() || selected.size() != keys.size())
        return error(uiText("请选择当前地图中的固体。"));

    QDir output(QFileInfo(root).canonicalFilePath());
    for (const auto& child : {QStringLiteral("models"), QStringLiteral("gams")}) {
        const QFileInfo info(output.filePath(child));
        if (info.isSymLink() || info.isJunction() || (!output.exists(child) && !output.mkdir(child)) ||
            !output.cd(child) || output.canonicalPath().compare(output.absolutePath(), Qt::CaseInsensitive))
            return error(uiText("无法在工程内创建模型目录。"));
    }
    const int count = separate ? int(selected.size()) : 1;
    QStringList files;
    for (int i = 0; i < count; ++i) {
        const auto file =
            stem + (count > 1 ? QString("_%1").arg(i + 1, 3, 10, QChar('0')) : QString{}) + ".mdl";
        if (output.exists(file))
            return error(uiText("模型 %1 已存在，请换一个名称。").arg(file));
        files.append(file);
    }
    QTemporaryDir staging(output.filePath(".convert-XXXXXX"));
    if (!staging.isValid())
        return error(staging.errorString());
    QByteArray entities;
    for (int i = 0; i < count; ++i) {
        const auto model =
            makeBrushMdl(separate ? QList<const SceneBrush*>{selected[i]} : selected, files[i], load);
        if (!model)
            return model.error();
        QFile file(staging.filePath(files[i]));
        const auto& bytes = model.value().bytes;
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || file.write(bytes) != bytes.size() ||
            !file.flush())
            return error(file.errorString());
        file.close();
        const auto check = mdl::open(file.fileName());
        if (!check)
            return check.error();
        const auto p = model.value().origin;
        const auto origin = QByteArray::number(p.x(), 'g', 9) + ' ' + QByteArray::number(p.y(), 'g', 9) + ' ' +
                            QByteArray::number(p.z(), 'g', 9);
        entities += "\n{\n\"classname\" \"env_sprite\"\n\"model\" \"models/gams/" + files[i].toLatin1() +
                    "\"\n\"origin\" \"" + origin + "\"\n\"spawnflags\" \"1\"\n}\n";
    }
    QStringList published;
    auto rollback = qScopeGuard([&] {
        for (const auto& path : published)
            QFile::remove(path);
    });
    for (const auto& file : files) {
        const auto target = output.filePath(file);
        QFile staged(staging.filePath(file));
        if (!staged.rename(target))
            return error(staged.errorString());
        published.append(target);
    }
    auto applied = BrushSelection::replaceWithModels(draft, scene, keys, entities, count);
    if (!applied)
        return applied.error();
    rollback.dismiss();
    return published;
}

void MapEditor::convertToMdl() {
    const auto* draft = studio.activeDraft();
    if (!draft || solids.isEmpty() || pendingSelection || !mdlProjectRoot)
        return;
    const auto root = mdlProjectRoot();
    const auto id = draft->documentId();
    const auto version = draft->revision();
    const auto keys = solids;
    const auto title = uiText("转换成 MDL…");
    if (root.isEmpty() || gameTree(root)) {
        QMessageBox::warning(this, title, uiText("请先在游戏目录外保存地图或打开 GAMS 工程。"));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.setObjectName("brushMdlDialog");
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(uiText("模型名称（不含扩展名）")));
    auto* name = new QLineEdit;
    name->setObjectName("brushMdlName");
    name->setMaxLength(40);
    const QDir folder(QDir(root).filePath("models/gams"));
    int serial = 1;
    while (folder.exists(QString("solid_%1.mdl").arg(serial)) ||
           folder.exists(QString("solid_%1_001.mdl").arg(serial)))
        ++serial;
    name->setText(QString("solid_%1").arg(serial));
    name->selectAll();
    layout->addWidget(name);
    auto* split = new QCheckBox(uiText("每个固体单独生成一个 MDL"));
    split->setObjectName("brushMdlSeparate");
    split->setVisible(keys.size() > 1);
    layout->addWidget(split);
    auto* path = new QLabel(QDir::toNativeSeparators(folder.absolutePath()));
    path->setTextFormat(Qt::PlainText);
    path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    path->setWordWrap(true);
    layout->addWidget(path);
    auto* info =
        new QLabel(uiText("将用静态模型替换草稿中的 %1 个固体。模型不封闭地图，不保留碰撞和实体功能。Ctrl+Z "
                          "可恢复固体，模型文件会保留。")
                       .arg(keys.size()));
    info->setWordWrap(true);
    layout->addWidget(info);
    auto* status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->hide();
    layout->addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(uiText("转换"));
    buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto* current = studio.activeDraft();
        if (!current || current->documentId() != id || current->revision() != version || pendingSelection ||
            keys != solids || mdlProjectRoot() != root) {
            dialog.reject();
            hint->setText(uiText("草稿已改变，请重新选择固体。"));
            return;
        }
        const auto result =
            convertBrushesToMdl(*current, scene, keys, root, name->text().trimmed(), split->isChecked(),
                                [this](const QString& key) { return materials->originalImage(key); });
        if (!result) {
            status->setText(result.error().message);
            status->show();
            return;
        }
        dialog.accept();
        studio.refreshDraft();
        hint->setText(uiText("已生成 %1 个模型，BSP 编译成功后将复制到 package/models/gams/。")
                          .arg(result.value().size()));
    });
    dialog.resize(440, dialog.sizeHint().height());
    dialog.exec();
}
} // namespace gams
