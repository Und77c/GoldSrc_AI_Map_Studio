#include "tutorial_pages.h"
#include "services/tutorials/reading.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextImageFormat>

namespace gams {
bool TutorialPages::open(const QString& path) {
    if (path.isEmpty()) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) return false;
    const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
    const auto pages = manifest["pages"].toObject();
    if (manifest["version"].toInt() != 1 || !manifest["images"].isObject() || pages.isEmpty()) return false;
    QJsonObject known;
    for (const auto ref : tutorials::catalog()["references"].toArray()) {
        const auto url = ref.toObject()["url"].toString();
        const auto record = pages[url].toObject();
        const auto format = record["format"].toString();
        if ((format == "markdown" || format == "html") && !record["body"].toString().trimmed().isEmpty())
            known.insert(url, record);
    }
    if (known.isEmpty()) return false;
    pages_ = known;
    images_ = manifest["images"].toObject();
    translations_ = {};
    reviewed_ = {};
    for (const auto* language : {"zh-CN", "ja", "ko", "ru"}) {
        QFile translation(QFileInfo(file).absoluteDir().filePath(QString("translations/%1.json").arg(language)));
        if (!translation.open(QIODevice::ReadOnly) || translation.size() > 32*1024*1024) continue;
        const auto data = QJsonDocument::fromJson(translation.readAll()).object();
        if (data["language"].toString() != language) continue;
        const auto articles = data["articles"].toObject();
        const auto hashes = data["sources"].toObject();
        QJsonObject valid;
        for (auto it = articles.begin(); it != articles.end(); ++it) {
            const auto original = pages_.value(it.key()).toObject()["body"].toString();
            if (!original.isEmpty() && !it.value().toString().isEmpty() &&
                hashes[it.key()].toString().toLatin1() == QCryptographicHash::hash(original.toUtf8(), QCryptographicHash::Sha256).toHex())
                valid.insert(it.key(), it.value());
        }
        translations_.insert(language, valid);
        reviewed_.insert(language, data["reviewed"].toArray());
    }
    imageDirectory_ = QFileInfo(file).absoluteDir().filePath("images");
    return true;
}

bool TutorialPages::translated(const QString& url, const QString& language) const {
    return translations_[language].toObject().contains(url);
}
bool TutorialPages::reviewed(const QString& url, const QString& language) const {
    return reviewed_[language].toArray().contains(url);
}
QString TutorialPages::body(const QString& url, const QString& language) const {
    if (translated(url, language)) return translations_[language].toObject()[url].toString();
    return pages_[url].toObject()["body"].toString();
}

QImage TutorialPages::illustration(const QUrl& asset, int maxWidth) const {
    if (asset.scheme() != "gams-asset") return {};
    const auto digest = images_[asset.path()].toString();
    static const QRegularExpression hash("^[0-9a-f]{64}$");
    if (!hash.match(digest).hasMatch()) return {};
    QFile file(QDir(imageDirectory_).filePath(digest));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 32*1024*1024) return {};
    const auto bytes = file.readAll();
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != digest.toLatin1()) return {};
    QBuffer source;
    source.setData(bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader image(&source);
    const auto size = image.size();
    if (!size.isValid() || qint64(size.width()) * size.height() > 32000000) return {};
    if (maxWidth && size.width() > maxWidth)
        image.setScaledSize(size.scaled(maxWidth, size.height(), Qt::KeepAspectRatio));
    return image.read();
}

bool TutorialPages::append(QTextCursor& cursor, const QString& url, const QString& missingLabel, const QString& language) const {
    const auto page = pages_[url].toObject();
    if (page.isEmpty()) return false;
    const int start = cursor.position();
    auto body = this->body(url, language);
    if (page["format"] == "html" || translated(url, language))
        cursor.insertHtml(body);
    else {
        // Qt's Markdown importer drops an image when its alternative text is empty.
        body.replace("![](gams-asset:", "![Figure](gams-asset:");
        cursor.insertMarkdown(body, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)
                                     | QTextDocument::MarkdownNoHTML);
    }

    // Record positions first; replacing a missing image changes all later offsets.
    QList<QPair<int,QTextImageFormat>> figures;
    auto* doc = cursor.document();
    for (auto block = doc->findBlock(start); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto frag = it.fragment();
            if (frag.position() >= start && frag.charFormat().isImageFormat())
                figures.append({frag.position(), frag.charFormat().toImageFormat()});
        }
    }
    for (auto it = figures.crbegin(); it != figures.crend(); ++it) {
        QTextCursor at(doc);
        at.setPosition(it->first);
        at.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        auto fmt = it->second;
        const QUrl asset(fmt.name());
        const auto image = asset.scheme() == "gams-asset" ?
            doc->resource(QTextDocument::ImageResource, asset).value<QImage>() : QImage{};
        if (image.isNull()) {
            const auto alt = fmt.property(QTextFormat::ImageAltText).toString();
            at.insertText("[" + missingLabel + "]" + (alt.isEmpty() || alt == "Figure" ? QString{} : " " + alt),
                          QTextCharFormat{});
        } else {
            fmt.setWidth(image.width());
            fmt.setHeight(image.height());
            fmt.setAnchor(true);
            fmt.setAnchorHref(asset.toString());
            at.setCharFormat(fmt);
        }
    }
    return true;
}

QVariant TutorialBrowser::loadResource(int type, const QUrl& url) {
    if (type == QTextDocument::ImageResource && url.scheme() == "gams-asset")
        return pages_.illustration(url, isVisible() ? qMax(200, viewport()->width() - 32) : 520);
    return QImage{};
}
} // namespace gams
