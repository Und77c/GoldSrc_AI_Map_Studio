#include "apps/desktop/window.h"
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QHeaderView>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QToolButton>
#include <gtest/gtest.h>

namespace gams {
namespace {
void checkPage(QWidget& page, const QString& id) {
    for (int i = 0; i < 3; ++i)
        QApplication::processEvents();
    const QString path = qEnvironmentVariable("GAMS_LAYOUT_AUDIT");
    QFile log(path + "/layout.txt");
    if (!path.isEmpty())
        log.open(QIODevice::Append);
    QTextStream out(&log);
    if (log.isOpen()) {
        out << id << " PAGE " << page.width() << " " << page.height() << " " << page.minimumSizeHint().width()
            << " " << page.minimumSizeHint().height() << " " << page.windowTitle() << "\n";
        if (qEnvironmentVariableIsSet("GAMS_LAYOUT_CAPTURE"))
            page.grab().save(path + "/" + id + ".png");
    }
    SCOPED_TRACE(id.toStdString());
    if (id.contains("-tool"))
        EXPECT_LE(page.minimumSizeHint().width(), 960);
    if (id.endsWith("barCordonEdit"))
        EXPECT_GE(page.width(), page.fontMetrics().horizontalAdvance(page.windowTitle()) + 64);
    QList<QWidget*> controls;
    for (auto* w : page.findChildren<QWidget*>()) {
        if (!w->isVisible() || w->window() != page.window())
            continue;
        if (auto* area = qobject_cast<QScrollArea*>(w);
            area && area->widget() && area->horizontalScrollBar()->isVisible()) {
            if (log.isOpen())
                out << id << " SCROLL " << area->horizontalScrollBar()->maximum() << " "
                    << area->widget()->minimumSizeHint().width() << "\n";
            if (id.contains("configure") && page.screen()->availableGeometry().width() >= 960)
                EXPECT_EQ(area->horizontalScrollBar()->maximum(), 0);
        }
        if (auto* header = qobject_cast<QHeaderView*>(w); header && header->orientation() == Qt::Horizontal) {
            for (int j = 0; j < header->count(); ++j)
                if (!header->isSectionHidden(j))
                    EXPECT_GE(header->sectionSize(j), header->sectionSizeHint(j))
                        << header->model()->headerData(j, Qt::Horizontal).toString().toStdString();
        }
        if (auto* tabs = qobject_cast<QTabBar*>(w); tabs && id.contains("openReferenceManual"))
            EXPECT_GE(tabs->width(), tabs->sizeHint().width());
        QString text;
        int needed = 0;
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            auto* tool = qobject_cast<QToolButton*>(w);
            if (tool && tool->toolButtonStyle() == Qt::ToolButtonIconOnly && !tool->icon().isNull())
                continue;
            text = b->text();
            if (b->hasHeightForWidth()) {
                EXPECT_GE(b->height(), b->heightForWidth(b->width())) << text.toStdString();
                if (log.isOpen() && b->height() < b->heightForWidth(b->width()))
                    out << id << " WRAP " << b->height() << "/" << b->heightForWidth(b->width()) << " " << text
                        << "\n";
                continue;
            }
            needed = b->fontMetrics().size(Qt::TextShowMnemonic, text).width() + 8;
            if (!text.isEmpty() && !tool && text.size() > 1) {
                EXPECT_GE(b->width(), needed) << text.toStdString();
            }
        } else if (auto* label = qobject_cast<QLabel*>(w)) {
            if (label->wordWrap() || label->textFormat() == Qt::RichText)
                continue;
            text = label->text();
            needed = label->sizeHint().width();
        } else if (auto* c = qobject_cast<QComboBox*>(w)) {
            if (c->isEditable())
                continue;
            text = c->currentText();
            QStyleOptionComboBox opt;
            opt.initFrom(c);
            auto field = c->style()->subControlRect(QStyle::CC_ComboBox, &opt, QStyle::SC_ComboBoxEditField, c);
            needed = w->fontMetrics().horizontalAdvance(text) + w->width() - field.width() + 2;
            if (c->objectName() == "appearance/theme")
                EXPECT_GE(c->width(), needed);
        }
        if (text.isEmpty())
            continue;
        if (log.isOpen() && w->width() < needed)
            out << id << " WIDTH " << w->metaObject()->className() << " " << w->objectName() << " "
                << w->width() << "/" << needed << " " << text.left(75).simplified() << "\n";
        for (auto* other : controls) {
            if (w->parentWidget() != other->parentWidget())
                continue;
            const auto overlap = w->geometry().intersected(other->geometry());
            EXPECT_TRUE(overlap.width() <= 2 || overlap.height() <= 2) << text.toStdString();
        }
        controls << w;
    }
}
void checkTabs(QWidget& page, const QString& id, QWidget* root = nullptr) {
    checkPage(page, id);
    for (auto* tabs : (root ? root : &page)->findChildren<QTabWidget*>()) {
        if (tabs->window() != page.window() || !tabs->isVisible())
            continue;
        auto* p = tabs->parentWidget();
        while (p && p != root && p != &page && !qobject_cast<QTabWidget*>(p))
            p = p->parentWidget();
        if (p != root && p != &page)
            continue;
        int initial = tabs->currentIndex();
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            checkTabs(page, id + "-" + tabs->objectName() + QString::number(i), tabs->widget(i));
        }
        tabs->setCurrentIndex(initial);
    }
}
TEST(LocalizedLayout, DesktopDialogsAndToolPages) {
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto restore = qScopeGuard([&] {
        settings.remove(languageSetting);
        loadUiLanguage(settings);
    });
    for (const QString code : QStringList{"zh-CN", "en", "ru", "ja", "ko"}) {
        settings.clear();
        settings.setValue(languageSetting, code);
        loadUiLanguage(settings);
        Window window;
        window.resize(1240, 800);
        window.show();
        ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
        EXPECT_FALSE(window.findChild<QAction*>("operationStatistics"));
        checkPage(window, code + "-editor");
        auto* tool = window.findChild<QComboBox*>("editorTool");
        ASSERT_TRUE(tool);
        for (int index : {1, 2, 3, 4, 5, 8}) {
            tool->setCurrentIndex(index);
            checkPage(window, code + "-mode" + QString::number(index));
        }
        tool->setCurrentIndex(0);
        const auto dialogs = window.findChildren<QDialog*>(Qt::FindDirectChildrenOnly);
        EXPECT_GE(dialogs.size(), 5);
        int n = 0;
        bool checkedResources = false;
        for (auto* dialog : dialogs) {
            dialog->show();
            if (auto* inputs = dialog->findChild<QPushButton*>("toggleBuildInputs"))
                inputs->setChecked(true);
            checkTabs(*dialog, code + "-tool" + QString::number(++n));
            // Count the individual pages visited in each combined dialog.
            if (auto* tabs = dialog->findChild<QTabWidget*>("entityManager")) {
                ASSERT_EQ(tabs->count(), 2);
                n += tabs->count() - 1;
            }
            if (auto* tabs = dialog->findChild<QTabWidget*>("reportTabs")) {
                ASSERT_EQ(tabs->count(), 3);
                n += tabs->count() - 1;
            }
            if (auto* tabs = dialog->findChild<QTabWidget*>("resourceTabs")) {
                ASSERT_TRUE(tabs->isVisible());
                ASSERT_EQ(tabs->count(), 7);
                n += tabs->count() - 1;
                checkedResources = true;
            }
            dialog->hide();
        }
        EXPECT_TRUE(checkedResources);
        EXPECT_GE(n, 14);
        for (auto* id : {"openReferenceManual", "openMcpService"}) {
            auto* action = window.findChild<QAction*>(id);
            ASSERT_TRUE(action) << id;
            action->trigger();
            for (auto* d : window.findChildren<QDialog*>(Qt::FindDirectChildrenOnly))
                if (d->isVisible()) {
                    checkTabs(*d, code + "-" + id);
                    if (auto* picker = d->findChild<QComboBox*>("manualChapterPicker")) {
                        auto* book = d->findChild<QTabWidget*>();
                        ASSERT_TRUE(book);
                        d->resize(540, 520);
                        QApplication::processEvents();
                        EXPECT_TRUE(picker->isVisible() || book->tabBar()->sizeHint().width() <= book->width());
                        book->setCurrentIndex(6);
                        EXPECT_EQ(picker->currentText(), book->tabText(6));
                    }
                    d->hide();
                }
        }
        for (auto* id :
             {"dockTextureLight", "openShapeLibrary", "configureStudio", "compileEditorDraft", "configureCompiler",
              "mapProperties", "checkPlayerClearance", "goToBrush",
              "chooseEditorMaterial", "modelLoadReport", "barCordonEdit"}) {
            auto* action = window.findChild<QAction*>(id);
            auto* button = window.findChild<QPushButton*>(id);
            ASSERT_TRUE(button || action) << id;
            bool visited = false;
            QTimer::singleShot(0, &window, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                visited = true;
                checkTabs(*dialog, code + "-" + id);
                if (auto* expert = dialog->findChild<QPushButton*>("compileModeSwitch")) {
                    expert->click();
                    checkTabs(*dialog, code + "-expert");
                }
                if (code == "zh-CN" && QString(id) == "configureStudio") {
                    auto* languages = dialog->findChild<QComboBox*>(languageSetting);
                    EXPECT_TRUE(languages);
                    if (languages) {
                        languages->setCurrentIndex(languages->findData("ru"));
                        checkTabs(*dialog, code + "-configureLive");
                    }
                }
                dialog->reject();
            });
            if (button)
                button->click();
            else
                action->trigger();
            QApplication::processEvents();
            EXPECT_TRUE(visited) << id;
        }
    }
}
} // namespace
} // namespace gams
