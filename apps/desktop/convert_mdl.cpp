#include "brush_mdl.h"
#include "brush_selection.h"
#include "core/mdl_core/model.h"
#include "core/project/project.h"
#include "editor_materials.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "services/compiler/deferred_mdl.h"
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
#include <QRadioButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QVBoxLayout>

namespace gams {
namespace {
QList<MdlBrush> staticWorld(const MapDraft& draft, const BrushScene& scene, const BrushKeys& selected) {
    const auto id = draft.entityIdAt(0);
    if (draft.firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive)) return {};
    QList<MdlBrush> world;
    for (const auto& b : scene.brushes) {
        if (b.entity != id || selected.contains({id, b.index}) || b.sourceDigest != draft.document().sha256())
            continue;
        world.append({b.low, b.high, b.faces});
    }
    return world;
}

QSet<QString> pendingModelFiles(const MapDraft& draft, const BrushKeys& keys, QString* previous = nullptr) {
    QSet<QString> files;
    for (int row = 0; row < draft.document().entities().size(); ++row) {
        const auto id = draft.entityIdAt(row);
        if (draft.firstValue(id, "classname").compare(deferredMdlClass, Qt::CaseInsensitive))
            continue;
        const auto stem = draft.firstValue(id, deferredMdlName);
        const auto count = draft.document().entities()[row].brushes.size();
        // A fully selected group is replaced by this operation, so it can keep its name.
        int i = 0;
        while (i < count && keys.contains({id, i})) ++i;
        if (count && i == count) {
            if (previous && count == keys.size() && stem.size() <= 40) *previous = stem;
        } else {
            files.insert(stem.toCaseFolded() + ".mdl");
        }
    }
    return files;
}
} // namespace

Result<QStringList> convertBrushesToMdl(MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                        const QString& root, const QString& stem, bool separate,
                                        const MdlTextureLoader& load, MdlTiming timing, MdlFaceOptions options) {
    auto error = [](const QString& why) { return Error{"mdl.convert", why, {}}; };
    static const QRegularExpression validName(R"(\A[A-Za-z0-9_-]{1,40}\z)");
    if (!validName.match(stem).hasMatch() || !validBuildFileName(stem + ".mdl"))
        return error(uiText("模型名请用 1 到 40 个英文字母、数字、下划线或短横线。"));
    if (root.isEmpty() || !QFileInfo(root).isDir() || gameTree(QFileInfo(root).canonicalFilePath()))
        return error(uiText("请先在游戏目录外保存地图或打开 GAMS 工程。"));
    QList<const SceneBrush*> selected;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (b.sourceDigest != draft.document().sha256() || !draft.editable(b.entity) ||
            b.index < 0 || b.index >= draft.document().entities()[draft.rowOfEntity(b.entity)].brushes.size())
            return error(uiText("草稿已改变，请重新选择固体。"));
        selected.append(&b);
    }
    if (selected.isEmpty() || selected.size() != keys.size())
        return error(uiText("请选择当前地图中的固体。"));

    const QDir folder(QDir(root).filePath("models/gams"));
    const auto pending = pendingModelFiles(draft, keys);
    const int count = separate ? int(selected.size()) : 1;
    QStringList files;
    for (int i = 0; i < count; ++i) {
        const auto file =
            stem + (count > 1 ? QString("_%1").arg(i + 1, 3, 10, QChar('0')) : QString{}) + ".mdl";
        if (folder.exists(file) || pending.contains(file.toCaseFolded()))
            return error(uiText("模型 %1 已存在，请换一个名称。").arg(file));
        files.append(file);
    }
    if (timing == MdlTiming::OnBuild) {
        const auto& doc = draft.document();
        QByteArray groups;
        for (int i = 0; i < selected.size(); ++i) {
            if (separate || i == 0) {
                groups += "\n{\n\"classname\" \"";
                groups += deferredMdlClass;
                groups += "\"\n\"";
                groups += deferredMdlFaces;
                groups += "\" \"" + QByteArray::number(options.flags()) + "\"\n\"";
                if (options.splitPartial) {
                    groups += deferredMdlSplit;
                    groups += "\" \"1\"\n\"";
                }
                groups += deferredMdlName;
                groups += "\" \"" + files[separate ? i : 0].chopped(4).toLatin1() + "\"\n";
            }
            const auto& b = *selected[i];
            const auto& brush = doc.entities()[draft.rowOfEntity(b.entity)].brushes[b.index];
            groups.append(doc.view(brush.span));
            groups += '\n';
            if (separate || i + 1 == selected.size()) groups += "}\n";
        }
        auto applied = BrushSelection::replaceWithModels(draft, scene, keys, groups, count);
        if (!applied) return applied.error();
        return files;
    }
    QDir output(QFileInfo(root).canonicalFilePath());
    for (const auto& child : {QStringLiteral("models"), QStringLiteral("gams")}) {
        const QFileInfo info(output.filePath(child));
        if (info.isSymLink() || info.isJunction() || (!output.exists(child) && !output.mkdir(child)) ||
            !output.cd(child) || output.canonicalPath().compare(output.absolutePath(), Qt::CaseInsensitive))
            return error(uiText("无法在工程内创建模型目录。"));
    }
    QTemporaryDir staging(output.filePath(".convert-XXXXXX"));
    if (!staging.isValid())
        return error(staging.errorString());
    const auto world = options.world ? staticWorld(draft, scene, keys) : QList<MdlBrush>{};
    QByteArray entities;
    for (int i = 0; i < count; ++i) {
        const auto model =
            makeBrushMdl(separate ? QList<const SceneBrush*>{selected[i]} : selected, files[i], load, options, world);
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
        entities += staticModelEntity(files[i], model.value().origin);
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
    QString previous;
    const auto pending = pendingModelFiles(*draft, keys, &previous);
    int serial = 1;
    while (pending.contains(QString("solid_%1.mdl").arg(serial)) ||
           pending.contains(QString("solid_%1_001.mdl").arg(serial)) ||
           folder.exists(QString("solid_%1.mdl").arg(serial)) ||
           folder.exists(QString("solid_%1_001.mdl").arg(serial)))
        ++serial;
    name->setText(previous.isEmpty() ? QString("solid_%1").arg(serial) : previous);
    name->selectAll();
    layout->addWidget(name);
    auto* when = new QHBoxLayout;
    auto* now = new QRadioButton(uiText("立即转换"));
    auto* onBuild = new QRadioButton(uiText("编译地图时转换"));
    now->setObjectName("brushMdlNow");
    onBuild->setObjectName("brushMdlOnBuild");
    now->setChecked(true);
    when->addWidget(now);
    when->addWidget(onBuild);
    layout->addLayout(when);
    auto* split = new QCheckBox(uiText("每个固体单独生成一个 MDL"));
    split->setObjectName("brushMdlSeparate");
    split->setVisible(keys.size() > 1);
    layout->addWidget(split);
    auto* internal = new QCheckBox(uiText("剔除同一模型内部被遮挡的面"));
    auto* partial = new QCheckBox(uiText("自动切分部分遮挡的斜面和不规则面（可能增加三角面）"));
    partial->setObjectName("brushMdlPartial");
    auto* skipNull = new QCheckBox(uiText("跳过 NULL 和 NODRAW 面"));
    auto* wall = new QCheckBox(uiText("剔除贴紧静态墙面或地面的部分（移动模型后可能露洞）"));
    auto* showStats = new QCheckBox(uiText("显示优化结果"));
    auto* stats = new QLabel;
    internal->setObjectName("brushMdlInternal");
    skipNull->setObjectName("brushMdlSkipNull");
    wall->setObjectName("brushMdlWorld");
    showStats->setObjectName("brushMdlShowStats");
    stats->setObjectName("brushMdlStats");
    MdlFaceOptions defaults;
    if (!previous.isEmpty()) {
        const auto marker = draft->firstValue(keys.cbegin()->first, deferredMdlFaces);
        defaults = marker.size() == 1 && marker.front() >= '0' && marker.front() <= '7'
                       ? MdlFaceOptions::fromFlags(marker.front().digitValue())
                       : MdlFaceOptions{false, false, true};
    }
    partial->setChecked(previous.isEmpty() || draft->firstValue(keys.cbegin()->first, deferredMdlSplit) == "1");
    internal->setChecked(defaults.internal);
    skipNull->setChecked(defaults.skipNull);
    wall->setChecked(defaults.world);
    showStats->setChecked(true);
    stats->setWordWrap(true);
    for (auto* check : {internal, partial, skipNull, wall, showStats}) layout->addWidget(check);
    layout->addWidget(stats);
    auto options = [=] {
        return MdlFaceOptions{internal->isChecked() && !split->isChecked(), wall->isChecked(),
                              skipNull->isChecked(), partial->isEnabled() && partial->isChecked()};
    };
    QList<MdlBrush> preview;
    for (const auto& b : scene.brushes)
        if (keys.contains({b.entity, b.index})) preview.append({b.low, b.high, b.faces});
    std::optional<QList<MdlBrush>> previewWorld;
    auto updateStats = [&] {
        internal->setEnabled(!split->isChecked());
        partial->setEnabled((internal->isEnabled() && internal->isChecked()) || wall->isChecked());
        stats->setVisible(showStats->isChecked());
        if (!showStats->isChecked()) return;
        const auto current = options();
        if (current.world && !previewWorld) {
            const auto* active = studio.activeDraft();
            if (!active || active->documentId() != id || active->revision() != version) {
                stats->setText(uiText("草稿已改变，请重新选择固体。"));
                return;
            }
            previewWorld = staticWorld(*active, scene, keys);
        }
        int before = 0, after = 0;
        auto add = [&](const QList<MdlBrush>& input) {
            const auto result = prepareMdlFaces(input, current, current.world ? *previewWorld : QList<MdlBrush>{});
            before += result.before;
            after += result.after;
        };
        if (split->isChecked()) {
            for (const auto& b : std::as_const(preview)) add({b});
        } else {
            add(preview);
        }
        const auto summary = after > before
            ? uiText("当前三角面数 %1 → %2，增加 %3%（已排除跳过的工具面）")
            : uiText("当前三角面数 %1 → %2，减少 %3%（已排除跳过的工具面）");
        stats->setText(summary.arg(before).arg(after)
                           .arg(before ? 100. * std::abs(before - after) / before : 0, 0, 'f', 1));
    };
    for (auto* check : {internal, partial, skipNull, wall, showStats, split})
        connect(check, &QCheckBox::toggled, &dialog, updateStats);
    updateStats();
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
    connect(onBuild, &QRadioButton::toggled, &dialog,
            [=, originalPath = path->text(), originalInfo = info->text()](bool delayed) {
        path->setText(delayed ? uiText("BSP 编译成功后输出到 package/models/gams/。") : originalPath);
        info->setText(delayed ? uiText("保留可编辑的固体，编译时按最新形状和贴图生成模型。原实体功能会移除，模型不封闭地图，也没有碰撞。")
                              : originalInfo);
        buttons->button(QDialogButtonBox::Ok)->setText(delayed ? uiText("确定") : uiText("转换"));
        status->hide();
    });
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
                                [this](const QString& key) { return materials->originalImage(key); },
                                onBuild->isChecked() ? MdlTiming::OnBuild : MdlTiming::Now, options());
        if (!result) {
            status->setText(result.error().message);
            status->show();
            return;
        }
        dialog.accept();
        studio.refreshDraft();
        hint->setText((onBuild->isChecked() ? uiText("已标记 %1 个模型，编译地图时生成。Ctrl+Z 可撤销。")
                                            : uiText("已生成 %1 个模型，BSP 编译成功后将复制到 package/models/gams/。"))
                          .arg(result.value().size()));
    });
    dialog.resize(440, dialog.sizeHint().height());
    dialog.exec();
}
} // namespace gams
