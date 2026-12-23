#include "ui_language.h"
#include "entity_graph_save.h"
#include "diagnostics.h"
#include "qa_trace.h"
#include "backup_retention.h"
#include "history_log.h"
#include "game_resources.h"
#include "installed_game_models.h"
#include "resource_browser.h"
#include "game_fgd_profiles.h"
#include "mcp_service_dialog.h"
#include <QDesktopServices>
#include <QComboBox>
#include <QTabBar>
#include <QPushButton>
#include <QUrlQuery>
#include <QShortcut>
#include "compile_options.h"
#include "texture_light_dialog.h"
#include "texture_light_file.h"
#include "asset_manager.h"
#include "brush_reshape.h"
#include "core/map_core/map_copy.h"
#include "core/map_core/autosave.h"
#include "core/map_core/source.h"
#include "map_editor.h"
#include "door_lesson.h"
#include "assistant_questions.h"
#include "tool_practice.h"
#include "mountain_join.h"
#include "interior_texture.h"
#include "player_clearance_dialog.h"
#include "manual_search.h"
#include "core/wad_core/archive.h"
#include <QSaveFile>
#include <QtConcurrentRun>
#include <QRegularExpression>
#include <QStyle>
#include <QCryptographicHash>
#include "window.h"
#include "map_workspace.h"
#include "release_updates.h"
#include <QActionGroup>
#include <QApplication>
#include <QStandardPaths>
#include <QDockWidget>
#include <QDialog>
#include <QTextBrowser>
#include <QUrl>
#include <QFileDialog>
#include <QFontDatabase>
#include <QImageReader>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QStatusBar>
#include <QStackedWidget>
#include <QScrollBar>
#include <QToolBar>
#include <algorithm>

namespace gams {
namespace {
QIcon mapAssistantIcon() {
    QPixmap image(48, 48);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(2, 2);
    const QColor ink("#20394d");
    painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(QColor("#83dfff"));
    QPainterPath bubble;
    bubble.moveTo(6, 3);
    bubble.lineTo(18, 3);
    bubble.quadTo(23, 3, 23, 8);
    bubble.lineTo(23, 14);
    bubble.quadTo(23, 19, 18, 19);
    bubble.lineTo(11, 19);
    bubble.lineTo(5, 23);
    bubble.lineTo(5, 19);
    bubble.quadTo(1, 18, 1, 14);
    bubble.lineTo(1, 8);
    bubble.quadTo(1, 3, 6, 3);
    painter.drawPath(bubble);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(ink, 2.3, Qt::SolidLine, Qt::RoundCap));
    QPainterPath question;
    question.moveTo(9, 8.5);
    question.cubicTo(9, 5, 15.5, 5, 15, 8.8);
    question.cubicTo(14.8, 10.6, 12, 10.6, 12, 12.4);
    painter.drawPath(question);
    painter.drawPoint(QPointF(12, 15.8));
    return QIcon(image);
}

Result<bool> readableEditorWad(const QString& path) {
    const auto archive = wad::Archive::open(path);
    if (!archive) return archive.error();
    const auto& entries = archive.value().entries();
    if (std::none_of(entries.cbegin(), entries.cend(), [](const auto& item) { return item.previewable(); }))
        return Error{"wad.preview", uiText("WAD 中没有可预览的纹理。"), path};
    return true;
}

void showFeedback(QWidget* parent) {
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(uiText("反馈"));
    auto* layout = new QFormLayout(dialog);
    auto* category = new QComboBox(dialog);
    category->setObjectName("feedbackCategory");
    category->addItem(uiText("编译器问题"), uiText("在哪个编译阶段报错？（CSG / BSP / VIS / RAD）\n\n请粘贴该阶段的报错日志：\n"));
    category->addItem(uiText("功能问题"), uiText("复现步骤：\n1. \n2. \n\n预期结果：\n\n实际结果：\n"));
    category->addItem(uiText("功能提议"), uiText("希望增加什么功能？\n\n你会在什么情况下使用它？\n"));
    category->addItem(uiText("其他"), uiText("请描述你想反馈的事情：\n"));
    layout->addRow(uiText("反馈类型"), category);
    auto* diagnostic = new QPushButton(uiText("诊断反馈…"), dialog);
    diagnostic->setObjectName("openDiagnosticFeedback");
    layout->addRow(diagnostic);
    QObject::connect(diagnostic, &QPushButton::clicked, dialog, [parent, category, dialog] {
        const int index = category->currentIndex();
        dialog->accept();
        diagnostics::showReport(parent, {}, index);
    });

    auto* github = new QPushButton(uiText("在 GitHub Issues 中反馈"), dialog);
    const QUrl mailto("mailto:q529545453@gmail.com");
    auto* email = new QPushButton(uiText("写邮件给 %1").arg(mailto.path()), dialog);
    github->setObjectName("feedbackGitHub");
    email->setObjectName("feedbackEmail");
    layout->addRow(github);
    layout->addRow(email);
    const auto openDraft = [dialog, category](QUrl url, const QString& titleKey) {
        QUrlQuery query;
        query.addQueryItem(titleKey, QStringLiteral("[%1]").arg(category->currentText()));
        QString body = category->currentData().toString();
        if (url.scheme() == "mailto")
            body.replace(u'\n', QStringLiteral("\r\n"));
        query.addQueryItem("body", body);
        url.setQuery(query);
        if (QDesktopServices::openUrl(url))
            dialog->accept();
        else
            QMessageBox::warning(dialog, dialog->windowTitle(),
                uiText("无法打开反馈草稿。请手动前往 %1").arg(url.toDisplayString(QUrl::RemoveQuery)));
    };
    QObject::connect(github, &QPushButton::clicked, dialog, [openDraft] {
        openDraft(QUrl("https://github.com/Und77c/GoldSrc_AI_Map_Studio/issues/new"), "title");
    });
    QObject::connect(email, &QPushButton::clicked, dialog, [openDraft, mailto] {
        openDraft(mailto, "subject");
    });
    dialog->open();
}

// Keep chapter names intact on narrow windows, including after a live language change.
class ManualChapters final : public QTabWidget {
  public:
    explicit ManualChapters(QWidget* parent) : QTabWidget(parent), picker(new QComboBox(parent)) {
        picker->setObjectName("manualChapterPicker");
        picker->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        connect(picker, &QComboBox::activated, this, &QTabWidget::setCurrentIndex);
        connect(this, &QTabWidget::currentChanged, picker, &QComboBox::setCurrentIndex);
    }
    void fitNavigation() {
        const bool compact = tabBar()->sizeHint().width() > width();
        tabBar()->setVisible(!compact);
        picker->setVisible(compact);
    }
    QComboBox* picker;
  protected:
    void resizeEvent(QResizeEvent* event) override {
        QTabWidget::resizeEvent(event);
        fitNavigation();
    }
};

void showReferenceManual(QWidget* parent) {
    auto* dialog = parent->findChild<QDialog*>("gamsReferenceManual");
    if (!dialog) {
        dialog = new QDialog(parent);
        dialog->setObjectName("gamsReferenceManual");
        dialog->setWindowTitle(uiText("GAMS 参考手册"));
        dialog->resize(800, 620);
        auto* layout = new QVBoxLayout(dialog);
        auto* chapters = new ManualChapters(dialog);
        layout->addWidget(chapters->picker);
        layout->addWidget(chapters);
        auto addChapter = [chapters](const QString& title, const QString& filename) {
            auto* page = new QTextBrowser(chapters);
            page->document()->setDocumentMargin(18);
            page->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            page->setSource(QUrl(manualSource(filename)), QTextDocument::MarkdownResource);
            page->setOpenLinks(false);
            QObject::connect(page, &QTextBrowser::anchorClicked, chapters, [page, chapters](const QUrl& link) {
                const auto target = page->source().resolved(link);
                for (int i = 0; i < chapters->count(); ++i) {
                    auto* chapter = qobject_cast<QTextBrowser*>(chapters->widget(i));
                    if (chapter && chapter->source() == target) {
                        chapters->setCurrentIndex(i);
                        return;
                    }
                }
            });
            chapters->picker->addItem(title);
            chapters->addTab(page, title);
        };
        addChapter(uiText("使用入门"), "getting-started.md");
        addChapter(uiText("工程与工具"), "projects.md");
        addChapter(uiText("对象编辑"), "objects.md");
        addChapter(uiText("视图与窗口"), "views.md");
        addChapter(uiText("纹理与资源"), "materials.md");
        addChapter(uiText("工具栏"), "toolbars.md");
        addChapter(uiText("编译器手册"), "compiler.md");
        addChapter(uiText("快捷键速查"), "shortcuts.md");
        addManualSearch(*layout, *chapters);
    }
    dialog->showNormal();
    dialog->raise();
    dialog->activateWindow();
}
} // namespace

void Window::changeDisplayLanguage(const QString& code) {
    const auto oldTitle = studioTitle();
    if (!switchUiLanguage(code, *this)) return;
    // Only the application prefix is translated. Preserve the document name and [*] marker.
    const auto newTitle = studioTitle();
    const auto refreshTitle = [&](QWidget* page) {
        if (!page || oldTitle == newTitle) return;
        const auto title = page->windowTitle();
        if (title == oldTitle || title.startsWith(oldTitle + " - [") || title.startsWith(oldTitle + " · "))
            page->setWindowTitle(newTitle + title.mid(oldTitle.size()));
    };
    refreshTitle(this);
    if (mapWorkspace) {
        for (int i = 0; i < mapWorkspace->pages->count(); ++i)
            refreshTitle(mapWorkspace->pageAt(i));
        refreshTitle(mapWorkspace);
        mapWorkspace->refreshTabs();
    }
    editor->refreshLanguageLabels();
    studio.refreshLanguageLabels();
    refreshReportLabels();
    if (auto* manual = findChild<QDialog*>("gamsReferenceManual")) {
        auto* chapters = static_cast<ManualChapters*>(manual->findChild<QTabWidget*>());
        chapters->fitNavigation();
        for (int i = 0; i < chapters->count(); ++i) {
            auto* page = qobject_cast<QTextBrowser*>(chapters->widget(i));
            auto* scroll = page->verticalScrollBar();
            const double progress = double(scroll->value()) / qMax(1, scroll->maximum());
            page->setSource(QUrl(manualSource(page->source().fileName())), QTextDocument::MarkdownResource);
            page->clearHistory();
            scroll->setValue(qRound(progress * scroll->maximum()));
        }
    }
}

void Window::configureAutosave() {
    studio.backupOnSave = settings.value("editor/backup/onSave", false).toBool();
    const int minutes = qBound(1, settings.value("editor/backup/minutes", 5).toInt(), 1440);
    if (autosaveTimer.interval() != minutes * 60000)
        autosaveTimer.setInterval(minutes * 60000);
    const bool enabled = settings.value("editor/backup/enabled", false).toBool();
    if (enabled && !autosaveTimer.isActive()) autosaveTimer.start();
    if (!enabled) autosaveTimer.stop();
}
void Window::autosave() {
    auto* draft = studio.activeDraft();
    if (!draft || !autosaveTimer.isActive()) return;
    const bool modified = settings.value("editor/backup/modifiedOnly", true).toBool();
    if (modified && !draft->dirty()) return;
    QString dir = settings.value("editor/backup/directory").toString();
    if (settings.value("editor/backup/beside", true).toBool()) {
        dir = QFileInfo(draft->lastCopy().isEmpty() ? studio.openedPath() : draft->lastCopy()).absolutePath();
        if (dir == untitled.path()) {
            dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
            if (!dir.isEmpty()) QDir().mkpath(dir);
        }
    }
    const auto hash = draft->document().sha256();
    if (modified && autosavedDocument == draft->documentId() && autosavedHash == hash &&
        autosavedDirectory == dir && QFileInfo(autosavedPath).isFile()) return;
    QString documentKey = studio.isImported() ? studio.openedPath() : QString();
    if (QFileInfo(draft->sourcePath()).absolutePath() == untitled.path())
        documentKey = draft->lastCopy().isEmpty() ? draft->documentId().toString() : draft->lastCopy();
    auto saved = saveRecoveryMap(*draft, dir, settings.value("editor/backup/keep", 5).toInt(), documentKey);
    if (!saved) {
        statusBar()->showMessage(saved.error().message + " " + saved.error().location);
        return;
    }
    autosavedDocument = draft->documentId();
    autosavedPath = saved.value();
    autosavedHash = hash;
    autosavedDirectory = dir;
    statusBar()->showMessage(uiText("自动保存：") + saved.value(), 12000);
    if (settings.value("editor/backup/beep", false).toBool()) QApplication::beep();
}
void Window::rememberWads(const QStringList& paths) {
    for (const auto& path : paths)
        knownWads.insert(QFileInfo(path).fileName().toCaseFolded(), path);
}
Result<bool> Window::addMapWad(const QString& path) {
    return addMapWads({path}, {});
}
Result<bool> Window::addMapWads(const QStringList& paths, const QList<SurfaceEdit>& edits, bool fromPalette) {
    auto* draft = studio.activeDraft();
    if (!draft) return Error{"wad.attach", uiText("请打开地图，并选择可用的 WAD 文件。"), {}};
    if (paths.isEmpty()) return draft->paintFaces(draft->revision(), edits);
    for (int row = 0; row < draft->document().entities().size(); ++row) {
        const auto id = draft->entityIdAt(row);
        if (draft->firstValue(id, "classname") != "worldspawn")
            continue;
        const QDir base = QFileInfo(studio.openedPath()).absoluteDir();
        auto refs = draft->firstValue(id, "wad").split(';', Qt::SkipEmptyParts);
        QStringList added;
        bool reloadPalette = !fromPalette;
        for (const auto& path : paths) {
            const QFileInfo wad(path);
            if (!wad.isFile() || !wad.fileName().endsWith(".wad", Qt::CaseInsensitive))
                return Error{"wad.attach", uiText("请打开地图，并选择可用的 WAD 文件。"), path};
            if (!fromPalette || !editor->currentMaterialSource(path)) {
                const auto valid = readableEditorWad(path);
                if (!valid) return valid.error();
                reloadPalette = true;
            }
            const bool declared = std::any_of(refs.cbegin(), refs.cend(), [&](const QString& ref) {
                return !QFileInfo(QDir::fromNativeSeparators(ref)).fileName().compare(wad.fileName(), Qt::CaseInsensitive);
            });
            if (declared) {
                if (editorWads.contains(wad.canonicalFilePath(), Qt::CaseInsensitive) || added.contains(wad.canonicalFilePath()))
                    continue;
                return Error{"wad.conflict", uiText("地图已经声明同名 WAD，请使用不同文件名。"), path};
            }
            QString ref = base.relativeFilePath(wad.absoluteFilePath());
            if (ref.startsWith("../")) ref = wad.absoluteFilePath();
            if (ref.contains(';') || ref.contains('"'))
                return Error{"wad.attach", uiText("WAD 路径不能包含分号或引号。"), path};
            refs.append(ref);
            added.append(wad.canonicalFilePath());
        }
        if (added.isEmpty()) return edits.isEmpty() ? Result<bool>(true) : draft->paintFaces(draft->revision(), edits);
        PairId field = 0;
        const auto& pairs = draft->document().entities()[row].pairs;
        for (int i = 0; i < pairs.size(); ++i)
            if (draft->display(pairs[i].key) == "wad") {
                field = draft->pairId(id, i);
                break;
            }
        const PairEdit wad{field ? PairAction::Set : PairAction::Append, id, field, "wad", refs.join(';')};
        const auto change = edits.isEmpty() ? draft->apply(draft->revision(), {wad})
                                            : draft->paintFacesWithWadField(draft->revision(), edits, wad);
        if (!change)
            return change.error();
        rememberWads(added);
        if (edits.isEmpty()) {
            studio.refreshDraft();
            // refreshDraft synchronizes the declared sources in map order.
            if (reloadPalette) syncEditorWads(true);
        }
        return true;
    }
    return Error{"wad.attach", uiText("地图缺少 worldspawn。"), {}};
}
namespace {
struct TextureInput {
    QImage image;
    QSize original;
    QString format;
    int holes{};
    bool partial{};
};
Result<TextureInput> readTextureInput(const QString& path, bool blueKey = false) {
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const auto format = reader.format().toLower();
    if (format!="png" && format!="jpeg" && format!="bmp")
        return Error{"wad.image",uiText("请选择有效的 PNG、JPEG 或 BMP 图片。"),path};
    const auto size = reader.size();
    if (size.isEmpty())
        return Error{"wad.image",uiText("请选择有效的 PNG、JPEG 或 BMP 图片。"),path};
    if (qint64(size.width())*size.height()>32000000)
        return Error{"wad.image",uiText("原图 %1 × %2，超过 3200 万像素，请先缩小图片。")
                     .arg(size.width()).arg(size.height()),path};
    auto image = reader.read();
    if (image.isNull())
        return Error{"wad.image", reader.errorString(), path};
    const auto original = image.size();
    if (blueKey) {
        // Remove the key before filtering, so edges do not blend with blue.
        image.convertTo(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if ((row[x] & 0xffffff) == 0x0000ff) row[x] = 0;
        }
    }
    image = image.scaled(wad::imageTextureSize(original),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    image.convertTo(QImage::Format_ARGB32);
    if (image.isNull()) return Error{"wad.image",uiText("请选择有效的 PNG、JPEG 或 BMP 图片。"),path};
    TextureInput input{image, original, QString::fromLatin1(format.toUpper())};
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const auto a = qAlpha(row[x]);
            input.holes += a < 128;
            input.partial |= a > 0 && a < 255;
        }
    }
    return input;
}
QString maskProblem(const TextureInput& input) {
    if (!input.holes) return uiText("没有镂空区域。请用透明 PNG，或手动选「透明纹理」并勾选纯蓝底（RGB 0, 0, 255）。");
    if (input.holes == input.image.width() * input.image.height())
        return uiText("转换后整张图都透明，请保留一些可见像素。");
    return {};
}
QPixmap texturePreview(const QImage& image) {
    QPixmap tile(128, 128);
    QPainter p(&tile);
    p.fillRect(tile.rect(), Qt::darkGray);
    QRect area(QPoint(), image.size().scaled(tile.size(), Qt::KeepAspectRatio));
    area.moveCenter(tile.rect().center());
    p.setClipRect(area);
    for (int y = 0; y < tile.height(); y += 8)
        for (int x = 0; x < tile.width(); x += 8)
            p.fillRect(x, y, 8, 8, ((x+y)/8)%2 ? Qt::lightGray : Qt::white);
    p.drawImage(area, image);
    return tile;
}
}
Result<QString> Window::importTextureImage(const QString& path, QString name, const QString&) {
    const auto input=readTextureInput(path);
    if (!input) return input.error();
    name=name.trimmed().toUpper();
    if (input.value().holes && !name.startsWith('!') && !name.startsWith('{')) name.prepend('{');
    if (name.startsWith('{')) {
        const auto problem = maskProblem(input.value());
        if (!problem.isEmpty()) return Error{"wad.image", problem, path};
    }
    const auto bytes = wad::fromImage(input.value().image, name);
    if (!bytes) return bytes.error();
    const auto result=storeTextureImage(bytes.value(),name);
    if (result) editor->selectMaterial(name);
    return result;
}
Result<QString> Window::storeTextureImage(const QByteArray& bytes,const QString& name) {
    auto* draft = studio.activeDraft();
    if (!draft) return Error{"wad.import",uiText("请先打开地图。"),name};
    if (editor->hasMaterial(name))
        return Error{"wad.name", uiText("地图已加载同名纹理，请更换纹理名。"), name};
    wad::ImagePack pack;
    const auto converted = pack.append(bytes);
    if (!converted) return converted.error();
    const auto output = draft->stageTextureWad(name,pack.finish());
    if (!output) return output.error();
    const auto added = addMapWad(output.value());
    if (!added) return added.error();
    return output;
}
QString Window::chooseTextureImage(QWidget* parent) {
    const auto* draft=studio.activeDraft();
    if (!draft) return {};
    const auto document=draft->documentId();
    const auto revision=draft->revision();
    QDialog dialog(parent);
    dialog.setObjectName("textureImageImport");
    dialog.setWindowTitle(uiText("添加图片纹理"));
    QFormLayout form(&dialog);
    QLabel limits(uiText("PNG、JPEG、BMP，原图最多 3200 万像素。输出宽高须为 16 的倍数，每边 16–512 像素。"));
    limits.setWordWrap(true);
    form.addRow(&limits);
    QHBoxLayout files;
    QLineEdit file,name;
    file.setObjectName("textureImagePath");
    name.setObjectName("textureImageName");
    QPushButton browse(uiText("选择图片…"));
    files.addWidget(&file);
    files.addWidget(&browse);
    form.addRow(uiText("图片"),&files);
    enum Kind { Automatic, Regular, Water, Masked };
    QComboBox kind;
    kind.setObjectName("textureImageType");
    kind.addItems({uiText("自动识别"), uiText("普通纹理"), uiText("水纹理"), uiText("透明纹理")});
    form.addRow(uiText("纹理类型"), &kind);
    QCheckBox blueKey(uiText("纯蓝底也镂空（RGB 0, 0, 255）"));
    blueKey.setObjectName("textureBlueKey");
    form.addRow(&blueKey);
    wad::WaterFog fog;
    QHBoxLayout waterOptions;
    QPushButton color;
    color.setObjectName("textureFogColor");
    auto showColor = [&] {
        QPixmap swatch(22, 16);
        swatch.fill(QColor::fromRgb(fog.color));
        color.setIcon(QIcon(swatch));
        color.setText(QColor::fromRgb(fog.color).name().toUpper());
    };
    showColor();
    connect(&color, &QPushButton::clicked, &dialog, [&] {
        const auto chosen = QColorDialog::getColor(QColor::fromRgb(fog.color), &dialog, uiText("水下雾色"));
        if (chosen.isValid()) { fog.color = chosen.rgb(); showColor(); }
    });
    QSpinBox density;
    density.setObjectName("textureFogDensity");
    density.setRange(0, 255);
    density.setValue(fog.density);
    QLabel strength(uiText("浓度（0–255）"));
    waterOptions.addWidget(&color);
    waterOptions.addWidget(&strength);
    waterOptions.addWidget(&density);
    form.addRow(uiText("水下雾色"), &waterOptions);
    QHBoxLayout resultRow;
    QVBoxLayout details;
    QLabel thumbnail, verdict, conversion, description;
    thumbnail.setObjectName("textureImagePreview");
    thumbnail.setFixedSize(128, 128);
    verdict.setObjectName("textureImageVerdict");
    auto bold = verdict.font();
    bold.setBold(true);
    verdict.setFont(bold);
    conversion.setObjectName("textureConversionSize");
    description.setObjectName("textureImageDetails");
    resultRow.addWidget(&thumbnail);
    for (auto* line : {&verdict, &conversion, &description}) {
        line->setWordWrap(true);
        details.addWidget(line);
    }
    resultRow.addLayout(&details, 1);
    form.addRow(&resultRow);
    form.addRow(uiText("纹理名"),&name);
    QLabel naming(uiText("最多 15 位，可用英文字母、数字、下划线和加减号。自动添加的 ! 或 { 也占一位。"));
    naming.setWordWrap(true);
    form.addRow(&naming);
    QLabel storage(uiText("保存地图时，已有的 GAMS 自定义包会先备份再合并。其他同名 WAD 需另取名。"));
    storage.setWordWrap(true);
    form.addRow(&storage);
    QLabel message;
    message.setObjectName("textureImportStatus");
    message.setTextFormat(Qt::PlainText);
    message.setWordWrap(true);
    form.addRow(&message);
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    auto* add=buttons.button(QDialogButtonBox::Ok);
    add->setText(uiText("自动转换并添加"));
    form.addRow(&buttons);
    TextureInput input;
    QString readError, added, prefix, suggested;
    auto textureName = [&] {
        auto label = name.text().trimmed().toUpper();
        if (!label.startsWith(prefix)) label.prepend(prefix);
        return label;
    };
    auto validate=[&] {
        const auto label=textureName();
        QString problem=readError;
        if (!input.image.isNull() && problem.isEmpty()) {
            if (!wad::validImageTextureName(label) || (prefix.isEmpty() && (label.startsWith('!') || label.startsWith('{'))))
                problem=uiText("请输入符合限制的纹理名。");
            else if (editor->hasMaterial(label))
                problem=uiText("已有同名纹理，请换一个名称。");
        }
        message.setText(problem.isEmpty() && !input.image.isNull() && label != name.text()
                        ? uiText("写入名称为 %1").arg(label) : problem);
        add->setEnabled(!input.image.isNull() && problem.isEmpty());
    };
    bool keyed = false;
    auto refresh=[&](bool newFile) {
        const bool useBlue = kind.currentIndex() == Masked && blueKey.isChecked();
        if (newFile || keyed != useBlue) {
            keyed = useBlue;
            input = {};
            readError.clear();
            if (!file.text().isEmpty()) {
                const auto result = readTextureInput(file.text(), keyed);
                if (!result) readError = result.error().message;
                else input = result.value();
            }
        }
        QString base = QFileInfo(file.text()).completeBaseName().toUpper();
        auto type = Kind(kind.currentIndex());
        if (type == Automatic)
            type = base.startsWith('!') ? Water : (base.startsWith('{') || input.holes) ? Masked : Regular;
        prefix = type == Water ? "!" : type == Masked ? "{" : "";
        form.setRowVisible(&waterOptions, type == Water);
        form.setRowVisible(&blueKey, kind.currentIndex() == Masked);
        thumbnail.clear();
        conversion.clear();
        description.clear();
        if (input.image.isNull()) {
            verdict.setText(file.text().isEmpty() ? uiText("选择图片后检查规格并预览。") : uiText("规格不符合"));
            validate();
            return;
        }
        if (base.startsWith('!') || base.startsWith('{')) base.remove(0, 1);
        base.replace(QRegularExpression("[^A-Z0-9_+-]+"),"_");
        if (base.isEmpty() || base=="_") base="TEXTURE";
        auto custom = name.text().trimmed();
        const bool autoName = newFile || custom == suggested;
        if (custom.startsWith('!') || custom.startsWith('{')) custom.remove(0, 1);
        suggested = prefix + base.left(15 - prefix.size());
        name.setText(autoName ? suggested : prefix + custom);

        readError = type == Masked ? maskProblem(input) : QString();
        wad::ImageTextureReport report;
        const auto encoded = wad::fromImage(input.image, prefix + "PREVIEW", fog, &report);
        if (!encoded) readError = encoded.error().message;
        else thumbnail.setPixmap(texturePreview(report.preview));
        const bool adjusted = input.original != input.image.size() || report.reduced || input.partial ||
                              (type != Masked && input.holes) || keyed;
        verdict.setText(!readError.isEmpty() ? uiText("规格不符合") :
                        adjusted ? uiText("可添加，会自动转换") : uiText("规格符合"));
        conversion.setText(input.format + "  " + uiText("原图 %1 × %2 → WAD3 纹理 %3 × %4")
            .arg(input.original.width()).arg(input.original.height()).arg(input.image.width()).arg(input.image.height()));
        QStringList notes;
        notes << (type == Water ? uiText("水纹理 · 最多 254 色。建议用可无缝平铺的 128 × 128 图片。") :
                  type == Masked ? uiText("透明纹理 · 最多 255 色。Alpha 低于 128 时镂空，其余完全显示。") :
                  uiText("普通纹理 · 最多 256 色。"));
        if (report.reduced) notes << uiText("颜色过多，将自动减色。");
        if (type != Masked && (input.holes || input.partial)) notes << uiText("此类型会去掉透明效果。");
        description.setText(notes.join(' '));
        validate();
    };
    connect(&file,&QLineEdit::textChanged,&dialog,[&]{ refresh(true); });
    connect(&kind,&QComboBox::currentIndexChanged,&dialog,[&]{ refresh(false); });
    connect(&blueKey,&QCheckBox::toggled,&dialog,[&]{ refresh(false); });
    connect(&name,&QLineEdit::textChanged,&dialog,validate);
    connect(&browse,&QPushButton::clicked,&dialog,[&] {
        const auto path=QFileDialog::getOpenFileName(&dialog,uiText("选择纹理图片"),file.text(),uiText("图片 (*.png *.jpg *.jpeg *.bmp)"));
        if (!path.isEmpty()) file.setText(path);
    });
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        auto* current=studio.activeDraft();
        if (!current || current->documentId()!=document || current->revision()!=revision) {
            message.setText(uiText("草稿已改变，请重新选择纹理。"));
            return;
        }
        const auto label=textureName();
        fog.density = quint8(density.value());
        const auto bytes = wad::fromImage(input.image, label, fog);
        if (!bytes) { message.setText(bytes.error().message); return; }
        const auto result=storeTextureImage(bytes.value(),label);
        if (!result) { message.setText(result.error().message); return; }
        added=label;
        dialog.accept();
    });
    refresh(true);
    dialog.resize(570,dialog.sizeHint().height());
    dialog.exec();
    return added;
}
Project Window::editorAssetProject() const {
    if (!studio.draft())
        return project;
    Project context;
    if (QFileInfo(studio.draft()->sourcePath()) == QFileInfo(project.map))
        context = project;
    else {
        context.map = studio.draft()->sourcePath();
        context.root = QFileInfo(studio.openedPath()).absolutePath();
    }
    context.wads = editorWads;
    return context;
}
QString Window::editorRadPath() const {
    if (!studio.draft()) return {};
    const auto& draft = *studio.draft();
    const bool untitledMap = studio.openedPath() == untitledMapPath;
    if (!project.root.isEmpty() && (QFileInfo(draft.sourcePath()) == QFileInfo(project.map) ||
                                     (untitledMap && project.map.isEmpty())))
        return project.textureLightPath();
    Project loose;
    loose.map = untitledMap ? draft.lastCopy() : studio.openedPath();
    return loose.textureLightPath();
}
void Window::editTextureLight(const QString& selected) {
    if (!studio.draft()) return;
    auto path = editorRadPath();
    if (path.isEmpty()) {
        if (!saveEditorCopy()) return;
        path = editorRadPath();
        if (path.isEmpty()) return;
    }
    QSet<QString> textures;
    const auto& doc = studio.draft()->document();
    for (const auto& entity : doc.entities())
        for (const auto& brush : entity.brushes)
            for (const auto& face : brush.faces)
                textures.insert(QString::fromLatin1(doc.view(face.texture)).toUpper());
    auto names = textures.values();
    names.removeIf([](const QString& name) { return !validTextureLightName(name); });
    auto* parent = QApplication::activeModalWidget();
    auto* viewport = editor->beginTextureLightPreview();
    const auto opacity = parent ? parent->windowOpacity() : 1.;
    if (parent && viewport) parent->setWindowOpacity(0.);
    const bool saved = editTextureLightDialog(parent ? parent : this, path, names,
        validTextureLightName(selected) ? selected : QString{}, viewport,
        [this](const QHash<QString, QVector3D>& values, int bounces) { editor->previewTextureLights(values, bounces); });
    if (parent && viewport) parent->setWindowOpacity(opacity);
    if (saved) {
        editor->setPreviewRadPath(path);
        statusBar()->showMessage(uiText("已保存 ") + QDir::toNativeSeparators(path));
    }
    editor->endTextureLightPreview();
}
void Window::refreshEditorRoots() {
    const auto context = editorAssetProject();
    auto roots = AssetManager::configuredRoots(context);
    packageWads.clear();
    if (studio.isImported() || !editorPackageDirectory.isEmpty()) {
        const QFileInfo original(studio.openedPath());
        const auto folder = editorPackageDirectory.isEmpty() ? original.dir() : QDir(editorPackageDirectory);
        QStringList packageRoots{folder.absolutePath()};
        for (const auto& child : {original.completeBaseName(), folder.dirName()}) {
            auto package = folder;
            if (package.cd(child) && (package.exists("models") || package.exists("sound") ||
                                      package.exists("sprites") || package.exists("maps"))) {
                packageRoots.prepend(package.absolutePath());
                break;
            }
        }
        roots = editorPackageDirectory.isEmpty() ? roots + packageRoots : packageRoots + roots;
        // An imported draft lives in a temporary folder. Discover sidecars at the source.
        const auto wads = folder.entryInfoList({"*.wad"}, QDir::Files, QDir::Name);
        for (const auto& wad : wads)
            packageWads << wad.absoluteFilePath();
        roots.removeDuplicates();
    }
    const auto resources = settings.value("editor/game/resources").toMap();
    editorAssetRoots = gameSearchRoots(resources, roots, context.root);
    const auto profile = activeGameProfile(settings);
    const auto installed = installedModelRoots(profile, studio.fgdPaths(), resources, localSteamRoot());
    auto modelRoots = editorAssetRoots;
    if (editor->mdlProjectRoot && studio.draft()) {
        const auto root = editor->mdlProjectRoot();
        if (!root.isEmpty() && !modelRoots.contains(root)) modelRoots.append(root);
    }
    editor->setModelRoots(modelRoots, installed);
    resourceBrowser->setRoots(profile, resources, editorAssetRoots, installed);
}
QStringList Window::configuredWads() const {
    return settings.value("editor/game/resources").toMap().value("wads").toStringList() + toolResources.wads;
}
void Window::refreshCompilerResources() {
    auto next = compilerResources(Family(family.currentIndex()), toolDir.text(),
                ToolArchitecture(settings.value("editor/compiler/architecture").toInt()));
    const bool changeFgd = next.fgds != toolResources.fgds;
    const bool changeWads = next.wads != toolResources.wads;
    toolResources = next;
    if (changeFgd) studio.importFgds(studio.gameFgdPaths(), next.fgds);
    if (changeWads) syncEditorWads();
}
void Window::syncEditorWads(bool reload) {
    const auto* draft = studio.activeDraft();
    if (!draft)
        return;
    QStringList resolved;
    QStringList issues;
    bool declared = false;
    const auto profileWads = configuredWads();
    QHash<QString, QString> profileFiles;
    for (const auto& path : profileWads) {
        const QFileInfo file(path);
        const auto key = file.fileName().toCaseFolded();
        if (file.isFile() && !profileFiles.contains(key)) profileFiles.insert(key, file.canonicalFilePath());
    }
    const auto lightPath = editorRadPath();
    editor->setPreviewRadPath(QFileInfo(lightPath).isFile() ? lightPath : QString{});
    if (reload) packedWads.clear();
    const bool allowPak = settings.value("editor/textures/pak", false).toBool();
    QStringList roots{QFileInfo(studio.openedPath()).absolutePath()};
    roots.append(editorAssetRoots);
    roots.removeDuplicates();
    for (int row = 0; row < draft->document().entities().size(); ++row) {
        const int id = draft->entityIdAt(row);
        if (draft->firstValue(id, "classname") != "worldspawn")
            continue;
        const auto names = draft->firstValue(id, "wad").split(';', Qt::SkipEmptyParts);
        declared = !names.isEmpty();
        for (auto ref : names) {
            const auto name = QFileInfo(ref.trimmed().replace(QChar(92), '/')).fileName();
            if (!name.endsWith(".wad", Qt::CaseInsensitive))
                continue;
            auto path = knownWads.value(name.toCaseFolded());
            const auto relative=QDir::fromNativeSeparators(ref.trimmed());
            // A project may remember another WAD with the same basename.
            // Resolve the map's own image pack beside it before using that fallback.
            if (!path.isEmpty() && relative==name) {
                QFile local(QDir(roots.first()).filePath(name));
                if (QFileInfo(local)!=QFileInfo(path) && local.open(QIODevice::ReadOnly) &&
                    wad::ImagePack::marked(local.read(28))) path = QFileInfo(local).canonicalFilePath();
            }
            if (relative.contains('/') || !QFileInfo(path).isFile()) {
                for (const auto& root : roots) {
                    QFileInfo candidate(QDir(root).absoluteFilePath(relative));
                    if (candidate.isFile()) {path=candidate.canonicalFilePath();break;}
                }
            }
            if (!QFileInfo(path).isFile()) {
                for (const auto& root : roots) {
                    const QFileInfo candidate(QDir(root).filePath(name));
                    if (candidate.isFile()) { path = candidate.canonicalFilePath(); break; }
                }
            }
            if (!QFileInfo(path).isFile()) path = profileFiles.value(name.toCaseFolded());
            if (allowPak && !QFileInfo(path).isFile() && packedResources.isValid()) {
                const auto key = name.toCaseFolded();
                if (!packedWads.contains(key)) {
                    QString extracted;
                    for (const auto& root : roots) {
                        const QDir directory(root);
                        const auto archives = directory.entryInfoList({"*.pak"}, QDir::Files, QDir::Name | QDir::Reversed);
                        for (const auto& archive : archives) {
                            auto bytes = wad::readPackedWad(archive.absoluteFilePath(), name);
                            if (!bytes) continue;
                            const auto hash = QCryptographicHash::hash(bytes.value(), QCryptographicHash::Sha256).toHex();
                            const auto target = packedResources.filePath(hash + ".wad");
                            QSaveFile copy(target);
                            if (QFileInfo::exists(target) || (copy.open(QIODevice::WriteOnly) &&
                                copy.write(bytes.value()) == bytes.value().size() && copy.commit())) extracted = target;
                            if (!extracted.isEmpty()) break;
                        }
                        if (!extracted.isEmpty()) break;
                    }
                    packedWads.insert(key, extracted);
                }
                path = packedWads.value(key);
            }
            if (QFileInfo(path).isFile() && !resolved.contains(path))
                resolved << path;
            if (!QFileInfo(path).isFile())
                issues << uiText("找不到 WAD") + " · " + name;
        }
        break;
    }
    editorWads = resolved; // Only declared packages belong in the compiler snapshot.
    QStringList palette = resolved;
    QSet<QString> usedNames;
    for (const auto& path : resolved) usedNames.insert(QFileInfo(path).fileName().toCaseFolded());
    if (!declared || !editorPackageDirectory.isEmpty()) {
        for (const auto& path : packageWads) {
            const auto key = QFileInfo(path).fileName().toCaseFolded();
            if (!usedNames.contains(key)) palette << path;
            usedNames.insert(key);
        }
    }
    for (const auto& ref : profileWads) {
        const auto key = QFileInfo(ref).fileName().toCaseFolded();
        if (usedNames.contains(key) || !profileFiles.contains(key)) continue;
        usedNames.insert(key);
        palette << profileFiles.value(key);
    }
    if (reload || paletteWads != palette) {
        paletteWads = palette;
        issues.append(editor->setWads(palette, !reload));
        const auto generation = ++resourceCheckGeneration;
        if (studio.openedPath() == untitledMapPath) return;
        const auto name = QFileInfo(studio.openedPath()).fileName();
        if (!palette.isEmpty())
            console.appendPlainText(name + " · " + uiText("预览 WAD") + " · " + palette.join(" / "));
        if (!issues.isEmpty()) console.appendPlainText(name + "\n" + issues.join('\n'));
        auto search = editorAssetRoots;
        if (!search.contains(QFileInfo(studio.openedPath()).absolutePath()))
            search << QFileInfo(studio.openedPath()).absolutePath();
        auto* checked = new QFutureWatcher<QStringList>(this);
        connect(checked, &QFutureWatcher<QStringList>::finished, this, [this, checked, generation, name] {
            checked->deleteLater();
            if (generation != resourceCheckGeneration) return;
            const auto messages = checked->result();
            if (!messages.isEmpty()) console.appendPlainText(name + "\n" + messages.join('\n'));
        });
        checked->setFuture(QtConcurrent::run([map = draft->document(), search, fgd = studio.catalog()] {
            QStringList messages;
            for (const auto& error : assets::checkEntityResources(map, search, fgd))
                messages << error.location + " · " + error.message;
            return messages;
        }));
    }
}
QList<Window*> Window::mapWindows() const {
    return mapWorkspace ? mapWorkspace->documents() : QList<Window*>{const_cast<Window*>(this)};
}
void Window::saveLastWindow() {
    if (!isVisible() || mapWindows().size() > 1) return;
    settings.setValue("editor/layout/windowGeometry", saveGeometry());
    editor->saveSessionLayout();
}
void Window::activateMapWindow() {
    if (mapWorkspace) {
        mapWorkspace->activate(this);
        return;
    }
    editor->revealDocument();
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void Window::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    // Qt resets the main window's modified flag when a maximized MDI child loses its menu buttons.
    if (event->type() == QEvent::ModifiedChange && isWindowModified() != mapDirty)
        setWindowModified(mapDirty);
}

void Window::updateMapWindowTitle() {
    const bool wasDirty = mapDirty;
    auto name = QFileInfo(studio.openedPath()).fileName();
    QString title = studioTitle();
    if (!project.root.isEmpty()) title += " · " + QDir(project.root).dirName();
    setWindowTitle(title + " - [" + name + "[*]]");
    mapDirty = studio.draft() && studio.draft()->dirty();
    setWindowModified(mapDirty);
    if (mapWorkspace && mapWorkspace->activeDocument() == this) mapWorkspace->setWindowModified(mapDirty);
    if (mapWorkspace) {
        const int i = mapWorkspace->pages->indexOf(this);
        if (i >= 0 && (wasDirty != mapDirty || mapWorkspace->tabs->tabData(i).toString() != studio.openedPath()))
            mapWorkspace->refreshTabs();
    }
}

Result<Window*> Window::openInMapWindow(const std::function<Result<bool>(Window&)>& load) {
    if (mapWorkspace) return mapWorkspace->open(load);
    auto result = load(*this);
    if (!result) return result.error();
    return this;
}

void Window::chooseMapFiles(bool entityPage) {
    QString filter;
    const auto paths = pickMapFiles(this, project.root, filter);
    for (const auto& path : paths) showMapFile(path, filter, entityPage);
}

Result<bool> Window::loadMapFile(const QString& path, const QString& filter) {
    if (!studio.openMap(path, filter)) return Error{"map.open", studio.openError(), path};
    editor->frame();
    if (studio.isImported())
        statusBar()->showMessage(uiText("已导入 ") + QFileInfo(path).fileName() +
                                 uiText("，可另存为 GoldSrc MAP。"), 12000);
    return true;
}

Window* Window::showMapFile(const QString& path, const QString& filter, bool entityPage) {
    if (openBspIfSelected(this, path)) return nullptr;
    const QFileInfo source(path);
    Window* targetWindow = mapWorkspace ? mapWorkspace->findDocument(path) : nullptr;
    if (targetWindow) {
        mapWorkspace->reuse(targetWindow);
    } else if (!mapWorkspace && studio.draft() &&
               (QFileInfo(studio.openedPath()) == source || QFileInfo(studio.draft()->sourcePath()) == source)) {
        targetWindow = this;
        activateMapWindow();
    } else {
        const auto result = openInMapWindow([&](Window& target) { return target.loadMapFile(path, filter); });
        if (!result) {
            if (!result.error().message.isEmpty())
                QMessageBox::warning(this, uiText("无法打开地图"), source.fileName() + "\n" + result.error().message);
            return nullptr;
        }
        targetWindow = result.value();
    }
    rememberOpenedMap(path,filter);
    if (entityPage) targetWindow->showToolWindow(&targetWindow->studio);
    return targetWindow;
}

void Window::populateMapMenu(QMenu* menu) {
    if (mapWorkspace) return mapWorkspace->populateMapMenu(menu);
    menu->clear();
    for (auto* window : mapWindows()) {
        const auto source = window->studio.openedPath();
        auto label = source == window->untitledMapPath ? QFileInfo(source).fileName() : QDir::toNativeSeparators(source);
        if (window->mapDirty) label += " *";
        auto* action = menu->addAction(label.replace('&', "&&"));
        action->setCheckable(true);
        action->setChecked(window == this);
        connect(action, &QAction::triggered, window, [window] { window->activateMapWindow(); });
    }
}

void Window::setupEditor(QMenu* file) {
    editor = new MapEditor(studio, this);
    editor->kitPlaced = [this](const MapDraft& draft, const QByteArray& metadata, const PastedSelection& selection) {
        applyKitLayout(settings,draft,metadata,selection);
    };
    editor->mdlProjectRoot = [this]() -> QString {
        if (studio.openedPath() == untitledMapPath) {
            if (!project.root.isEmpty() && project.map.isEmpty()) return project.root;
            const auto copy = studio.draft()->lastCopy();
            return copy.isEmpty() ? QString{} : QFileInfo(copy).absolutePath();
        }
        return editorAssetProject().root;
    };
    editor->editTextureLight = [this](const QString& texture) { editTextureLight(texture); };
    editor->supportsSolidHint = [this] {
        const auto overrides = selectedStageBackends();
        const auto primary = Family(family.currentIndex());
        auto supports = [&](Stage stage) {
            const auto it = overrides.constFind(stage);
            const auto chosen = it == overrides.cend() ? primary : it->family;
            return chosen == Family::VHLT || chosen == Family::SDHLT || chosen == Family::UnifiedHLTools;
        };
        return supports(Stage::CSG) && supports(Stage::BSP);
    };
    studio.fgdChanged = [this] { refreshEditorRoots(); editor->refreshFgd(); };
    setCentralWidget(editor);
    auto showEditor = [this] { editor->setFocus(); };
    auto* newMap = new QAction(uiText("新建地图"), this);
    newMap->setObjectName("newEditorMap");
    file->insertAction(createAction, newMap);
    auto* openMap = new QAction(uiText("打开地图…"), this);
    openMap->setObjectName("openEditorMap");
    file->insertAction(createAction, openMap);
    auto* saveMap = new QAction(uiText("保存地图"), this);
    saveMap->setObjectName("saveEditorMap");
    file->insertAction(createAction, saveMap);
    auto* saveAs = new QAction(uiText("地图另存为…"),this);
    saveAs->setObjectName("saveEditorMapAs");
    file->insertAction(createAction,saveAs);
    file->insertSeparator(createAction);
    newMap->setShortcut(QKeySequence::New);
    openMap->setShortcut(QKeySequence::Open);
    saveMap->setShortcut(QKeySequence::Save);
    saveAs->setShortcut(QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_S));
    studio.documentChanged = [this] {
        updateMapWindowTitle();
        const bool newDocument=studio.draft() && studio.draft()->documentId()!=wadDocument;
        if (newDocument) {
            wadDocument = studio.draft()->documentId();
            knownWads.clear();
            editorPackageDirectory.clear();
            refreshEditorRoots();
            if (QFileInfo(studio.draft()->sourcePath()) == QFileInfo(project.map))
                rememberWads(project.wads);
        }
        syncEditorWads(newDocument);
        editor->refresh();
    };
    static int nextUntitled = 0;
    const QFileInfo untitledName(uiText("未命名.map"));
    const auto blank = untitledMapPath = untitled.filePath(
        QString("%1-%2.%3").arg(untitledName.completeBaseName()).arg(++nextUntitled).arg(untitledName.suffix()));
    auto init = writeFile(blank, "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    if (init)
        studio.openMap(blank);
    else
        statusBar()->showMessage(init.error().message);
    connect(newMap, &QAction::triggered, this, [this] {
        const auto result = openInMapWindow([](Window& target) -> Result<bool> {
            if (!target.studio.draft()) return Error{"map.new", target.statusBar()->currentMessage(), {}};
            return true;
        });
        if (!result) QMessageBox::warning(this, uiText("新建地图"), result.error().message);
    });
    connect(openMap, &QAction::triggered, this, [this] { chooseMapFiles(false); });
    studio.chooseMaps = [this] { chooseMapFiles(true); };
    connect(saveMap, &QAction::triggered, this, [this] { saveEditorCopy(false,true); });
    connect(saveAs, &QAction::triggered, this, [this] { saveEditorCopy(false,true,true); });
    auto* edit = menuBar()->addMenu(uiText("编辑(&E)"));
    auto* undo = edit->addAction(uiText("撤销"));
    undo->setShortcut(QKeySequence::Undo);
    auto* redo = edit->addAction(uiText("重做"));
    redo->setShortcut(QKeySequence::Redo);
    auto* erase = edit->addAction(uiText("删除选中对象"));
    erase->setShortcut(QKeySequence::Delete);
    connect(undo, &QAction::triggered, this, [this] { editor->undo(false); });
    connect(redo, &QAction::triggered, this, [this] { editor->undo(true); });
    connect(erase, &QAction::triggered, editor, &MapEditor::erase);
    editor->addBrushActions(edit);
    auto* mapMenu = menuBar()->addMenu(uiText("地图(&M)"));
    mapMenu->addAction(editor->distanceAction());
    auto* clearance = mapMenu->addAction(uiText("出生点与传送检测"));
    clearance->setObjectName("checkPlayerClearance");
    connect(clearance, &QAction::triggered, this, [this] { showPlayerClearance(*editor, studio); });
    auto* report = mapMenu->addAction(uiText("实体报告…"));
    report->setObjectName("entityReport");
    connect(report, &QAction::triggered, this, &Window::showEntityReport);
    auto* graph = mapMenu->addAction(uiText("实体关联图…"));
    graph->setObjectName("entityGraph");
    connect(graph, &QAction::triggered, this, &Window::showEntityGraph);
    auto* modelLoad = mapMenu->addAction(uiText("模型绘制负载…"));
    modelLoad->setObjectName("modelLoadReport");
    connect(modelLoad, &QAction::triggered, editor, &MapEditor::showModelLoad);
    auto* fgdAssets = mapMenu->addAction(uiText("FGD 素材清单"));
    fgdAssets->setObjectName("fgdAssetReport");
    connect(fgdAssets, &QAction::triggered, editor, &MapEditor::showFgdAssetReport);
    auto* world = mapMenu->addAction(uiText("地图属性…"));
    world->setObjectName("mapProperties");
    connect(world, &QAction::triggered, this, [this] {
        const auto* draft = studio.activeDraft();
        if (!draft) return;
        for (int row = 0; row < draft->document().entities().size(); ++row) {
            const int id = draft->entityIdAt(row);
            if (draft->firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0) {
                showMapProperties(id);
                return;
            }
        }
        statusBar()->showMessage(uiText("当前地图没有 worldspawn 实体。"));
    });
    auto* view = menuBar()->addMenu(uiText("视图(&V)"));
    auto* home = view->addAction(uiText("地图编辑器"));
    connect(home, &QAction::triggered, this, showEditor);
    auto* fit = view->addAction(uiText("显示全图"));
    connect(fit, &QAction::triggered, editor, &MapEditor::frame);
    auto* center2d = view->addAction(uiText("在二维视图居中所选对象"));
    center2d->setShortcut(QKeySequence("Ctrl+E"));
    auto* center3d = view->addAction(uiText("在三维视图居中所选对象"));
    center3d->setShortcut(QKeySequence("Ctrl+3"));
    connect(center2d, &QAction::triggered, editor, [this] { editor->centerSelection(false); });
    connect(center3d, &QAction::triggered, editor, [this] { editor->centerSelection(true); });
    auto* walk = view->addAction(uiText("行走预览"));
    walk->setShortcut(Qt::Key_F5);
    connect(walk, &QAction::triggered, this, [this, showEditor] {
        showEditor();
        editor->preview();
    });
    auto* loadWads = view->addAction(uiText("载入 WAD 纹理…"));
    auto* loadPackage = view->addAction(uiText("载入地图资源包目录…"));
    loadPackage->setObjectName("loadMapResourceDirectory");
    connect(loadPackage, &QAction::triggered, this, [this] {
        const auto folder = QFileDialog::getExistingDirectory(this, uiText("载入地图资源包目录"),
                                                              QFileInfo(studio.openedPath()).absolutePath());
        if (folder.isEmpty()) return;
        editorPackageDirectory = folder;
        refreshEditorRoots();
        syncEditorWads(true);
    });
    auto* resources = view->addAction(uiText("地图资源管理器…"));
    resources->setObjectName("openMapResources");
    connect(resources, &QAction::triggered, this, [this] {
        auto context = editorAssetProject();
        context.assetRoots = editorAssetRoots;
        assetsPanel->setContext(context);
        showToolWindow(assetsPanel);
    });
    auto* importImage=view->addAction(uiText("导入图片为地图纹理…"));
    importImage->setObjectName("importImageTexture");
    editor->addTextureImage=[this](QWidget* parent) { return chooseTextureImage(parent); };
    connect(importImage,&QAction::triggered,this,[this] {
        const auto name=chooseTextureImage(this);
        if (!name.isEmpty()) editor->selectMaterial(name);
    });
    editor->useMaterialSource = [this](const QString& path) -> Result<bool> {
        if (editorWads.contains(path, Qt::CaseInsensitive) || !paletteWads.contains(path, Qt::CaseInsensitive)) return true;
        return addMapWads({path}, {}, true);
    };
    editor->requestWads=[loadWads]{loadWads->trigger();};
    editor->paintWithMaterialSources = [this](QStringList paths, const QList<SurfaceEdit>& edits) {
        paths.removeIf([&](const QString& path) {
            return editorWads.contains(path, Qt::CaseInsensitive) || !paletteWads.contains(path, Qt::CaseInsensitive);
        });
        return addMapWads(paths, edits);
    };
    connect(loadWads, &QAction::triggered, this, [this] {
        auto files = QFileDialog::getOpenFileNames(this, uiText("选择本张地图的纹理包"), project.root, "WAD (*.wad)");
        if (files.isEmpty())
            return;
        auto* draft = studio.activeDraft();
        if (!draft)
            return;
        QStringList names;
        for (const auto& path : files) {
            const auto name = QFileInfo(path).fileName();
            const auto valid = readableEditorWad(path);
            if (!valid) {
                QMessageBox::warning(this, "WAD", name + " · " + valid.error().message);
                return;
            }
            if (name.contains(';') || names.contains(name, Qt::CaseInsensitive)) {
                QMessageBox::warning(this, "WAD", uiText("纹理包需要各自独立的文件名。"));
                return;
            }
            names << name;
        }
        for (int row = 0; row < draft->document().entities().size(); ++row) {
            int id = draft->entityIdAt(row);
            if (draft->firstValue(id, "classname") != "worldspawn")
                continue;
            PairId key = 0;
            const auto& pairs = draft->document().entities()[row].pairs;
            for (int i = 0; i < pairs.size(); ++i)
                if (draft->display(pairs[i].key) == "wad")
                    key = draft->pairId(id, i);
            auto joined=names.join(';');
            if (key && draft->firstValue(id,"wad")==joined) {
                rememberWads(files);
                syncEditorWads(true);
                return;
            }
            auto result =
                draft->apply(draft->revision(),
                             {{key ? PairAction::Set : PairAction::Append, id, key, "wad", joined}});
            if (!result) {
                QMessageBox::warning(this, "WAD", result.error().message);
                return;
            }
            rememberWads(files);
            studio.refreshDraft();
            return;
        }
        statusBar()->showMessage(uiText("当前 MAP 缺少 worldspawn。"));
    });
    auto* buildMenu = menuBar()->addMenu(uiText("编译(&B)"));
    auto* build = buildMenu->addAction(uiText("运行地图…"));
    file->addSeparator();
    file->addAction(build);
    build->setObjectName("compileEditorDraft");
    build->setShortcut(Qt::Key_F9);
    connect(build, &QAction::triggered, this, &Window::buildEditor);
    auto* options = buildMenu->addAction(uiText("当前地图编译选项…"));
    options->setObjectName("editorBuildOptions");
    options->setShortcut(QKeySequence("Shift+F9"));
    connect(options, &QAction::triggered, this, &Window::configureEditorBuild);
    cancelBuildAction = buildMenu->addAction(uiText("取消编译"));
    cancelBuildAction->setObjectName("cancelBuild");
    // Pause/Break keyboards can deliver Ctrl+Break as a Cancel key on Windows.
    cancelBuildAction->setShortcuts({QKeySequence(Qt::Key_Pause), QKeySequence(Qt::Key_Cancel),
                                     QKeySequence(Qt::CTRL | Qt::Key_Pause), QKeySequence(Qt::CTRL | Qt::Key_Cancel)});
    connect(cancelBuildAction, &QAction::triggered, &stop, &QPushButton::click);
    auto* config = buildMenu->addAction(uiText("编译器设置…"));
    config->setObjectName("configureCompiler");
    connect(config, &QAction::triggered, this, [this] { showConfiguration(true); });
    auto* advanced = menuBar()->addMenu(uiText("工具(&T)"));
    advanced->setObjectName("studioToolsMenu");
    auto* preferences = advanced->addAction(uiText("配置 GAMS…"));
    preferences->setObjectName("configureStudio");
    connect(preferences, &QAction::triggered, this, [this] { showConfiguration(false); });
    preferences->setShortcut(Qt::Key_F2);
    auto addToolWindowAction = [this, build](QMenu* menu, const QString& id) {
        auto* content = findChild<QWidget*>(id);
        auto* dialog = content->window();
        auto* action = menu->addAction(dialog->windowTitle());
        action->setObjectName("open_" + id);
        dialog->addAction(build);
        dialog->addAction(cancelBuildAction);
        new QShortcut(QKeySequence::HelpContents, dialog, [this] { showReferenceManual(this); });
        new QShortcut(Qt::Key_F2, dialog, [this, dialog] {
            dialog->close();
            activateMapWindow();
        });
        connect(action, &QAction::triggered, content, [content] { showToolWindow(content); });
    };
    addToolWindowAction(advanced, "toolDetection");
    advanced->addSeparator();
    addToolWindowAction(advanced, "projectExplorer");
    addToolWindowAction(advanced, "mapStudio");
    auto* compileTools = advanced->addMenu(uiText("编译与检查"));
    for (const auto* id : {"compilerStudio", "buildHistory", "console", "bspInspector", "qaReport"})
        addToolWindowAction(compileTools, id);
    auto* resourceTools = advanced->addMenu(uiText("资源与预览"));
    for (const auto* id : {"assetManager", "resourceBrowser", "wadBrowser"})
        addToolWindowAction(resourceTools, id);
    editor->properties = [this] { showMapProperties(editor->selectedEntity()); };
    auto* extensions = menuBar()->addMenu(uiText("扩展(&X)"));
    auto* mcpService = extensions->addAction(uiText("MCP 服务"));
    mcpService->setObjectName("openMcpService");
    connect(mcpService, &QAction::triggered, this, [this] {
        if (!mcpDialog) mcpDialog = new McpServiceDialog(this);
        mcpDialog->show();
        mcpDialog->raise();
        mcpDialog->activateWindow();
    });
#ifdef GAMS_VIEWPORT_LAB
    auto* rendererMenu = extensions->addMenu(uiText("3D 渲染器"));
    auto* renderers = new QActionGroup(rendererMenu);
    const QString rendererKey = "extensions/viewRenderer";
    const auto preferred = settings.value(rendererKey, "auto").toString();
    auto addRenderer = [&](const QString& label, const QString& id, ViewRenderer mode) {
        auto* action = rendererMenu->addAction(label);
        action->setObjectName("renderer_" + id);
        action->setCheckable(true);
        renderers->addAction(action);
        if (id == preferred) {
            action->setChecked(true);
            editor->setViewRenderer(mode);
        }
        connect(action, &QAction::triggered, this, [this, mode, id, rendererKey] {
            settings.setValue(rendererKey, id);
            for (auto* document : mapWindows()) {
                document->editor->setViewRenderer(mode);
                if (auto* choice = document->findChild<QAction*>("renderer_" + id))
                    choice->setChecked(true);
            }
        });
        return action;
    };
    auto* automatic = addRenderer(uiText("自动选择"), "auto", ViewRenderer::Automatic);
    addRenderer("Vulkan", "vulkan", ViewRenderer::Vulkan);
#ifdef Q_OS_WIN
    addRenderer("Direct3D 11", "d3d11", ViewRenderer::Direct3D11);
#endif
    if (!renderers->checkedAction())
        automatic->trigger();
#endif
    auto* cache = extensions->addAction(uiText("缓存静态墙面（试验）"));
    cache->setObjectName("staticBrushCache");
    cache->setCheckable(true);
    cache->setChecked(settings.value("extensions/staticBrushCache", true).toBool());
    editor->setStaticBrushCacheEnabled(cache->isChecked());
    connect(cache, &QAction::toggled, this, [this](bool enabled) {
        editor->setStaticBrushCacheEnabled(enabled);
        settings.setValue("extensions/staticBrushCache", enabled);
    });
    editor->reportWalkRenderer = [this](const QString& message) { console.appendPlainText(message); };
    auto* bar = addToolBar(uiText("地图"));
    bar->setObjectName("mapFileBar");
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    bar->setIconSize({20, 20});
    auto fileButton = [&](QAction* a, QStyle::StandardPixmap icon) {
        a->setIcon(style()->standardIcon(icon));
        bar->addAction(a);
    };
    fileButton(newMap, QStyle::SP_FileIcon);
    fileButton(openMap, QStyle::SP_DialogOpenButton);
    fileButton(saveMap, QStyle::SP_DialogSaveButton);
    auto* repeat = file->addAction(uiText("再次导出 MAP 副本"));
    repeat->setObjectName("repeatMapExport");
    repeat->setShortcut(Qt::Key_F4);
    fileButton(repeat, QStyle::SP_DriveFDIcon);
    connect(repeat, &QAction::triggered, this, [this] { saveEditorCopy(true); });
    auto* messages = compileMessages = new QDockWidget(uiText("消息"), this);
    messages->setObjectName("editorMessages");
    auto* output = new QPlainTextEdit(messages);
    output->setReadOnly(true);
    // The dock outlives the console member and may still receive focus events during shutdown.
    console.document()->setParent(output);
    output->setDocument(console.document());
    bindProblemLog(*output);
    bindProblemLog(console);
    output->setLineWrapMode(QPlainTextEdit::NoWrap);
    output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    output->setPlaceholderText(console.placeholderText());
    messages->setWidget(output);
    addDockWidget(Qt::BottomDockWidgetArea, messages);
    resizeDocks({messages}, {height() / 5}, Qt::Vertical);
    messages->toggleViewAction()->setText(uiText("消息窗口"));
    messages->toggleViewAction()->setShortcut(QKeySequence("Alt+F3"));
    auto* exportLog = buildMenu->addAction(uiText("导出消息日志…"));
    exportLog->setObjectName("exportCompileMessages");
    exportLog->setShortcut(QKeySequence("Ctrl+Shift+P"));
    exportLog->setEnabled(!console.document()->isEmpty());
    connect(console.document(), &QTextDocument::contentsChanged, this, [this, exportLog] {
        exportLog->setEnabled(!console.document()->isEmpty());
    });
    connect(exportLog, &QAction::triggered, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, uiText("导出消息日志"), QDir(historyRoot).filePath("compile.log"),
                                                      uiText("日志 (*.log);;文本 (*.txt)"));
        if (path.isEmpty()) return;
        const auto ext = QFileInfo(path).suffix().toLower();
        if (ext != "log" && ext != "txt") {
            QMessageBox::warning(this, uiText("导出消息日志"), uiText("请选择 .log 或 .txt 文件。"));
            return;
        }
        flushLog();
        auto saved = historyLog::save(console, path);
        if (!saved) QMessageBox::warning(this, uiText("导出消息日志"), saved.error().message);
    });
    auto* windows = menuBar()->addMenu(uiText("窗口(&W)"));
    editor->installLayoutMenu(windows, settings, this);
    windows->addSeparator();
    auto* maps = windows->addMenu(uiText("已打开的地图"));
    maps->setObjectName("openMapWindows");
    connect(maps, &QMenu::aboutToShow, maps, [this, maps] { populateMapMenu(maps); });
    windows->addSeparator();
    windows->addAction(messages->toggleViewAction());
    windows->addAction(exportLog);
    editor->populateCommandBar(bar,windows,build);
    view->insertAction(loadWads, editor->findChild<QAction*>("barSoundRange"));
    bar->addSeparator();
    fileButton(undo,QStyle::SP_ArrowBack);
    fileButton(redo,QStyle::SP_ArrowForward);
    fileButton(home,QStyle::SP_DesktopIcon);
    auto* help = menuBar()->addMenu(uiText("帮助(&H)"));
    auto* checkUpdates = help->addAction(uiText("检查更新…"));
    checkUpdates->setObjectName("checkReleaseUpdates");
    enableReleaseUpdates(*this, *checkUpdates, qApp->property("gamsAutomaticUpdateChecks").toBool());
    auto* manual = help->addAction(uiText("GAMS 参考手册…"));
    manual->setObjectName("openReferenceManual");
    manual->setShortcut(QKeySequence::HelpContents);
    connect(manual, &QAction::triggered, this, [this] { showReferenceManual(this); });
    auto* tutor = help->addAction(uiText("制图助手"));
    tutor->setObjectName("openTutorPanel");
    connect(tutor, &QAction::triggered, editor, &MapEditor::showTutorPanel);
    auto* guide = help->addAction(uiText("实体百科…"));
    guide->setObjectName("openEntityGuide");
    connect(guide, &QAction::triggered, editor, &MapEditor::showEntityGuide);
    auto* lesson = help->addAction(uiText("互动跟练…"));
    lesson->setObjectName("openDoorLesson");
    connect(lesson, &QAction::triggered, editor, &MapEditor::showDoorLesson);
    auto* questions = help->addAction(mapAssistantIcon(), uiText("地图助手…"));
    questions->setObjectName("openQuestions");
    questions->setToolTip(uiText("地图助手"));
    questions->setStatusTip(questions->toolTip());
    connect(questions, &QAction::triggered, editor, &MapEditor::showQuestions);
    bar->addAction(questions);
    editor->lessonBuild = &lastEditorBuild;
    editor->compilerIssues = [this] { return lastEditorBuild.summary(studio.activeDraft()); };
    if (mapWorkspace) {
        const auto openSample = [this](const QString& file) -> Window* {
            auto result = mapWorkspace->open([=](Window& target) -> Result<bool> {
                if (file.isEmpty()) {
                    if (!target.studio.activeDraft()) return Error{"lesson.new", uiText("无法打开练习图。"), {}};
                    return true;
                }
                QFile sample(":/lessons/" + file);
                if (!sample.open(QIODevice::ReadOnly) || !target.untitled.isValid())
                    return Error{"lesson.open", uiText("无法打开练习图。"), {}};
                const auto path = target.untitled.filePath(file);
                if (!QFile::copy(":/lessons/workshop.wad", target.untitled.filePath("workshop.wad")))
                    return Error{"lesson.wad", uiText("无法打开练习图。"), {}};
                auto written = writeFile(path, sample.readAll());
                if (!written) return written.error();
                return target.loadMapFile(path, {});
            });
            if (!result) {
                QMessageBox::warning(this, uiText("互动跟练…"), result.error().message);
                return nullptr;
            }
            return result.value();
        };
        const auto practiceWindow = [this,openSample](LessonCourse course, bool room, bool inChat, bool beginner,
                                            bool tools = false, std::optional<int> demo = {}, unsigned examplePlan = 0) {
            const auto plan = !beginner && inChat && course == LessonCourse::FirstMap ? editor->currentRoomPlan() : 0u;
            const auto stages = !beginner && inChat && !room ? editor->remainingStages() : QList<LessonCourse>{};
            auto* page = openSample(tools ? QStringLiteral("tool-practice.map") :
                                    room ? QStringLiteral("door-walk.map") : lessonInfo(course).practice);
            if (!page) return false;
            auto* target = page->editor;
            // Saved layouts restore on the first event loop turn and can hide the assistant.
            if (demo && tools) {
                const auto* draft = page->studio.activeDraft();
                if (!draft) return false;
                QTimer::singleShot(0, target, [page, target, id = draft->documentId(),
                                               revision = draft->revision(), tool = *demo] {
                    const auto* current = page->studio.activeDraft();
                    if (!current || current->documentId() != id || current->revision() != revision ||
                        page->mapWorkspace->activeDocument() != page) return;
                    ToolPractice::demonstrate(*target, tool);
                });
            } else if (beginner) QTimer::singleShot(0, target, [target, tools, examplePlan] {
                if (tools) target->startToolPractice();
                else target->startBeginnerPractice(examplePlan);
            });
            else {
                target->frame();
                target->startPractice(course, room, inChat, plan, stages);
            }
            return true;
        };
        editor->openPractice = [practiceWindow](LessonCourse course, bool room, bool inChat) {
            practiceWindow(course, room, inChat, false);
        };
        auto* beginnerGuide = help->addAction(uiText("新手引导"));
        beginnerGuide->setObjectName("openBeginnerGuide");
        auto* panel = static_cast<AssistantQuestions*>(findChild<QDockWidget*>("assistantQuestions"));
        panel->setGuideAction(beginnerGuide);
        panel->openPointLinkPractice = [openSample] {
            auto* page = openSample("point-link.map");
            if (!page) return false;
            const auto* draft = page->studio.activeDraft();
            if (!draft) return false;
            QTimer::singleShot(0, page, [page,id=draft->documentId(),revision=draft->revision()] {
                const auto* current = page->studio.activeDraft();
                if (current && current->documentId()==id && current->revision()==revision &&
                    page->mapWorkspace->activeDocument()==page) page->editor->startPointLinkPractice();
            });
            return true;
        };
        panel->setExampleLauncher([practiceWindow](LessonCourse course, unsigned plan) {
            const bool door = course == LessonCourse::Door;
            return practiceWindow(course, door, true, !door, false, {}, plan);
        });
        panel->openToolDemo = [practiceWindow](int tool) {
            return practiceWindow(LessonCourse::FirstMap, false, true, true, true, tool);
        };
        panel->openInteriorDemo = [this](const QString& texture) -> QString {
            if (mapWorkspace->activeDocument() != this) return "请回到要查看的地图再演示。";
            const auto sample = InteriorTexture::practiceMap(*editor);
            if (!sample) return sample.error().message;
            const auto result = mapWorkspace->open([&](Window& target) -> Result<bool> {
                if (!target.untitled.isValid() ||
                    !QFile::copy(":/lessons/workshop.wad", target.untitled.filePath("workshop.wad")))
                    return Error{"interior.open", "无法创建内部面练习图。", {}};
                const auto path = target.untitled.filePath("interior-texture.map");
                const auto written = writeFile(path, sample.value());
                if (!written) return written.error();
                return target.loadMapFile(path, {});
            });
            if (!result) return result.error().message;
            auto* target = result.value()->editor;
            InteriorTexture::demonstrate(*target, texture);
            return "已打开独立练习图。原图保持不变。";
        };
        panel->openMountainDemo = [this]() -> QString {
            if (mapWorkspace->activeDocument() != this) return "请回到要查看的地图再演示。";
            const auto plan = MountainDemo::prepare(*editor);
            if (!plan) return plan.error().message;
            const auto result = mapWorkspace->open([&](Window& target) -> Result<bool> {
                if (!target.untitled.isValid() ||
                    !QFile::copy(":/lessons/workshop.wad", target.untitled.filePath("workshop.wad")))
                    return Error{"mountain.open", "无法创建山体练习副本。", {}};
                const auto path = target.untitled.filePath("mountain-join.map");
                const auto written = writeFile(path, plan.value().practiceMap);
                if (!written) return written.error();
                return target.loadMapFile(path, {});
            });
            if (!result) return result.error().message;
            auto* target = result.value()->editor;
            QTimer::singleShot(0, target, [target, join = plan.value()] {
                MountainDemo::start(*target, join);
            });
            return plan.value().example ? "已新开内置横纵山体练习图。原图保持不变。"
                                        : "已把两座山体复制到新练习图。连接只在副本中演示。";
        };
        connect(beginnerGuide, &QAction::triggered, this, [editor = editor, panel, practiceWindow] {
            editor->showQuestions();
            panel->offerBeginnerGuide([practiceWindow](bool tools) {
                return practiceWindow(LessonCourse::FirstMap, false, true, true, tools);
            });
        });
        auto* current = findChild<QAction*>("questionCoursePractice");
        current->setVisible(true);
        connect(current, &QAction::triggered, editor, &MapEditor::openLessonPractice);
        auto* practice = findChild<QAction*>("questionPractice");
        practice->setVisible(true);
        connect(practice, &QAction::triggered, editor, [this] {
            editor->openPractice(LessonCourse::Door, true, true);
        });
    }
    auto* systemInfo = help->addAction(uiText("系统信息…"));
    systemInfo->setObjectName("openSystemInfo");
    connect(systemInfo, &QAction::triggered, this, [this] { diagnostics::showSystemInfo(this); });
    auto* feedback = help->addAction(uiText("反馈…"));
    feedback->setObjectName("openFeedback");
    connect(feedback, &QAction::triggered, this, [this] { showFeedback(this); });
    for (const auto& [name, address] : {std::pair{"The303", "https://www.the303.org/"},
                                       std::pair{"TWHL", "https://twhl.info/"}}) {
        auto* website = help->addAction(name);
        connect(website, &QAction::triggered, this, [this, url = QUrl(address)] {
            if (!QDesktopServices::openUrl(url))
                statusBar()->showMessage(url.toString(), 10000);
        });
    }
    auto* statistics = help->addAction(uiText("操作统计…"));
    statistics->setObjectName("operationStatistics");
    connect(statistics, &QAction::triggered, this, &Window::showOperationStatistics);
    editor->operationCompleted = [this](const QString& kind) { recordOperation(kind); };
    studio.copySaved = [this] { recordOperation("export"); };
    const auto paths = activeGameFgds(settings);
    if (!paths.isEmpty() || !toolResources.fgds.isEmpty()) studio.importFgds(paths, toolResources.fgds);
    editor->restoreConfiguration(settings);
    editor->previewChanged = [this, undo, redo, erase, clearance] {
        const bool editing = !editor->walkingPosition();
        for (auto* action : {undo, redo, erase, clearance}) action->setEnabled(editing);
    };
    editor->previewChanged();
    QTimer::singleShot(0, editor, [this] { editor->frame(); });
}
void Window::finishMapSave(const PendingMapCopy& saved, MapSaveMode saveMode, const QString& path, bool refresh) {
#ifdef GAMS_QA_TRACE
    if (auto* log = QaTrace::forWidget(this)) log->action("save_complete",int(saveMode));
#endif
    if (saveMode==MapSaveMode::FirstSave) {
        studio.adoptSavedMap();
        rememberRecentMap(studio.openedPath());
        refreshEditorRoots();
    }
    if (refresh || saveMode!=MapSaveMode::Copy) studio.refreshDraft();
    else {
        updateMapWindowTitle();
        editor->refresh();
    }
    recordOperation("export");
    QStringList backups;
    if (!saved.mapBackup().isEmpty()) backups << QDir::toNativeSeparators(saved.mapBackup());
    if (!saved.wadBackup().isEmpty()) backups << QDir::toNativeSeparators(saved.wadBackup());
    auto message = uiText("已保存 ") + QDir::toNativeSeparators(path);
    if (!backups.isEmpty()) message += uiText(" · 备份 %1").arg(backups.join(" · "));
    const auto warning = maintainBackups(saved);
    if (!warning.isEmpty()) message = warning+" · "+message;
    statusBar()->showMessage(message);
}

bool Window::saveEditorCopy(bool repeat, bool shortcut, bool saveAs) {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,saveAs ? "save_as" : repeat ? "save_copy" : "save_map");
    trace.result = "not_saved";
#endif
    auto* draft = studio.activeDraft();
    if (!draft)
        return false;
    const auto doc = draft->documentId();
    const auto revision = draft->revision();
    const bool moving = shortcut && editor->hasPendingEdit();
    if (findChild<QFutureWatcherBase*>("writingMovedMap")) {
        statusBar()->showMessage(uiText("正在保存上一份地图。"));
        return false;
    }
    const auto current = studio.openedPath();
    auto start = QFileInfo(current).dir().absolutePath() == untitled.path() ? project.root
                                                                            : QFileInfo(current).absolutePath();
    if (QFileInfo(current).absolutePath() == untitled.path()) {
        const auto dir = gamePath(settings.value("editor/game/resources").toMap(), "mapDir");
        if (QFileInfo(dir).isDir()) start = dir;
    }
    if (studio.isImported()) start = QFileInfo(current).dir().filePath(QFileInfo(current).completeBaseName() + "-goldsrc.map");
    const auto source = QFileInfo(draft->sourcePath());
    const bool chooseFile = saveAs || studio.isImported() || source.absolutePath()==untitled.path() ||
                            source.suffix().compare("map",Qt::CaseInsensitive)!=0 ||
                            gameTree(source.canonicalPath()) || source.isSymLink() ||
                            (source.exists() && !source.isWritable());
    const auto saveMode = repeat ? MapSaveMode::Copy :
                      chooseFile ? MapSaveMode::FirstSave : MapSaveMode::Current;
    QString name = saveMode==MapSaveMode::Current ? draft->sourcePath() : QString{};
    if (repeat && !draft->lastCopy().isEmpty()) {
        const QFileInfo previous(draft->lastCopy());
        auto base = previous.completeBaseName();
        base.remove(QRegularExpression("-export-[0-9]+$"));
        for (int i = 1; i <= 10000; ++i) {
            const auto candidate = previous.dir().filePath(QString("%1-export-%2.map").arg(base).arg(i));
            if (!QFileInfo::exists(candidate)) {
                name = candidate;
                break;
            }
        }
    }
    if (name.isEmpty())
        name = QFileDialog::getSaveFileName(this, uiText("地图另存为新文件"), start, "GoldSrc MAP (*.map)", nullptr,
                                            QFileDialog::DontConfirmOverwrite);
    if (name.isEmpty())
        return false;
    if (!name.endsWith(".map", Qt::CaseInsensitive))
        name += ".map";
    // The native file chooser can run an event loop. Never save a new
    // document (or the unchanged original after a cancelled move).
    draft = studio.activeDraft();
    if (!draft || draft->documentId()!=doc) return false;
    if (moving) {
        if (!editor->hasPendingEdit() && draft->revision()==revision) {
            statusBar()->showMessage(uiText("移动未完成，未保存。"));
            return false;
        }
        statusBar()->showMessage(uiText("正在保存移动后的地图…"));
        editor->saveSelectionSnapshot([this,name,doc,saveMode](std::shared_ptr<MapDraft> snapshot) {
            if (!snapshot || doc!=snapshot->documentId()) {
                statusBar()->showMessage(uiText("操作已取消或未通过检查，未保存。"));
                return;
            }
            using Saved = Result<std::shared_ptr<PendingMapCopy>>;
            auto* work = new QFutureWatcher<Saved>(this);
            work->setObjectName("writingMovedMap");
            connect(work,&QFutureWatcherBase::finished,this,[this,work,doc,name,saveMode,snapshot,previous=snapshot->lastCopy()] {
                work->deleteLater();
                auto saved = work->result();
                auto* active = studio.activeDraft();
                if (!active || active->documentId()!=doc) return;
                if (!saved && (saved.error().code=="copy.wad_exists" || saved.error().code=="copy.wad_name")) {
                    saved = studio.prepareMapCopy(*snapshot,snapshot->revision(),name,saveMode);
                    active = studio.activeDraft();
                    if (!active || active->documentId()!=doc) return;
                    if (saved) {
                        auto ok = saved.value()->publish(*snapshot,{},studio.backupOnSave);
                        if (!ok) saved = ok.error();
                    } else if (saved.error().code=="copy.cancelled") {
                        statusBar()->showMessage(uiText("已取消保存。"));
                        return;
                    }
                }
                if (!saved) {
#ifdef GAMS_QA_TRACE
                    if (auto* log = QaTrace::forWidget(this)) log->error(saved.error().code);
#endif
                    statusBar()->showMessage(uiText("保存失败。"));
                    if (saved.error().code=="copy.conflict" && saveMode!=MapSaveMode::Current && !editor->hasPendingEdit())
                        studio.reviewMapCopy(name);
                    else QMessageBox::warning(this,uiText("保存地图"),saved.error().code=="copy.conflict"
                        ? uiText("原地图已在外部修改，未覆盖。请另存为新文件或重新打开地图。") : saved.error().message);
                    return;
                }
                // A different export may have completed via the review UI.
                // Never replace its more recent save marker with this one.
                const auto before = active->revision();
                if ((saveMode!=MapSaveMode::Copy || active->lastCopy()==previous) &&
                    saved.value()->recordPublication(*active))
                    finishMapSave(*saved.value(),saveMode,name,active->revision()!=before);
            });
            work->setFuture(QtConcurrent::run([snapshot=std::move(snapshot),name,saveMode,backup=studio.backupOnSave]() -> Saved {
                auto copy = PendingMapCopy::prepare(*snapshot,snapshot->revision(),name,{},saveMode);
                if (!copy) return copy.error();
                auto ok = copy.value()->publish(*snapshot,{},backup);
                if (!ok) return ok.error();
                return copy.value();
            }));
        });
#ifdef GAMS_QA_TRACE
        trace.result = "pending";
#endif
        return true;
    }
    auto copy = studio.prepareMapCopy(*draft, draft->revision(), name,saveMode);
    if (!copy) {
        if (copy.error().code=="copy.cancelled") return false;
#ifdef GAMS_QA_TRACE
        if (trace.session) trace.session->error(copy.error().code);
#endif
        QMessageBox::warning(this, uiText("保存地图"), copy.error().message);
        return false;
    }
    const auto before = draft->revision();
    auto published = copy.value()->publish(*draft, {}, studio.backupOnSave);
    if (!published) {
#ifdef GAMS_QA_TRACE
        if (trace.session) trace.session->error(published.error().code);
#endif
        if (published.error().code == "copy.conflict" && saveMode!=MapSaveMode::Current)
            return studio.reviewMapCopy(name);
        QMessageBox::warning(this,uiText("保存地图"),published.error().code=="copy.conflict"
            ? uiText("原地图已在外部修改，未覆盖。请另存为新文件或重新打开地图。") : published.error().message);
        return false;
    }
    finishMapSave(*copy.value(),saveMode,name,draft->revision()!=before);
#ifdef GAMS_QA_TRACE
    trace.result = "saved";
#endif
    return true;
}
QPair<QString, QString> Window::editorBuildModes() const {
    const auto currentVis = settings.value("editor/build/includeVis", true).toBool()
                                ? visQuality.currentData().toString() : QStringLiteral("off");
    const auto currentRad = settings.value("editor/build/includeRad", true).toBool()
                                ? (extraRad.isChecked() ? "extra" : "normal") : "off";
    return {currentVis, currentRad};
}
void Window::configureEditorBuild() {
    const auto [currentVis, currentRad] = editorBuildModes();
    reviewEditorBuild(CompileAction::SaveOptions, currentVis, currentRad);
}
bool Window::reviewEditorBuild(CompileAction action, const QString& visMode, const QString& radMode,
                             const QString& historicalProfile, std::optional<GamePlaytest>* playtest,
                             bool* terrainLayers) {
    auto prepare = [this, action, playtest](bool testRequested) {
        if (action != CompileAction::StartBuild) return true;
        const auto ready = [this] {
            if (!settings.value("editor/game/enabled", true).toBool()) return false;
            if (!toolDir.text().trimmed().isEmpty() || !stagePaths("editor/compiler/programs").isEmpty()) return true;
            const auto architecture = ToolArchitecture(settings.value("editor/compiler/architecture").toInt());
            if (!bundledCompilerDirectory(Family(family.currentIndex()), architecture).isEmpty()) return true;
            for (const auto& backend : selectedStageBackends())
                if (!backend.directory.trimmed().isEmpty() || !bundledCompilerDirectory(backend.family).isEmpty()) return true;
            return false;
        };
        if (!ready()) showConfiguration(true);
        if (!ready()) return false;
        if (playtest && testRequested) {
            auto target = GamePlaytest::configured(settings.value("editor/game/resources").toMap());
            if (!target) {
                showConfiguration(false, "playtest");
                target = GamePlaytest::configured(settings.value("editor/game/resources").toMap());
                if (!target) {
                    QMessageBox::information(this, uiText("编译成功后启动游戏测试"), target.error().message);
                    return false;
                }
            }
            *playtest = target.value();
        }
        return true;
    };
    auto parameterFamilies = [this] {
        QMap<Stage, Family> stages;
        const auto overrides = selectedStageBackends();
        for (int i = 0; i < stageNames.size(); ++i) {
            const auto stage = Stage(i);
            const auto backend = overrides.constFind(stage);
            const auto selected = backend == overrides.cend() ? Family(family.currentIndex()) : backend->family;
            if (selected == Family::UnifiedHLTools || selected == Family::SDHLT) stages.insert(stage, selected);
        }
        return stages;
    };
    auto terrainLayersSupported = [this] {
        const auto overrides = selectedStageBackends();
        for (const auto stage : {Stage::CSG,Stage::BSP}) {
            const auto backend = overrides.constFind(stage);
            if ((backend == overrides.cend() ? Family(family.currentIndex()) : backend->family) != Family::VHLT)
                return false;
        }
        return true;
    };
    const auto* draft = studio.activeDraft();
    const bool offerTerrainLayers = terrainLayers && draft && terrainLayersSupported() &&
        isGeneratedTerrainBrush(draft->document().originalBytes());
    CompileOptions dialog(settings, visMode, radMode, this, historicalProfile, action, seedDir.text(), prepare,
                          [this] { showConfiguration(true); }, parameterFamilies, offerTerrainLayers,
                          [this] { editTextureLight({}); }, [this] { return editorRadPath(); });
    if (action == CompileAction::StartBuild)
        if (auto* dock = findChild<QDockWidget*>("assistantQuestions"))
            static_cast<AssistantQuestions*>(dock)->guideBuild(dialog);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    if (terrainLayers) *terrainLayers = dialog.useTerrainLayers() && terrainLayersSupported();
    seedDir.setText(dialog.seedDirectory());
    const auto vis = dialog.visMode(), rad = dialog.radMode();
    settings.setValue("editor/build/includeVis", vis != "off");
    settings.setValue("editor/build/includeRad", rad != "off");
    if (vis != "off")
        visQuality.setCurrentIndex(visQuality.findData(vis));
    if (rad != "off")
        extraRad.setChecked(rad == "extra");
    if (action == CompileAction::SaveOptions)
        statusBar()->showMessage(uiText("已保存 F9 编译选项"));
    return true;
}
void Window::buildEditor() {
    if (busy_ || !studio.activeDraft())
        return;
    const auto [currentVis, currentRad] = editorBuildModes();
    std::optional<GamePlaytest> playtest;
    bool terrainLayers = false;
    if (!reviewEditorBuild(CompileAction::StartBuild, currentVis, currentRad, {}, &playtest, &terrainLayers))
        return;
    auto* d = studio.activeDraft();
    const bool blank = QFileInfo(d->sourcePath()).absolutePath() == untitled.path();
    bool bound = !project.root.isEmpty() &&
                 (QFileInfo(project.map) == QFileInfo(d->sourcePath()) || (blank && project.map.isEmpty()));
    if (!bound && blank && d->lastCopy().isEmpty() && !saveEditorCopy())
        return;
    BuildRequest request;
    if (bound)
        request.project = project;
    else
        request.project.root = QFileInfo(blank ? d->lastCopy() : studio.openedPath()).absolutePath();
    request.project.map = d->sourcePath();
    const auto lightPath = editorRadPath();
    if (QFileInfo(lightPath).isFile()) request.project.rad = lightPath;
    request.project.assetRoots = editorAssetRoots;
    request.project.wads = editorWads;
    request.draft = BuildMapRevision::capture(*d);
    if (settings.value("editor/build/visibleOnly", false).toBool()) {
        editor->refresh();
        auto visible = editor->visibleCompileMap();
        if (!visible) {
            QMessageBox::warning(this, uiText("仅编译可见对象"), visible.error().message);
            return;
        }
        request.draft->unfilteredMapHash = request.draft->map.sha256();
        request.draft->map = visible.value();
    }
    if (terrainLayers) {
        const auto layered = terrainLayersForCompile(request.draft->map);
        if (!layered) {
            QMessageBox::warning(this, uiText("生成的地形分层编译（VHLT）"), layered.error().message);
            return;
        }
        if (layered.value().sha256() != request.draft->map.sha256()) {
            request.draft->preTerrainLayerMapHash = request.draft->map.sha256();
            request.draft->map = layered.value();
        }
    }
    applyEditorStages(request);
    const auto [vis, rad] = editorBuildModes();
    const auto profile = CompileOptions::selectedProfileName(settings, vis, rad);
    request.editorProfile = profile.isEmpty() ? QStringLiteral("自定义") : profile;
    startBuild(std::move(request), playtest);
    compileMessages->show();
    compileMessages->raise();
}
void Window::applyEditorStages(BuildRequest& request) const {
    const auto csgMode = settings.value("editor/build/csgMode", "normal").toString();
    request.includeCsg = csgMode != "off";
    request.includeBsp = settings.value("editor/build/bspMode", "normal").toString() != "off";
    request.options.onlyEntities = csgMode == "entities";
    request.lightFirst = settings.value("editor/build/lightFirst", false).toBool();
    const auto [vis, rad] = editorBuildModes();
    request.includeVis = vis != "off";
    request.includeRad = rad != "off";
}
} // namespace gams
