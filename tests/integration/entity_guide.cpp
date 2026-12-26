#include "apps/desktop/entity_guide.h"
#include "apps/desktop/entity_field_help.h"
#include "apps/desktop/game_fgd_profiles.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QComboBox>
#include <QLabel>
#include <QTemporaryDir>
#include <QToolBar>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListWidget>
#include <QScopeGuard>
#include <QScrollBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTest>
#include <algorithm>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(EntityGuide, FgdSourceTracksIncludesCompanionsAndReloadWithoutChangingClassNames) {
    QTemporaryDir dir;
    auto write = [&](QString name, QByteArray bytes) {
        QFile file(dir.filePath(name));
        EXPECT_TRUE(file.open(QIODevice::WriteOnly));
        EXPECT_EQ(file.write(bytes),bytes.size());
        return file.fileName();
    };
    write("lights.fgd", "@PointClass = light : \"Lamp\" []\n");
    const auto game = write("game.fgd","@include \"lights.fgd\"\n@SolidClass = func_door []\n");
    const auto extra = write("extra.fgd","@PointClass = light : \"Other\" []\n@PointClass = info_target []\n");
    Window w;
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* points = w.findChild<QComboBox*>("editorPointClass");
    auto* brushes = w.findChild<QComboBox*>("editorBrushClass");
    ASSERT_TRUE(studio && points && brushes);
    ASSERT_TRUE(studio->importFgds({game},{extra}));
    points->setCurrentText("light");
    brushes->setCurrentText("func_door");
    EXPECT_EQ(points->currentText(),"light");
    EXPECT_EQ(brushes->currentText(),"func_door");
    EXPECT_TRUE(points->currentData(Qt::ToolTipRole).toString().isEmpty());
    EXPECT_TRUE(brushes->currentData(Qt::AccessibleDescriptionRole).toString().contains("game.fgd"));
    auto* source = w.findChild<QLabel*>("editorPointClassSource");
    ASSERT_TRUE(source);
    EXPECT_TRUE(source->text().contains("lights.fgd"));
    EXPECT_TRUE(source->toolTip().contains("lights.fgd"));
    EXPECT_TRUE(source->toolTip().contains("Lamp"));
    EXPECT_TRUE(source->toolTip().contains(QFileInfo(dir.filePath("lights.fgd")).canonicalFilePath()));
    const auto output = qEnvironmentVariable("GAMS_FGD_SOURCE_SHOT");
    if (!output.isEmpty()) {
        w.show();
        for (auto* action : w.findChild<QToolBar*>("mapToolsBar")->actions())
            if (action->text() == "放置实体") action->trigger();
        QApplication::processEvents();
        EXPECT_TRUE(source->isVisible());
        EXPECT_TRUE(source->parentWidget()->grab().save(output + "-selected.png"));
        points->showPopup();
        QApplication::processEvents();
        EXPECT_TRUE(points->view()->window()->grab().save(output + "-list.png"));
        points->hidePopup();
    }
    points->setCurrentText("info_target");
    EXPECT_TRUE(source->text().contains("extra.fgd"));
    points->setCurrentText("light");
    EntityGuide guide(nullptr);
    guide.present(studio->catalog(),nullptr,-1,false,true);
    guide.findChild<QLineEdit*>("guideSearch")->setText("lights.fgd");
    EXPECT_TRUE(guide.findChild<QTextBrowser*>("guideOverview")->toPlainText().contains("lights.fgd"));
    ASSERT_TRUE(studio->importFgds({extra},{}));
    points->setCurrentText("light");
    EXPECT_TRUE(source->text().contains("extra.fgd"));
    auto* brushSource = w.findChild<QLabel*>("editorBrushClassSource");
    ASSERT_TRUE(brushSource);
    EXPECT_TRUE(brushSource->text().isEmpty());
    EXPECT_TRUE(brushSource->toolTip().isEmpty());
    EXPECT_FALSE(brushes->currentData(Qt::ToolTipRole).toString().contains("game.fgd"));
    ASSERT_TRUE(studio->importFgds({},{}));
    EXPECT_TRUE(source->text().isEmpty());
    EXPECT_GE(points->findText("light"),0);
    ASSERT_TRUE(QDir().mkpath(dir.filePath("one")) && QDir().mkpath(dir.filePath("two")));
    const auto first = write("one/shared.fgd","@PointClass = first []\n");
    const auto second = write("two/shared.fgd","@PointClass = second []\n");
    ASSERT_TRUE(studio->importFgds({first,second},{}));
    points->setCurrentText("first");
    EXPECT_TRUE(source->text().contains("one/shared.fgd"));
    points->setCurrentText("second");
    EXPECT_TRUE(source->text().contains("two/shared.fgd"));
}
TEST(EntityGuide, PointAndBrushClassMenusShowTenNamesAndSourceAfterSelection) {
    Window w;
    w.resize(1240, 800);
    w.show();
    ASSERT_TRUE(w.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* rail = w.findChild<QToolBar*>("mapToolsBar");
    ASSERT_TRUE(studio && rail && studio->activeDraft());
    ASSERT_TRUE(studio->importFgds({csFgdChinese}, {}));
    const auto before = studio->activeDraft()->revision();
    const auto shots = qEnvironmentVariable("GAMS_FGD_MENU_SHOTS");
    auto check = [&](const QString& tool, const QString& id, const QString& name) {
        for (auto* action : rail->actions())
            if (action->text() == tool) action->trigger();
        QApplication::processEvents();
        auto* combo = w.findChild<QComboBox*>(id);
        auto* source = w.findChild<QLabel*>(id + "Source");
        ASSERT_TRUE(combo && source && combo->isVisible());
        ASSERT_GE(combo->count(), 10);
        EXPECT_EQ(combo->maxVisibleItems(), 10);
        for (int i = 0; i < combo->count(); ++i) {
            EXPECT_FALSE(combo->itemText(i).contains(".fgd", Qt::CaseInsensitive));
            EXPECT_TRUE(combo->itemData(i, Qt::ToolTipRole).toString().isEmpty());
        }
        const auto row = combo->findText(name);
        ASSERT_GE(row, 0);
        combo->setCurrentIndex(-1);
        EXPECT_TRUE(source->isHidden());
        ASSERT_TRUE(combo->isEnabled());
        QTest::mouseClick(combo, Qt::LeftButton, {}, QPoint(combo->width() - 9, combo->height() / 2));
        const auto close = qScopeGuard([&] { combo->hidePopup(); });
        auto* view = combo->view();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(view->window()));
        // Let the native popup finish opening and release its initial mouse guard.
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        if (combo->count() > 10) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return view->verticalScrollBar()->isVisible(); }, 1500));
            view->scrollToBottom();
            EXPECT_GT(view->verticalScrollBar()->value(), 0);
        } else {
            QApplication::processEvents();
            EXPECT_EQ(view->verticalScrollBar()->maximum(), 0);
        }
        EXPECT_LE(view->viewport()->height(), 10 * view->sizeHintForRow(0) + 2);
        const auto index = combo->model()->index(row, 0);
        view->scrollTo(index, QAbstractItemView::PositionAtCenter);
        QApplication::processEvents();
        const auto center = view->visualRect(index).center();
        ASSERT_EQ(view->indexAt(center), index);
        ASSERT_TRUE(index.data(Qt::AccessibleDescriptionRole).toString().contains("counter-strike.zh-CN.fgd"));
        QTest::mouseMove(view->viewport(), center);
        QApplication::processEvents();
        EXPECT_TRUE(source->isHidden());
        if (!shots.isEmpty())
            EXPECT_TRUE(view->window()->grab().save(QDir(shots).filePath(id + "-menu.png")));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, center);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->isVisible() && source->isVisible(); }, 1500))
            << id.toStdString() << " popup=" << view->isVisible() << " current=" << combo->currentText().toStdString()
            << " source=" << source->text().toStdString();
        EXPECT_EQ(combo->currentText(), name);
        EXPECT_EQ(source->text(), "FGD · counter-strike.zh-CN.fgd");
        EXPECT_TRUE(source->toolTip().contains(csFgdChinese));
        EXPECT_TRUE(QTest::qWaitFor([&] {
            return combo->height() >= combo->minimumSizeHint().height() &&
                   source->height() >= source->fontMetrics().height() &&
                   source->geometry().top() > combo->geometry().bottom();
        }, 1500));
        if (!shots.isEmpty())
            EXPECT_TRUE(source->parentWidget()->grab().save(QDir(shots).filePath(id + "-selected.png")));
        if (combo->count() == 10) {
            combo->addItem("fixture_overflow");
            combo->showPopup();
            ASSERT_TRUE(QTest::qWaitFor([&] { return view->verticalScrollBar()->isVisible(); }, 1500));
            EXPECT_LE(view->viewport()->height(), 10 * view->sizeHintForRow(0) + 2);
            view->scrollToBottom();
            EXPECT_GT(view->verticalScrollBar()->value(), 0);
            combo->hidePopup();
            combo->removeItem(10);
            EXPECT_EQ(combo->currentText(), name);
        }
    };
    check("放置实体", "editorPointClass", "light");
    check("绘制方块", "editorBrushClass", "func_door");
    EXPECT_EQ(studio->activeDraft()->revision(), before);
}
TEST(EntityGuide, BundledInheritanceUsesTheGameDefinition) {
    const auto cs = FgdCatalog::read(csFgdOriginal);
    ASSERT_TRUE(cs);
    const auto* flags = cs.value().field("func_door_rotating", "spawnflags");
    ASSERT_TRUE(flags);
    EXPECT_FALSE(flags->ambiguous);
    EXPECT_TRUE(flags->hint("3").isEmpty());
    EXPECT_TRUE(flags->description().contains("Reverse Dir"));
    EXPECT_TRUE(flags->description().contains("Starts Open"));
    const auto* push = cs.value().field("trigger_push", "spawnflags");
    ASSERT_TRUE(push);
    EXPECT_EQ(push->options.size(), 3);
    EXPECT_FALSE(push->description().contains("No Players"));
    EXPECT_TRUE(push->description().contains("Start Off"));
    const auto* counter = cs.value().field("trigger_counter", "spawnflags");
    ASSERT_TRUE(counter);
    EXPECT_EQ(counter->options.size(), 1);
    EXPECT_FALSE(counter->hint("2").isEmpty());

    const auto op4 = FgdCatalog::readFiles(bundledGameFgds("Opposing Force"));
    ASSERT_TRUE(op4);
    const auto* speed = op4.value().field("func_plat", "speed");
    ASSERT_TRUE(speed);
    EXPECT_FALSE(speed->defaultValue.has_value());
    const auto cz = FgdCatalog::readFiles(bundledGameFgds("Counter-Strike Condition Zero Deleted Scenes"));
    ASSERT_TRUE(cz);
    const auto* skin = cz.value().field("func_water", "skin");
    ASSERT_TRUE(skin);
    EXPECT_EQ(skin->defaultValue, QString("-3"));
    EXPECT_FALSE(skin->hint("-2").isEmpty());
    const auto tfc = FgdCatalog::readFiles(bundledGameFgds("Team Fortress Classic"));
    ASSERT_TRUE(tfc);
    const auto* count = tfc.value().field("trigger_counter", "count");
    ASSERT_TRUE(count);
    EXPECT_EQ(count->defaultValue, QString("2"));
    EXPECT_EQ(count->origin, "trigger_counter");
}

TEST(EntityGuide, ReconciledFlagsShowTheChosenCombinationWithoutChangingTheDraft) {
    const auto map = MapDocument::parse("{\n\"classname\" \"func_door_rotating\"\n\"spawnflags\" \"3\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    EntityGuide guide(nullptr);
    auto* page = guide.findChild<QTextBrowser*>("guideFields");
    auto* filter = guide.findChild<QLineEdit*>("guideFieldSearch");
    ASSERT_TRUE(page && filter);
    for (const auto& path : {csFgdOriginal, csFgdChinese}) {
        const auto catalog = FgdCatalog::read(path);
        ASSERT_TRUE(catalog);
        guide.present(catalog.value(), &draft, draft.entityIdAt(0), false, true);
        filter->setText("spawnflags");
        const auto text = page->toPlainText();
        EXPECT_TRUE(text.contains("spawnflags = 3"));
        EXPECT_TRUE(text.contains("当前草稿 · 3") && text.contains("当前选项"));
        EXPECT_TRUE(text.contains("初始开启") && text.contains("反向"));
        EXPECT_FALSE(text.contains("定义冲突"));
        const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
        if (!output.isEmpty() && path == csFgdChinese) {
            guide.findChild<QTabWidget*>()->setCurrentIndex(1);
            guide.show();
            QApplication::processEvents();
            ASSERT_TRUE(guide.grab().save(output + "/rotation.png"));
        }
    }
    EXPECT_EQ(draft.document().originalBytes(), map.value().originalBytes());
}

TEST(EntityGuide, AllBundledPropertiesHaveChineseGuidanceAndCompatibleExamples) {
    QFile file(":/tutorials/entity_fields.zh-CN.json");
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto table = QJsonDocument::fromJson(file.readAll()).object();
    const auto labels = table.value("labels").toObject();
    const auto aliases = table.value("aliases").toObject();
    for (const auto& alias : aliases) EXPECT_TRUE(labels.contains(alias.toString()));
    int files = 0, fields = 0, conflicts = 0;
    QJsonObject audit;
    int resolved = 0, mergedFlags = 0;
    QSet<QString> flags;
    for (const auto& root : {":/fgd", ":/fgd-locales"}) {
        QDirIterator paths(root, {"*.fgd"}, QDir::Files, QDirIterator::Subdirectories);
        while (paths.hasNext()) {
            const auto path = paths.next();
            ++files;
            const auto catalog = FgdCatalog::read(path);
            ASSERT_TRUE(catalog);
            for (const auto& cls : catalog.value().classes()) {
                if (cls.kind == "baseclass") continue;
                for (const auto& f : cls.fields) {
                    ++fields;
                    SCOPED_TRACE((path + " " + cls.name + "." + f.key + " " + f.label).toStdString());
                    const auto help = chineseFieldHelp(cls, f);
                    if (f.reconciled || f.ambiguous) {
                        const auto key = path + "/" + cls.name.toLower() + "." + f.key.toLower();
                        audit[key] = QJsonObject{{"origin", f.origin}, {"conflict", f.ambiguous},
                                                {"meaning", help.meaning}, {"range", help.range},
                                                {"example", help.example}, {"effect", help.effect},
                                                {"definition", f.description(true)}};
                    }
                    if (f.reconciled) {
                        ++resolved;
                        if (f.type == "flags") ++mergedFlags;
                        EXPECT_FALSE(f.ambiguous);
                        EXPECT_FALSE(help.range.contains("待确认"));
                        EXPECT_FALSE(help.meaning.contains("冲突"));
                        EXPECT_FALSE(help.effect.isEmpty());
                        EXPECT_FALSE(help.effect.startsWith("仅勾选"));
                        if (f.type == "flags") {
                            QSet<QString> bits;
                            for (const auto& opt : f.options) {
                                const auto bit = opt.value.toULongLong();
                                EXPECT_TRUE(bit && !(bit & (bit - 1)));
                                EXPECT_FALSE(bits.contains(opt.value));
                                bits.insert(opt.value);
                            }
                        }
                    }
                    EXPECT_TRUE(std::any_of(help.meaning.cbegin(), help.meaning.cend(),
                                [](QChar c) { return c.script() == QChar::Script_Han; }));
                    EXPECT_FALSE(help.range.isEmpty());
                    EXPECT_FALSE(help.example.isEmpty());
                    EXPECT_FALSE(help.meaning.contains("按当前定义填写"));
                    EXPECT_FALSE(help.meaning.contains("用整数设置"));
                    EXPECT_FALSE(help.meaning.contains("从此属性列出的选项"));
                    if (f.ambiguous) {
                        ++conflicts;
                        EXPECT_TRUE(help.meaning.contains("冲突"));
                        EXPECT_TRUE(help.meaning.contains(f.origin));
                        EXPECT_TRUE(help.range.contains("待确认"));
                    }
                    const auto label = f.label.trimmed().toLower();
                    if (!label.isEmpty()) EXPECT_TRUE(labels.contains(aliases.value(label).toString(label)));
                    const auto value = help.example == "空字符串" ? QString() : help.example;
                    if (f.ambiguous) {
                        // A conflict must remain unresolved. Check the sample against
                        // the displayed declaration in isolation, never against a draft.
                        EXPECT_FALSE(f.hint(value).isEmpty());
                        auto declaration = f;
                        declaration.ambiguous = false;
                        EXPECT_TRUE(declaration.hint(value).isEmpty()) << value.toStdString();
                    } else {
                        EXPECT_TRUE(f.hint(value).isEmpty()) << value.toStdString();
                    }
                    if (f.type == "choices" || f.type == "flags") {
                        for (const auto& option : f.options) {
                            EXPECT_TRUE(help.range.contains(option.value.isEmpty() ? QString("空字符串") : option.value));
                            if (f.type == "flags") {
                                const auto translated = chineseOptionLabel(option.label);
                                EXPECT_TRUE(std::any_of(translated.cbegin(), translated.cend(),
                                            [](QChar c) { return c.script() == QChar::Script_Han; }));
                                if (path != csFgdChinese) flags.insert(option.label.trimmed().toLower());
                            }
                        }
                    }
                    if (f.type == "color255") {
                        const auto components = value.split(' ');
                        ASSERT_TRUE(components.size() == 3 || components.size() == 4);
                        for (int i = 0; i < 3; ++i) {
                            bool ok = false;
                            const int component = components[i].toInt(&ok);
                            EXPECT_TRUE(ok && component >= 0 && component <= 255);
                        }
                    }
                }
            }
        }
    }
    EXPECT_EQ(files, 18);  // Includes both HLTools editions.
    const auto output = qEnvironmentVariable("GAMS_GUIDE_AUDIT");
    if (!output.isEmpty()) {
        QFile report(output);
        ASSERT_TRUE(report.open(QIODevice::WriteOnly));
        report.write(QJsonDocument(audit).toJson());
    }
    EXPECT_EQ(conflicts, 0);
    EXPECT_EQ(resolved, 397);
    EXPECT_EQ(mergedFlags, 240);
    RecordProperty("resolved", resolved);
    RecordProperty("mergedFlags", mergedFlags);
    EXPECT_EQ(fields, 28533 + 2 * 173);  // Each HLTools edition contributes 173 fields.
    RecordProperty("fields", fields);
    RecordProperty("conflicts", conflicts);
    RecordProperty("flagNames", flags.size());
}

TEST(EntityGuide, FieldDetailsExplainDifferentMeaningsAndSearchExamples) {
    EntityGuide guide(nullptr);
    auto* page = guide.findChild<QTextBrowser*>("guideFields");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    auto* filter = guide.findChild<QLineEdit*>("guideFieldSearch");
    ASSERT_TRUE(page && search && filter);
    auto open = [&](const QString& game, const QString& entity, const QString& key) {
        const auto fgd = FgdCatalog::readFiles(bundledGameFgds(game));
        ASSERT_TRUE(fgd);
        guide.present(fgd.value(), nullptr, -1, false, true);
        search->setText(entity);
        ASSERT_EQ(guide.currentClass(), entity);
        filter->setText(key);
    };
    open("Counter-Strike", "func_breakable", "health");
    EXPECT_TRUE(page->toPlainText().contains("伤害") && page->toPlainText().contains("health = 50"));
    filter->setText("破碎时触发的目标");
    EXPECT_TRUE(page->toPlainText().contains("target"));
    open("Counter-Strike", "light", "_light");
    EXPECT_TRUE(page->toPlainText().contains("亮度") && page->toPlainText().contains("0～255"));
    filter->setText("255 220 160 300");
    EXPECT_TRUE(page->toPlainText().contains("取值范围"));
    open("Counter-Strike", "func_door", "wait");
    EXPECT_TRUE(page->toPlainText().contains("-1") && page->toPlainText().contains("自动"));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        guide.findChild<QTabWidget*>()->setCurrentIndex(1);
        guide.show();
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/door-wait.png"));
    }
    filter->setText("spawnflags");
    EXPECT_TRUE(page->toPlainText().contains("标志位"));
    EXPECT_TRUE(page->toPlainText().contains("Starts Open", Qt::CaseInsensitive));
    EXPECT_TRUE(page->toPlainText().contains("初始开启"));
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/door-flags.png"));
    }
    open("Counter-Strike", "ambient_generic", "health");
    EXPECT_TRUE(page->toPlainText().contains("音量") && page->toPlainText().contains("0～10"));
    EXPECT_FALSE(page->toPlainText().contains("赞成"));
    open("Counter-Strike", "light", "_light");
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/light.png"));
    }
}

TEST(EntityGuide, FieldHelpSeparatesUncertainOptionsEmptyValuesAndRawKeys) {
    const auto fgd = FgdCatalog::parse(R"(@BaseClass = A [ mode(choices) : "Base" = [ 1 : "First" ] ]
        @PointClass base(A) = sample [
            mode(choices) : "Duplicate" = [ 1 : "<a>Other</a>" ]
            pick(choices) : "Pick" : "" = [ "" : "Empty" 0 : "Zero" 8 : "<img>" ]
        ])");
    ASSERT_TRUE(fgd);
    const auto parsed = MapDocument::parse(R"({
"classname" "sample"
"mode" "1"
"pick" "0"
"extra" "<b>raw</b>"
})");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    EntityGuide guide(nullptr);
    guide.present(fgd.value(), &draft, draft.entityIdAt(0), false);
    auto* page = guide.findChild<QTextBrowser*>("guideFields");
    auto* filter = guide.findChild<QLineEdit*>("guideFieldSearch");
    ASSERT_TRUE(page && filter);
    filter->setText("mode");
    EXPECT_TRUE(page->toPlainText().contains("冲突") && page->toPlainText().contains("当前草稿 · 1"));
    EXPECT_FALSE(page->toPlainText().contains("当前选项"));
    filter->setText("pick");
    EXPECT_TRUE(page->toPlainText().contains("空字符串、0、8"));
    EXPECT_TRUE(page->toPlainText().contains("当前选项 · Zero"));
    EXPECT_TRUE(page->toPlainText().contains("pick = 8") && page->toPlainText().contains("<img>"));
    filter->setText("extra");
    EXPECT_TRUE(page->toPlainText().contains("限制未知") && page->toPlainText().contains("<b>raw</b>"));
    EXPECT_EQ(draft.document().originalBytes(), parsed.value().originalBytes());
}

TEST(EntityGuide, ModExamplesFollowTheActiveDefinition) {
    EntityGuide guide(nullptr);
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    ASSERT_TRUE(page && search);
    for (const auto& game : QStringList{"Counter-Strike", "Day of Defeat", "Spirit of Half-Life"}) {
        const auto fgd = FgdCatalog::readFiles(bundledGameFgds(game));
        ASSERT_TRUE(fgd);
        guide.present(fgd.value(), nullptr, -1, false, true);
        search->setText("env_rain");
        EXPECT_EQ(guide.currentClass(), "env_rain");
        const auto text = page->toPlainText();
        EXPECT_EQ(text.contains("Shift+E"), game == "Counter-Strike");
        EXPECT_EQ(text.contains("Ctrl+T"), game != "Counter-Strike");
        EXPECT_EQ(text.contains("降雨范围"), game != "Counter-Strike");
    }
    const auto dod = FgdCatalog::readFiles(bundledGameFgds("Day of Defeat"));
    ASSERT_TRUE(dod);
    guide.present(dod.value(), nullptr, -1, false, true);
    search->setText("据点旗帜");
    EXPECT_EQ(guide.currentClass(), "dod_control_point");
    EXPECT_TRUE(page->toPlainText().contains("Day of Defeat"));
    EXPECT_TRUE(page->toPlainText().contains("point_name") && page->toPlainText().contains("point_default_owner"));
    const auto spirit = FgdCatalog::readFiles(bundledGameFgds("Spirit of Half-Life"));
    ASSERT_TRUE(spirit);
    guide.present(spirit.value(), nullptr, -1, false, true);
    search->setText("trigger_changevalue");
    EXPECT_TRUE(page->toPlainText().contains("netname"));
    EXPECT_FALSE(page->toPlainText().contains("point_default_owner"));
    auto custom = FgdCatalog::parse(R"(@PointClass = dod_control_point : "Local point" [local_id(integer)])");
    ASSERT_TRUE(custom);
    guide.present(custom.value(), nullptr, -1, false, true);
    search->setText("dod_control_point");
    EXPECT_TRUE(page->toPlainText().contains("local_id"));
    EXPECT_FALSE(page->toPlainText().contains("Day of Defeat"));
}

TEST(EntityGuide, EveryBundledModEntryMatchesItsOwnFieldsAndBothLanguages) {
    QFile notes(":/tutorials/mod_entities.json"), base(":/tutorials/entity_guide.json");
    ASSERT_TRUE(notes.open(QIODevice::ReadOnly) && base.open(QIODevice::ReadOnly));
    const auto mods = QJsonDocument::fromJson(notes.readAll()).object();
    const auto common = QJsonDocument::fromJson(base.readAll()).object();
    ASSERT_EQ(mods.size(), 11);
    EntityGuide guide(nullptr);
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* list = guide.findChild<QListWidget*>("guideClasses");
    ASSERT_TRUE(page && list);
    const auto old = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(old, guide); });
    QDirIterator files(":/fgd", {"*.fgd"}, QDir::Files, QDirIterator::Subdirectories);
    QSet<QString> games;
    while (files.hasNext()) {
        const auto path = files.next();
        const auto game = QFileInfo(path).dir().dirName();
        if (game == "Half-Life" || game == "Counter-Strike") continue;
        games.insert(game);
        SCOPED_TRACE(path.toStdString());
        const auto entries = mods.value(game).toObject();
        ASSERT_FALSE(entries.isEmpty());
        const auto fgd = FgdCatalog::read(path);
        ASSERT_TRUE(fgd) << path.toStdString();
        for (const auto& cls : fgd.value().classes()) {
            if (cls.kind == "baseclass") continue;
            EXPECT_EQ(cls.sourceFile, path);
            const auto key = cls.name.toLower();
            EXPECT_TRUE(entries.contains(key) || common.value(cls.kind).toObject().contains(key))
                << key.toStdString();
        }
        for (const QString code : {"zh-CN", "en"}) {
            switchUiLanguage(code, guide);
            guide.present(fgd.value(), nullptr, -1, false, true);
            QSet<QString> examples;
            for (const auto& key : entries.keys()) {
                SCOPED_TRACE(key.toStdString());
                const auto entry = entries.value(key).toObject();
                const auto cls = fgd.value().classes().value(key);
                ASSERT_EQ(entry.value("kind").toString(), cls.kind);
                const auto rows = list->findItems(key, Qt::MatchFixedString);
                ASSERT_EQ(rows.size(), 1);
                list->setCurrentItem(rows.first());
                const auto text = page->toPlainText();
                const auto pair = entry.value(code).toArray();
                ASSERT_EQ(pair.size(), 2);
                for (const auto& note : pair) {
                    EXPECT_FALSE(note.toString().trimmed().isEmpty());
                    EXPECT_TRUE(text.contains(note.toString()));
                }
                EXPECT_TRUE(text.contains(game));
                EXPECT_FALSE(examples.contains(pair.last().toString()));
                examples.insert(pair.last().toString());
                const bool separator = key == "_halflife_entities_below_";
                EXPECT_EQ(text.contains("Shift+E"), !separator && cls.kind == "pointclass");
                EXPECT_EQ(text.contains("Ctrl+T"), !separator && cls.kind == "solidclass");
                for (const auto& name : entry.value("fields").toArray()) {
                    const auto* field = fgd.value().field(key, name.toString());
                    ASSERT_TRUE(field && !field->ambiguous) << name.toString().toStdString();
                    EXPECT_TRUE(page->toHtml().contains("field:" + field->key));
                }
            }
        }
    }
    EXPECT_EQ(games.size(), mods.size());
}

TEST(EntityGuide, CyclerShowsModelExampleAndSearchablePropertyWithoutChangingSelection) {
    auto fgd = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(fgd);
    auto map = MapDocument::parse("{\n\"classname\" \"light\"\n\"targetname\" \"lamp_a\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    EntityGuide guide(nullptr);
    guide.present(fgd.value(), &draft, draft.entityIdAt(0), false);
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* fields = guide.findChild<QTextBrowser*>("guideFields");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    ASSERT_TRUE(page && fields && search);
    search->setText("测试模型动画");
    ASSERT_EQ(guide.currentClass(), "cycler");
    EXPECT_TRUE(page->toPlainText().contains("models/demo.mdl"));
    EXPECT_TRUE(page->toPlainText().contains("Shift+E"));
    EXPECT_TRUE(page->toHtml().contains("https://developer.valvesoftware.com/wiki/Point_entity"));
    EXPECT_FALSE(page->toPlainText().contains("lamp_a"));
    EXPECT_FALSE(page->openExternalLinks());
    guide.show();
    QApplication::processEvents();
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        search->setText("cycler");
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/cycler.png"));
    }
    auto* tabs = guide.findChild<QTabWidget*>();
    auto* fieldSearch = guide.findChild<QLineEdit*>("guideFieldSearch");
    ASSERT_TRUE(tabs && fieldSearch);
    auto cursor = page->document()->find("model ·");
    ASSERT_FALSE(cursor.isNull());
    cursor.setPosition(cursor.selectionStart() + 2);
    const auto point = page->cursorRect(cursor).center();
    ASSERT_EQ(page->anchorAt(point), "field:model");
    QTest::mouseClick(page->viewport(), Qt::LeftButton, Qt::NoModifier, point);
    EXPECT_EQ(tabs->currentIndex(), 1);
    EXPECT_EQ(fieldSearch->text(), "model");
    fieldSearch->setText("相对路径");
    EXPECT_TRUE(fields->toPlainText().contains("model"));
    guide.findChild<QPushButton*>("guideFollow")->click();
    EXPECT_TRUE(page->toPlainText().contains("lamp_a"));
    EXPECT_EQ(draft.document().originalBytes(), map.value().originalBytes());
}

TEST(EntityGuide, AllBundledCsHalfLifeAndCompilerClassesHaveSpecificGuidance) {
    EntityGuide guide(nullptr);
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* list = guide.findChild<QListWidget*>("guideClasses");
    ASSERT_TRUE(page && list);
    const auto old = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(old, guide); });
    QFile file(":/tutorials/entity_guide.json");
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto data = QJsonDocument::fromJson(file.readAll()).object();
    QMap<QString, QSet<QString>> defined;
    for (const auto& path : QStringList{csFgdChinese, csFgdOriginal, ":/fgd/Half-Life/half-life.fgd",
                                        ":/fgd-locales/zhlt.zh-CN.fgd",
                                        ":/fgd-locales/sdhlt.zh-CN.fgd"}) {
        switchUiLanguage(path == csFgdOriginal ? "en" : "zh-CN", guide);
        auto fgd = FgdCatalog::read(path);
        ASSERT_TRUE(fgd) << path.toStdString();
        guide.present(fgd.value(), nullptr, -1, false, true);
        QSet<QString> examples;
        for (const auto& cls : fgd.value().classes()) {
            if (cls.kind == "baseclass") continue;
            const auto key = cls.name.toLower();
            SCOPED_TRACE(key.toStdString());
            const auto entry = data.value(cls.kind).toObject().value(key).toObject();
            ASSERT_FALSE(entry.value("group").toString().isEmpty());
            auto& keys = defined[cls.kind + "/" + key];
            for (const auto& field : cls.fields) keys.insert(field.key.toLower());
            const auto rows = list->findItems(key, Qt::MatchFixedString);
            ASSERT_EQ(rows.size(), 1);
            list->setCurrentItem(rows.first());
            EXPECT_EQ(page->toHtml().contains("wiki/Point_entity"), cls.kind == "pointclass");
            if (!guideArticle(key).isEmpty()) continue;
            for (const auto* code : {"zh-CN", "en"}) {
                const auto notes = entry.value(code).toArray();
                ASSERT_EQ(notes.size(), 2);
                for (const auto& note : notes) {
                    EXPECT_FALSE(note.toString().trimmed().isEmpty());
                    if (uiLanguage() == code) EXPECT_TRUE(page->toPlainText().contains(note.toString()));
                }
                EXPECT_FALSE(examples.contains(notes.last().toString()));
                examples.insert(notes.last().toString());
            }
        }
        EXPECT_GT(examples.size(), 5);
    }
    for (const auto& kind : data.keys()) {
        const auto entries = data.value(kind).toObject();
        for (const auto& key : entries.keys()) {
            const auto id = kind + "/" + key;
            ASSERT_TRUE(defined.contains(id)) << id.toStdString();
            for (const auto& field : entries.value(key).toObject().value("fields").toArray())
                EXPECT_TRUE(defined[id].contains(field.toString().toLower()))
                    << id.toStdString() << " " << field.toString().toStdString();
        }
    }
}

TEST(EntityGuide, CategoriesFollowFgdAndLinksRemainReadableOnDarkBackground) {
    auto fgd = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(fgd);
    EntityGuide guide(nullptr);
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    ASSERT_TRUE(page && search);
    auto colors = guide.palette();
    colors.setColor(QPalette::Base, QColor("#202020"));
    colors.setColor(QPalette::Window, QColor("#202020"));
    colors.setColor(QPalette::Text, Qt::white);
    colors.setColor(QPalette::WindowText, Qt::white);
    guide.setPalette(colors);
    guide.present(fgd.value(), nullptr, -1, false);
    search->setText("触发逻辑");
    EXPECT_TRUE(page->toPlainText().contains("触发逻辑"));
    search->setText("cycler");
    const auto link = page->document()->find("Valve Developer Community");
    ASSERT_FALSE(link.isNull());
    EXPECT_GT(link.charFormat().foreground().color().lightness(), 140);
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        guide.show();
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/dark.png"));
    }
    guide.present({}, nullptr, -1, false, true);
    search->setText("cycler");
    EXPECT_TRUE(page->toPlainText().contains("没有匹配项"));
}

TEST(EntityGuide, CustomClassesUseOwnFieldsAndKind) {
    auto fgd = FgdCatalog::parse(R"(@PointClass = custom_fx : "Spark" [
        tint(string) : "<a>Color</a>" : "red"
        asset(sprite) : "Sprite file"
        aim(target_destination) : "Aim"
    ]
    @SolidClass = cycler : "Local brush" [ speed(integer) : "Speed" ])");
    ASSERT_TRUE(fgd);
    EntityGuide guide(nullptr);
    guide.present(fgd.value(), nullptr, -1, false);
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    ASSERT_TRUE(page && search);
    search->setText("custom_fx");
    EXPECT_TRUE(page->toPlainText().contains("tint") && page->toPlainText().contains("<a>Color</a>"));
    EXPECT_TRUE(page->toHtml().contains("wiki/Point_entity"));
    auto* props = guide.findChild<QTextBrowser*>("guideFields");
    ASSERT_TRUE(props);
    EXPECT_TRUE(props->toPlainText().contains("相对路径"));
    EXPECT_TRUE(props->toPlainText().contains("targetname"));
    search->setText("cycler");
    EXPECT_TRUE(page->toPlainText().contains("Ctrl+T"));
    EXPECT_FALSE(page->toHtml().contains("wiki/Point_entity"));
    EXPECT_FALSE(page->toPlainText().contains(".mdl"));
}

TEST(EntityGuide, DraftValuesRemainSeparateFromDefaultsAndUntrustedText) {
    auto parsed = MapDocument::parse(R"({
"classname" "func_door"
"targetname" "<b>west</b>"
"origin" "1.125 2.75 -3.5"
"speed" "0"
"spawnflags" "6"
"style" "1"
"note" ""
"note" "second"
})");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    auto fgd = FgdCatalog::parse(R"(@SolidClass = func_door : "Sliding door" [
        speed(integer) : "Speed" : 100
        wait(integer) : "Wait" : 7
        spawnflags(flags) = [ 1 : "Start open" : 1 2 : "Silent" : 0 4 : "Toggle" : 0 ]
        style(choices) : "Mode" : 0 = [ 0 : "Normal" 1 : "Fast" ]
    ])");
    ASSERT_TRUE(fgd);
    EntityGuide guide(nullptr);
    guide.present(fgd.value(), &draft, draft.entityIdAt(0), false);
    auto* overview = guide.findChild<QTextBrowser*>("guideOverview");
    auto* page = guide.findChild<QTextBrowser*>("guideFields");
    auto* filter = guide.findChild<QLineEdit*>("guideFieldSearch");
    ASSERT_TRUE(overview && page && filter);
    const QString text = overview->toPlainText();
    EXPECT_TRUE(text.contains("<b>west</b>") && text.contains("没有绑定"));
    EXPECT_TRUE(text.contains("hall_door") && text.contains("Ctrl+K") && text.contains("TWHL"));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        guide.show();
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/overview.png"));
        guide.findChild<QTabWidget*>()->setCurrentIndex(1);
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/fields.png"));
    }
    EXPECT_TRUE(page->toPlainText().contains("1.125 2.75 -3.5"));
    EXPECT_TRUE(page->toPlainText().contains("空字符串") && page->toPlainText().contains("second"));
    filter->setText("speed");
    EXPECT_TRUE(page->toPlainText().contains("当前草稿 · 0") && page->toPlainText().contains("默认值：100"));
    filter->setText("wait");
    EXPECT_TRUE(page->toPlainText().contains("草稿未填写") && page->toPlainText().contains("默认值：7"));
    filter->setText("Start open");
    EXPECT_TRUE(page->toPlainText().contains("默认勾选"));
    EXPECT_TRUE(page->toPlainText().contains("当前选项 · Silent / Toggle"));
    filter->setText("Fast");
    EXPECT_TRUE(page->toPlainText().contains("0 = Normal"));
    EXPECT_TRUE(page->toPlainText().contains("当前选项 · Fast"));
    EXPECT_EQ(draft.document().originalBytes(), parsed.value().originalBytes());
}

TEST(EntityGuide, BrowsesOfflineWithoutSelectionAndClearsOldEvidence) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"custom_entity\"\n\"note\" \"private_note\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    EntityGuide guide(nullptr);
    guide.present({}, &draft, draft.entityIdAt(0), false);
    auto* overview = guide.findChild<QTextBrowser*>("guideOverview");
    auto* fields = guide.findChild<QTextBrowser*>("guideFields");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    ASSERT_TRUE(overview && fields && search);
    EXPECT_TRUE(overview->toPlainText().contains("当前 FGD 没有"));
    EXPECT_TRUE(fields->toPlainText().contains("private_note"));
    search->setText("no_such_entity");
    EXPECT_TRUE(overview->toPlainText().contains("没有匹配项"));
    EXPECT_FALSE(fields->toPlainText().contains("private_note"));
    guide.findChild<QPushButton*>("guideFollow")->click();
    EXPECT_TRUE(fields->toPlainText().contains("private_note"));
    guide.present({}, &draft, draft.entityIdAt(0), true);
    EXPECT_TRUE(overview->toPlainText().contains("多个实体"));
    EXPECT_FALSE(fields->toPlainText().contains("private_note"));
    guide.present({}, nullptr, -1, false);
    search->setText("梯子");
    EXPECT_TRUE(overview->toPlainText().contains("func_ladder"));
    search->setText("LIGHT");
    EXPECT_TRUE(overview->toPlainText().contains("点光源"));
    search->setText("no_such_entity");
    EXPECT_FALSE(overview->toPlainText().contains("点光源"));
}

TEST(EntityGuide, AllLessonsAndFgdRefreshAcrossLanguages) {
    EntityGuide guide(nullptr);
    const auto old = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(old, guide); });
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* list = guide.findChild<QListWidget*>("guideClasses");
    ASSERT_TRUE(page && list);
    for (const QString code : {"zh-CN", "en", "ja", "ko", "ru"}) {
        switchUiLanguage(code, guide);
        guide.present({}, nullptr, -1, false, true);
        ASSERT_EQ(list->count(), 11);
        for (int i = 0; i < list->count(); ++i) {
            list->setCurrentRow(i);
            const QString text = page->toPlainText();
            EXPECT_TRUE(text.contains("1. ") && text.contains("3. ") && text.contains("http"))
                << code.toStdString() << " " << list->currentItem()->text().toStdString();
        }
    }
    auto fgd = FgdCatalog::parse(R"(@BaseClass = Base [ ]
        @PointClass base(Base) = custom_effect : "Custom spark" [ style(integer) : "Style" : 3 ])");
    ASSERT_TRUE(fgd);
    guide.present(fgd.value(), nullptr, -1, false, true);
    ASSERT_EQ(list->count(), 12);
    guide.findChild<QLineEdit*>("guideSearch")->setText("Custom spark");
    EXPECT_TRUE(page->toPlainText().contains("Shift+E"));
    guide.present({}, nullptr, -1, false, true);
    EXPECT_FALSE(page->toPlainText().contains("Custom spark"));
}

TEST(EntityGuide, SwitchingMapHidesPreviousGuide) {
    MapWorkspace workspace;
    workspace.show();
    auto* first = workspace.activeDocument();
    ASSERT_TRUE(first);
    auto* action = first->findChild<QAction*>("openEntityGuide");
    ASSERT_TRUE(action);
    action->trigger();
    auto* dialog = first->findChild<QDialog*>("entityGuide");
    ASSERT_TRUE(dialog && dialog->isVisible());
    auto other = workspace.open([](Window&) { return Result<bool>(true); });
    ASSERT_TRUE(other);
    EXPECT_NE(first, workspace.activeDocument());
    EXPECT_FALSE(dialog->isVisible());
}

TEST(EntityGuide, EditorMenuFollowsSelectionAndReopensWithoutWriting) {
    Window window;
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    auto light = draft.createPoint(draft.revision(), {{"classname","light"}, {"origin","64 0 64"}});
    ASSERT_TRUE(light);
    auto sound = draft.createPoint(draft.revision(), {{"classname","ambient_generic"}, {"origin","0 0 16"}});
    ASSERT_TRUE(sound);
    studio->refreshDraft();
    const auto before = draft.document().originalBytes();
    const auto rev = draft.revision();
    auto* action = window.findChild<QAction*>("openEntityGuide");
    auto* button = window.findChild<QPushButton*>("selectionEntityGuide");
    ASSERT_TRUE(action && button);
    editor->locateEntity(light.value(), false);
    action->trigger();
    auto* dialog = window.findChild<QDialog*>("entityGuide");
    ASSERT_TRUE(dialog && dialog->isVisible() && !dialog->isModal());
    auto* overview = dialog->findChild<QTextBrowser*>("guideOverview");
    ASSERT_TRUE(overview);
    EXPECT_TRUE(overview->toPlainText().contains("点光源"));
    editor->locateEntity(sound.value(), false);
    EXPECT_TRUE(overview->toPlainText().contains("ambience/fan.wav"));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(dialog->grab().save(output + "/sound.png"));
    }
    dialog->close();
    editor->locateEntity(light.value(), false);
    button->click();
    EXPECT_TRUE(dialog->isVisible() && overview->toPlainText().contains("点光源"));
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_EQ(draft.revision(), rev);
}
} // namespace
} // namespace gams
