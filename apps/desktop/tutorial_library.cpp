#include "tutorial_library.h"
#include "user_preferences.h"
#include "tutorial_download.h"
#include "ui_language.h"
#include "services/tutorials/reading.h"

#include <QComboBox>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QPointer>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QScrollBar>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
namespace {
using tutorials::catalog;
const QHash<QString, QJsonObject>& lessonsByUrl() {
    static const auto lessons = [] {
        QHash<QString, QJsonObject> index;
        for (const auto entry : catalog()["articles"].toArray()) {
            const auto lesson = entry.toObject();
            index.insert(lesson["url"].toString(), lesson);
        }
        return index;
    }();
    return lessons;
}
const QStringList codes{"zh-CN", "en", "ja", "ko", "ru"};
const QStringList names{"简体中文", "English", "日本語", "한국어", "Русский"};
QSettings preferences() {
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
}
QString preferredLanguage() {
    const auto code = preferences().value("tutorials/language", uiLanguage()).toString();
    return codes.contains(code) ? code : codes.first();
}
QString label(const QString& code, const QString& key) {
    return catalog()["labels"].toObject()[code].toObject()[key].toString();
}
QByteArray verifiedPack(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != catalog()["packBytes"].toInteger()) return {};
    const auto bytes = file.readAll();
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() !=
        catalog()["packSha256"].toString().toLatin1()) return {};
    return bytes;
}
QString normalized(QString text) {
    return text.normalized(QString::NormalizationForm_KC).simplified().toCaseFolded();
}
QJsonArray translation(const QJsonObject& article, const QString& code) {
    return article["text"].toObject()[code].toArray();
}
QString searchable(const QJsonObject& article) {
    QStringList fields{article["title"].toString(), article["site"].toString(), article["keywords"].toString()};
    for (const auto& code : codes) {
        fields.append(article["names"].toObject()[code].toString());
        fields.append(article["note"].toObject()[code].toString());
        for (const auto value : translation(article, code)) fields.append(value.toString());
    }
    return normalized(fields.join(' '));
}
} // namespace

QString TutorialLibrary::answer(const QString& question, const TutorialMapContext& map) {
    const auto code = preferredLanguage();
    const bool planning = tutorials::planningQuestion(question);
    auto readings = tutorials::study(question, code, map.selectedClass);
    if (readings.isEmpty()) return {};
    QStringList sections;
    if (map.entities >= 0) {
        QString observed = label(code, "draftFacts").arg(map.name).arg(map.entities).arg(map.brushes);
        if (!map.selectedClass.isEmpty()) observed += "\n" + label(code, "selectedClass").arg(map.selectedClass);
        if (!map.target.isEmpty() && !map.target.startsWith('!') &&
            std::any_of(readings.cbegin(), readings.cend(), [](const auto& r) {
                return r.id == "door" || r.id == "sequence" || r.id == "interlock";
            }))
            observed += "\n" + label(code, "targetMatches").arg(map.target).arg(map.targetMatches);
        sections.append(observed);
    }
    if (planning && map.brushes == 0)
        sections.append(label(code, "blockout"));
    if (planning) {
        QStringList actions, checks, sources;
        const auto stage = [](const tutorials::Reading& r) {
            if (r.id == "compile" || r.id == "leak" || r.id == "errors") return 2;
            if (r.id == "visibility" || r.id == "hint" || r.id == "relight" ||
                r.id == "rspeeds" || r.id == "playtest") return 3;
            return r.site == "THE303" ? 1 : 0;
        };
        std::stable_sort(readings.begin(), readings.end(), [&](const auto& a, const auto& b) {
            return stage(a) < stage(b);
        });
        for (const auto& r : readings) {
            // Guides end with their own verification step. Short topic notes are indivisible.
            auto steps = r.steps;
            if (steps.size() > 1) checks.append(r.title + " — " + steps.takeLast());
            actions.append(QString::number(actions.size()+1) + ". " + steps.join(' '));
            const auto locator = label(code, r.fromLocalArticle ? "readParagraph" : "indexParagraph").arg(r.paragraph);
            sources.append(r.site + " · " + r.sourceTitle + " · " + locator + "\n" + r.url);
        }
        sections.append(label(code, "planActions") + "\n" + actions.join('\n'));
        if (!checks.isEmpty()) sections.append(label(code, "planChecks") + "\n" + checks.join('\n'));
        sections.append(label(code, "planSources") + "\n" + sources.join('\n'));
        return sections.join("\n\n");
    }
    for (const auto& r : readings) {
        QStringList lines{r.title};
        for (qsizetype i = 0; i < r.steps.size(); ++i)
            lines.append(QString::number(i+1) + ". " + r.steps[i]);
        const auto locator = label(code, r.fromLocalArticle ? "readParagraph" : "indexParagraph").arg(r.paragraph);
        lines.append(r.site + " · " + r.sourceTitle + " · " + locator);
        lines.append(r.url);
        sections.append(lines.join('\n'));
    }
    return sections.join("\n\n");
}

TutorialLibrary::TutorialLibrary(QWidget* parent, const QString& dataDirectory) : QDialog(parent) {
    const QDir root(dataDirectory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                                            : dataDirectory);
    artPath_ = root.filePath("tutorials/goldsrc-hd-v1.gamsart");
    const auto defaultPack = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
                                 .filePath("GAMS/tutorial-pages/v1/tutorial-pages.json");
    if (dataDirectory.isEmpty()) {
        if (!pages_.open(preferences().value("tutorials/pagesFile").toString()))
            pages_.open(defaultPack);
    } else {
        pages_.open(root.filePath("tutorial-pages.json"));
    }
    setObjectName("tutorialLibrary");
    resize(900, 600);
    auto* outer = new QVBoxLayout(this);
    auto* controls = new QHBoxLayout;
    section_ = new QComboBox;
    section_->setObjectName("tutorialSection");
    section_->addItems({"", ""});
    language_ = new QComboBox;
    language_->setObjectName("tutorialLanguage");
    language_->addItems(names);
    language_->setCurrentIndex(int(codes.indexOf(preferredLanguage())));
    controls->addWidget(section_, 1);
    controls->addWidget(language_);
    original_ = new QCheckBox;
    original_->setObjectName("tutorialOriginal");
    userPreferences::remember(*original_, "tutorials/showOriginal");
    userPreferences::remember(*section_, "tutorials/section");
    controls->addWidget(original_);
    connect(original_, &QCheckBox::toggled, this, [this] { showArticle(); });
    outer->addLayout(controls);
    query_ = new QLineEdit;
    query_->setObjectName("tutorialSearch");
    query_->setClearButtonEnabled(true);
    outer->addWidget(query_);
    auto* split = new QSplitter;
    results_ = new QListWidget;
    results_->setObjectName("tutorialResults");
    reader_ = new TutorialBrowser(pages_);
    reader_->setObjectName("tutorialReader");
    reader_->setOpenExternalLinks(false);
    reader_->setOpenLinks(false);
    connect(reader_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme() == "gams-asset") {
            viewImage(QPixmap::fromImage(pages_.illustration(url)));
            return;
        }
        const auto references = catalog()["references"].toArray();
        if (url.scheme() == "https" && std::any_of(references.cbegin(),
                references.cend(), [&](const auto entry) {
                    return QUrl(entry.toObject()["url"].toString()) == url;
                }))
            QDesktopServices::openUrl(url);
    });
    split->addWidget(results_);
    split->addWidget(reader_);
    split->setSizes({260, 620});
    outer->addWidget(split, 1);
    auto* footer = new QHBoxLayout;
    install_ = new QPushButton;
    install_->setObjectName("tutorialInstall");
    zoom_ = new QPushButton;
    zoom_->setObjectName("tutorialZoom");
    footer->addWidget(install_);
    openPages_ = new QPushButton;
    openPages_->setObjectName("tutorialOpenPages");
    footer->addWidget(openPages_);
    download_ = new QPushButton;
    download_->setObjectName("tutorialDownload");
    footer->addWidget(download_);
    connect(download_, &QPushButton::clicked, this, [this, dataDirectory] {
        const auto root = dataDirectory.isEmpty()
            ? QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath("GAMS/tutorial-packages")
            : QDir(dataDirectory).filePath("tutorial-packages");
        const auto code = codes[language_->currentIndex()];
        const auto path = downloadTutorialPackage(this, root, catalog()["labels"].toObject()[code].toObject(),
                                                   catalog()["download"].toObject());
        if (!path.isEmpty() && pages_.open(path)) {
            if (dataDirectory.isEmpty()) preferences().setValue("tutorials/pagesFile", path);
            refresh();
        }
    });
    connect(openPages_, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, openPages_->text(), {}, "tutorial-pages.json (*.json)");
        if (path.isEmpty()) return;
        if (pages_.open(path)) {
            preferences().setValue("tutorials/pagesFile", path);
            refresh();
        } else {
            QMessageBox::warning(this, windowTitle(), label(codes[language_->currentIndex()], "invalidPages"));
        }
    });
    footer->addStretch();
    footer->addWidget(zoom_);
    outer->addLayout(footer);
    connect(install_, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, install_->text(), {}, "GAMS (*.gamsart)");
        if (!path.isEmpty() && !installArt(path))
            QMessageBox::warning(this, windowTitle(), label(codes[language_->currentIndex()], "invalid"));
    });
    connect(zoom_, &QPushButton::clicked, this, [this] { viewImage(currentImage_); });
    connect(language_, &QComboBox::currentIndexChanged, this, [this](int index) {
        preferences().setValue("tutorials/language", codes[index]);
        refresh();
    });
    connect(query_, &QLineEdit::textChanged, this, [this] { refresh(); });
    connect(section_, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(results_, &QListWidget::currentRowChanged, this, [this] { showArticle(); });
    readInstalledArt();
    refresh();
    query_->setFocus();
}

void TutorialLibrary::viewImage(const QPixmap& picture) {
    if (picture.isNull() || !results_->currentItem()) return;
    QDialog viewer(this);
    viewer.setWindowTitle(results_->currentItem()->text());
    auto* layout = new QVBoxLayout(&viewer);
    auto* scroll = new QScrollArea;
    auto* image = new QLabel;
    image->setPixmap(picture);
    image->resize(picture.size());
    scroll->setWidget(image);
    layout->addWidget(scroll);
    viewer.resize(size());
    viewer.exec();
}

void TutorialLibrary::readInstalledArt() {
    art_ = QJsonDocument::fromJson(verifiedPack(artPath_)).object()["images"].toObject();
}
bool TutorialLibrary::installArt(const QString& file) {
    const auto bytes = verifiedPack(file);
    if (bytes.isEmpty()) return false;
    const auto& dest = artPath_;
    if (!QDir().mkpath(QFileInfo(dest).absolutePath())) return false;
    QSaveFile output(dest);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) return false;
    art_ = QJsonDocument::fromJson(bytes).object()["images"].toObject();
    refresh();
    return !art_.isEmpty();
}
void TutorialLibrary::refresh() {
    const auto code = codes[language_->currentIndex()];
    setWindowTitle(label(code, "library"));
    {
        QSignalBlocker block(section_);
        section_->setItemText(0, label(code, "lessons"));
        section_->setItemText(1, label(code, "references"));
    }
    language_->setAccessibleName(label(code, "language"));
    query_->setPlaceholderText(label(code, "search"));
    install_->setText(label(code, art_.isEmpty() ? "install" : "installed"));
    install_->setEnabled(art_.isEmpty());
    zoom_->setText(label(code, "zoom"));
    openPages_->setText(label(code, "openPages"));
    download_->setText(label(code, "download"));
    original_->setText(label(code, "viewOriginal"));
    const bool reference = section_->currentIndex() == 0;
    const auto rows = catalog()[reference ? "references" : "articles"].toArray();
    const auto terms = normalized(query_->text()).split(' ', Qt::SkipEmptyParts);
    const auto previous = results_->currentItem() ? results_->currentItem()->data(Qt::UserRole).toString() : QString();
    {
        QSignalBlocker block(results_);
        results_->clear();
        int selection = 0;
        for (const auto value : rows) {
            auto article = value.toObject();
            if (reference) {
                const auto lesson = lessonsByUrl().constFind(article["url"].toString());
                if (lesson != lessonsByUrl().constEnd()) {
                    article["text"] = lesson.value()["text"];
                    article["id"] = lesson.value()["id"];
                    article["keywords"] = lesson.value()["keywords"];
                }
            }
            auto haystack = searchable(article);
            if (!terms.isEmpty()) {
                const auto url = article["url"].toString();
                const auto body = pages_.body(url);
                haystack += ' ' + normalized(body.isEmpty() ? tutorials::originalParagraphs(url).join(' ') : body);
                if (pages_.translated(url, code)) haystack += ' ' + normalized(pages_.body(url, code));
            }
            if (!std::all_of(terms.cbegin(), terms.cend(), [&](const QString& term) { return haystack.contains(term); }))
                continue;
            const auto fields = translation(article, code);
            const auto title = fields.isEmpty() ? article["names"].toObject()[code].toString(article["title"].toString())
                                                : fields.first().toString();
            auto* item = new QListWidgetItem(title, results_);
            item->setData(Qt::UserRole, article["url"].toString());
            item->setData(Qt::UserRole + 1, article);
            item->setToolTip(article["site"].toString() + " · " + title);
            if (article["url"].toString() == previous) selection = results_->count() - 1;
        }
        if (results_->count()) results_->setCurrentRow(selection);
    }
    showArticle();
}
void TutorialLibrary::showArticle() {
    const auto code = codes[language_->currentIndex()];
    // Release the previous page's decoded screenshots when the selection changes.
    QPointer<QTextDocument> old = reader_->document();
    auto* document = new QTextDocument(reader_);
    document->setDefaultFont(reader_->font());
    reader_->setDocument(document);
    if (old && old->parent() == reader_) delete old.data();
    currentImage_ = {};
    zoom_->hide();
    const auto* item = results_->currentItem();
    if (!item) {
        original_->setEnabled(false);
        reader_->setPlainText(label(code, "empty"));
        return;
    }
    const auto article = item->data(Qt::UserRole + 1).toJsonObject();
    const auto sourceUrl = article["url"].toString();
    original_->setEnabled(pages_.translated(sourceUrl, code));
    const auto language = original_->isChecked() ? QString{} : code;
    const auto literal = [](const QString& s) { return s.toHtmlEscaped(); };
    const auto fields = translation(article, code);
    QString html = "<h2>" + literal(fields.isEmpty() ? item->text() : fields.first().toString()) + "</h2>";
    if (fields.isEmpty()) {
        html += "<p><b>" + literal(label(code, "referenceNote")) + "</b></p><p>" +
                literal(article["note"].toObject()[code].toString()) + "</p>";
    } else {
        html += "<ol>";
        for (qsizetype i = 1; i < fields.size(); ++i)
            html += "<li><p>" + literal(fields[i].toString()) + "</p></li>";
        html += "</ol>";
        const auto encoded = art_.value(article["id"].toString()).toString().toLatin1();
        if (!encoded.isEmpty() && currentImage_.loadFromData(QByteArray::fromBase64(encoded), "PNG")) {
            reader_->document()->addResource(QTextDocument::ImageResource, QUrl("gams:diagram"), currentImage_);
            html += "<p><img width='420' height='236' src='gams:diagram'></p>";
            zoom_->show();
        }
    }
    const auto url = literal(article["url"].toString());
    html += "<p>" + literal(label(code, "source")) + " · " + literal(article["site"].toString()) +
            " · <a href=\"" + url + "\">" + literal(article["title"].toString()) + "</a></p>";
    reader_->setHtml(html);
    QTextCursor cursor(reader_->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock();
    const auto heading = pages_.translated(sourceUrl, language)
        ? (pages_.reviewed(sourceUrl, language) ? "reviewedBody" : "machineBody") : "originalBody";
    cursor.insertHtml("<h3>" + literal(label(code, heading)) + "</h3>");
    cursor.insertBlock();
    if (!pages_.append(cursor, sourceUrl, label(code, "missingFigure"), language)) {
        const auto paragraphs = tutorials::originalParagraphs(article["url"].toString());
        if (paragraphs.isEmpty()) cursor.insertText(label(code, "noBody"));
        else cursor.insertText(paragraphs.join("\n\n"));
    }
    reader_->verticalScrollBar()->setValue(0);
}
} // namespace gams
