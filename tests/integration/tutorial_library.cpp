#include "apps/desktop/tutorial_library.h"
#include "apps/desktop/assistant_panel.h"
#include "apps/desktop/window.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/entity_studio.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTextBlock>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <gtest/gtest.h>

namespace {
using gams::TutorialLibrary;

TEST(TutorialLibrary, AllTranslationsSourcesAndOfflineSearch) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto original = prefs.value("tutorials/language");
    auto restore = qScopeGuard([&] {
        if (original.isValid()) prefs.setValue("tutorials/language", original);
        else prefs.remove("tutorials/language");
    });
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    TutorialLibrary library(nullptr, root.path());
    auto* language = library.findChild<QComboBox*>("tutorialLanguage");
    auto* search = library.findChild<QLineEdit*>("tutorialSearch");
    auto* list = library.findChild<QListWidget*>("tutorialResults");
    auto* reader = library.findChild<QTextBrowser*>("tutorialReader");
    auto* section = library.findChild<QComboBox*>("tutorialSection");
    ASSERT_TRUE(language && search && list && reader && section);
    EXPECT_EQ(list->count(), 204);
    for (int row = 0; row < list->count(); ++row) {
        const auto item = list->item(row)->data(Qt::UserRole + 1).toJsonObject();
        for (const auto& code : {"zh-CN", "en", "ja", "ko", "ru"}) {
            ASSERT_TRUE(item["text"].toObject()[code].toArray().size() == 4 ||
                        !item["note"].toObject()[code].toString().trimmed().isEmpty());
            EXPECT_FALSE(item["names"].toObject()[code].toString(item["title"].toString()).isEmpty());
        }
    }
    section->setCurrentIndex(1);
    const QStringList terms{"接缝", "pointfile", "ポイントファイル", "점 파일", "щель"};
    const QStringList titles{"沿点文件找漏点", "Trace a map leak", "ポイントファイルでリークを探す", "점 파일로 누수 찾기", "Поиск утечки по линии"};
    const int count = list->count();
    ASSERT_GE(count, 20);
    for (int i = 0; i < language->count(); ++i) {
        search->clear();
        language->setCurrentIndex(i);
        ASSERT_EQ(list->count(), count);
        for (int row = 0; row < count; ++row) {
            list->setCurrentRow(row);
            const auto article = list->currentItem()->data(Qt::UserRole + 1).toJsonObject();
            EXPECT_EQ(article["text"].toObject().size(), 5);
            EXPECT_EQ(article["sourceTextSha256"].toString().size(), 64);
            EXPECT_TRUE(reader->toPlainText().contains(list->currentItem()->text()));
            EXPECT_GT(reader->toPlainText().size(), 75);
            EXPECT_TRUE(reader->toHtml().contains(article["url"].toString().toHtmlEscaped()));
        }
        search->setText(terms[i]);
        ASSERT_FALSE(list->findItems(titles[i], Qt::MatchExactly).isEmpty());
    }
    search->setText("unknown_test_598765");
    EXPECT_EQ(list->count(), 0);
    EXPECT_FALSE(reader->toPlainText().isEmpty());
    search->setText("THE303");
    EXPECT_GE(list->count(), 9);
    for (const auto* source : {"The Level Design Book", "ZHLT", "Tommy14", "Valve Hammer Editor 3.4", "Sven Co-op Wiki"}) {
        search->setText(source);
        ASSERT_GT(list->count(), 0) << source;
        int row = 0;
        while (row < list->count() && list->item(row)->data(Qt::UserRole + 1).toJsonObject()["site"].toString() != source)
            ++row;
        ASSERT_LT(row, list->count()) << source;
        list->setCurrentRow(row);
        const auto article = list->currentItem()->data(Qt::UserRole + 1).toJsonObject();
        EXPECT_TRUE(reader->toPlainText().contains(article["text"].toObject()["ru"].toArray()[1].toString()));
    }
    section->setCurrentIndex(0);
    search->setText("螺旋楼梯");
    ASSERT_GT(list->count(), 0);
    EXPECT_TRUE(list->currentItem()->text().contains("лестниц", Qt::CaseInsensitive));
    search->setText("Elevators TWHL");
    EXPECT_GT(list->count(), 0);
    EXPECT_TRUE(reader->toPlainText().contains("path_corner"));
    TutorialLibrary again(nullptr, root.path());
    EXPECT_EQ(again.findChild<QComboBox*>("tutorialLanguage")->currentIndex(), 4);
    EXPECT_TRUE(TutorialLibrary::answer("如何定位漏点？").contains(titles.last()));
    EXPECT_TRUE(TutorialLibrary::answer("螺旋楼梯怎么做？").contains("ступен"));
    EXPECT_TRUE(TutorialLibrary::answer("unrelated_question_xyz").isEmpty());
}

TEST(TutorialLibrary, FullArticlesKeepFiguresInOrderAndSearchOriginalText) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    ASSERT_TRUE(QDir(root.path()).mkdir("images"));
    QImage picture(24, 12, QImage::Format_RGB32);
    picture.fill(Qt::blue);
    QByteArray bytes;
    QBuffer buf(&bytes);
    ASSERT_TRUE(buf.open(QIODevice::WriteOnly));
    ASSERT_TRUE(picture.save(&buf, "PNG"));
    const QString digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    QFile image(root.filePath("images/" + digest));
    ASSERT_TRUE(image.open(QIODevice::WriteOnly));
    image.write(bytes);
    image.close();
    const QString url = "https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks";
    for (const auto format : {QString("markdown"), QString("html")}) {
        const QString body = format == "markdown"
            ? "FirstMarker\n\n![](gams-asset:figure)\n\nLastMarker\n\n![lost](gams-asset:lost)"
            : "<p>FirstMarker</p><img src='gams-asset:figure'><p>LastMarker</p><img src='gams-asset:lost'>";
        QJsonObject page{{"format", format}, {"body", body}};
        QJsonObject pack{{"version", 1}, {"pages", QJsonObject{{url, page}}},
                         {"images", QJsonObject{{"figure", digest}, {"lost", ""}}}};
        QFile manifest(root.filePath("tutorial-pages.json"));
        ASSERT_TRUE(manifest.open(QIODevice::WriteOnly));
        manifest.write(QJsonDocument(pack).toJson());
        manifest.close();
        TutorialLibrary library(nullptr, root.path());
        auto* query = library.findChild<QLineEdit*>("tutorialSearch");
        auto* reader = library.findChild<QTextBrowser*>("tutorialReader");
        query->setText("LastMarker");
        ASSERT_EQ(library.findChild<QListWidget*>("tutorialResults")->count(), 1);
        const auto text = reader->toPlainText();
        const auto imageAt = text.indexOf(QChar::ObjectReplacementCharacter);
        EXPECT_LT(text.indexOf("FirstMarker"), imageAt);
        EXPECT_GT(text.indexOf("LastMarker"), imageAt);
        EXPECT_EQ(text.count(QChar::ObjectReplacementCharacter), 1);
        EXPECT_TRUE(reader->toHtml().contains("href=\"gams-asset:figure\""));
        EXPECT_EQ(reader->document()->resource(QTextDocument::ImageResource, QUrl("gams-asset:figure")).value<QImage>().size(), picture.size());
    }
}

TEST(TutorialLibrary, InstalledLeakArticleShowsOriginalIllustrations) {
    if (!qEnvironmentVariableIsSet("GAMS_TEST_TUTORIAL_PAGES")) GTEST_SKIP();
    TutorialLibrary library(nullptr, qEnvironmentVariable("GAMS_TEST_TUTORIAL_PAGES"));
    library.show();
    QApplication::processEvents();
    auto* reader = library.findChild<QTextBrowser*>("tutorialReader");
    auto* original = library.findChild<QCheckBox*>("tutorialOriginal");
    ASSERT_TRUE(original);
    original->setChecked(true);
    ASSERT_TRUE(reader->toPlainText().contains("playable map space", Qt::CaseInsensitive));
    EXPECT_GT(reader->toPlainText().size(), 5000);
    EXPECT_GT(reader->toPlainText().count(QChar::ObjectReplacementCharacter), 4);
    auto capture = qEnvironmentVariable("GAMS_PAGES_SCREENSHOT");
    if (!capture.isEmpty()) {
        for (auto block = reader->document()->begin(); block.isValid(); block = block.next()) {
            bool found = false;
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto frag = it.fragment();
                if (frag.charFormat().isImageFormat() && frag.charFormat().toImageFormat().width() > 250) {
                    QTextCursor at(reader->document());
                    at.setPosition(frag.position());
                    reader->setTextCursor(at);
                    reader->ensureCursorVisible();
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
        EXPECT_TRUE(library.grab().save(capture));
    }
}

TEST(TutorialLibrary, InstalledCollectionRendersEveryAvailableFigure) {
    const auto path = qEnvironmentVariable("GAMS_TEST_TUTORIAL_PAGES");
    if (path.isEmpty()) GTEST_SKIP();
    QFile file(QDir(path).filePath("tutorial-pages.json"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto pack = QJsonDocument::fromJson(file.readAll()).object();
    const auto pages = pack["pages"].toObject(), images = pack["images"].toObject();
    TutorialLibrary library(nullptr, path);
    const auto* reader = library.findChild<QTextBrowser*>("tutorialReader");
    auto* list = library.findChild<QListWidget*>("tutorialResults");
    ASSERT_EQ(list->count(), pages.size());
    const QRegularExpression key("gams-asset:([a-f0-9]{64})");
    for (int i = 0; i < list->count(); ++i) {
        list->setCurrentRow(i);
        const auto url = list->currentItem()->data(Qt::UserRole).toString();
        const auto body = pages[url].toObject()["body"].toString();
        ASSERT_FALSE(body.isEmpty());
        QSet<QString> expected;
        auto hits = key.globalMatch(body);
        while (hits.hasNext()) {
            const auto m = hits.next();
            if (!images[m.captured(1)].toString().isEmpty()) expected.insert(m.captured());
        }
        for (auto block = reader->document()->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto fmt = it.fragment().charFormat();
                if (fmt.isImageFormat()) expected.remove(fmt.toImageFormat().name());
            }
        }
        EXPECT_TRUE(expected.isEmpty()) << url.toStdString() << " missing " << expected.size();
    }
}

TEST(TutorialLibrary, OptionalPackInstallsPersistsAndRejectsDamage) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const auto package = QStringLiteral(GAMS_SOURCE_DIR "/resources/tutorials/optional/goldsrc-hd-v1.gamsart");
    TutorialLibrary library(nullptr, root.path());
    auto* install = library.findChild<QPushButton*>("tutorialInstall");
    library.findChild<QComboBox*>("tutorialSection")->setCurrentIndex(1);
    auto* zoom = library.findChild<QPushButton*>("tutorialZoom");
    ASSERT_TRUE(install && zoom);
    ASSERT_TRUE(install->isEnabled());
    EXPECT_TRUE(zoom->isHidden());
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto resetDialogs = qScopeGuard([&] {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
    });
    QTimer::singleShot(0, [&] {
        auto* chooser = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(chooser);
        chooser->selectFile(package);
        static_cast<QDialog*>(chooser)->accept();
    });
    install->click();
    EXPECT_FALSE(install->isEnabled());
    const auto capture = qEnvironmentVariable("GAMS_TUTORIAL_QA_IMAGE");
    if (!capture.isEmpty()) {
        library.show();
        QApplication::processEvents();
        EXPECT_TRUE(library.grab().save(capture));
    }
    auto* list = library.findChild<QListWidget*>("tutorialResults");
    QFile pack(package);
    ASSERT_TRUE(pack.open(QIODevice::ReadOnly));
    const auto images = QJsonDocument::fromJson(pack.readAll()).object()["images"].toObject();
    int illustrated = 0;
    for (int row = 0; row < list->count(); ++row) {
        list->setCurrentRow(row);
        const auto id = list->currentItem()->data(Qt::UserRole + 1).toJsonObject()["id"].toString();
        if (!images.contains(id)) {
            EXPECT_TRUE(zoom->isHidden()) << row;
            continue;
        }
        ++illustrated;
        EXPECT_FALSE(zoom->isHidden()) << row;
        auto* doc = library.findChild<QTextBrowser*>("tutorialReader")->document();
        const auto picture = doc->resource(QTextDocument::ImageResource, QUrl("gams:diagram")).value<QPixmap>();
        EXPECT_EQ(picture.size(), QSize(1920, 1080));
    }
    EXPECT_EQ(illustrated, images.size());
    list->setCurrentRow(0);
    QTimer::singleShot(0, [] {
        auto* viewer = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(viewer);
        EXPECT_TRUE(viewer->findChild<QScrollArea*>());
        viewer->accept();
    });
    zoom->click();
    QFile valid(package);
    ASSERT_TRUE(valid.open(QIODevice::ReadOnly));
    QByteArray bytes = valid.readAll();
    bytes[bytes.size()/2] ^= 1;
    QFile broken(root.filePath("damaged.gamsart"));
    ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
    ASSERT_EQ(broken.write(bytes), bytes.size());
    broken.close();
    EXPECT_FALSE(library.installArt(broken.fileName()));
    TutorialLibrary restored(nullptr, root.path());
    EXPECT_FALSE(restored.findChild<QPushButton*>("tutorialInstall")->isEnabled());
    EXPECT_FALSE(restored.findChild<QPushButton*>("tutorialZoom")->isHidden());
}

TEST(TutorialLibrary, AssistantOpensDirectory) {
    gams::AssistantPanel panel([] { return QString("map"); }, [] {}, nullptr);
    auto* button = panel.findChild<QToolButton*>("assistantTutorials");
    ASSERT_TRUE(button);
    button->click();
    auto* dialog = panel.findChild<QDialog*>("tutorialLibrary");
    ASSERT_TRUE(dialog && dialog->isVisible());
    EXPECT_FALSE(dialog->isModal());
    button->click();
    EXPECT_EQ(panel.findChildren<QDialog*>("tutorialLibrary").size(), 1);
    dialog->close();
}

TEST(TutorialLibrary, SelectedButtonUsesCurrentDraftAndBothTutorialSources) {
    QTemporaryDir root;
    QFile file(root.filePath("button-room.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("{\"classname\" \"worldspawn\"}\n{\"classname\" \"func_button\" \"target\" \"hall_door\"}\n");
    file.close();
    gams::Window window;
    auto* tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    ASSERT_TRUE(tabs);
    auto* editor = static_cast<gams::MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<gams::EntityStudio*>(tabs->widget(1));
    ASSERT_TRUE(studio->openMap(file.fileName()));
    editor->locateEntity(studio->draft()->entityIdAt(1), false);
    const auto revision = studio->draft()->revision();
    auto* input = window.findChild<QPlainTextEdit*>("assistantInput");
    auto* send = window.findChild<QToolButton*>("assistantSend");
    auto* transcript = window.findChild<QTextBrowser*>("assistantTranscript");
    ASSERT_TRUE(input && send && transcript);
    input->setPlainText("优化选中的按钮，给门旁边做铁丝网");
    send->click();
    const auto result = transcript->toPlainText();
    EXPECT_TRUE(result.contains("button-room.map"));
    EXPECT_TRUE(result.contains("hall_door"));
    EXPECT_TRUE(result.contains("0 个同名 targetname"));
    EXPECT_TRUE(result.contains("TWHL") && result.contains("THE303"));
    EXPECT_TRUE(result.contains("建议制作顺序") && result.contains("完成后怎样验证"));
    if (qEnvironmentVariableIsSet("GAMS_EXPECT_PRIMARY_READING"))
        EXPECT_TRUE(result.contains("本机原文第"));
    EXPECT_EQ(studio->draft()->revision(), revision);
}
} // namespace
