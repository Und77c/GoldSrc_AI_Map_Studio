#include "apps/desktop/walk_entities.h"
#include "apps/desktop/texture_replace_dialog.h"
#include "tests/fixtures/brush_operations.h"
#include "core/map_core/document_edit.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/wire_raster.h"
#include "apps/desktop/vertex_stamps.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/visual_preview.h"
#include "apps/desktop/map_review.h"
#include "apps/desktop/sky_browser.h"
#include "core/assets/sky_face.h"
#include <QTableView>
#include "apps/desktop/compile_options.h"
#include "apps/desktop/window.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/resource_file_dialog.h"
#include "apps/desktop/sound_browser.h"
#include "apps/desktop/sound_range.h"
#include "tests/fixtures/synthetic.h"
#include <QFileSystemModel>
#include "apps/desktop/editor_render.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/game_fgd_profiles.h"
#include <QDirIterator>
#include <QDataStream>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QInputDialog>
#include <QMimeData>
#include <QtMath>
#include <array>
#include <cmath>
#include <numeric>
#include "core/map_core/map_copy.h"
#include "core/map_core/pattern.h"
#include <QSlider>
#include <QScrollBar>
#include <QScopeGuard>
#include <QScreen>
#include <QProcess>
#include <QProgressBar>
#include "apps/desktop/release_updates.h"
#include "services/updates/feed.h"
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QPainter>
#include <QApplication>
#include <QDockWidget>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QTreeView>
#include <QLabel>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QStyleOptionComplex>
#include <QProxyStyle>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTest>
#include <QThreadPool>
#include <QTextBrowser>
#include <QToolBar>
#include <QTabBar>
#include <QToolButton>
#include <QHelpEvent>
#include <QToolTip>
#include <QWheelEvent>
#include <QWidgetAction>
#include <QVector2D>
#include <QWindow>
#include <gtest/gtest.h>
#include <random>
#include <QPaintEvent>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace gams {
namespace {
class EditorLayoutTest : public testing::Test {
  protected:
    QSettings prefs{QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio"};
    void SetUp() override { prefs.remove("editor/layout"); }
    void TearDown() override { prefs.remove("editor/layout"); }
    void trigger(Window& window, const char* id) {
        auto* action = window.findChild<QAction*>(id);
        ASSERT_TRUE(action) << id;
        action->trigger();
        QApplication::processEvents();
    }
    void openRoom(Window& window) {
        window.resize(1240, 800);
        window.show();
        ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
        QApplication::processEvents();
    }
    void inspectDialog(Window& window,const char* action,std::function<void(QDialog&)> inspect) {
        if (QByteArray(action) == "selectionProperties") {
            trigger(window, action);
            auto* dialog = window.findChild<QDialog*>("objectProperties");
            ASSERT_TRUE(dialog && dialog->isVisible() && !dialog->isModal());
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            ASSERT_TRUE(QTest::qWaitForWindowActive(dialog));
            inspect(*dialog);
            return;
        }
        bool visited = false;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            visited = true;
            inspect(*dialog);
        });
        trigger(window,action);
        EXPECT_TRUE(visited);
    }
    void inspectEntities(Window& window, std::function<void(QWidget&)> inspect) {
        trigger(window, "open_entityManager");
        auto* pages = window.findChild<QTabWidget*>("entityManager");
        ASSERT_TRUE(pages && pages->isVisible());
        pages->setCurrentIndex(0);
        inspect(*pages->currentWidget());
        pages->window()->close();
    }
    void capture(Window& window, const QString& name) {
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(window.grab().save(QDir(dir).filePath(name)));
    }
};
TEST_F(EditorLayoutTest, ToolWindowsBelongToTheMapThatOpenedThem) {
    MapWorkspace host;
    host.show();
    // Let the first viewport paint write its renderer description before setting the console marker.
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* first = host.activeDocument();
    first->findChild<QDockWidget*>("editorMessages")->show();
    auto* log = first->findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(log && log->isVisible());
    log->setPlainText("first map");

    auto result = host.open([](Window&) -> Result<bool> { return true; });
    ASSERT_TRUE(result);
    auto* second = result.value();
    second->findChild<QDockWidget*>("editorMessages")->show();
    auto* logView = second->findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(logView);
    QPointer<QWidget> secondLog = logView->parentWidget();
    ASSERT_NE(secondLog.data(), log->parentWidget());
    EXPECT_TRUE(second->centralWidget()->isVisible());
    EXPECT_TRUE(secondLog->isVisible());
    host.requestClose(second);
    ASSERT_TRUE(QTest::qWaitFor([&] { return secondLog.isNull(); }));
    EXPECT_EQ(host.activeDocument(), first);
    first->findChild<QDockWidget*>("editorMessages")->show();
    EXPECT_TRUE(log->isVisible());
    EXPECT_EQ(log->toPlainText(), "first map");
}
TEST_F(EditorLayoutTest, FourViewsRestoreTogetherFromMenuBarAndKeepTheSameDraft) {
    Window window;
    openRoom(window);
    auto* child = window.findChild<QMdiSubWindow*>("mapDocumentWindow");
    auto* area = window.findChild<QMdiArea*>("mapWindowArea");
    auto* dock = window.findChild<QDockWidget*>("mapPropertiesDock");
    auto* messages = window.findChild<QDockWidget*>("editorMessages");
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(child && area && dock && messages && studio && studio->activeDraft());
    const auto* draft = studio->activeDraft();
    const auto bytes = draft->document().originalBytes();
    const auto revision = draft->revision();
    window.resize(1400, 920);
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    QApplication::processEvents();
    const auto frame = window.geometry();
    const auto panelRect = dock->geometry(), messagesRect = messages->geometry();
    ASSERT_TRUE(child->isMaximized());
    ASSERT_EQ(child->mdiArea(), area);
    ASSERT_TRUE(child->windowTitle().contains("room.map"));
    auto* buttons = window.menuBar()->cornerWidget(Qt::TopRightCorner);
    ASSERT_TRUE(buttons && buttons->isVisible());
    QStyleOptionComplex option;
    option.initFrom(buttons);
    option.subControls = QStyle::SC_MdiMinButton | QStyle::SC_MdiNormalButton | QStyle::SC_MdiCloseButton;
    const auto restore = buttons->style()->subControlRect(QStyle::CC_MdiControls, &option,
                                                          QStyle::SC_MdiNormalButton, buttons);
    ASSERT_TRUE(restore.isValid());
    window.findChild<QAction*>("open_entityManager")->trigger();
    window.findChild<QTabWidget*>("entityManager")->setCurrentIndex(1);
    QApplication::processEvents();
    EXPECT_TRUE(studio->isVisible());
    EXPECT_TRUE(buttons->isVisible());
    studio->window()->close();
    capture(window, "map-window-maximized.png");
    QTest::mouseClick(buttons, Qt::LeftButton, {}, restore.center());
    ASSERT_FALSE(child->isMaximized());
    ASSERT_TRUE(child->isVisible());
    EXPECT_LT(child->width(), area->viewport()->width());
    EXPECT_LT(child->height(), area->viewport()->height());
    for (auto name : {"cameraView", "topView", "sideView", "frontView"}) {
        auto* pane = child->findChild<QWidget*>(name);
        ASSERT_TRUE(pane && pane->isVisible()) << name;
    }
    capture(window, "map-window-restored.png");
    child->setGeometry(19, 21, 510, 297);
    const auto restored = child->geometry();
    const QPoint titleBar(child->width() / 2, child->widget()->geometry().top() / 2);
    QTest::mouseMove(child, titleBar);
    QTest::mouseClick(child, Qt::LeftButton, {}, titleBar);
    QTest::mouseDClick(child, Qt::LeftButton, {}, titleBar);
    ASSERT_TRUE(child->isMaximized());
    trigger(window, "toggleMapWindow");
    EXPECT_EQ(child->geometry(), restored);
    EXPECT_EQ(window.geometry(), frame);
    EXPECT_TRUE(dock->isVisible() && !dock->isFloating());
    EXPECT_EQ(dock->geometry().topLeft(), panelRect.topLeft());
    EXPECT_EQ(dock->width(), panelRect.width());
    EXPECT_TRUE(messages->isVisible() && !messages->isFloating());
    EXPECT_EQ(window.dockWidgetArea(messages), Qt::BottomDockWidgetArea);
    EXPECT_EQ(messages->geometry().bottomLeft(), messagesRect.bottomLeft());
    EXPECT_EQ(studio->activeDraft(), draft);
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), bytes);
}

TEST_F(EditorLayoutTest, MapWindowCanBeRecoveredAndRestoresSavedGeometry) {
    Window window;
    openRoom(window);
    auto* child = window.findChild<QMdiSubWindow*>("mapDocumentWindow");
    ASSERT_TRUE(child);
    trigger(window, "toggleMapWindow");
    child->setGeometry(31, 24, 480, 283);
    const auto saved = child->geometry();
    trigger(window, "saveViewLayout");
    child->showMinimized();
    ASSERT_TRUE(child->isMinimized());
    trigger(window, "toggleMapWindow");
    ASSERT_TRUE(child->isMaximized());
    child->close();
    EXPECT_TRUE(child->isHidden());
    EXPECT_TRUE(window.isVisible());
    trigger(window, "toggleMapWindow");
    ASSERT_TRUE(child->isVisible() && child->isMaximized());
    trigger(window, "loadViewLayout");
    EXPECT_FALSE(child->isMaximized());
    EXPECT_EQ(child->geometry(), saved);
    trigger(window, "resetViewLayout");
    EXPECT_TRUE(child->isMaximized());
}

TEST_F(EditorLayoutTest, RetiredToolSettingsDoNotInjectAnFgd) {
    QTemporaryDir temp;
    const auto fgd = temp.filePath("map2prop.fgd");
    ASSERT_TRUE(writeFile(fgd, "@SolidClass = func_map2prop [outname(string)]"));
    const auto base = temp.filePath("base.fgd");
    ASSERT_TRUE(writeFile(base, "@PointClass = custom_point []"));
    prefs.setValue("editor/game/fgds", QStringList{base});
    prefs.setValue("editor/build/useMap2Prop", true);
    prefs.setValue("editor/tools/map2PropFgd", fgd);
    Window first;
    EXPECT_FALSE(first.findChild<QAction*>("configureMap2Prop"));
    auto* studio = dynamic_cast<EntityStudio*>(first.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio);
    EXPECT_FALSE(studio->catalog().classes().contains("func_map2prop"));
    EXPECT_LT(first.findChild<QComboBox*>("editorBrushClass")->findText("func_map2prop"), 0);
    EXPECT_TRUE(studio->catalog().classes().contains("custom_point"));
    ASSERT_TRUE(studio->importFgds({base, fgd}));
    EXPECT_TRUE(studio->catalog().field("func_map2prop", "outname"));
}
TEST(SelectionCurve, RingSeamMatchesSourceCornersInBothDirections) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-48,-40,0},{48,-24,16},"GRID"));
    const auto scene = BrushScene::build(draft);
    const auto& source = scene.brushes.first();
    for (bool right : {false,true}) {
        const auto curve = makeSelectionCurve(draft,source,nullptr,24,12,right);
        ASSERT_TRUE(curve) << curve.error().message.toStdString();
        const auto map = appendMapBrushes(draft.document(), 0, curve.value().brushes);
        ASSERT_TRUE(map);
        const auto& brushes = map.value().entities().first().brushes;
        ASSERT_EQ(brushes.size(),13);
        for (int index : {1,12}) {
            QList<QVector3D> corners{{48,-40,0},{48,-24,0},{48,-40,16},{48,-24,16}};
            QList<BrushPolygon> faces;
            QVector3D lo,hi;
            ASSERT_TRUE(meshBrushPlanes(brushes[index],faces,lo,hi));
            for (const auto& face : faces) for (auto v : face.vertices)
                corners.removeIf([v](auto p){ return (p-v).length()<.01f; });
            EXPECT_TRUE(corners.isEmpty());
        }
        float low=0, high=0;
        for (const auto& edge : curve.value().edges) {
            low=std::min(low,edge.first.y());
            high=std::max(high,edge.first.y());
        }
        if (right) EXPECT_NEAR(low,-104,.05);
        else EXPECT_NEAR(high,40,.05);
    }
    EXPECT_FALSE(makeSelectionCurve(draft,source,nullptr,24,0,false));
}

TEST(SelectionCurve, AdjustableSBendKeepsBothFacingCapsAndEverySharedSection) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({48,240,-5},{166,298,85},"GRID"));
    ASSERT_TRUE(draft.addBox({60,-283,-5},{178,-225,85},"GRID"));
    const auto scene = BrushScene::build(draft);
    constexpr int segments = 12;
    QImage image(630,368,QImage::Format_RGB32);
    image.fill(QColor("#1c242d"));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QList<QVector3D> straight;
    for (int amplitude : {0,16,32,-32}) {
        const auto curve = makeSelectionCurve(draft,scene.brushes[0],&scene.brushes[1],0,segments,
                                              amplitude>=0,CurveRoute::SBend,std::abs(amplitude));
        ASSERT_TRUE(curve) << curve.error().message.toStdString();
        const auto combined = appendMapBrushes(draft.document(), 0, curve.value().brushes);
        ASSERT_TRUE(combined);
        MapDraft check(combined.value());
        const auto mesh = BrushScene::build(check);
        ASSERT_EQ(mesh.brushes.size(),segments+2);
        auto corners = [](const SceneBrush& brush) {
            QList<QVector3D> unique;
            for (const auto& face : brush.faces) for (auto v : face.vertices)
                if (std::none_of(unique.begin(),unique.end(),[&](auto p){ return (p-v).length()<.02f; }))
                    unique.append(v);
            return unique;
        };
        QList<QVector3D> centers;
        for (int k=0; k<=segments; ++k) {
            const auto before = corners(mesh.brushes[k==0 ? 0 : k+1]);
            const auto after = corners(mesh.brushes[k==segments ? 1 : k+2]);
            QVector3D center;
            int count = 0;
            for (auto v : before)
                if (std::any_of(after.begin(),after.end(),[&](auto p){ return (p-v).length()<.03f; })) {
                    center += v;
                    ++count;
                }
            ASSERT_EQ(count,4) << k;
            centers.append(center/4.f);
        }
        EXPECT_LT((centers.first()-QVector3D(107,240,40)).length(),.03f);
        EXPECT_LT((centers.last()-QVector3D(119,-225,40)).length(),.03f);
        if (amplitude==0) straight = centers;
        const auto axis = QVector3D(465,12,0).normalized();
        EXPECT_NEAR(QVector3D::dotProduct(centers[4]-straight[4],axis),-amplitude,.05);
        EXPECT_NEAR(QVector3D::dotProduct(centers[8]-straight[8],axis),amplitude,.05);
        if (amplitude<0) continue;
        painter.save();
        const int column = amplitude/16*210;
        painter.setPen(QColor("#e0edf0"));
        painter.drawText(QRect(column,2,210,28),Qt::AlignCenter,QString("S · %1").arg(amplitude));
        painter.translate(column+105,198);
        painter.scale(.55,-.55);
        painter.translate(-113,-7.5);
        for (int i=0; i<mesh.brushes.size(); ++i) {
            painter.setPen(QPen(i<2 ? QColor("#ff977a") : QColor("#a2d7e3"),1.6));
            painter.setBrush(i<2 ? QColor("#854e40") : QColor("#355965"));
            for (const auto& face : mesh.brushes[i].faces) {
                if (face.inward.z()<.99f) continue;
                QPolygonF plan;
                for (auto v : face.vertices) plan.append({v.x(),v.y()});
                painter.drawPolygon(plan);
            }
        }
        painter.restore();
    }
    painter.end();
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) EXPECT_TRUE(image.save(QDir(dir).filePath("s-bend-widths.png")));
}

TEST_F(EditorLayoutTest, SelectionCurveSwingControlUpdatesAndRestoresThePreview) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({48,240,-5},{166,298,85},"GRID"));
    ASSERT_TRUE(draft.addBox({60,-283,-5},{178,-225,85},"GRID"));
    studio->refreshDraft();
    QApplication::processEvents();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = .82*std::min(top->width()/256.,top->height()/581.);
    auto pick = [&](int x,int y,Qt::KeyboardModifiers mods) {
        QTest::mouseClick(top,Qt::LeftButton,mods,
                          {qRound(top->width()/2.+(x-113)*scale),qRound(top->height()/2.-(y-7.5)*scale)});
    };
    pick(107,269,{});
    pick(119,-254,Qt::ControlModifier);
    auto* button = editor->findChild<QPushButton*>("selectedCurveButton");
    ASSERT_EQ(button->text(),"弯道连接");
    button->click();
    auto* route = editor->findChild<QComboBox*>("selectedCurveRoute");
    auto* swing = editor->findChild<QSpinBox*>("selectedCurveSwing");
    ASSERT_TRUE(swing->isVisible());
    ASSERT_EQ(route->currentData().toInt(),int(CurveRoute::SBend));
    EXPECT_GT(swing->value(),0);
    const auto before = draft.document().originalBytes();
    auto preview = [&] { return appendMapBrushes(draft.document(), 0, editor->pendingCurveBrushes().value()).value(); };
    swing->setValue(16);
    const auto gentle = preview();
    EXPECT_EQ(gentle.entities().first().brushes.size(),10);
    swing->setValue(32);
    const auto deeper = preview();
    EXPECT_EQ(deeper.entities().first().brushes.size(),10);
    EXPECT_NE(deeper.sha256(),gentle.sha256());
    editor->locateEntity(-1, false);
    pick(107,269,{});
    pick(119,-254,Qt::ControlModifier);
    EXPECT_EQ(swing->value(),32);
    EXPECT_EQ(preview().sha256(),deeper.sha256());
    EXPECT_EQ(draft.document().originalBytes(),before);
    QApplication::processEvents();
    capture(window,"s-bend-panel.png");
    QTest::keyClick(top, Qt::Key_Escape);
    EXPECT_TRUE(editor->pendingCurveBrushes().value().isEmpty());
    EXPECT_EQ(draft.document().originalBytes(), before);
}

TEST_F(EditorLayoutTest, SelectionCurvePanelConfirmsRingAndConnectionBeforeF9) {
    prefs.setValue("editor/build/useMap2Curve", true);
    prefs.setValue("editor/build/curveTemplate", "missing-template.map");
    QTemporaryDir tmp;
    Project project;
    project.root = tmp.path();
    project.map = tmp.filePath("room.map");
    project.wads = {tmp.filePath("grid.wad")};
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    ASSERT_TRUE(QFile::copy(fixtures + "room.map", project.map));
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", project.wads.first()));
    const auto original = MapDocument::read(project.map).value();
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    ASSERT_TRUE(window.createProject(project));
    window.show();
    window.findChild<QDockWidget*>("mapTextureDock")->hide();
    QApplication::processEvents();
    auto* editor = dynamic_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-48,-40,0},{48,-24,16},"GRID"));
    ASSERT_TRUE(draft.addBox({-48,24,0},{48,40,16},"GRID"));
    studio->refreshDraft();
    editor->frame();
    const auto before = draft.document().originalBytes();
    const auto revision = draft.revision();
    auto* top = editor->findChild<QWidget*>("topView");
    EXPECT_FALSE(window.findChild<QAction*>("configureMap2Curve"));
    auto* button = editor->findChild<QPushButton*>("selectedCurveButton");
    auto* clear = editor->findChild<QPushButton*>("clearSelectionCurves");
    auto* radius = editor->findChild<QSpinBox*>("selectedCurveRadius");
    auto* segments = editor->findChild<QSpinBox*>("selectedCurveSegments");
    auto* direction = editor->findChild<QComboBox*>("selectedCurveDirection");
    auto* status = editor->findChild<QLabel*>("selectedCurveStatus");
    ASSERT_TRUE(top && button && clear && radius && segments && direction && status);
    EXPECT_FALSE(button->isVisible());
    const auto scale = std::clamp(.82f*std::min(top->width()/288.f,top->height()/288.f),.01f,2.f);
    auto pick = [&](int y, Qt::KeyboardModifiers modifiers) {
        QTest::mouseClick(top,Qt::LeftButton,modifiers,{top->width()/2,qRound(top->height()*.5-y*scale)});
    };
    auto snapshot = [&] { return appendMapBrushes(draft.document(), 0, editor->pendingCurveBrushes().value()).value(); };
    const auto base = original.entities().first().brushes.size() + 2;
    pick(-32,{});
    ASSERT_TRUE(button->isVisible());
    ASSERT_EQ(button->text(),"生成 360° 环形");
    button->click();
    radius->setValue(16);
    segments->setValue(12);
    ASSERT_TRUE(radius->isVisible());
    ASSERT_EQ(snapshot().entities().first().brushes.size(),base+12) << status->text().toStdString();
    const auto ring = snapshot().sha256();
    direction->setCurrentIndex(1-direction->currentIndex());
    EXPECT_NE(snapshot().sha256(),ring);
    QTest::keyClick(top,Qt::Key_Return);
    ASSERT_EQ(draft.document().entities().first().brushes.size(),base+12);
    EXPECT_EQ(draft.revision(),revision+1);
    EXPECT_TRUE(editor->pendingCurveBrushes().value().isEmpty());
    editor->undo(false);
    EXPECT_EQ(snapshot().originalBytes(),before);
    pick(-32,{});
    pick(32,Qt::ControlModifier);
    ASSERT_EQ(button->text(),"弯道连接");
    button->click();
    auto* route = editor->findChild<QComboBox*>("selectedCurveRoute");
    ASSERT_TRUE(route && route->isVisible());
    EXPECT_EQ(route->currentData().toInt(),int(CurveRoute::SBend));
    ASSERT_EQ(snapshot().entities().first().brushes.size(),base+8) << status->text().toStdString();
    route->setCurrentIndex(route->findData(int(CurveRoute::Direct)));
    EXPECT_EQ(snapshot().entities().first().brushes.size(),base+1);
    route->setCurrentIndex(route->findData(int(CurveRoute::Arc)));
    direction->setCurrentIndex(0);
    segments->setValue(8);
    ASSERT_FALSE(radius->isVisible());
    ASSERT_EQ(snapshot().entities().first().brushes.size(),base+8) << status->text().toStdString();
    QApplication::processEvents();
    const auto image = top->grab().toImage();
    int cyan = 0;
    for (int y=0;y<image.height();++y) for (int x=0;x<image.width();++x) {
        const auto c = image.pixelColor(x,y);
        if (c.green()>185 && c.blue()>195 && c.red()<115) ++cyan;
    }
    EXPECT_GT(cyan,30);
    capture(window,"selection-curve-panel.png");

    auto* confirm = editor->findChild<QPushButton*>("confirmSelectionCurves");
    ASSERT_TRUE(confirm && confirm->isVisible());
    confirm->click();
    ASSERT_EQ(draft.document().entities().first().brushes.size(),base+8);
    EXPECT_TRUE(editor->pendingCurveBrushes().value().isEmpty());
    const auto confirmed = draft.document().originalBytes();
    editor->locateEntity(-1, false);
    pick(-32,{});
    button->click();
    ASSERT_FALSE(editor->pendingCurveBrushes().value().isEmpty());
    const auto native = qEnvironmentVariable("GAMS_TEST_MAP2CURVE_ZHLT");
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::ZHLT));
    window.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
    inspectDialog(window,"compileEditorDraft",[](QDialog& d) {
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    ASSERT_TRUE(QTest::qWaitFor([&] { return !window.busy(); },60000));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(),1);
    QDir output(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(output.filePath("manifest.json")), log(output.filePath("build.log"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly) && log.open(QIODevice::ReadOnly));
    const auto build = QJsonDocument::fromJson(manifest.readAll()).object();
    ASSERT_EQ(build["status"],"succeeded") << log.readAll().toStdString();
    EXPECT_EQ(build["stages"].toArray().size(),4);
    EXPECT_EQ(MapDocument::read(output.filePath("level.map")).value().entities().first().brushes.size(),base+8);
    if (!native.isEmpty()) {
        const auto bsp = readBsp(output.filePath("level.bsp"));
        ASSERT_TRUE(bsp);
        QFile file(output.filePath("level.bsp"));
        ASSERT_TRUE(file.open(QIODevice::ReadOnly) && file.seek(bsp.value().lumps[3].offset));
        QDataStream input(&file);
        input.setByteOrder(QDataStream::LittleEndian);
        input.setFloatingPointPrecision(QDataStream::SinglePrecision);
        QList<QVector3D> midpointCorners{{72,0,16},{88,0,16}};
        for (qint64 i=0;i<bsp.value().lumps[3].count;++i) {
            float x,y,z;
            input >> x >> y >> z;
            midpointCorners.removeIf([&](QVector3D p){ return (p-QVector3D(x,y,z)).length()<.1f; });
        }
        EXPECT_TRUE(midpointCorners.isEmpty());
    }
    EXPECT_EQ(draft.document().originalBytes(),confirmed);
    clear->click();
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
    EXPECT_EQ(MapDocument::read(project.map).value().originalBytes(),original.originalBytes());
    editor->locateEntity(-1, false);
    pick(32,{});
    button->click();
    ASSERT_FALSE(editor->pendingCurveBrushes().value().isEmpty());
    ASSERT_TRUE(BrushSelection::transform(draft, BrushScene::build(draft), {{draft.entityIdAt(0), base-1}}, {0,8,0}, 0, 1, 0, false));
    studio->refreshDraft();
    EXPECT_EQ(snapshot().originalBytes(),draft.document().originalBytes());
}

// Synthetic XZ stroke patterned after the loop-with-tail gesture, in map units.
TEST(PatternTest, ProjectsNestedInkAndOutlineOnEachDrawingPlane) {
    QImage image(20,20,QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    {
        QPainter p(&image);
        p.fillRect(QRect(0,0,20,20),Qt::black);
        p.fillRect(QRect(4,4,12,12),Qt::white);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(QRect(8,8,4,4),Qt::black);
        p.fillRect(QRect(0,0,3,3),Qt::transparent);
    }
    PatternDesign design;
    design.path = bitmapPattern(image,64);
    design.anchor = {140,-110,240};
    design.height = 100;
    design.depth = 12;
    for (int axis=0; axis<3; ++axis) for (int width : {0,4}) {
        design.axis = axis;
        design.wallWidth = width;
        MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(draft.addPattern(design,"GRID"));
        const auto scene = BrushScene::build(draft);
        ASSERT_FALSE(scene.brushes.isEmpty());
        const int h = axis == 0 ? 1 : 0, v = axis == 2 ? 1 : 2;
        auto covers = [&](double x,double y) {
            QVector3D p(design.anchor[0],design.anchor[1],design.anchor[2]);
            p[h] += x;
            p[v] += y;
            p[axis] += 6;
            return std::any_of(scene.brushes.begin(),scene.brushes.end(),[&](const auto& brush) {
                return std::all_of(brush.faces.begin(),brush.faces.end(),[&](const auto& face) {
                    return QVector3D::dotProduct(p,face.inward) >= face.distance-.001;
                });
            });
        };
        EXPECT_EQ(covers(0,0),width==0); // Island inside the hole.
        EXPECT_FALSE(covers(20,0));
        EXPECT_EQ(covers(40,0),width==0);
        EXPECT_TRUE(covers(49,0));
        EXPECT_FALSE(covers(-43,43)); // The transparent corner stays at the upper left.
        EXPECT_EQ(covers(-43,-43),width==0);
    }
    QPainterPath block;
    block.addRect(0,0,10,10);
    design.path = block;
    design.wallWidth = 0;
    const auto rectangle = patternGeometry(design);
    ASSERT_TRUE(rectangle);
    ASSERT_EQ(rectangle.value().size(),1);
    EXPECT_EQ(rectangle.value().first().size(),6);
    design.anchor = {32760,32760,32760};
    EXPECT_FALSE(patternGeometry(design));
    design.path = {};
    EXPECT_FALSE(patternGeometry(design));
}

TEST_F(EditorLayoutTest, PatternDialogCreatesTextAndPngAsUndoableBrushes) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    const auto before = draft.document().originalBytes();
    QTemporaryDir temp;
    QImage logo(36,36,QImage::Format_ARGB32);
    logo.fill(Qt::transparent);
    {
        QPainter p(&logo);
        p.fillRect(2,2,32,32,Qt::black);
        p.fillRect(8,8,20,20,Qt::white);
        p.fillRect(14,14,8,8,Qt::black);
    }
    const auto path = temp.filePath("sample.png");
    ASSERT_TRUE(logo.save(path));
    for (int source : {-1,0,1}) {
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
        auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
        shape->setCurrentText("文字 / PNG 图案");
        auto* pane = editor->findChild<QWidget*>(source==1 ? "frontView" : "topView");
        QApplication::processEvents();
        bool visited = false;
        int count = 0;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&]{ if (dialog->isVisible()) dialog->reject(); });
            visited = true;
            auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            auto* input = dialog->findChild<QLineEdit*>("patternText");
            if (source == 0 && !qEnvironmentVariableIsEmpty("GAMS_LAYOUT_SCREENSHOTS"))
                EXPECT_TRUE(dialog->grab().save(QDir(qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS")).filePath("pattern-hui.png")));
            input->clear();
            EXPECT_FALSE(ok->isEnabled());
            if (source < 0) return;
            if (source == 0) {
                input->setText("GAMS");
            } else {
                dialog->findChild<QComboBox*>("patternSource")->setCurrentIndex(1);
                auto* filename = dialog->findChild<QLineEdit*>("patternFile");
                filename->setText(temp.filePath("missing.png"));
                EXPECT_FALSE(ok->isEnabled());
                filename->setText(path);
                dialog->findChild<QComboBox*>("patternMode")->setCurrentIndex(1);
            }
            dialog->findChild<QSlider*>("patternPrecision")->setValue(96);
            dialog->findChild<QSpinBox*>("patternDepth")->setValue(16);
            ASSERT_TRUE(ok->isEnabled());
            const auto message = dialog->findChild<QLabel*>("patternStatus")->text();
            count = QRegularExpression("[0-9]+").match(message).captured().toInt();
            ASSERT_GT(count,0);
            const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
            if (!dir.isEmpty())
                EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath(source==0 ? "pattern-text.png" : "pattern-png.png")));
            ok->click();
        });
        QTest::mouseClick(pane,Qt::LeftButton,{},pane->rect().center());
        QApplication::processEvents();
        ASSERT_TRUE(visited);
        if (source >= 0) {
            EXPECT_EQ(BrushScene::build(draft).brushes.size(),count);
            editor->frame();
            QApplication::processEvents();
            capture(window,source==0 ? "text-in-editor.png" : "png-in-editor.png");
            editor->undo(false);
        }
        EXPECT_EQ(draft.document().originalBytes(),before);
    }
}

FreehandStroke loopWithTail() {
    const QList<QPointF> xz{{-115, 85}, {-119, 78}, {-119, 50}, {-115, 42}, {-102, 26}, {-84, 19}, {-66, 16},
                            {-38, 16},  {-24, 23},  {-12, 32},  {-3, 44},   {1, 55},    {1, 76},   {-4, 80},
                            {-29, 80},  {-37, 79},  {-39, 73},  {-39, 54},  {-31, 46},  {-20, 42}, {0, 36},
                            {29, 34},   {47, 35},   {66, 39},   {84, 40},   {95, 46},   {111, 47}, {120, 54}};
    FreehandStroke stroke;
    for (auto p : xz)
        stroke.points.append({p.y(), p.x()});
    stroke.axis = 1;
    stroke.base = -100;
    stroke.width = 16;
    stroke.depth = 64;
    stroke.grid = 1;
    stroke.tolerance = 2;
    return stroke;
}

TEST(FreehandStrokeTest, StoredRidgesReloadAndReplaceOnlyThePickedRun) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QFile source(dir.filePath("source.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    source.write("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    source.close();
    MapDraft draft(MapDocument::read(source.fileName()).value(),source.fileName());
    FreehandStroke ridge;
    ridge.points={{-96,-32},{0,20},{96,-32}};
    ridge.pointsAreControls=true; ridge.terrain=StrokeTerrain::Mountain; ridge.axis=1;
    ridge.pointHeights={0,77.25,28}; ridge.grid=4; ridge.smoothing=.35; ridge.seed=3197;
    ridge.base=12; ridge.width=24; ridge.depth=56; ridge.terrainSegments=12;
    ASSERT_TRUE(draft.addFreehand(ridge,"ROCK",true,.5));
    const int owner=draft.entityIdAt(0);
    StoredRidge first;
    ASSERT_TRUE(draft.readRidge(owner,2,first));
    EXPECT_EQ(first.stroke,ridge);
    BrushKeys members;
    for (int i = 0; i < first.count; ++i) members.insert({owner,i});
    const auto bound = draft.convertBrushes(members,"func_wall");
    ASSERT_TRUE(bound);
    const int hill = bound.value().cbegin()->first;
    StoredRidge grouped;
    ASSERT_TRUE(draft.readRidge(hill,2,grouped));
    auto taller = ridge;
    taller.depth += 16;
    ASSERT_TRUE(draft.replaceRidge(grouped,taller));
    const auto groupedScene = BrushScene::build(draft);
    ASSERT_FALSE(groupedScene.brushes.isEmpty());
    const auto group = groupedScene.brushes.first().group;
    EXPECT_FALSE(group.isNull());
    for (const auto& b : groupedScene.brushes) EXPECT_EQ(b.group,group);
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.undo());
    ridge.terrain=StrokeTerrain::Cliff; ridge.closed=true; ridge.axis=2;
    ridge.points={{-96,-64},{96,-64},{96,64},{-96,64}}; ridge.pointHeights={28,92,0,44};
    ASSERT_TRUE(draft.addFreehand(ridge,"CLIFF",false,.25));
    ASSERT_TRUE(draft.addBox({160,0,0},{192,32,32},"GRID"));
    const auto path=dir.filePath("ridges.map");
    const auto save=PendingMapCopy::prepare(draft,draft.revision(),path);
    ASSERT_TRUE(save);
    ASSERT_TRUE(save.value()->publish(draft));
    const auto disk=MapDocument::read(path);
    ASSERT_TRUE(disk);
    MapDraft reopened(disk.value(),path);
    const auto before=reopened.document().originalBytes();
    StoredRidge second;
    QByteArray crlf=before;
    crlf.replace("\n","\r\n");
    MapDraft windowsMap(MapDocument::parse(crlf).value());
    EXPECT_TRUE(windowsMap.readRidge(owner,first.count+3,second));
    QByteArray legacy;
    for (const auto& line : before.split('\n'))
        if (!line.startsWith("// GAMS-RIDGE-")) legacy+=line+'\n';
    MapDraft older(MapDocument::parse(legacy).value());
    EXPECT_FALSE(older.readRidge(owner,first.count+3,second));
    ASSERT_TRUE(reopened.readRidge(owner,first.count+3,second));
    EXPECT_EQ(second.stroke,ridge);
    EXPECT_EQ(second.first,first.count);
    EXPECT_EQ(second.texture,"CLIFF");
    EXPECT_EQ(second.textureScale,.25);
    EXPECT_TRUE(second.valve220);
    const auto originalCount=reopened.document().entities()[0].brushes.size();
    const auto originalRevision=reopened.revision();
    ASSERT_TRUE(reopened.replaceRidge(second,ridge));
    EXPECT_EQ(reopened.revision(),originalRevision);
    ridge.pointHeights[1]=120;
    ridge.terrainSegments=20;
    ASSERT_TRUE(reopened.replaceRidge(second,ridge));
    EXPECT_EQ(reopened.revision(),originalRevision+1);
    EXPECT_FALSE(reopened.replaceRidge(second,ridge));
    StoredRidge changed,other;
    ASSERT_TRUE(reopened.readRidge(owner,first.count+1,changed));
    EXPECT_EQ(changed.stroke,ridge);
    EXPECT_EQ(changed.texture,second.texture);
    EXPECT_EQ(changed.textureScale,.25);
    EXPECT_NE(changed.count,second.count);
    EXPECT_EQ(reopened.document().entities()[0].brushes.size(),originalCount+changed.count-second.count);
    ASSERT_TRUE(reopened.readRidge(owner,first.count-1,other));
    EXPECT_EQ(other.stroke,first.stroke);
    EXPECT_TRUE(reopened.document().originalBytes().endsWith(before.mid(disk.value().entities()[0].brushes.last().span.begin)));
    ASSERT_TRUE(reopened.undo());
    EXPECT_EQ(reopened.document().originalBytes(),before);
    ASSERT_TRUE(BrushSelection::transform(reopened, BrushScene::build(reopened), {{owner, first.count+1}}, {4,0,0}, 0, 1, 0, false));
    EXPECT_FALSE(reopened.readRidge(owner,first.count,changed));
    EXPECT_TRUE(reopened.readRidge(owner,0,other));
}

TEST(FreehandStrokeTest, ElevationHandlesUseTheBuiltCrestVerticesInPathOrder) {
    for (auto terrain : {StrokeTerrain::Mountain,StrokeTerrain::Cliff}) for (int axis=0; axis<3; ++axis) {
        FreehandStroke s;
        s.axis=axis; s.terrain=terrain; s.base=12; s.depth=72; s.width=32;
        s.points={{-120,0},{0,40},{72,36},{120,0}};
        s.smoothing=.6;
        s.pointsAreControls=true;
        QList<PrimitivePoint> handles;
        for (bool closed : {false,true}) {
            if (closed) s.points={{-120,-100},{120,-100},{120,100},{-120,100}};
            s.closed=closed;
            s.pointHeights={};
            for (bool manual : {false,true}) {
                if (manual) s.pointHeights={32,100,64,20};
                const auto geometry=freehandGeometry(s,&handles);
                ASSERT_TRUE(geometry);
                ASSERT_EQ(handles.size(),s.points.size());
                for (int i=0; i<handles.size(); ++i) {
                    const auto& point=handles[i];
                    EXPECT_TRUE(std::any_of(geometry.value().begin(),geometry.value().end(),
                        [&](const auto& solid){return solid.last().contains(point);}));
                    EXPECT_LE(std::abs(point[(axis+1)%3]-s.points[i].x()),32);
                    EXPECT_LE(std::abs(point[(axis+2)%3]-s.points[i].y()),32);
                    if (manual) EXPECT_NEAR(point[axis]-s.base,s.pointHeights[i],.001);
                }
            }
        }
        s.points.clear();
        EXPECT_FALSE(freehandGeometry(s,&handles));
        EXPECT_TRUE(handles.isEmpty());
    }
}

TEST(FreehandStrokeTest, IndependentHeightsFollowControlsAndInterpolateByDistance) {
    for (auto terrain : {StrokeTerrain::Mountain,StrokeTerrain::Cliff}) for (int axis=0; axis<3; ++axis) {
        FreehandStroke s;
        s.axis=axis; s.terrain=terrain; s.base=-8; s.width=24; s.depth=48; s.terrainSegments=16;
        s.points={{0,0},{64,0},{256,0}};
        s.pointHeights={32,160,16};
        s.smoothing=.8;
        s.integerPoints=true;
        const auto geometry=freehandGeometry(s);
        ASSERT_TRUE(geometry);
        auto crestAt=[&](double x) {
            double peak=s.base;
            for (const auto& solid : geometry.value()) for (const auto& p : solid.last())
                if (std::abs(p[(axis+1)%3]-x)<.01) peak=std::max(peak,p[axis]);
            return peak-s.base;
        };
        EXPECT_EQ(crestAt(0),32);
        EXPECT_EQ(crestAt(32),96);
        EXPECT_EQ(crestAt(64),160);
        EXPECT_EQ(crestAt(160),88);
        EXPECT_EQ(crestAt(256),16);
        MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(draft.addFreehand(s,"GRID"));
        const auto scene=BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(),geometry.value().size());
        double committedPeak=s.base;
        for (const auto& brush : scene.brushes) committedPeak=std::max(committedPeak,double(brush.high[axis]));
        EXPECT_NEAR(committedPeak-s.base,160,.02);
        s.pointHeights={};
        const auto automatic=freehandGeometry(s);
        ASSERT_TRUE(automatic);
        s.pointHeights={0,0,0};
        ASSERT_EQ(freehandGeometry(s).value(),automatic.value());
        s.pointHeights={24};
        EXPECT_FALSE(freehandGeometry(s));
        s.pointHeights={24,65000,16};
        const auto tall = freehandGeometry(s);
        ASSERT_TRUE(tall);
        double highest = s.base;
        for (const auto& solid : tall.value()) for (const auto& p : solid.last())
            highest = std::max(highest,p[axis]);
        EXPECT_EQ(highest - s.base,65000);
        s.pointHeights={24,-1,16};
        EXPECT_FALSE(freehandGeometry(s));
        s.closed=true;
        s.points={{0,0},{96,0},{96,96},{0,96}};
        s.pointHeights={112,32,96,24};
        const auto loop=freehandGeometry(s);
        ASSERT_TRUE(loop);
        double seamPeak=0, approachPeak=0;
        for (const auto& solid : loop.value()) for (const auto& p : solid.last()) {
            const double x=p[(axis+1)%3], y=p[(axis+2)%3];
            if (x==y && x<24) seamPeak=std::max(seamPeak,p[axis]-s.base);
            if (y==48 && x<24) approachPeak=std::max(approachPeak,p[axis]-s.base);
        }
        EXPECT_EQ(seamPeak,112);
        EXPECT_EQ(approachPeak,68);
        s.closed=false; s.integerPoints=false;
        s.points={{-128,0},{0,32},{128,0}};
        s.pointHeights={24,132,32};
        const auto smooth=freehandGeometry(s);
        ASSERT_TRUE(smooth);
        // At this symmetric bend the rounded arc midpoint has a vertical cross section at x=0.
        double mid=0;
        for (const auto& solid : smooth.value()) for (const auto& p : solid.last())
            if (std::abs(p[(axis+1)%3])<.001) mid=std::max(mid,p[axis]-s.base);
        EXPECT_NEAR(mid,132,.001);
    }
}

TEST(FreehandStrokeTest, TerrainFollowsBendsAndClosedRidgesLeaveTheCentreEmpty) {
    for (int axis=0; axis<3; ++axis) for (auto terrain : {StrokeTerrain::Mountain,StrokeTerrain::Cliff}) {
        FreehandStroke s;
        s.terrain=terrain; s.axis=axis; s.base=8; s.depth=48; s.width=40; s.seed=93;
        s.points={{-96,-64},{96,-64},{96,64},{-96,64}};
        for (bool closed : {false,true}) {
            s.closed=closed; s.integerPoints=closed;
            MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
            const auto before=draft.document().originalBytes();
            const auto geometry=freehandGeometry(s);
            ASSERT_TRUE(geometry) << geometry.error().message.toStdString();
            ASSERT_TRUE(draft.addFreehand(s,"GRID"));
            const auto scene=BrushScene::build(draft);
            EXPECT_EQ(scene.brushes.size(),geometry.value().size());
            float peak=0;
            for (const auto& brush : scene.brushes) {
                ASSERT_EQ(brush.faces.size(),5);
                EXPECT_NEAR(brush.low[axis],8,.01);
                peak=std::max(peak,brush.high[axis]);
            }
            EXPECT_NEAR(peak,56,.02);
            auto covers=[&](int x,int y) {
                QVector3D p;
                p[axis]=8.5; p[(axis+1)%3]=x; p[(axis+2)%3]=y;
                return std::any_of(scene.brushes.begin(),scene.brushes.end(),[&](const auto& brush) {
                    return std::all_of(brush.faces.begin(),brush.faces.end(),[&](const auto& face) {
                        return QVector3D::dotProduct(p,face.inward)>=face.distance-.01;
                    });
                });
            };
            EXPECT_TRUE(covers(0,-64)); EXPECT_TRUE(covers(96,0)); EXPECT_TRUE(covers(0,64));
            EXPECT_FALSE(covers(0,0)); EXPECT_EQ(covers(-96,0),closed);
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(),before);
        }
        s.closed=false;
        s.points={{-64,-64},{64,64},{-64,64},{64,-64}};
        EXPECT_FALSE(freehandGeometry(s));
    }
}

TEST(FreehandStrokeTest, OpenCurvedWallUsesSharedCrossSections) {
    FreehandStroke s;
    s.width = 16;
    s.points = {{18,28},{150,28},{222,48},{249,76},{274,116},{292,160},
                {292,226},{268,252},{218,272},{150,272},{105,263},{90,248}};
    const auto geometry = freehandGeometry(s);
    ASSERT_TRUE(geometry);
    const auto& solids = geometry.value();
    const auto output = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!output.isEmpty()) {
        QImage image(328,304,QImage::Format_RGB32);
        image.fill(QColor("#1c242d"));
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor("#a4d9e9"),1.25));
        painter.setBrush(QColor("#344753"));
        for (const auto& solid : solids) {
            QPolygonF polygon;
            for (const auto& p : solid.first()) polygon.append({p[0],p[1]});
            painter.drawPolygon(polygon);
        }
        painter.end();
        EXPECT_TRUE(image.save(QDir(output).filePath("open-curve-brushes.png")));
    }

    const auto segments = s.points.size()-1;
    ASSERT_EQ(solids.size(),segments);
    double area = 0, pathLength = 0;
    for (qsizetype i = 0; i < segments; ++i) {
        const auto& cap = solids[i].first();
        ASSERT_EQ(cap.size(),4);
        QPolygonF polygon;
        for (const auto& p : cap) polygon.append({p[0],p[1]});
        const QLineF leg(s.points[i],s.points[i+1]);
        EXPECT_TRUE(polygon.containsPoint(leg.center(),Qt::OddEvenFill));
        pathLength += leg.length();
        for (int j = 0; j < 4; ++j) {
            const auto a = polygon[j], b = polygon[(j+1)%4], c = polygon[(j+2)%4];
            EXPECT_GT((b.x()-a.x())*(c.y()-b.y())-(b.y()-a.y())*(c.x()-b.x()),0.);
            area += .5*(a.x()*b.y()-a.y()*b.x());
        }
        if (i > 0) {
            int shared = 0;
            for (const auto& p : cap) shared += solids[i-1].first().contains(p);
            EXPECT_EQ(shared,2);
        }
    }
    EXPECT_NEAR(area,s.width*pathLength,1e-6);
}

TEST(FreehandStrokeTest, CrossingLoopKeepsItsHoleAndBothTails) {
    for (bool integral : {false, true}) {
        auto stroke = loopWithTail();
        stroke.integerPoints = integral;
        MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        const auto added = draft.addFreehand(stroke, "GRID");
        ASSERT_TRUE(added) << added.error().message.toStdString();
        const auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(), draft.document().entities().first().brushes.size());
        auto covers = [&](float x, float z) {
            QVector3D sample(x, -70, z);
            return std::any_of(scene.brushes.cbegin(), scene.brushes.cend(), [&](const auto& brush) {
                return std::all_of(brush.faces.cbegin(), brush.faces.cend(), [&](const auto& face) {
                    return QVector3D::dotProduct(face.inward, sample) >= face.distance - .01f;
                });
            });
        };
        EXPECT_TRUE(covers(-118, 66));
        EXPECT_TRUE(covers(-6, 37));
        EXPECT_TRUE(covers(100, 46));
        EXPECT_FALSE(covers(-18, 60)); // The loop's interior.
        EXPECT_FALSE(covers(60, 60));
        const auto output = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!integral && !output.isEmpty()) {
            EditorCamera camera;
            camera.yaw = 103;
            camera.pitch = -19;
            camera.eye = QVector3D(0, -68, 49) - camera.forward() * 220.f;
            QImage stone(2, 2, QImage::Format_ARGB32);
            stone.fill(QColor(176, 169, 149));
            const auto image = renderMap(scene, camera, {720, 360}, {{"GRID", stone}}, -1, -1);
            EXPECT_TRUE(image.save(QDir(output).filePath("freehand-loop.png")));
        }
    }
}

TEST(FreehandStrokeTest, ClosedWallKeepsHoleAndFillCoversCenterInAllPlanes) {
    for (int axis = 0; axis < 3; ++axis) {
        FreehandStroke s;
        s.axis = axis;
        s.closed = true;
        s.width = 8;
        s.points = {{0,0}, {48,0}, {64,16}, {64,64}, {0,64}};
        for (bool fill : {false, true}) {
            s.fillClosed = fill;
            for (double smoothing : {0., 1.}) {
                s.smoothing = smoothing;
                MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
                ASSERT_TRUE(draft.addFreehand(s, "GRID"));
                const auto scene = BrushScene::build(draft);
                auto covers = [&](double x, double y) {
                    QVector3D p;
                    p[axis] = 32;
                    p[(axis+1)%3] = x;
                    p[(axis+2)%3] = y;
                    return std::any_of(scene.brushes.begin(),scene.brushes.end(),[&](const auto& brush) {
                        return std::all_of(brush.faces.begin(),brush.faces.end(),[&](const auto& face) {
                            return QVector3D::dotProduct(p,face.inward) >= face.distance - .01;
                        });
                    });
                };
                EXPECT_EQ(covers(32,32),fill);
                EXPECT_TRUE(covers(1,32));
                EXPECT_TRUE(covers(1,63)); // The square corner survives full smoothing.
                EXPECT_FALSE(covers(-10,32));
            }
        }
    }
}

TEST(FreehandStrokeTest, RetracedWallHasOneLayerOfMaterial) {
    FreehandStroke stroke;
    stroke.points = {{0, 0}, {96, 0}, {32, 0}, {64, 0}};
    stroke.width = 16;
    const auto geometry = freehandGeometry(stroke);
    ASSERT_TRUE(geometry) << geometry.error().message.toStdString();
    double area = 0;
    for (const auto& solid : geometry.value()) {
        const auto& cap = solid.first();
        for (int i = 0; i < cap.size(); ++i) {
            const auto& a = cap[i];
            const auto& b = cap[(i + 1) % cap.size()];
            area += (a[0] * b[1] - a[1] * b[0]) * .5;
        }
    }
    EXPECT_NEAR(area, 96 * 16, .01);
}

TEST(FreehandStrokeTest, WallsTurnInThreePlanesAndClosedCrossingsFillBothLobes) {
    for (int axis = 0; axis < 3; ++axis) {
        FreehandStroke stroke;
        stroke.axis = axis;
        stroke.points = {{0, 0}, {32, 0}, {32, 32}};
        stroke.base = 16;
        stroke.depth = 24;
        stroke.width = 8;
        MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(draft.addFreehand(stroke, "GRID"));
        const auto scene = BrushScene::build(draft);
        ASSERT_FALSE(scene.brushes.isEmpty());
        auto inside = [&](double u, double v) {
            QVector3D p;
            p[axis] = 24;
            p[(axis + 1) % 3] = u;
            p[(axis + 2) % 3] = v;
            return std::any_of(scene.brushes.begin(), scene.brushes.end(), [&](const SceneBrush& brush) {
                return std::all_of(brush.faces.begin(), brush.faces.end(), [&](const auto& f) {
                    return QVector3D::dotProduct(p, f.inward) >= f.distance - .01f;
                });
            });
        };
        EXPECT_TRUE(inside(10, 2));
        EXPECT_TRUE(inside(30, 20));
        EXPECT_FALSE(inside(12, 16));
        for (const auto& brush : scene.brushes) {
            EXPECT_NEAR(brush.low[axis], 16, .01);
            EXPECT_NEAR(brush.high[axis], 40, .01);
        }
        const auto before = draft.document().originalBytes();
        stroke.closed = true;
        stroke.points = {{0, 0}, {64, 48}, {0, 48}, {64, 0}, {0, 0}};
        ASSERT_TRUE(draft.addFreehand(stroke, "GRID"));
        EXPECT_EQ(draft.document().entities().first().brushes.size(),scene.brushes.size()+2);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), before);
        stroke.points={{0,0},{1,0},{0,0}};
        EXPECT_FALSE(draft.addFreehand(stroke,"GRID"));
        EXPECT_EQ(draft.document().originalBytes(), before);
    }
}

TEST_F(EditorLayoutTest, FreehandDrawingBuildsWallAndConcaveProfileFromF9) {
    QTemporaryDir temp;
    Project project;
    project.root = temp.path();
    project.map = temp.filePath("room.map");
    project.wads = {temp.filePath("grid.wad")};
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    ASSERT_TRUE(QFile::copy(fixtures + "room.map", project.map));
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", project.wads.first()));
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440, 900);
    ASSERT_TRUE(window.createProject(project));
    window.show();
    QApplication::processEvents();
    auto* editor = dynamic_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    const auto original = draft.document().originalBytes();
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* top = editor->findChild<QWidget*>("topView");
    auto* width = editor->findChild<QDoubleSpinBox*>("freehandWidth");
    auto* depth = editor->findChild<QDoubleSpinBox*>("primitiveThickness");
    ASSERT_TRUE(shape && top && width && depth);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("8");
    auto draw = [&](QList<QPoint> points, QWidget* xz = nullptr) {
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
        shape->setCurrentText("自由画线");
        ASSERT_TRUE(width->isVisible());
        QApplication::processEvents();
        editor->frame();
        auto* view = xz ? xz : top;
        const float scale = std::clamp(
            .82f * std::min(view->width() / 288.f, view->height() / (xz ? 160.f : 288.f)), .01f, 2.f);
        auto pixel = [&](QPoint p) {
            return QPoint(qRound(view->width() * .5 + p.x() * scale),
                          qRound(view->height() * .5 - (p.y() - (xz ? 64 : 0)) * scale));
        };
        QTest::mousePress(view, Qt::LeftButton, {}, pixel(points.first()));
        for (auto p : points.sliced(1))
            QTest::mouseMove(view, pixel(p));
        QTest::mouseRelease(view, Qt::LeftButton, {}, pixel(points.last()));
    };
    const QList<QPoint> line{{-96, -64}, {-72, -64}, {-32, -64}};
    const QList<QPoint> concave{{16, 8}, {96, 8}, {96, 32}, {48, 32}, {48, 80}, {16, 80}, {16, 8}};
    draw(line);
    QTest::keyClick(top, Qt::Key_Escape);
    EXPECT_EQ(draft.document().originalBytes(), original);
    draw(line);
    width->setValue(24);
    depth->setValue(16);
    QTest::keyClick(top, Qt::Key_Return);
    const auto baseline = MapDocument::parse(original).value().entities().first().brushes.size();
    ASSERT_EQ(draft.document().entities().first().brushes.size(), baseline + 1);
    const auto wall = BrushScene::build(draft).brushes.last();
    EXPECT_NEAR(wall.high.y() - wall.low.y(), 24, .01);
    EXPECT_NEAR(wall.high.z() - wall.low.z(), 16, .01);
    EXPECT_TRUE(width->isEnabled());
    const auto wallOnly = draft.document().originalBytes();
    draw(concave);
    auto* mode = editor->findChild<QComboBox*>("freehandMode");
    ASSERT_TRUE(mode && mode->isEnabled());
    EXPECT_TRUE(width->isEnabled());
    mode->setCurrentText("填满轮廓");
    EXPECT_FALSE(width->isEnabled());
    QApplication::processEvents();
    capture(window, "freehand-preview.png");
    EXPECT_EQ(draft.document().originalBytes(), wallOnly);
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_EQ(draft.document().entities().first().brushes.size(), baseline + 5);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), wallOnly);
    editor->undo(true);
    auto* xz = editor->findChild<QWidget*>("frontView");
    ASSERT_TRUE(xz);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("1");
    width->setValue(16);
    depth->setValue(64);
    QList<QPoint> loop;
    for (auto p : loopWithTail().points)
        loop.append(QPoint(qRound(p.y()), qRound(p.x())));
    draw(loop, xz);
    QTest::keyClick(xz, Qt::Key_Return);
    ASSERT_GT(draft.document().entities().first().brushes.size(), baseline + 5);
    const auto native = qEnvironmentVariable("GAMS_TEST_FREEHAND_ZHLT");
    window.findChild<QComboBox*>("family")->setCurrentIndex(
        int(native.isEmpty() ? Family::Mock : Family::ZHLT));
    window.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
    inspectDialog(window, "compileEditorDraft",
                  [](QDialog& d) { d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click(); });
    ASSERT_TRUE(QTest::qWaitFor([&] { return !window.busy(); }, 60000));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    QDir out(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(out.filePath("manifest.json")), log(out.filePath("build.log"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly) && log.open(QIODevice::ReadOnly));
    const auto build = QJsonDocument::fromJson(manifest.readAll()).object();
    ASSERT_EQ(build["status"], "succeeded") << log.readAll().toStdString();
    EXPECT_EQ(build["stages"].toArray().size(), 4);
    EXPECT_TRUE(QFileInfo(out.filePath("level.bsp")).size() > 0);
    EXPECT_EQ(MapDocument::read(project.map).value().originalBytes(), original);
}

TEST_F(EditorLayoutTest, TerrainPresetsCompileAsConvexBrushesFromF9) {
    QTemporaryDir temp;
    Project project;
    project.root = temp.path();
    project.map = temp.filePath("room.map");
    project.wads = {temp.filePath("grid.wad")};
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    ASSERT_TRUE(QFile::copy(fixtures+"room.map",project.map));
    ASSERT_TRUE(QFile::copy(fixtures+"grid.wad",project.wads.first()));
    Window window;
    ASSERT_TRUE(window.createProject(project));
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    const auto original = draft.document().originalBytes();
    const auto originalCount = draft.document().entities().first().brushes.size();
    // Enlarge the synthetic room to fit the reported 303 x 90 x 186 rock clear of the other brushes.
    for (int i=0; i<originalCount; ++i)
        ASSERT_TRUE(BrushSelection::transformComponents(draft, BrushScene::build(draft), {{draft.entityIdAt(0), i}},
            ComponentTransform{.scale = {2,2,2}, .lockMove = false, .lockScale = false, .pivot = QVector3D{0,0,0}}));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-112,44,0},{-8,108,64},2,6,"GRID",true,false,1.,42));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Cliff,{38,-108,0},{116,96,80},0,8,"GRID",false,false,1.,781));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Rock,{-195,-232,16},{108,-142,202},1,12,"GRID",true,false,1.,8));
    studio->refreshDraft();
    const auto& pieces = draft.document().entities().first().brushes;
    ASSERT_EQ(pieces.size(),originalCount+(6+8)*8+1);
    for (auto i=originalCount;i<pieces.size();++i) {
        QList<BrushPolygon> faces;
        QVector3D low,high;
        ASSERT_TRUE(meshBrushPlanes(pieces[i],faces,low,high));
        if (i == pieces.size()-1) EXPECT_GE(faces.size(),10);
        else EXPECT_EQ(faces.size(),5);
        EXPECT_GE(low.z(),-.01);
        EXPECT_GT(high.z(),0);
    }
    const auto native = qEnvironmentVariable("GAMS_TEST_TERRAIN_ZHLT");
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::ZHLT));
    window.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
    inspectDialog(window,"compileEditorDraft",[](QDialog& d) {
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    ASSERT_TRUE(QTest::qWaitFor([&] { return !window.busy(); },60000));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(),1);
    QDir output(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(output.filePath("manifest.json")), log(output.filePath("build.log"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly) && log.open(QIODevice::ReadOnly));
    const auto build = QJsonDocument::fromJson(manifest.readAll()).object();
    ASSERT_EQ(build["status"],"succeeded") << log.readAll().toStdString();
    EXPECT_EQ(build["stages"].toArray().size(),4);
    if (!native.isEmpty()) {
        const auto bsp = readBsp(output.filePath("level.bsp"));
        ASSERT_TRUE(bsp);
        QFile file(output.filePath("level.bsp"));
        ASSERT_TRUE(file.open(QIODevice::ReadOnly) && file.seek(bsp.value().lumps[3].offset));
        QDataStream input(&file);
        input.setByteOrder(QDataStream::LittleEndian);
        input.setFloatingPointPrecision(QDataStream::SinglePrecision);
        float peak=0,crest=0;
        QList<QVector3D> stoneVertices;
        for (qint64 i=0;i<bsp.value().lumps[3].count;++i) {
            float x,y,z;
            input >> x >> y >> z;
            if (x>=-196 && x<=109 && y>=-233 && y<=-141 && z>1 && z<220)
                stoneVertices.append(QVector3D(x,y,z));
            if (x>=-113 && x<=-7 && y>=43 && y<=109 && z<=80) peak=std::max(peak,z);
            if (x>=37 && x<=117 && y>=-109 && y<=97 && z<=90) crest=std::max(crest,z);
        }
        EXPECT_NEAR(peak,64,.2);
        EXPECT_NEAR(crest,80,.2);
        const auto rock = primitiveGeometry(BrushPrimitive::Rock,{-195,-232,16},{108,-142,202},1,12,true,8);
        ASSERT_TRUE(rock);
        for (const auto& face : rock.value().first()) for (const auto& vertex : face) {
            const QVector3D expected(vertex[0],vertex[1],vertex[2]);
            EXPECT_TRUE(std::any_of(stoneVertices.cbegin(),stoneVertices.cend(),
                [&](const auto& actual) { return (actual-expected).length()<.5f; }));
        }
    }
    EXPECT_EQ(MapDocument::read(project.map).value().originalBytes(),original);
}

TEST_F(EditorLayoutTest, GridSizeAndDisplayChoicesSurviveReopening) {
    const auto size = "editor/grid/size";
    const auto visible = "editor/grid/visible";
    const auto names = "editor/grid/entityNames";
    for (auto key : {size, visible, names}) prefs.remove(key);
    const auto clean = qScopeGuard([&] {
        for (auto key : {size, visible, names}) prefs.remove(key);
    });
    {
        Window olderWindow;
        Window window;
        auto* grid = window.findChild<QComboBox*>("editorGrid");
        auto* lines = window.findChild<QToolButton*>("showGridLines");
        auto* labels = window.findChild<QToolButton*>("showEntityNames");
        ASSERT_TRUE(grid && lines && labels);
        EXPECT_EQ(grid->currentText(), "16");
        EXPECT_TRUE(lines->isChecked());
        EXPECT_TRUE(labels->isChecked());
        grid->setCurrentText("512");
        trigger(window, "barGrid2d");
        labels->click();
        EXPECT_FALSE(lines->isChecked());
        inspectDialog(olderWindow, "configureStudio", [](QDialog& dialog) {
            auto* sizeChoice = dialog.findChild<QComboBox*>("configGridSize");
            ASSERT_TRUE(sizeChoice);
            EXPECT_EQ(sizeChoice->currentText(), "512");
            sizeChoice->setCurrentText("64");
            dialog.reject();
        });
    }
    {
        Window reopened;
        auto* grid = reopened.findChild<QComboBox*>("editorGrid");
        ASSERT_TRUE(grid);
        EXPECT_EQ(grid->currentText(), "512");
        EXPECT_FALSE(reopened.findChild<QToolButton*>("showGridLines")->isChecked());
        EXPECT_FALSE(reopened.findChild<QAction*>("barGrid2d")->isChecked());
        EXPECT_FALSE(reopened.findChild<QToolButton*>("showEntityNames")->isChecked());
        trigger(reopened, "smallerGrid");
        EXPECT_EQ(grid->currentText(), "256");
    }
    Window next;
    EXPECT_EQ(next.findChild<QComboBox*>("editorGrid")->currentText(), "256");
}
TEST_F(EditorLayoutTest, EditingAndBrowserPreferencesRestoreWithoutEditingTheNewMap) {
    for (bool reopened : {false, true}) {
        Window window;
        const auto choose = [&](const char* name, int value) {
            auto* box = window.findChild<QComboBox*>(name);
            ASSERT_TRUE(box) << name;
            if (!reopened) {
                box->setCurrentIndex(value);
                box->activated(value);
                box->textActivated(box->currentText());
            }
            EXPECT_EQ(box->currentIndex(), value) << name;
        };
        choose("brushPrimitive", 2);
        choose("editorTool", 3);
        choose("clipSide", 2);
        choose("editorPointClass", 1);
        choose("editorBrushClass", 1);
        choose("buildOutputMode", 1);
        choose("stage", 2);
        choose("buildInput", 1);
        choose("wadZoom", 3);
        choose("wadMip", 2);
        choose("assetMode", 1);
        for (auto [name, checked] : {std::pair{"wadMask",false}, {"sprPalette",true}, {"mdlBounds",true},
                                     {"mdlSkeleton",true}, {"mapGroup",true}}) {
            auto* button = window.findChild<QCheckBox*>(name);
            ASSERT_TRUE(button) << name;
            if (!reopened) button->setChecked(checked);
            EXPECT_EQ(button->isChecked(), checked) << name;
        }
        auto* mask = window.findChild<QPushButton*>("hideFaceMask");
        auto* together = window.findChild<QCheckBox*>("faceAlignTogether");
        auto* modes = window.findChild<QPushButton*>("facePaintMode")->menu();
        ASSERT_TRUE(mask && together && modes);
        auto* mode = modes->actions().last();
        if (!reopened) {
            mask->setChecked(true);
            together->setChecked(true);
            mode->trigger();
        }
        EXPECT_TRUE(mask->isChecked() && together->isChecked() && mode->isChecked());
        for (auto [name, checked] : {std::pair{"barIgnoreGroups",true}, {"displayGroup4",false}}) {
            auto* action = window.findChild<QAction*>(name);
            ASSERT_TRUE(action) << name;
            if (!reopened) action->setChecked(checked);
            EXPECT_EQ(action->isChecked(), checked) << name;
        }
        auto* thickness = window.findChild<QDoubleSpinBox*>("primitiveThickness");
        auto* sides = window.findChild<QSpinBox*>("primitiveSides");
        auto* fps = window.findChild<QSpinBox*>("sprFps");
        auto* texture = window.findChild<QLineEdit*>("activeMaterial");
        ASSERT_TRUE(thickness && sides && fps && texture);
        if (!reopened) {
            thickness->setValue(96.5);
            sides->setValue(12);
            fps->setValue(24);
            texture->setText("STONE");
        }
        EXPECT_EQ(thickness->value(), 96.5);
        EXPECT_EQ(sides->value(), 12);
        EXPECT_EQ(fps->value(), 24);
        EXPECT_EQ(texture->text(), "STONE");
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        EXPECT_EQ(studio->activeDraft()->revision(), 0);
    }
}
TEST_F(EditorLayoutTest, LegacyExtensionChoiceOpensBlockAndLegacyPatternStillOpensPattern) {
    for (const auto& [saved, expected] : {std::pair{10, "方块"}, std::pair{11, "文字 / PNG 图案"}}) {
        prefs.setValue("editor/primitive/shape", saved);
        Window window;
        auto* shape = window.findChild<QComboBox*>("brushPrimitive");
        ASSERT_TRUE(shape);
        EXPECT_EQ(shape->currentText(), expected);
        EXPECT_LT(shape->findText("沿笔画续建"), 0);
    }
}
TEST_F(EditorLayoutTest, InvalidToolPreferencesFallBackAndWindowsOnlyWriteChangedCompilerValues) {
    prefs.setValue("editor/primitive/shape", -9);
    prefs.setValue("editor/primitive/sides", 1000);
    prefs.setValue("editor/primitive/thickness", "invalid");
    Window first, older;
    EXPECT_EQ(first.findChild<QComboBox*>("brushPrimitive")->currentIndex(), 0);
    EXPECT_EQ(first.findChild<QSpinBox*>("primitiveSides")->value(), 8);
    EXPECT_EQ(first.findChild<QDoubleSpinBox*>("primitiveThickness")->value(), 64);
    first.findChild<QSpinBox*>("buildThreads")->setValue(12);
    older.findChild<QSpinBox*>("stageTimeout")->setValue(500);
    Window next;
    EXPECT_EQ(next.findChild<QSpinBox*>("buildThreads")->value(), 12);
    EXPECT_EQ(next.findChild<QSpinBox*>("stageTimeout")->value(), 500);
}
TEST_F(EditorLayoutTest, DialogDisplayPreferencesSurviveCancelAndReopen) {
    for (bool reopened : {false, true}) {
        Window window;
        inspectDialog(window, "chooseEditorMaterial", [&](QDialog& dialog) {
            auto* zoom = dialog.findChild<QComboBox*>("materialZoom");
            auto* used = dialog.findChild<QCheckBox*>("usedMaterialsOnly");
            auto* animate = dialog.findChild<QCheckBox*>("animateMaterialTiles");
            ASSERT_TRUE(zoom && used && animate);
            if (!reopened) {
                zoom->setCurrentIndex(3);
                used->setChecked(true);
                animate->setChecked(true);
            }
            EXPECT_EQ(zoom->currentData().toInt(), 200);
            EXPECT_TRUE(used->isChecked() && animate->isChecked());
        });
        CompileOptions options(prefs, "normal", "normal", &window);
        if (!reopened) options.findChild<QPushButton*>("compileModeSwitch")->click();
        EXPECT_TRUE(options.windowTitle().contains(QStringLiteral("专家")));
        inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
            auto* tabs = dialog.findChild<QTabWidget*>("configurationTabs");
            if (!reopened) tabs->setCurrentIndex(2);
            EXPECT_EQ(tabs->currentIndex(), 2);
        });
        inspectEntities(window, [&](QWidget& dialog) {
            auto* hidden = dialog.findChild<QCheckBox*>("includeHiddenEntities");
            if (!reopened) hidden->setChecked(false);
            EXPECT_FALSE(hidden->isChecked());
        });
    }
}
TEST_F(EditorLayoutTest, NormalCloseRestoresLastLayoutAndPreservesExplicitDefault) {
    QSize closedSize;
    QByteArray geometry;
    {
        Window window;
        window.resize(1030, 720);
        window.show();
        QApplication::processEvents();
        auto* dock = window.findChild<QDockWidget*>("mapPropertiesDock");
        ASSERT_TRUE(dock && !dock->isHidden());
        trigger(window, "saveViewLayout");
        dock->hide();
        trigger(window, "independentLayout");
        geometry = window.saveGeometry();
        closedSize = window.size();
        ASSERT_TRUE(window.close());
    }
    Window reopened;
    reopened.show();
    QApplication::processEvents();
    EXPECT_EQ(prefs.value("editor/layout/windowGeometry").toByteArray(), geometry);
    if (reopened.screen()->availableGeometry().size().expandedTo(closedSize + QSize(32, 64)) ==
        reopened.screen()->availableGeometry().size())
        EXPECT_EQ(reopened.size(), closedSize);
    auto* dock = reopened.findChild<QDockWidget*>("mapPropertiesDock");
    EXPECT_TRUE(dock->isHidden());
    EXPECT_TRUE(reopened.findChild<QAction*>("independentLayout")->isChecked());
    trigger(reopened, "loadViewLayout");
    EXPECT_FALSE(dock->isHidden());
    EXPECT_FALSE(reopened.findChild<QAction*>("independentLayout")->isChecked());
}
TEST(DesktopPreferences, FreshProcessReadsPreviousProcessSettings) {
    const auto step = qEnvironmentVariable("GAMS_QA_PREFS_STEP");
    if (!step.isEmpty()) {
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, qEnvironmentVariable("GAMS_QA_PREFS_DIR"));
        Window window;
        window.show();
        QApplication::processEvents();
        auto* sides = window.findChild<QSpinBox*>("primitiveSides");
        auto* grid = window.findChild<QComboBox*>("editorGrid");
        auto* dock = window.findChild<QDockWidget*>("mapPropertiesDock");
        ASSERT_TRUE(sides && grid && dock);
        if (step == "save") {
            EXPECT_EQ(sides->value(), 8);
            sides->setValue(17);
            grid->setCurrentText("512");
            dock->hide();
        } else {
            EXPECT_EQ(sides->value(), 17);
            EXPECT_EQ(grid->currentText(), "512");
            EXPECT_TRUE(dock->isHidden());
        }
        ASSERT_TRUE(window.close());
        return;
    }
    QTemporaryDir profile;
    ASSERT_TRUE(profile.isValid());
    for (auto phase : {"save", "read"}) {
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("GAMS_QA_PREFS_STEP", phase);
        env.insert("GAMS_QA_PREFS_DIR", profile.path());
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(),
                    {"--gtest_filter=DesktopPreferences.FreshProcessReadsPreviousProcessSettings"});
        ASSERT_TRUE(child.waitForFinished(20000)) << child.errorString().toStdString();
        ASSERT_EQ(child.exitStatus(), QProcess::NormalExit);
        ASSERT_EQ(child.exitCode(), 0) << child.readAll().toStdString();
    }
}
TEST_F(EditorLayoutTest, DefaultToolbarsMeetAtTheLeftEdgeOfTheEditor) {
    Window window;
    window.resize(1440, 900);
    window.show();
    QApplication::processEvents();
    auto* files = window.findChild<QToolBar*>("mapFileBar");
    auto* views = window.findChild<QToolBar*>("viewToolsBar");
    ASSERT_TRUE(files && files->isVisible() && views && views->isVisible());
    EXPECT_EQ(views->mapTo(&window, QPoint()), files->mapTo(&window, QPoint(0, files->height())));
}
#ifdef GAMS_VIEWPORT_LAB
TEST_F(EditorLayoutTest, RendererMenuMigratesDisabledGpuAndRestoresManualChoice) {
    const auto oldGpu = prefs.value("extensions/gpuPreview");
    const auto oldChoice = prefs.value("extensions/viewRenderer");
    const auto restore = qScopeGuard([&] {
        if (oldGpu.isValid()) prefs.setValue("extensions/gpuPreview", oldGpu);
        else prefs.remove("extensions/gpuPreview");
        if (oldChoice.isValid()) prefs.setValue("extensions/viewRenderer", oldChoice);
        else prefs.remove("extensions/viewRenderer");
    });
    prefs.remove("extensions/viewRenderer");
    prefs.setValue("extensions/gpuPreview", false);
    {
        Window window;
        auto* automatic = window.findChild<QAction*>("renderer_auto");
        ASSERT_TRUE(automatic);
        EXPECT_TRUE(automatic->isChecked());
    }
    prefs.setValue("extensions/viewRenderer", "software");
    {
        Window window;
        auto* automatic = window.findChild<QAction*>("renderer_auto");
        auto* cache = window.findChild<QAction*>("staticBrushCache");
        ASSERT_TRUE(automatic && cache);
        EXPECT_EQ(window.findChild<QAction*>("renderer_software"), nullptr);
        EXPECT_TRUE(automatic->isChecked());
        EXPECT_TRUE(cache->isEnabled());
        EXPECT_EQ(prefs.value("extensions/viewRenderer").toString(), "auto");
#ifdef Q_OS_WIN
        trigger(window, "renderer_d3d11");
        EXPECT_EQ(prefs.value("extensions/viewRenderer").toString(), "d3d11");
#endif
        EXPECT_EQ(rendererCandidates(ViewRenderer::Automatic).first(), BrushApi::Vulkan);
        trigger(window, "renderer_vulkan");
        EXPECT_EQ(prefs.value("extensions/viewRenderer").toString(), "vulkan");
        Window restored;
        auto* vk = restored.findChild<QAction*>("renderer_vulkan");
        ASSERT_TRUE(vk);
        EXPECT_TRUE(vk->isChecked());
        EXPECT_EQ(window.findChild<QAction*>("renderer_opengl"), nullptr);
    }
}
#else
TEST_F(EditorLayoutTest, MainViewportIgnoresLegacyRendererSettings) {
    EXPECT_EQ(rendererCandidates(ViewRenderer::Automatic), QList<BrushApi>{BrushApi::Vulkan});
    const auto restore = qScopeGuard([&] {
        prefs.remove("editor/render/backend");
        prefs.remove("extensions/viewRenderer");
    });
    for (auto choice : {"", "auto", "d3d11", "opengl", "software", "vulkan", "unknown"}) {
        SCOPED_TRACE(choice);
        if (*choice) {
            prefs.setValue("extensions/viewRenderer", choice);
            prefs.setValue("editor/render/backend", choice);
        } else {
            prefs.remove("extensions/viewRenderer");
            prefs.remove("editor/render/backend");
        }
        Window window;
        openRoom(window);
        for (auto id : {"renderer_d3d11", "renderer_software", "renderer_auto", "renderer_vulkan", "renderer_opengl"})
            EXPECT_EQ(window.findChild<QAction*>(id), nullptr);
        EXPECT_EQ(window.findChild<QWidget*>("gpuCameraCanvas"), nullptr);
        auto* log = window.findChild<QPlainTextEdit*>("console");
        ASSERT_TRUE(log);
        auto checkRenderer = [&](const QString& prefix, const QString& phase) {
            // After a file dialog Windows can expose the next window after
            // the first processEvents(). Wait for the actual renderer message.
            EXPECT_TRUE(QTest::qWaitFor([&] { return log->toPlainText().contains(prefix); },1000))
                << phase.toStdString();
            const auto lines = log->toPlainText().split('\n').filter(prefix);
            ASSERT_FALSE(lines.isEmpty()) << phase.toStdString();
            for (const auto& line : lines)
                EXPECT_TRUE(line.contains("Vulkan") || line.endsWith(uiText("显卡加速不可用，使用软件绘制")));
            RecordProperty((phase + "_" + choice).toStdString(), lines.last().toStdString());
        };
        checkRenderer(uiText("3D 绘制方式 · "), "viewport");
        if (QByteArrayView(choice) == "auto") {
            // Replacing a project clears its console but keeps the viewport.
            openRoom(window);
            checkRenderer(uiText("3D 绘制方式 · "), "reopened");
        }
        auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
        ASSERT_TRUE(editor);
        editor->preview();
        ASSERT_TRUE(editor->walkingPosition());
        QApplication::processEvents();
        checkRenderer(uiText("F5 绘制方式 · "), "walk");
        editor->stopPreview();
    }
}
TEST_F(EditorLayoutTest, BetaTitlePreservesMachineVersion) {
    const auto saved = QCoreApplication::applicationVersion();
    auto restoreVersion = qScopeGuard([&] { QCoreApplication::setApplicationVersion(saved); });
    QCoreApplication::setApplicationVersion("0.1.0-beta.23");
    EXPECT_EQ(studioTitle(), QStringLiteral("GoldSrc AI Map Studio Beta版 23"));
    Window window;
    EXPECT_TRUE(window.windowTitle().startsWith(studioTitle()));
    EXPECT_EQ(QCoreApplication::applicationVersion(), "0.1.0-beta.23");
    QCoreApplication::setApplicationVersion("1.0.0");
    EXPECT_EQ(studioTitle(), "GoldSrc AI Map Studio 1.0.0");
}

TEST_F(EditorLayoutTest, VulkanStartsAcrossMapsAndWalkDespiteSavedOpenGLChoice) {
    const auto restore = qScopeGuard([&] { prefs.remove("editor/render/backend"); });
    prefs.setValue("editor/render/backend", "opengl");
    {
        MapWorkspace host;
        auto* first = host.activeDocument();
        auto second = host.open([](Window&) -> Result<bool> { return true; });
        ASSERT_TRUE(second);
        for (auto* page : {first, second.value()}) {
            EXPECT_EQ(page->findChild<QAction*>("renderer_opengl"), nullptr);
            EXPECT_EQ(page->findChild<QAction*>("renderer_vulkan"), nullptr);
        }
    }
    Window window;
    openRoom(window);
    auto* log = window.findChild<QPlainTextEdit*>("console");
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(log && editor);
    auto check = [&](QString prefix, QString api) {
        const auto lines = log->toPlainText().split('\n').filter(prefix);
        ASSERT_FALSE(lines.isEmpty());
        std::cout << lines.last().toStdString() << std::endl;
        if (QApplication::platformName() == "windows")
            EXPECT_TRUE(lines.last().contains(api)) << lines.last().toStdString();
        else
            EXPECT_TRUE(lines.last().contains(api) || lines.last().contains(uiText("显卡加速不可用，使用软件绘制")));
    };
    check(uiText("3D 绘制方式 · "), "Vulkan");
    editor->preview();
    ASSERT_TRUE(editor->walkingPosition());
    QApplication::processEvents();
    check(uiText("F5 绘制方式 · "), "Vulkan");
    editor->stopPreview();
    QApplication::processEvents();
    check(uiText("3D 绘制方式 · "), "Vulkan");
}
#endif
TEST(SoundRangeTest, AmbientFlagsFollowEnginePriorityAndDefault) {
    EXPECT_EQ(ambientRange(0).radius, 1250);
    EXPECT_EQ(ambientRange(2 | 16).radius, 800);
    EXPECT_EQ(ambientRange(4 | 32).radius, 1250);
    EXPECT_EQ(ambientRange(8).radius, 2000);
    EXPECT_EQ(ambientRange(2 | 4 | 8).radius, 800);
    EXPECT_EQ(ambientRange(4 | 8).radius, 1250);
    EXPECT_EQ(ambientRange(1 | 2).kind, SoundRange::Everywhere);
    EXPECT_EQ(ambientRange(1).radius, 0);
    EXPECT_TRUE(ambientRange(2).contains(800));
    EXPECT_FALSE(ambientRange(2).contains(800.1f));
}

TEST(SoundRangeTest, RoomEffectUsesOnlyValidExplicitRadius) {
    EXPECT_EQ(roomRange("96.5").radius, 96.5f);
    EXPECT_EQ(roomRange("96.5").kind, SoundRange::Room);
    for (const auto* invalid : {"", "0", "-40", "foo", "nan", "inf", "1e30"}) {
        EXPECT_EQ(roomRange(invalid).kind, SoundRange::InvalidRoom);
        EXPECT_EQ(roomRange(invalid).radius, 0);
    }
}

TEST(SoundRangeTest, CircleScalesAroundSourceAndGlobalOnlyShowsCaption) {
    QImage image(460, 320, QImage::Format_RGB32);
    auto paint = [&](SoundRange range) {
        image.fill(Qt::black);
        QPainter painter(&image);
        drawSoundCircle(painter, range, {180, 140}, 0.1);
    };
    paint(ambientRange(2));
    EXPECT_NE(image.pixelColor(180, 140), QColor(Qt::black));
    EXPECT_GT(image.pixelColor(260, 140).green(), 200);
    EXPECT_EQ(image.pixelColor(264, 140), QColor(Qt::black));
    const auto caption = image.copy(0, 270, 460, 50);
    paint(ambientRange(1));
    EXPECT_EQ(image.pixelColor(180, 140), QColor(Qt::black));
    EXPECT_EQ(image.pixelColor(260, 140), QColor(Qt::black));
    EXPECT_NE(image.copy(0, 270, 460, 50), caption);
    EXPECT_NE(image.pixelColor(20, 300), QColor(Qt::black));
}

TEST_F(EditorLayoutTest, SoundRangeFollowsSelectionInAllFourViews) {
    Window window;
    window.resize(1920, 1080);
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* toggle = window.findChild<QAction*>("barSoundRange");
    ASSERT_TRUE(studio && editor && toggle && toggle->isCheckable());
    EXPECT_TRUE(toggle->isChecked());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-1088,-1088,-192}, {1088,1088,-160}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-1088,1056,-160}, {1088,1088,256}, "WALL"));
    ASSERT_TRUE(draft.addBox({1056,-1088,-160}, {1088,1056,256}, "WALL"));
    ASSERT_TRUE(draft.addBox({256,-512,-160}, {288,544,128}, "WALL"));
    const auto lamp = draft.createPoint(draft.revision(), {{"classname","light"}, {"origin","-448 -384 1024"}});
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","info_target"}, {"origin","736 -736 -1024"}}));
    const auto sound = draft.createPoint(draft.revision(), {{"classname","ambient_generic"},
        {"origin","0 0 0"}, {"spawnflags","2"}, {"message","ambience/test.wav"}, {"health","10"}});
    const auto global = draft.createPoint(draft.revision(), {{"classname","ambient_generic"},
        {"origin","-640 512 0"}, {"spawnflags","1"}});
    const auto room = draft.createPoint(draft.revision(), {{"classname","env_sound"},
        {"origin","512 0 0"}, {"radius","400"}});
    ASSERT_TRUE(lamp && sound && global && room);
    studio->refreshDraft();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    camera->setFocus();
    trigger(window, "layoutMode5");
    editor->frame();
    const auto revision = draft.revision();
    const bool original = toggle->isChecked();
    const auto restore = qScopeGuard([&] { toggle->setChecked(original); });
    auto check = [&](int id, bool enabled, bool ring) {
        editor->locateEntity(id, false);
        toggle->setChecked(enabled);
        QApplication::processEvents();
        for (const auto* name : {"cameraView", "topView", "frontView", "sideView"}) {
            auto* view = editor->findChild<QWidget*>(name);
            ASSERT_TRUE(view);
            const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
            int count = 0;
            // Ignore the caption along the bottom edge.
            for (int y = 0; y < image.height() - 48 * image.devicePixelRatio(); ++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                count += int(std::count(row, row + image.width(), qRgb(54, 235, 202)));
            }
            if (ring) EXPECT_GT(count, 20) << name;
            else EXPECT_EQ(count, 0) << name;
        }
    };
    check(sound.value(), true, true);
    capture(window, "sound-range.png");
    check(sound.value(), false, false);
    check(global.value(), true, false);
    check(room.value(), true, true);
    check(lamp.value(), true, false);
    EXPECT_EQ(draft.revision(), revision);
    const auto log = window.findChild<QPlainTextEdit*>("console")->toPlainText();
    RecordProperty("renderer", log.split('\n').filter(uiText("3D 绘制方式 · ")).join('\n').toStdString());
}

TEST_F(EditorLayoutTest, TargetLinkToggleDrawsGreenInAllFourViews) {
    Window window;
    window.resize(1240, 800);
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* links = window.findChild<QAction*>("barLinks");
    ASSERT_TRUE(studio && editor && links);
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    ASSERT_TRUE(draft->addBox({-96,-96,-32}, {96,96,-24}, "FLOOR"));
    // From the framed 3D camera this pillar hides the middle of the link.
    ASSERT_TRUE(draft->addBox({-44,-44,-24}, {-18,-18,48}, "WALL"));
    ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname","trigger_relay"},
        {"origin","-96 64 -16"}, {"target","destination"}}));
    ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname","info_target"},
        {"origin","96 -64 48"}, {"targetname","destination"}}));
    studio->refreshDraft();
    editor->frame();
    const auto revision = draft->revision();
    for (bool visible : {false, true, false}) {
        links->setChecked(visible);
        for (const auto* name : {"cameraView", "topView", "frontView", "sideView"}) {
            auto* view = editor->findChild<QWidget*>(name);
            ASSERT_TRUE(view);
            const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
            // Sample the interior of the connection, away from entity markers and view controls.
            const QRect middle(image.width()/3, image.height()/3, image.width()/3, image.height()/3);
            int green = 0, greenAtCenter = 0;
            for (int y = middle.top(); y <= middle.bottom(); ++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                green += int(std::count(row + middle.left(), row + middle.right() + 1, qRgb(0,255,0)));
                const auto* center = row + image.width()/2;
                greenAtCenter += int(std::count(center - 2, center + 3, qRgb(0,255,0)));
            }
            if (visible) EXPECT_GT(green, 20) << name;
            else EXPECT_EQ(green, 0) << name;
            EXPECT_EQ(greenAtCenter > 0, visible && view->objectName() != "cameraView") << name;
        }
        if (visible) capture(window, "green-target-links.png");
        EXPECT_EQ(draft->revision(), revision);
    }
}

TEST_F(EditorLayoutTest, TargetLinkArrowsFollowSelectionAndToggleWithoutDroppingIt) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* top = w.findChild<QWidget*>("topView");
    auto* camera = w.findChild<QWidget*>("cameraView");
    auto* links = w.findChild<QAction*>("barLinks");
    ASSERT_TRUE(studio && editor && top && camera && links);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","trigger_relay"},{"origin","-120 0 0"},{"target","mid"}}));
    const auto relay = d.createPoint(d.revision(),{{"classname","trigger_relay"},{"origin","0 0 0"},
                                                    {"targetname","mid"},{"target","end"}});
    ASSERT_TRUE(relay);
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_target"},{"origin","120 0 0"},{"targetname","end"}}));
    studio->refreshDraft();
    editor->frame();
    editor->setPerspectivePose({0,-200,0},90,0,85);
    QApplication::processEvents();
    QTest::mouseClick(top,Qt::LeftButton,{},top->rect().center());
    ASSERT_EQ(editor->selectedEntity(),relay.value());
    for (bool enabled : {true,false,true}) {
        links->setChecked(enabled);
        ASSERT_EQ(editor->selectedEntity(),relay.value());
        for (auto* pane : {top,camera}) {
            const auto image = pane->grab().toImage().convertToFormat(QImage::Format_RGB32);
            const auto shots = qEnvironmentVariable("GAMS_LINK_SHOTS");
            if (enabled && !shots.isEmpty()) ASSERT_TRUE(image.save(shots+"/"+pane->objectName()+".png"));
            int left=0,right=0;
            for (int y=image.height()/2-8;y<=image.height()/2+8;++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                left += int(std::count(row,row+image.width()/2,qRgb(69,216,255)));
                right += int(std::count(row+image.width()/2,row+image.width(),qRgb(255,196,54)));
            }
            EXPECT_EQ(left>20,enabled) << pane->objectName().toStdString();
            EXPECT_EQ(right>20,enabled) << pane->objectName().toStdString();
        }
    }
}

TEST_F(EditorLayoutTest, TargetLinkWorldAndUnlinkedBrushKeepOverviewThenButtonShowsItsOwnLinks) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    auto* top = w.findChild<QWidget*>("topView");
    auto* camera = w.findChild<QWidget*>("cameraView");
    auto* links = w.findChild<QAction*>("barLinks");
    ASSERT_TRUE(studio && editor && top && camera && links);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48,-16,-16},{48,16,16},"WALL"));
    const auto points = d.createPoints(d.revision(),{
        {{"classname","trigger_relay"},{"origin","-120 0 0"},{"target","end"},{"targetname","source"}},
        {{"classname","trigger_relay"},{"origin","120 0 0"},{"targetname","end"},{"target","button"}},
        {{"classname","info_target"},{"origin","0 80 0"},{"targetname","unused"}}
    });
    ASSERT_TRUE(points);
    auto refresh = [&] {
        studio->refreshDraft();
        editor->frame();
        editor->setPerspectivePose({0,-260,0},90,0,85);
        QApplication::processEvents();
    };
    auto verify = [&](QRgb color, const QString& step, bool expected=true) {
        const auto revision = d.revision();
        for (auto* pane : {top,camera}) {
            const auto image = pane->grab().toImage().convertToFormat(QImage::Format_RGB32);
            int pixels=0;
            for (int y=0;y<image.height();++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                pixels += int(std::count(row,row+image.width(),color));
            }
            EXPECT_EQ(pixels>20,expected) << step.toStdString() << " " << pane->objectName().toStdString() << " " << pixels;
            const auto dir = qEnvironmentVariable("GAMS_LINK_SHOTS");
            if (!dir.isEmpty() && expected) EXPECT_TRUE(image.save(dir+"/"+step+"-"+pane->objectName()+".png"));
        }
        EXPECT_EQ(d.revision(),revision);
    };
    auto clickCenter = [&] {
        QTest::mouseClick(camera,Qt::LeftButton,{},camera->rect().center());
        QApplication::processEvents();
    };
    refresh();
    links->setChecked(true);
    verify(qRgb(0,255,0),"overview");
    clickCenter();
    ASSERT_EQ(editor->selectedEntity(),d.entityIdAt(0));
    ASSERT_FALSE(editor->selectedBrushes().isEmpty());
    verify(qRgb(0,255,0),"world");
    links->setChecked(false);
    verify(qRgb(0,255,0),"off",false);
    links->setChecked(true);
    verify(qRgb(0,255,0),"restored");
    editor->locateEntity(points.value().last(),false);
    editor->setPerspectivePose({0,-260,0},90,0,85);
    verify(qRgb(0,255,0),"unlinked-point");
    const auto button = d.createGraphEntity(d.revision(),"func_button",{},{{d.entityIdAt(0),0}});
    ASSERT_TRUE(button);
    refresh();
    clickCenter();
    ASSERT_EQ(editor->selectedEntity(),button.value());
    verify(qRgb(0,255,0),"unlinked-brush");
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,button.value(),0,"targetname","button"},
                                      {PairAction::Append,button.value(),0,"target","source"}}));
    refresh();
    clickCenter();
    ASSERT_EQ(editor->selectedEntity(),button.value());
    verify(qRgb(255,196,54),"button");
    verify(qRgb(69,216,255),"incoming");
    verify(qRgb(0,255,0),"filtered",false);
    const auto source = points.value().first();
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,source,d.pairId(source,2),"target","button"}}));
    refresh();
    clickCenter();
    ASSERT_EQ(editor->selectedEntity(),button.value());
    verify(TargetLine::colorFor(TargetLine::Both),"mutual");
    verify(qRgb(255,196,54),"no-duplicate",false);
}

TEST(TargetLinkSelection, SharedTargetsMultiSelectionAndMutualLinksKeepEachPairOnce) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "trigger_relay" "targetname" "a" "target" "b"}
        {"classname" "trigger_relay" "targetname" "b" "target" "a"}
        {"classname" "trigger_relay" "target" "b"}
        {"classname" "trigger_relay" "target" "b"}
        {"classname" "trigger_relay" "targetname" "self" "target" "self"})").value());
    QHash<int,QVector3D> points;
    for (int i=1;i<=5;++i) points.insert(draft.entityIdAt(i),{float(i*64),0,0});
    TargetLinks links;
    links.build(draft,EntityIndex(draft,{}),points);
    links.select({1,2});
    ASSERT_EQ(links.visible.size(),3);
    EXPECT_EQ(links.visible[0].kind,TargetLine::Both);
    EXPECT_EQ(links.relation(2),TargetLine::Both);
    EXPECT_EQ(links.relation(3),TargetLine::Incoming);
    links.select({1},[](int id) { return id==1 ? QVector3D(24,8,8) : QVector3D(12,8,8); });
    ASSERT_EQ(links.visible.size(),1);
    EXPECT_EQ(links.visible.first().from,QVector3D(88,0,0));
    EXPECT_EQ(links.visible.first().to,QVector3D(116,0,0));
    links.select({1},[](int) { return QVector3D(48,8,8); });
    EXPECT_EQ(links.visible.first().from,points.value(1));
    EXPECT_EQ(links.visible.first().to,points.value(2));
    links.select({0,1,3});
    ASSERT_EQ(links.visible.size(),2);
    EXPECT_EQ(links.visible[0].kind,TargetLine::Both);
    EXPECT_EQ(links.visible[1].kind,TargetLine::Outgoing);
    links.select({5});
    EXPECT_EQ(links.visible.size(),4);
    EXPECT_TRUE(links.origins.isEmpty() && links.destinations.isEmpty());
    EXPECT_EQ(links.visible.first().kind,TargetLine::Overview);
}

TEST_F(EditorLayoutTest, DenseTargetLinksPrioritizeClickedEntityBeyondOverviewLimit) {
    QTemporaryDir dir;
    QFile map(dir.filePath("fan.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    QByteArray bytes = "{\n\"classname\" \"worldspawn\"\n}\n";
    auto marker = [&](int x,int y,const char* key,const char* name) {
        bytes += "{\n\"classname\" \"trigger_relay\"\n\"origin\" \"" + QByteArray::number(x)
            + " " + QByteArray::number(y) + " 0\"\n\"" + key + "\" \"" + name + "\"\n}\n";
    };
    // 513 x 513 legal combinations. The last source is outside the overview budget.
    for (int i=0;i<512;++i) {
        marker(-4096+(i%16)*128,(i/16-16)*128,"target","fan");
        marker(4096-(i%16)*128,(i/16-16)*128,"targetname","fan");
    }
    marker(-1024,0,"target","fan");
    marker(1024,0,"targetname","fan");
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* links = w.findChild<QAction*>("barLinks");
    auto* top = w.findChild<QWidget*>("topView");
    auto* names = w.findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(studio && editor && links && top && names && studio->openMap(map.fileName()));
    const auto revision = studio->activeDraft()->revision();
    QElapsedTimer timer;
    timer.start();
    links->setChecked(true);
    const auto buildMs = timer.nsecsElapsed()/1.e6;
    editor->frame();
    QApplication::processEvents();
    const auto overview = top->grab().toImage();
    names->setChecked(false);
    EXPECT_EQ(overview,top->grab().toImage());
    names->setChecked(true);
    const float scale = .82f*std::min(top->width()/8192.f,top->height()/3968.f);
    const auto output = qEnvironmentVariable("GAMS_LINK_CSV");
    QFile csv(output);
    if (!output.isEmpty()) {
        ASSERT_TRUE(csv.open(QIODevice::WriteOnly|QIODevice::NewOnly));
        csv.write("step,click_ms,paint_ms\n");
        std::cout << "links_ms=" << buildMs << " scale=" << scale << std::endl;
        ASSERT_TRUE(overview.save(output+".overview.png"));
    }
    for (int i=0;i<(output.isEmpty() ? 2 : 30);++i) {
        const bool incoming = i%2;
        const QPoint xy(qRound(top->width()*.5+(incoming ? 1024 : -1024)*scale),
                        qRound(top->height()*.5-64*scale));
        timer.start();
        QTest::mouseClick(top,Qt::LeftButton,{},xy);
        const auto clickMs = timer.nsecsElapsed()/1.e6;
        ASSERT_EQ(editor->selectedEntity(),studio->activeDraft()->entityIdAt(incoming ? 1026 : 1025));
        timer.start();
        const auto image = top->grab().toImage().convertToFormat(QImage::Format_RGB32);
        const auto paintMs = timer.nsecsElapsed()/1.e6;
        if (csv.isOpen()) {
            csv.write(QByteArray::number(i)+","+QByteArray::number(clickMs)+","+QByteArray::number(paintMs)+"\n");
            if (i<2) ASSERT_TRUE(image.save(output+QString(".%1.png").arg(i)));
        }
        if (i<2) {
            const auto color = incoming ? qRgb(69,216,255) : qRgb(255,196,54);
            int highlighted = 0;
            for (int y=0;y<image.height();++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                highlighted += int(std::count(row,row+image.width(),color));
            }
            EXPECT_GT(highlighted,50);
        }
        QApplication::processEvents();
    }
    EXPECT_EQ(studio->activeDraft()->revision(),revision);
}

TEST_F(EditorLayoutTest, GridEntityNamesFadeByZoomAndRespectSettings) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* names = w.findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(studio && editor && names);
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","0 0 0"},{"targetname","beacon"}}));
    studio->refreshDraft();
    editor->frame();
    for (auto id : {"topView","frontView","sideView"}) {
        auto* pane = w.findChild<QWidget*>(id);
        ASSERT_TRUE(pane);
        const auto at = pane->rect().center();
        auto zoom = [&](int steps) {
            QWheelEvent wheel(at,pane->mapToGlobal(at),{},{0,steps*120},{},{},Qt::NoScrollPhase,false);
            QApplication::sendEvent(pane,&wheel);
        };
        auto contrast = [&](const char* phase) {
            names->setChecked(false);
            const auto plain = pane->grab().toImage();
            names->setChecked(true);
            const auto image = pane->grab().toImage();
            const auto path = qEnvironmentVariable("GAMS_LINK_SHOTS");
            if (!path.isEmpty()) EXPECT_TRUE(image.save(path+"/"+id+"-"+phase+".png"));
            qint64 sum = 0;
            for (int y=0;y<image.height();++y)
                for (int x=0;x<image.width();++x)
                    sum += std::abs(qRed(image.pixel(x,y))-qRed(plain.pixel(x,y)));
            return sum;
        };
        zoom(-40);
        EXPECT_EQ(contrast("far"),0) << id;
        // Zoom from the workspace minimum to about 15% and then 45%.
        const auto floor = .9*std::min(pane->width(),pane->height())/262144.;
        zoom(qRound(std::log(.15/floor)/std::log(1.25)));
        const auto faint = contrast("medium");
        EXPECT_GT(faint,0) << id;
        zoom(5);
        EXPECT_GT(contrast("near"),faint) << id;
    }
    const auto key = "editor/grid/entityNameZoom";
    inspectDialog(w,"configureStudio",[&](QDialog& dialog) {
        auto* field = dialog.findChild<QSpinBox*>(key);
        ASSERT_TRUE(field);
        EXPECT_EQ(field->value(),10);
        field->setValue(0);
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(prefs.value(key,-1).toInt(),0);
    auto* top = w.findChild<QWidget*>("topView");
    const auto at = top->rect().center();
    QWheelEvent wheel(at,top->mapToGlobal(at),{},{0,-4800},{},{},Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&wheel);
    const auto always = top->grab().toImage();
    names->setChecked(false);
    EXPECT_NE(always,top->grab().toImage());
}

TEST_F(EditorLayoutTest, OrthographicEntityColorsAndNames) {
    Window w;
    w.resize(1440, 900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-120,20,0}, {-96,60,32}, "GRID"));
    ASSERT_TRUE(d.addBox({-16,40,0}, {16,64,32}, "GRID"));
    ASSERT_TRUE(d.addBox({-16,-8,0}, {16,8,32}, "GRID"));
    const auto door = d.convertBrushes({{0,1}, {0,2}}, "func_door");
    ASSERT_TRUE(door);
    const auto id = door.value().cbegin()->first;
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, id, 0, "targetname", "front_gate"}}));
    const auto lamp = d.createPoint(d.revision(), {{"classname","light"}, {"origin","-80 -60 16"}});
    ASSERT_TRUE(lamp);
    const auto scene = BrushScene::build(d);
    EXPECT_EQ(scene.entityLabels.value(id), "func_door (front_gate)");
    EXPECT_EQ(scene.entityLabels.value(lamp.value()), "light");
    EXPECT_FALSE(scene.entityLabels.contains(0));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* names = editor->findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(top && names && names->isChecked());
    const auto scale = std::clamp(0.82f * std::min(top->width()/256.f, top->height()/128.f), 0.01f, 2.f);
    auto xy = [&](int x, int y) {
        return QPoint(qRound(top->width()*.5 + (x+52)*scale), qRound(top->height()*.5 - (y-2)*scale));
    };
    auto captureTop = [&] { return top->grab().toImage().scaled(top->size()); };
    const auto labeled = captureTop();
    auto* front = editor->findChild<QWidget*>("frontView");
    auto* side = editor->findChild<QWidget*>("sideView");
    ASSERT_TRUE(front && side);
    const auto frontLabels = front->grab().toImage();
    const auto sideLabels = side->grab().toImage();
    names->setChecked(false);
    EXPECT_NE(frontLabels, front->grab().toImage());
    EXPECT_NE(sideLabels, side->grab().toImage());
    const auto plain = captureTop();
    auto hasColor = [&](QPoint pt, QColor color) {
        const auto region = plain.copy(QRect(pt-QPoint(2,2), QSize(5,5)));
        for (int y = 0; y < region.height(); ++y)
            for (int x = 0; x < region.width(); ++x)
                if (region.pixelColor(x,y) == color) return true;
        return false;
    };
    EXPECT_TRUE(hasColor(xy(-120,40), QColor("#95baca")));
    EXPECT_TRUE(hasColor(xy(-16,52), QColor("#cc8aff")));
    EXPECT_TRUE(hasColor(xy(-16,0), QColor("#cc8aff")));
    EXPECT_TRUE(hasColor(xy(-80,-60) + QPoint(4,0), QColor("#cc8aff")));
    auto labelChanged = [&](QPoint anchor) {
        QRect area(anchor - QPoint(0,top->fontMetrics().ascent()), QSize(90,top->fontMetrics().height()));
        return labeled.copy(area) != plain.copy(area);
    };
    const auto gap = QPoint(0, 4 + top->fontMetrics().descent());
    EXPECT_TRUE(labelChanged(xy(0,64) - gap));
    const auto doorBounds = QRect(xy(-16,64),xy(16,-8)).normalized();
    EXPECT_EQ(labeled.copy(doorBounds), plain.copy(doorBounds));
    const auto light = xy(-80,-60);
    EXPECT_TRUE(labelChanged(light - QPoint(0,4) - gap));
    EXPECT_EQ(labeled.copy(QRect(light-QPoint(4,4),QSize(9,9))),
              plain.copy(QRect(light-QPoint(4,4),QSize(9,9))));
    names->setChecked(true);
    EXPECT_EQ(labeled, captureTop());
    EXPECT_EQ(frontLabels, front->grab().toImage());
    EXPECT_EQ(sideLabels, side->grab().toImage());
}
TEST_F(EditorLayoutTest, OverlappingGridBrushesPickOutlinesAndCycleInViewDepthOrder) {
    struct Projection { const char* pane; int horizontal, depth, towardViewer; };
    for (const auto view : {Projection{"topView",0,2,1}, Projection{"frontView",0,1,-1}, Projection{"sideView",1,0,1}}) {
        SCOPED_TRACE(view.pane);
        Window w;
        w.resize(1440,900);
        w.show();
        QApplication::processEvents();
        auto* editor = static_cast<MapEditor*>(w.centralWidget());
        auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        auto& d = *studio->activeDraft();
        auto box = [&](int halfWidth, int depth) {
            std::array<double,3> lo, hi;
            lo.fill(-halfWidth);
            hi.fill(halfWidth);
            lo[view.depth] = depth-8;
            hi[view.depth] = depth+8;
            return d.addBox(lo, hi, "GRID");
        };
        ASSERT_TRUE(box(24,-32*view.towardViewer));
        ASSERT_TRUE(box(48,32*view.towardViewer));
        const auto door = gams::fixtures::bindBrush(d, 0,1,"func_door");
        ASSERT_TRUE(door);
        studio->refreshDraft();
        editor->frame();
        auto* pane = editor->findChild<QWidget*>(view.pane);
        ASSERT_TRUE(pane);
        const auto scale = std::clamp(0.82f*std::min(pane->width()/256.f,pane->height()/128.f),0.01f,2.f);
        const QPoint center(qRound(pane->width()*.5),qRound(pane->height()*.5));
        const auto before = d.document().originalBytes();
        const auto interior = center + QPoint(qRound(12*scale),qRound(10*scale));
        QTest::mouseClick(pane,Qt::LeftButton,{},interior);
        EXPECT_EQ(editor->selectedEntity(),-1);
        // Start a marquee inside the larger unselected door, around only the smaller brush.
        const QPoint margin(qRound(34*scale),qRound(34*scale));
        QTest::mousePress(pane,Qt::LeftButton,{},center-margin);
        QTest::mouseRelease(pane,Qt::LeftButton,{},center+margin);
        EXPECT_EQ(editor->selectedEntity(),0);
        QTest::mouseClick(pane,Qt::LeftButton,{},center+margin);
        QTest::mouseClick(pane,Qt::LeftButton,{},center);
        EXPECT_EQ(editor->selectedEntity(),door.value().first);
        QTest::mouseClick(pane,Qt::LeftButton,Qt::ShiftModifier,center);
        EXPECT_EQ(editor->selectedEntity(),0);
        QTest::mouseClick(pane,Qt::LeftButton,Qt::ShiftModifier,center);
        EXPECT_EQ(editor->selectedEntity(),door.value().first);
        const auto innerEdge = center + QPoint(qRound(24*scale),0);
        // The rear outline is under the pointer. Shift-drag must clone the selected door.
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
        const auto drop = innerEdge + QPoint(qRound(67*scale),0);
        const auto revision = d.revision();
        QTest::mousePress(pane,Qt::LeftButton,Qt::ShiftModifier,innerEdge);
        QTest::mouseMove(pane,drop);
        EXPECT_EQ(editor->selectedEntity(),door.value().first);
        EXPECT_EQ(d.revision(),revision);
        QTest::mouseRelease(pane,Qt::LeftButton,Qt::ShiftModifier,drop);
        ASSERT_EQ(d.revision(),revision+1);
        const auto cloned = BrushScene::build(d);
        ASSERT_EQ(cloned.brushes.size(),3);
        const auto& source = cloned.brushes[1];
        const auto& copy = cloned.brushes[2];
        QVector3D offset;
        offset[view.horizontal] = 64;
        EXPECT_EQ(source.entity,door.value().first);
        EXPECT_EQ(source.low[view.horizontal],-48);
        EXPECT_EQ(copy.low,source.low+offset);
        EXPECT_EQ(copy.high,source.high+offset);
        EXPECT_NE(copy.entity,source.entity);
        EXPECT_EQ(d.firstValue(copy.entity,"classname"),"func_door");
        EXPECT_EQ(editor->selectedEntity(),copy.entity);
        editor->undo(false);
        ASSERT_EQ(d.document().originalBytes(),before);
        QTest::mouseClick(pane,Qt::LeftButton,{},center);
        // Moving from another brush's edge within the current selection keeps the drag target.
        QTest::mousePress(pane,Qt::LeftButton,{},innerEdge);
        QTest::mouseRelease(pane,Qt::LeftButton,{},innerEdge + QPoint(qRound(64*scale),0));
        const auto shiftedDoor = BrushScene::build(d);
        EXPECT_EQ(shiftedDoor.brushes.first().low[view.horizontal],-24);
        EXPECT_GT(shiftedDoor.brushes.last().low[view.horizontal],-48);
        editor->undo(false);
        QTest::mouseClick(pane,Qt::LeftButton,{},center + margin);
        QTest::mouseClick(pane,Qt::LeftButton,{},center);
        QTest::mouseClick(pane,Qt::LeftButton,{},innerEdge);
        EXPECT_EQ(editor->selectedEntity(),0);
        EXPECT_EQ(d.document().originalBytes(),before);
        // Drag the selected rear brush through the front door's projected interior.
        QTest::mousePress(pane,Qt::LeftButton,{},interior);
        QTest::mouseRelease(pane,Qt::LeftButton,{},interior+QPoint(qRound(64*scale),0));
        const auto moved = BrushScene::build(d);
        EXPECT_GT(moved.brushes.first().low[view.horizontal],-24);
        EXPECT_EQ(moved.brushes.last().low[view.horizontal],-48);
    }
}
TEST_F(EditorLayoutTest, TranslatedBuildProfileNamesKeepTheirSavedIdentity) {
    QTemporaryDir temp;
    QSettings config(temp.filePath("language.ini"), QSettings::IniFormat);
    config.setValue(languageSetting, "en");
    loadUiLanguage(config);
    const auto reset = qScopeGuard([&] { loadUiLanguage(prefs); });
    const QString setting = "editor/build/qualityProfile";
    config.setValue(setting, "标准编译");
    // A user could already have named a profile after the English built-in label.
    config.setValue("editor/build/qualityProfiles", QVariantMap{{"Standard Build", QStringList{"fast", "extra"}}});
    CompileOptions builtIn(config, "normal", "normal", nullptr);
    auto* profiles = builtIn.findChild<QComboBox*>("compileProfiles");
    ASSERT_TRUE(profiles);
    EXPECT_EQ(profiles->currentText(), "Standard Build");
    builtIn.accept();
    EXPECT_EQ(config.value(setting).toString(), "标准编译");
    config.setValue(setting, "Standard Build");
    CompileOptions custom(config, "fast", "extra", nullptr);
    auto* saved = custom.findChild<QComboBox*>("compileProfiles");
    ASSERT_TRUE(saved);
    EXPECT_EQ(saved->currentData().toStringList(), (QStringList{"fast", "extra"}));
    custom.accept();
    EXPECT_EQ(config.value(setting).toString(), "Standard Build");
}
TEST_F(EditorLayoutTest, ThreeDViewNumericInputsSyncWithSlidersAndSaveOnApplyOrOk) {
    const struct {
        const char* key;
        int original;
        int typed;
    } values[] = {{"editor/render/farClip", 2326, 50000},
                  {"editor/render/modelDistance", 503, 0},
                  {"editor/camera/fov", 73, 110},
                  {"editor/navigation/sensitivity", 10, 26},
                  {"editor/navigation/speed", 1000, 2468},
                  {"editor/navigation/acceleration", 500, 1300}};
    for (const auto& value : values) prefs.setValue(value.key, value.original);
    Window window;
    window.show();
    auto typeNumber = [](QLineEdit* input, int value) {
        input->setFocus();
        QTest::keyClick(input, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClicks(input, QString::number(value));
    };
    inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
        auto* pages = dialog.findChild<QTabWidget*>("configurationTabs");
        auto* buttons = dialog.findChild<QDialogButtonBox*>();
        ASSERT_TRUE(pages && buttons);
        pages->setCurrentIndex(2);
        QLineEdit* lastInput = nullptr;
        for (const auto& value : values) {
            SCOPED_TRACE(value.key);
            auto* slider = pages->currentWidget()->findChild<QSlider*>(value.key);
            auto* field = pages->currentWidget()->findChild<QSpinBox*>(QString(value.key) + "Input");
            ASSERT_TRUE(slider && field);
            EXPECT_EQ(field->minimum(), slider->minimum());
            EXPECT_EQ(field->maximum(), slider->maximum());
            EXPECT_EQ(field->value(), value.original);
            slider->setValue(value.original + 1);
            EXPECT_EQ(field->value(), slider->value());
            lastInput = field->findChild<QLineEdit*>();
            ASSERT_TRUE(lastInput);
            typeNumber(lastInput, value.typed);
            EXPECT_EQ(prefs.value(value.key).toInt(), value.original);
            EXPECT_EQ(slider->value(), value.typed);
        }
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_TRUE(dialog.isVisible());
        for (const auto& value : values) {
            SCOPED_TRACE(value.key);
            EXPECT_EQ(prefs.value(value.key).toInt(), value.typed);
            EXPECT_EQ(dialog.findChild<QSlider*>(value.key)->value(), value.typed);
        }
        typeNumber(lastInput, 1800);
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    EXPECT_EQ(prefs.value("editor/navigation/acceleration").toInt(), 1300);
    inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
        dialog.findChild<QTabWidget*>("configurationTabs")->setCurrentIndex(2);
        for (const auto& value : values) {
            SCOPED_TRACE(value.key);
            auto* field = dialog.findChild<QSpinBox*>(QString(value.key) + "Input");
            ASSERT_TRUE(field);
            EXPECT_EQ(field->value(), value.typed);
        }
        auto* fov = dialog.findChild<QSpinBox*>("editor/camera/fovInput");
        ASSERT_TRUE(fov);
        EXPECT_EQ(fov->suffix(), "°");
        auto* input = fov->findChild<QLineEdit*>();
        ASSERT_TRUE(input);
        typeNumber(input, 90);
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
    });
    EXPECT_EQ(prefs.value("editor/camera/fov").toInt(), 90);
}

TEST_F(EditorLayoutTest, TexturedCameraKeepsDetailWhileMovingAfterASlowFrame) {
    prefs.setValue("extensions/viewRenderer", "vulkan");
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(editor && view);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto* draft = studio->activeDraft();
    const auto plan = planTextureReplacement(*draft, {"GRID", "GAMS_RELAY", TextureMatch::Exact,
                                                      false, true, false, 1.}, {}, {}, {}, false);
    ASSERT_TRUE(plan);
    ASSERT_TRUE(draft->paintFaces(draft->revision(), plan.value().edits));
    studio->refreshDraft();
    ASSERT_TRUE(editor->setWads({QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad")}).isEmpty());
    editor->frame();
    view->setFixedSize(720, 400);
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    QString device;
    editor->reportWalkRenderer = [&](const QString& name) {
        device = name;
        // Make the first frame after a mode switch slow, even on a fast GPU.
        QTest::qSleep(45);
    };
    const auto resetReport = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    for (bool powerSaving : {false, true}) {
        for (bool antialias : {false, true}) {
            prefs.setValue("editor/render/powerSaving", powerSaving);
            prefs.setValue("editor/render/antialias", antialias);
            editor->restoreConfiguration(prefs);
            for (int direction : {1, -1, 0}) {
                SCOPED_TRACE(testing::Message() << "powerSaving=" << powerSaving
                    << " antialias=" << antialias << " direction=" << direction);
                modes->activated(modes->findData(4)); // Wireframe, then textured.
                view->repaint();
                EXPECT_TRUE(device.contains("Vulkan") && device.contains(uiText("3D 线框")));
                modes->activated(modes->findData(6));
                const auto before = view->grab().toImage();
                ASSERT_TRUE(device.contains("Vulkan")) << device.toStdString();
                const auto pos = view->rect().center();
                if (direction) {
                    QWheelEvent move(pos, view->mapToGlobal(pos), {}, QPoint(0, direction * 120),
                                     Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                    QApplication::sendEvent(view, &move);
                } else {
                    const auto to = pos + QPoint(32, 8);
                    QTest::mousePress(view, Qt::RightButton, {}, pos);
                    QTest::mouseMove(view, to);
                    QTest::mouseRelease(view, Qt::RightButton, {}, to);
                }
                const auto moving = view->grab().toImage();
                EXPECT_NE(moving, before);
                QTest::qWait(220);
                const auto settled = view->grab().toImage();
                EXPECT_EQ(moving, settled);
                const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
                if (!dir.isEmpty() && !powerSaving && !antialias && direction == 1) {
                    EXPECT_TRUE(moving.save(QDir(dir).filePath("moving.png")));
                    EXPECT_TRUE(settled.save(QDir(dir).filePath("settled.png")));
                }
            }
        }
    }
    RecordProperty("renderer", device.toStdString());
}

TEST_F(EditorLayoutTest, LargeNativeMapKeepsPreviousSceneUntilReady) {
    QTemporaryDir tmp;
    QFile room(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(room.open(QIODevice::ReadOnly));
    auto src = room.readAll();
    const auto first = src.indexOf("\n{",1);
    const auto last = src.indexOf("\n}",first);
    ASSERT_GT(first,0);
    ASSERT_GT(last,first);
    const auto path = tmp.filePath("large.map");
    ASSERT_TRUE(writeFile(path,src.left(first)+src.mid(first,last+2-first).repeated(2304)+"\n}\n"));
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->activeDraft());
    const auto oldId = studio->activeDraft()->documentId();
    const auto count = editor->brushScene().brushes.size();
    bool responsive = false;
    QTimer probe;
    probe.setSingleShot(true);
    QObject::connect(&probe,&QTimer::timeout,studio,[&] {
        responsive = true;
        EXPECT_EQ(studio->activeDraft()->documentId(),oldId);
        EXPECT_EQ(editor->brushScene().brushes.size(),count);
        EXPECT_FALSE(studio->openMap(path));
    });
    probe.start(0);
    ASSERT_TRUE(studio->openMap(path));
    probe.stop();
    EXPECT_TRUE(responsive);
    ASSERT_EQ(editor->brushScene().brushes.size(),2304);
    const auto& brush = editor->brushScene().brushes.last();
    EXPECT_EQ(brush.index,2303);
    EXPECT_EQ(brush.sourceDigest,studio->activeDraft()->document().sha256());
    EXPECT_EQ(brush.faces.size(),6);
    EXPECT_FALSE(studio->openMap(tmp.filePath("missing.map")));
    EXPECT_EQ(studio->openedPath(),path);
    EXPECT_EQ(editor->brushScene().brushes.size(),2304);
}
TEST_F(EditorLayoutTest, LargeMapLifecycle) {
    const auto root = qEnvironmentVariable("GAMS_PERF_SCENES");
    if (root.isEmpty()) GTEST_SKIP();
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/render/filter",true);
    prefs.setValue("editor/render/modelDistance",0);
    prefs.setValue("editor/render/animateModels",false);
    prefs.setValue("editor/render/animateTextures",false);
    QElapsedTimer elapsed;
    elapsed.start();
    int loads = 0;
    const auto duration = qint64(qEnvironmentVariableIntValue("GAMS_SOAK_SECONDS")) * 1000;
    const int minimumLoads = qMax(20,qEnvironmentVariableIntValue("GAMS_SOAK_LOADS"));
    const bool reuse = qEnvironmentVariableIsSet("GAMS_KEEP_WINDOW");
    const bool direct = qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT") != 0;
    prefs.setValue("editor/render/directPresent",direct);
    prefs.setValue("editor/render/nativePixels",direct);
    if (direct) {
        prefs.setValue("editor/bar/transparentToolTextures",true);
        prefs.setValue("editor/bar/opacity",true);
        prefs.setValue("editor/bar/sky",true);
    }
    std::unique_ptr<Window> container;
#ifdef Q_OS_WIN
    DWORD warmHandles = 0;
#endif
    do {
        {
            if (!container) {
                container = std::make_unique<Window>();
                openRoom(*container);
            }
            auto& window = *container;
            auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
            auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
            ASSERT_TRUE(studio && editor);
            auto* view = editor->findChild<QWidget*>("cameraView");
            ASSERT_TRUE(view);
            for (auto name : {"arte_drift",direct ? "cj_1937_Cinema" : "1930te_v2"}) {
                const QDir assets(root+"/"+name);
                QElapsedTimer section;
                section.start();
                ASSERT_TRUE(studio->openMap(assets.filePath(QString(name)+".map")));
                const auto opened = section.nsecsElapsed()/1000;
                QStringList wads;
                for (auto file : assets.entryList({"*.wad"},QDir::Files)) wads << assets.filePath(file);
                editor->setWads(wads);
                const auto textured = section.nsecsElapsed()/1000;
                editor->setModelRoots({assets.absolutePath()}, {});
                editor->frame();
                const auto framed = section.nsecsElapsed()/1000;
                QTest::qWait(100);
                if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                    qInfo("stages map=%s open_us=%lld wad_us=%lld roots_frame_us=%lld events_us=%lld",
                          name,opened,textured-opened,framed-textured,section.nsecsElapsed()/1000-framed);
                if (direct && QString::fromLatin1(name) == "cj_1937_Cinema") {
                    view->repaint();
                    ASSERT_TRUE(view->property("vulkanPresented").toBool());
                    if (qEnvironmentVariableIsSet("GAMS_VIEW_TRACE")) {
                        ASSERT_TRUE(view->property("residentTextureBytes").isValid());
                        std::cout << "resident=" << view->property("residentTextureBytes").toLongLong()
                                  << " textures=" << view->property("residentTextureCount").toInt() << std::endl;
                    }
                }
                ASSERT_FALSE(view->grab().isNull());
                ASSERT_TRUE(window.findChild<QPlainTextEdit*>("console")->toPlainText().contains("Vulkan"));
                ++loads;
                QElapsedTimer turn;
                turn.start();
                const auto center = view->rect().center();
                QTest::mousePress(view,Qt::RightButton,{},center);
                int i = 0;
                do {
                    const auto at = center+QPoint(5*(90-std::abs(i%180-90)),0);
                    QMouseEvent move(QEvent::MouseMove,at,view->mapToGlobal(at),Qt::NoButton,Qt::RightButton,{});
                    QApplication::sendEvent(view,&move);
                    view->repaint();
                    QTest::qWait(15);
                    ++i;
                } while (turn.elapsed() < (duration ? 40000 : 150));
                QTest::mouseRelease(view,Qt::RightButton,{},center);
            }
            if (!reuse) {
                window.close();
                container.reset();
            }
        }
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
#ifdef Q_OS_WIN
        if (qEnvironmentVariableIsSet("GAMS_SOAK_STATS")) {
            HEAP_SUMMARY stats{sizeof(HEAP_SUMMARY)};
            ASSERT_TRUE(HeapSummary(GetProcessHeap(),0,&stats));
            std::cout << "allocated=" << stats.cbAllocated << " committed=" << stats.cbCommitted
                      << " objects=" << (container ? container->findChildren<QObject*>().size() : 0)
                      << " windows=" << QApplication::allWindows().size() << std::endl;
        }
        if (qEnvironmentVariableIsSet("GAMS_SOAK_HEAP")) {
            HEAP_SUMMARY before{sizeof(HEAP_SUMMARY)}, after{sizeof(HEAP_SUMMARY)};
            auto heap = GetProcessHeap();
            ASSERT_TRUE(HeapSummary(heap,0,&before));
            QElapsedTimer timer;
            timer.start();
            HEAP_OPTIMIZE_RESOURCES_INFORMATION request{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION,0};
            ASSERT_TRUE(HeapSetInformation(heap,HeapOptimizeResources,&request,sizeof(request)));
            const auto us = timer.nsecsElapsed()/1000;
            ASSERT_TRUE(HeapSummary(heap,0,&after));
            std::cout << "heap=" << before.cbAllocated << " committed=" << before.cbCommitted
                      << " trimmed=" << after.cbCommitted << " us=" << us << std::endl;
        }
#endif
        std::cout << (reuse ? "loaded=" : "closed=") << loads << " elapsed_ms=" << elapsed.elapsed() << std::endl;
        QTest::qWait(150);
#ifdef Q_OS_WIN
        if (qEnvironmentVariableIsSet("GAMS_CHECK_HANDLES")) {
            DWORD handles = 0;
            ASSERT_TRUE(GetProcessHandleCount(GetCurrentProcess(),&handles));
            if (loads == 6) warmHandles = handles;
            // Opt-in diagnostic on a quiet, warmed-up native test process.
            if (loads >= 20) EXPECT_LE(handles,warmHandles+4);
        }
#endif
    } while (loads<minimumLoads || elapsed.elapsed()<duration);
    if (reuse && qEnvironmentVariableIsSet("GAMS_SOAK_IDLE")) {
        QTest::qWait(1600);
        std::cout << "idle=" << loads << " elapsed_ms=" << elapsed.elapsed() << std::endl;
        QTest::qWait(150);
    }
}

#ifdef GAMS_VULKAN_FAULT_TESTS
TEST_F(EditorLayoutTest, VulkanRecoversFromOutdatedPresentation) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    const auto restore = qScopeGuard([&] {
        prefs.remove("editor/render/nativePixels");
        prefs.remove("editor/render/directPresent");
    });
    prefs.setValue("editor/render/nativePixels", true);
    prefs.setValue("editor/render/directPresent", true);
    Window window;
    openRoom(window);
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        view->repaint();
        return view->property("vulkanPresented").toBool();
    },5000));
    auto* parent = window.windowHandle();
    ASSERT_TRUE(parent);
    for (int failures : {1,2}) {
        parent->setProperty("qaOutdatedFrames",failures);
        view->repaint();
        EXPECT_EQ(parent->property("qaOutdatedFrames").toInt(),0);
        EXPECT_EQ(view->property("vulkanPresented").toBool(),failures==1);
        if (failures==2) EXPECT_GT(view->property("presentationReadBytes").toLongLong(),0);
        view->repaint();
        EXPECT_TRUE(view->property("vulkanPresented").toBool());
        EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
    }
}
#endif

TEST_F(EditorLayoutTest, VulkanNativePresentationAndFallback) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    const auto restore = qScopeGuard([&] {
        prefs.remove("editor/render/nativePixels");
        prefs.remove("editor/render/directPresent");
    });
    prefs.setValue("editor/render/nativePixels", true);
    prefs.setValue("editor/render/directPresent", true);
    prefs.setValue("extensions/viewRenderer", "vulkan");
    Window window;
    openRoom(window);
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    auto check = [&](bool direct) {
        QTest::qWait(100);
        view->repaint();
        EXPECT_EQ(view->property("vulkanPresented").toBool(), direct);
        if (direct) {
            EXPECT_TRUE(view->property("presentationReadBytes").isValid());
            EXPECT_EQ(view->property("presentationReadBytes").toLongLong(), 0);
        }
    };
    check(true);
    // A first wheel notch in a settled direct viewport must reach painting
    // before another event-loop round trip. Ordinary QWidget fallback stays async.
    struct PaintProbe : QObject {
        int paints{};
        bool partial{};
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type() == QEvent::Paint) {
                ++paints;
                partial |= static_cast<QPaintEvent*>(event)->rect().size() == QSize(1,1);
            }
            return false;
        }
    } probe;
    view->installEventFilter(&probe);
    const auto pos = view->rect().center();
    QWheelEvent notch(pos,view->mapToGlobal(pos),{},QPoint(0,120),
                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(view,&notch);
    EXPECT_EQ(probe.paints,1);
    EXPECT_FALSE(probe.partial);
    // The second step uses a small Qt invalidation and still submits the
    // complete native viewport to the Vulkan child.
    QWheelEvent next(pos,view->mapToGlobal(pos),{},QPoint(0,120),
                     Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(view,&next);
    EXPECT_TRUE(QTest::qWaitFor([&] { return probe.partial; },500));
    EXPECT_EQ(view->property("gpuFrameSize").toSize(),view->size()*view->devicePixelRatioF());
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
    view->removeEventFilter(&probe);
    window.resize(1240,840);
    check(true);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(editor);
    editor->setViewRenderer(ViewRenderer::Software);
    check(false);
    editor->setViewRenderer(ViewRenderer::Automatic);
    check(true);
    window.showMinimized();
    QTest::qWait(80);
    window.showNormal();
    check(true);
    EXPECT_FALSE(view->grab().isNull());
}

TEST_F(EditorLayoutTest, WireWithTargetLinksKeepsVulkanAndF3Recording) {
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",false);
    const bool measure = qEnvironmentVariableIsSet("GAMS_WIRE_LINK_TIMING");
    const bool deep = qEnvironmentVariable("GAMS_WIRE_LINK_TIMING")=="deep";
    const bool partial = qEnvironmentVariable("GAMS_WIRE_LINK_TIMING")=="partial";
    const bool mixed = partial && qEnvironmentVariableIsSet("GAMS_LINK_MIXED");
    const bool vertex = partial || deep || qEnvironmentVariable("GAMS_WIRE_LINK_TIMING")=="vertex";
    if (vertex) {
        prefs.setValue("editor/render/modelDistance",0);
        prefs.setValue("editor/render/animateModels",!deep);
        if (deep || partial) {
            prefs.setValue("editor/grid/models",true);
            prefs.setValue("editor/grid/vertices",true);
            prefs.setValue("editor/grid/crosshair",false);
        }
        prefs.setValue("editor/render/animateTextures",true);
        prefs.setValue("editor/render/largeCache",true);
        prefs.setValue("editor/render/batchTextures",true);
    }
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({3001,3002,-48},{3011,3012,-32},"GRID"));
    const auto& doc = draft.document();
    const auto tile = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    QByteArray map = "{\n\"classname\" \"worldspawn\"\n";
    for (int i=0;i<(deep ? 21815 : vertex ? 17452 : measure ? 4363 : 32);++i) {
        // One brush entity in the marquee keeps the target overview visible.
        if (mixed && i==17451) map += "}\n{\n\"classname\" \"func_wall\"\n";
        const int x = partial && (mixed ? i>=17440 && i<17451 : i>=17441) ? 3800 : 64+(i/(vertex ? 132 : 66))*16, y = (i%(vertex ? 132 : 66)-(vertex ? 66 : 33))*16;
        map += QByteArray(tile).replace("3001",QByteArray::number(x)).replace("3011",QByteArray::number(x+10))
                               .replace("3002",QByteArray::number(y)).replace("3012",QByteArray::number(y+10)) + '\n';
    }
    map += R"(}
        {"classname" "trigger_relay" "origin" "320 160 0" "target" "dest"}
        {"classname" "info_target" "origin" "320 -160 0" "targetname" "dest"})";
    if (measure) {
        const bool crowded = partial || qEnvironmentVariable("GAMS_WIRE_LINK_TIMING")=="occlusion";
        for (int i=0;i<173;++i) {
            if (vertex && i<70) {
                const auto name = QString("fan%1.mdl").arg(i);
                ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                                        dir.filePath(name)));
                map += QString("\n{\"classname\" \"cycler\" \"model\" \"%1\" \"origin\" \"%2 %3 -32\"}")
                           .arg(name).arg(240+i/10*60).arg((i%10-5)*58).toUtf8();
                continue;
            }
            map += "\n{\"classname\" \"light\" \"origin\" \"" + QByteArray::number(200+i*4);
            if (crowded || (vertex && i<73))
                map += " " + QByteArray::number((i%17-8)*18) + " -84\" \"target\" \"dest\"}";
            else map += " 64 48\"}";
        }
    }
    const auto path = dir.filePath("wire-links.map");
    ASSERT_TRUE(writeFile(path,map));
    Window window;
    window.resize(vertex ? 1916 : 1440,vertex ? 1040 : 900);
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    auto* links = window.findChild<QAction*>("barLinks");
    ASSERT_TRUE(studio && editor && view && links && studio->openMap(path));
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(5));
    links->setChecked(true);
    if (vertex) {
        auto* top = editor->findChild<QWidget*>("topView");
        auto* tool = editor->findChild<QComboBox*>("editorTool");
        ASSERT_TRUE(top && tool);
        tool->setCurrentIndex(0);
        editor->frame();
        QTest::qWait(150);
        QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
        const auto margin = partial ? top->width()/3 : 4;
        QTest::mouseRelease(top,Qt::LeftButton,{},top->rect().bottomRight()-QPoint(margin,4));
        QTest::qWait(150);
        const auto labels = editor->findChildren<QLabel*>();
        ASSERT_TRUE(std::any_of(labels.cbegin(),labels.cend(),[deep,partial](const QLabel* label) {
            return label->text().contains(partial ? "17441" : deep ? "21815" : "17452");
        }));
        tool->setCurrentIndex(4);
        QTest::qWait(150);
    }
    editor->setPerspectivePose({},0,0,73);
    QTest::keyClick(view,Qt::Key_F3);
    auto* panel = view->findChild<QDialog*>("viewProfiler");
    ASSERT_TRUE(panel && panel->isVisible());
    auto* record = panel->findChild<QPushButton*>();
    ASSERT_TRUE(record && record->isCheckable());
#ifdef GAMS_QA_TRACE
    if (vertex && qEnvironmentVariableIsSet("GAMS_MEASURE_DETAILED_TRACE")) {
        auto* detailed = panel->findChild<QCheckBox*>("qaDetailedTrace");
        ASSERT_TRUE(detailed);
        detailed->setChecked(true);
    }
#endif
    QTest::qWait(300);
    record->click();
#ifdef GAMS_QA_TRACE
    if (vertex && qEnvironmentVariableIsSet("GAMS_MEASURE_DETAILED_TRACE"))
        qInfo().noquote() << "detail_path" << panel->property("qaTracePath").toString();
#endif
    QElapsedTimer timer;
    timer.start();
    modes->activated(modes->findData(4));
    view->repaint();
    if (measure) qInfo("switch_ns=%lld",timer.nsecsElapsed());
    if (partial) {
        auto* tool = editor->findChild<QComboBox*>("editorTool");
        ASSERT_TRUE(tool);
        for (int i=0;i<4;++i) {
            tool->setCurrentIndex(10);
            QTest::qWait(75);
            timer.restart();
            tool->setCurrentIndex(4);
            for (auto id : {"cameraView","topView","frontView","sideView"}) editor->findChild<QWidget*>(id)->repaint();
            qInfo("four_ns=%lld",timer.nsecsElapsed());
            QTest::qWait(100);
        }
        for (auto id : {"topView","frontView","sideView"}) {
            auto* pane = editor->findChild<QWidget*>(id);
            ASSERT_TRUE(pane);
            const QPointF pos(pane->rect().center());
            for (int i=0;i<6;++i) {
                QWheelEvent wheel(pos,pane->mapToGlobal(pos),{},{0,i<3 ? 120 : -120},{},{},Qt::NoScrollPhase,false);
                timer.restart();
                QApplication::sendEvent(pane,&wheel);
                pane->repaint();
                qInfo("zoom_ns=%lld",timer.nsecsElapsed());
            }
        }
        QTest::qWait(250);
        for (int i=0;i<36;++i) {
            if (mixed) editor->setPerspectivePose({},0,0,73);
            timer.restart();
            view->repaint();
            qInfo("idle_ns=%lld",timer.nsecsElapsed());
        }
    }
    if (deep) {
        auto* tool = editor->findChild<QComboBox*>("editorTool");
        ASSERT_TRUE(tool);
        auto hash = [](QWidget* pane) {
            const auto image = pane->grab().toImage();
            return QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                                            image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
        };
        for (int index : {0,4}) {
            tool->setCurrentIndex(index);
            QTest::qWait(250);
            for (auto id : {"topView","frontView","sideView"}) {
                auto* pane = editor->findChild<QWidget*>(id);
                ASSERT_TRUE(pane);
                const QPointF pos(pane->rect().center());
                for (int i=0;i<8;++i) {
                    QWheelEvent wheel(pos,pane->mapToGlobal(pos),{},{0,i<4 ? 120 : -120},{},{},Qt::NoScrollPhase,false);
                    timer.restart();
                    QApplication::sendEvent(pane,&wheel);
                    pane->repaint();
                    const auto ns = timer.nsecsElapsed();
                    const auto digest = hash(pane);
                    qInfo("grid %d %s %d %lld %s",index,id,i,ns,digest.constData());
                }
            }
        }
        QTest::qWait(250);
        for (int round=0;round<2;++round)
            for (int mode : {4,5,6,0,7,8,9,5,6,8,6,4}) {
                timer.restart();
                modes->activated(modes->findData(mode));
                view->repaint();
                const auto ns = timer.nsecsElapsed();
                const auto digest = hash(view);
                qInfo("mode %d %d %lld %s",round,mode,ns,digest.constData());
            }
    }
    timer.restart();
    for (int i=-4;i<(measure ? 64 : 6);++i) {
        editor->setPerspectivePose({},float(i%16-8),0,73);
        view->repaint();
        if (vertex && i>=0) qInfo("vertex_paint_ns=%lld",timer.nsecsElapsed());
        QApplication::processEvents();
        const auto ns = timer.nsecsElapsed();
        timer.restart();
        if (measure && i>=0) qInfo("wire_ns=%lld",ns);
    }
    QTest::qWait(270);
    editor->setPerspectivePose({},0,0,73);
    view->repaint();
    const auto lines = window.findChild<QPlainTextEdit*>("console")->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
    ASSERT_FALSE(lines.isEmpty());
    qInfo().noquote() << lines.last() << view->size();
    EXPECT_TRUE(lines.last().contains("Vulkan") && lines.last().contains(uiText("3D 线框")));
    auto counter = [&](QString field) {
        for (auto* label : panel->findChildren<QLabel*>()) {
            auto match = QRegularExpression(field+" (\\d+)").match(label->text());
            if (match.hasMatch()) return match.captured(1).toInt();
        }
        return -1;
    };
    const int wireSamples = counter("samples");
    qInfo("wire samples=%d lines=%d",wireSamples,counter("lines"));
    if (vertex) {
        for (auto* label : panel->findChildren<QLabel*>())
            if (label->text().contains("Model instances")) qInfo().noquote() << label->text();
        EXPECT_GT(counter("Model instances"),0);
        // Compare the handles separately from the moving model frames. Change
        // the pose between grabs so each pass must build its own overlay.
        auto* pool = QThreadPool::globalInstance();
        const int threads = pool->maxThreadCount();
        const auto restorePool = qScopeGuard([&] { pool->setMaxThreadCount(threads); });
        const auto handles = [&](int workers, float yaw) {
            pool->setMaxThreadCount(workers);
            editor->setPerspectivePose({},yaw+1,0,73);
            view->repaint();
            editor->setPerspectivePose({},yaw,0,73);
            const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
            QByteArray mask;
            mask.reserve(image.width()*image.height());
            for (int y=0;y<image.height();++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                for (int x=0;x<image.width();++x)
                    mask.append(row[x]==qRgb(255,219,73) ? 'y' : row[x]==qRgb(255,255,255) ? 'w' :
                                row[x]==qRgb(51,46,38) ? 'b' : row[x]==qRgb(221,221,221) ? 'e' : '.');
            }
            EXPECT_GT(mask.count('y'),100);
            EXPECT_GT(mask.count('w'),100);
            return QCryptographicHash::hash(mask,QCryptographicHash::Sha256).toHex();
        };
        for (float yaw : {-8.f,0.f,7.f}) {
            const auto serial = handles(1,yaw);
            qInfo() << "handle_mask" << yaw << serial;
            EXPECT_EQ(serial,handles(std::max(2,threads),yaw));
        }
    }
    EXPECT_GT(wireSamples,5);
    EXPECT_GT(counter("lines"),0);
    EXPECT_TRUE(record->isChecked());
    if (!measure) {
        // Entering the face tool must keep submitting the Vulkan edge mesh.
        trigger(window,"facePaintTool");
        QTest::qWait(270);
        view->repaint();
        EXPECT_GT(counter("samples"),wireSamples);
        EXPECT_GT(counter("lines"),0);
        trigger(window,"selectTool");
        QTest::qWait(270);
        view->repaint();
        EXPECT_GT(counter("lines"),0);
    }
    const auto beforeTexture = counter("samples");
    modes->activated(modes->findData(6));
    QTest::qWait(270);
    editor->setPerspectivePose({},2,0,73);
    view->repaint();
    qInfo("texture samples=%d",counter("samples"));
    EXPECT_GT(counter("samples"),beforeTexture);
    EXPECT_EQ(counter("lines"),0);
    EXPECT_TRUE(record->isChecked());
    record->click();
    if (measure) return;
    const bool native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([native] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,native); });
    const auto output = dir.filePath("frames.json");
    QTimer::singleShot(0,panel,[&] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->selectFile(output);
        static_cast<QDialog*>(dialog)->accept();
        if (dialog->isVisible()) dialog->reject();
    });
    for (auto* button : panel->findChildren<QPushButton*>())
        if (button->text()=="JSON") button->click();
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto frames = QJsonDocument::fromJson(file.readAll()).array();
    ASSERT_GE(frames.size(),counter("samples"));
    bool sawWire = false;
    for (const auto& frame : frames) {
        auto row = frame.toObject();
        if (row["lines"].toInt()>0 && row["device"].toString().contains("Vulkan")) sawWire = true;
    }
    EXPECT_TRUE(sawWire);
    EXPECT_EQ(frames.last().toObject()["lines"].toInt(-1),0);
    EXPECT_TRUE(frames.last().toObject()["device"].toString().contains("Vulkan"));
}

#if defined(Q_OS_WIN) && !defined(GAMS_VIEWPORT_LAB)
TEST_F(EditorLayoutTest, HardwareRecommendationCanBeDeclinedOrPreviewedWithoutSaving) {
    const auto prior=prefs.value("editor/render/preset"),clip=prefs.value("editor/render/farClip");
    const auto restore=qScopeGuard([&] {
        if (prior.isValid()) prefs.setValue("editor/render/preset",prior);
        else prefs.remove("editor/render/preset");
        if (clip.isValid()) prefs.setValue("editor/render/farClip",clip);
        else prefs.remove("editor/render/farClip");
    });
    prefs.setValue("editor/render/preset",4);
    prefs.setValue("editor/render/farClip",12345);
    Window window;
    inspectDialog(window,"configureStudio",[&](QDialog& dialog) {
        auto* button=dialog.findChild<QPushButton*>("assessHardware");
        auto* presets=dialog.findChild<QComboBox*>("performancePreset");
        auto* distance=dialog.findChild<QSpinBox*>("editor/render/farClipInput");
        ASSERT_TRUE(button && presets && distance);
        for (auto answer : {QMessageBox::Cancel,QMessageBox::Apply}) {
            bool seen=false;
            QTimer dismiss;
            QObject::connect(&dismiss,&QTimer::timeout,&dialog,[&] {
                auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                dismiss.stop();
                seen=box->objectName()=="hardwareRecommendation";
                if (seen) box->button(answer)->click();
                else box->reject();
            });
            dismiss.start(20);
            button->click();
            ASSERT_TRUE(seen);
            if (answer==QMessageBox::Cancel) {
                EXPECT_EQ(presets->currentIndex(),4);
                EXPECT_EQ(distance->value(),12345);
            } else {
                EXPECT_GE(presets->currentIndex(),1);
                EXPECT_LE(presets->currentIndex(),3);
                EXPECT_EQ(distance->value(),presets->currentIndex()==1 ? 8192 : 0);
            }
        }
    });
    EXPECT_EQ(prefs.value("editor/render/preset").toInt(),4);
    EXPECT_EQ(prefs.value("editor/render/farClip").toInt(),12345);
}
#endif

TEST_F(EditorLayoutTest, PerformancePanelDistanceAndViewportLifecycle) {
    Window window;
    openRoom(window);
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    QTest::keyClick(view,Qt::Key_F3);
    auto* panel = view->findChild<QDialog*>("viewProfiler");
    ASSERT_TRUE(panel && panel->isVisible());
    for (int i=0;i<6;++i) {
        window.resize(1200+10*i,800+10*i);
        QApplication::processEvents();
        view->repaint();
    }
    QTest::keyClick(view,Qt::Key_F3);
    EXPECT_FALSE(panel->isVisible());
    QTest::keyClick(view,Qt::Key_BracketLeft,Qt::ControlModifier|Qt::AltModifier);
    EXPECT_EQ(prefs.value("editor/render/farClip").toInt(),32768);
    QTest::keyClick(view,Qt::Key_BracketRight,Qt::ControlModifier|Qt::AltModifier);
    EXPECT_EQ(prefs.value("editor/render/farClip").toInt(),0);
    window.showMinimized();
    QApplication::processEvents();
    window.showNormal();
    QApplication::processEvents();
    EXPECT_FALSE(view->grab().isNull());
    inspectDialog(window,"configureStudio",[&](QDialog& dialog) {
        auto* presets = dialog.findChild<QComboBox*>("performancePreset");
        auto* distance = dialog.findChild<QSpinBox*>("editor/render/farClipInput");
        ASSERT_TRUE(presets && distance);
        presets->activated(1);
        EXPECT_EQ(distance->value(),8192);
        presets->activated(2);
        EXPECT_EQ(distance->value(),0);
    });
}

TEST_F(EditorLayoutTest, VulkanWorldSelectionKeepsDirectSurfaceInFourViews) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    prefs.setValue("editor/render/nativePixels", true);
    prefs.setValue("editor/render/directPresent", true);
    prefs.setValue("extensions/viewRenderer", "vulkan");
    prefs.setValue("extensions/staticBrushCache", true);
    prefs.setValue("editor/render/largeCache", true);
    prefs.setValue("editor/selection/escape", true);
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(editor && view);
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    const auto& solid = editor->brushScene().brushes.first();
    const auto center = (solid.low + solid.high) * .5f;
    editor->setPerspectivePose({solid.low.x()-32, center.y(), center.z()},0,0,73);
    QTest::qWait(100);
    view->repaint();
    ASSERT_TRUE(view->property("vulkanPresented").toBool());
    struct PaintOrder : QObject {
        int paints{};
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type()==QEvent::Paint) ++paints;
            return false;
        }
    } order;
    view->installEventFilter(&order);
    QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,view->rect().center());
    // Selection feedback must not wait for the regular, lower-priority
    // updates of all the orthographic views to finish.
    QCoreApplication::sendPostedEvents(view,QEvent::MetaCall);
    EXPECT_EQ(order.paints,1);
    view->removeEventFilter(&order);
    QTest::qWait(80);
    view->repaint();
    EXPECT_EQ(editor->selectedEntity(),solid.entity);
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
    EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
    QTest::keyClick(view,Qt::Key_Escape);
    QTest::qWait(80);
    EXPECT_EQ(editor->selectedEntity(),-1);
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
}

TEST_F(EditorLayoutTest, VulkanMultiSelectionRestoresBothBrushesAfterResize) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",true);
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("extensions/staticBrushCache",true);
    prefs.setValue("editor/render/largeCache",true);
    prefs.setValue("editor/selection/escape",true);
    Window window;
    window.resize(1250,800);
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(studio && editor && view && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({128,20,-20},{144,48,20},"GRID"));
    ASSERT_TRUE(draft.addBox({128,-48,-20},{144,-20,20},"GRID"));
    studio->refreshDraft();
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    editor->setPerspectivePose({0,0,0},0,0,73);
    auto point = [&](int sign) { return view->rect().center()+QPoint(sign*qRound(.18*view->width()),0); };
    auto check = [&](bool left, bool right) {
        QTest::qWait(100);
        view->repaint();
        EXPECT_TRUE(view->property("vulkanPresented").toBool());
        EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
        if (!qEnvironmentVariableIsSet("GAMS_QA_CHECK_DESKTOP") || !window.isActiveWindow()) return;
        QTest::qWait(60);
        auto* screen = view->screen();
        for (int sign : {-1,1}) {
            const auto pos = view->mapToGlobal(point(sign))-screen->geometry().topLeft();
            const auto image = screen->grabWindow(0,pos.x()-2,pos.y()-2,5,5).toImage();
            ASSERT_FALSE(image.isNull());
            const auto pixel = image.pixel(image.rect().center());
            std::cout << "selection " << sign << " " << qRed(pixel) << " " << qGreen(pixel)
                      << " " << qBlue(pixel) << std::endl;
            // GRID may be the black/magenta missing-texture checker. The
            // selected tint dominates both its green and blue channels.
            EXPECT_EQ(qRed(pixel)>qGreen(pixel)+80 && qRed(pixel)>qBlue(pixel)+80,
                      sign<0 ? left : right);
        }
    };
    check(false,false);
    QTest::mouseClick(view,Qt::LeftButton,{},point(-1));
    EXPECT_EQ(editor->selectedEntity(),0);
    check(true,false);
    QTest::mouseClick(view,Qt::LeftButton,Qt::ControlModifier,point(1));
    check(true,true);
    window.resize(1180,760);
    check(true,true);
    QTest::keyClick(view,Qt::Key_Escape);
    EXPECT_EQ(editor->selectedEntity(),-1);
    check(false,false);
}

TEST_F(EditorLayoutTest, VulkanLegacyLightPicksBrushWithSameLocalIndexAsWorld) {
    if (QApplication::platformName()!="windows") GTEST_SKIP();
    QTemporaryDir dir;
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",false);
    prefs.setValue("editor/render/largeCache",true);
    prefs.setValue("editor/render/spatialCulling",true);
    const auto path = dir.filePath("light-selection.map");
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({96,16,-16},{112,48,16},"GRID"));
    ASSERT_TRUE(draft.addBox({96,-48,-16},{128,-16,16},"GRID"));
    const auto& doc = draft.document();
    const auto& boxes = doc.entities().first().brushes;
    QByteArray map = "{\n\"classname\" \"worldspawn\"\n";
    map += doc.view(boxes.first().span).toByteArray();
    map += "\n}\n{\n\"classname\" \"func_wall\"\n";
    map += doc.view(boxes.last().span).toByteArray();
    map += "\n}\n{\"classname\" \"light\" \"origin\" \"32 0 48\"}\n";
    ASSERT_TRUE(writeFile(path,map));
    Window window;
    window.resize(1250,800);
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    auto* info = window.findChild<QLabel*>("editorSelectionInfo");
    ASSERT_TRUE(studio && editor && view && info && studio->openMap(path));
    auto* picker = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(picker && picker->findData(9)>=0);
    picker->activated(picker->findData(9));
    // Let the initial fit-to-map run before assigning the test pose.
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    QTest::qWait(150);
    auto* dock = editor->findChild<QPushButton*>("vertexDockButton");
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    ASSERT_TRUE(dock && link);
    for (int row : {1,0,1}) {
        editor->setPerspectivePose({0,row ? -32.f : 32.f,0},0,0,73);
        QTest::qWait(100);
        view->repaint();
        QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
        if (row==0) {
            const auto bytes = view->property("presentationReadBytes").toLongLong();
            EXPECT_GT(bytes,0);
            EXPECT_LE(bytes,qint64(view->width())*view->height()*4*view->devicePixelRatioF()*view->devicePixelRatioF());
        }
        const BrushKeys expected{{studio->activeDraft()->entityIdAt(row),0}};
        EXPECT_EQ(editor->selectedBrushes(),expected);
        EXPECT_TRUE(info->text().contains(QString("Entity %1, Brush 0").arg(row))) << info->text().toStdString();
        EXPECT_TRUE(info->parentWidget()->layout()->isEnabled());
        EXPECT_FALSE(dock->isHidden());
        EXPECT_FALSE(link->isHidden());
        QApplication::processEvents();
        EXPECT_FALSE(dock->geometry().intersects(link->geometry()));
    }
}

TEST_F(EditorLayoutTest, VulkanDensePicksKeepSceneSharedAcrossCameraMoves) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    const bool measure = qEnvironmentVariableIsSet("GAMS_DENSE_PICK_TIMING");
    const bool flush = qEnvironmentVariable("GAMS_DENSE_PICK_TIMING") == "events";
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",false);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/largeCache",true);
    prefs.setValue("editor/render/spatialCulling",true);
    QTemporaryDir dir;
    const auto path = dir.filePath("dense-pick.map");
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({48,48,-16},{64,80,16},"WALL"));
    ASSERT_TRUE(draft.addBox({3001,3002,-48},{3011,3012,-32},"GRID"));
    const auto& doc = draft.document();
    const auto tile = doc.view(doc.entities().first().brushes.last().span).toByteArray();
    QByteArray map = "{\n\"classname\" \"worldspawn\"\n";
    map += doc.view(doc.entities().first().brushes.first().span).toByteArray() + '\n';
    const auto previousTrace = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (previousTrace.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previousTrace);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    const int side = measure ? 128 : 48;
    for (int row=0;row<side;++row) for (int col=0;col<side;++col) {
        const int x = 32+row*16, y = (col-side/2)*16;
        map += QByteArray(tile).replace("3001",QByteArray::number(x)).replace("3011",QByteArray::number(x+10))
                               .replace("3002",QByteArray::number(y)).replace("3012",QByteArray::number(y+10)) + '\n';
    }
    map += R"(}
        {"classname" "light" "origin" "100 0 0"}
        {"classname" "light" "origin" "100 64 0"}
        {"classname" "light" "origin" "100 128 0"})";
    // Distant markers exercise the point index without changing the four
    // expected results (light, intervening brush, light, empty space).
    for (int i=0;i<320;++i)
        map += "\n{\"classname\" \"light\" \"origin\" \"-512 "+QByteArray::number(i*8)+" 64\"}\n";
    ASSERT_TRUE(writeFile(path,map));
    Window window;
    window.resize(1240,800);
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(studio && editor && view && studio->openMap(path));
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    editor->setPerspectivePose({},0,0,73);
    QTest::qWait(250);
    const auto devices = window.findChild<QPlainTextEdit*>("console")->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
    ASSERT_FALSE(devices.isEmpty());
    ASSERT_TRUE(devices.last().contains("Vulkan"));
    const auto source = editor->brushScene();
    ASSERT_EQ(source.brushes.size(),side*side+1);
    const auto* d = studio->activeDraft();
    const int expected[] = {d->entityIdAt(1),d->entityIdAt(0),d->entityIdAt(3),-1};
    const auto pos = view->rect().center();
    QList<qint64> clicks, intervals;
    QElapsedTimer clock;
    clock.start();
    qint64 previous = 0;
    for (int i=-4;i<(measure ? 96 : 4);++i) {
        const int step = (i+4)%4;
        editor->setPerspectivePose({0,float(step*64),0},0,0,73);
        QMouseEvent down(QEvent::MouseButtonPress,pos,view->mapToGlobal(pos),Qt::LeftButton,Qt::LeftButton,{});
        QMouseEvent up(QEvent::MouseButtonRelease,pos,view->mapToGlobal(pos),Qt::LeftButton,Qt::NoButton,{});
        const auto start = clock.nsecsElapsed();
        QApplication::sendEvent(view,&down);
        QApplication::sendEvent(view,&up);
        const auto elapsed = clock.nsecsElapsed()-start;
        if (i==-4) EXPECT_TRUE(view->property("pickIndexWarm").toBool());
        ASSERT_EQ(editor->selectedEntity(),expected[step]) << i;
        view->repaint();
        if (flush || !measure) QApplication::processEvents();
        const auto now = clock.nsecsElapsed();
        if (!measure) {
            auto* options = window.findChild<QWidget*>("mapOptions");
            ASSERT_TRUE(options && options->layout()->isEnabled());
            const auto visible = [&](const char* name) {
                auto* button = options->findChild<QPushButton*>(name);
                return button && !button->isHidden();
            };
            EXPECT_EQ(visible("mapSelectionAction"),step!=3);
            EXPECT_EQ(visible("mapBrushCheck"),step==1);
            EXPECT_EQ(visible("mapOverview"),step==3);
            EXPECT_EQ(visible("mapTrace"),step==0 || step==2);
        }
        if (i>=0) {
            clicks.append(elapsed);
            intervals.append(now-previous);
        }
        previous = now;
    }
    if (measure) {
        qInfo() << devices.last() << view->property("gpuFrameSize");
        qInfo() << "click_ns" << clicks;
        qInfo() << "interval_ns" << intervals;
        for (int step=0;step<4;++step) {
            editor->setPerspectivePose({0,float(step*64),0},0,0,73);
            const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
            ASSERT_FALSE(image.isNull());
            const QByteArrayView pixels(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes());
            qInfo() << "view_hash" << step << QCryptographicHash::hash(pixels,QCryptographicHash::Sha256).toHex();
        }
    }
    EXPECT_TRUE(source.points.isSharedWith(editor->brushScene().points));
    EXPECT_TRUE(source.brushes.isSharedWith(editor->brushScene().brushes));
}

TEST_F(EditorLayoutTest, VulkanPickAfterPoseChangeRejectsPreviousMarker) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/largeCache",true);
    prefs.setValue("editor/render/directPresent",false);
    QTemporaryDir dir;
    const auto path = dir.filePath("points.map");
    ASSERT_TRUE(writeFile(path,R"({"classname" "worldspawn"}
        {"classname" "light" "origin" "100 0 0"}
        {"classname" "light" "origin" "100 64 0"})"));
    Window window;
    window.resize(1240,800);
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->openMap(path));
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    editor->setPerspectivePose({},0,0,73);
    QTest::qWait(200);
    view->repaint();
    const auto size = view->property("gpuFrameSize").toSize();
    ASSERT_FALSE(size.isEmpty());
    EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),4ll*size.width()*size.height());
    // A Qt update is queued. Deliver the press before the new image is painted.
    auto click = [&](float y,int expected) {
        editor->setPerspectivePose({0,y,0},0,0,73);
        const auto pos = view->rect().center();
        QMouseEvent down(QEvent::MouseButtonPress,pos,view->mapToGlobal(pos),
                         Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(view,&down);
        EXPECT_EQ(editor->selectedEntity(),expected);
        QTest::mouseRelease(view,Qt::LeftButton,Qt::NoModifier,pos);
        view->repaint();
    };
    click(64,studio->activeDraft()->entityIdAt(2));
    click(256,-1);
    window.resize(1000,720);
    click(0,studio->activeDraft()->entityIdAt(1));
    editor->setEntityHidden(studio->activeDraft()->entityIdAt(1),true);
    click(0,-1);
}

TEST_F(EditorLayoutTest, VulkanWorldDragRetainsDashedPreviewAndCancels) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",true);
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("extensions/staticBrushCache",true);
    prefs.setValue("editor/render/largeCache",true);
    Window window;
    window.resize(1240,800);
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->activeDraft());
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft->addBox({-32,-32,-32},{32,32,32},"GRID"));
    studio->refreshDraft();
    const auto original = draft->document().originalBytes();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(top && view);
    editor->frame();
    editor->setPerspectivePose({-240,0,0},0,0,73);
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    QTest::qWait(100);
    const auto start = top->rect().center();
    const auto end = start+QPoint(64,-32);
    QTest::mousePress(top,Qt::LeftButton,{},start);
    QMouseEvent motion(QEvent::MouseMove,end,top->mapToGlobal(end),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(top,&motion);
    QTest::qWait(120);
    view->repaint();
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
    EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
    auto yellow = [](const QImage& image) {
        int total = 0;
        for (int y=0;y<image.height();++y)
            for (int x=0;x<image.width();++x)
                if (image.pixel(x,y)==qRgb(255,211,107)) ++total;
        return total;
    };
    if (qEnvironmentVariableIsSet("GAMS_QA_CHECK_DESKTOP") && window.isActiveWindow()) {
        QTest::qWait(80);
        auto screen = view->screen();
        const auto origin = view->mapToGlobal(QPoint()) - screen->geometry().topLeft();
        const auto visible = screen->grabWindow(0,origin.x(),origin.y(),view->width(),view->height()).toImage();
        EXPECT_GT(yellow(visible),20);
    }
    EXPECT_GT(yellow(view->grab().toImage()),20);
    EXPECT_EQ(draft->document().originalBytes(),original);
    QTest::keyClick(top,Qt::Key_Escape);
    QTest::mouseRelease(top,Qt::LeftButton,{},end);
    EXPECT_EQ(draft->document().originalBytes(),original);
    EXPECT_EQ(yellow(view->grab().toImage()),0);
}

TEST_F(EditorLayoutTest, VulkanWalkUploadsHudOnlyWhenItsContentsChange) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    const auto previous = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",true);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/navigation/walkMouseLook",false);
    Window window;
    openRoom(window);
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    auto* nav = view->findChild<QLabel*>("walkNavigation");
    ASSERT_TRUE(nav);
    view->setFocus();
    QTest::keyClick(view,Qt::Key_F5);
    ASSERT_TRUE(QTest::qWaitFor([&]{return nav->isVisible() && view->property("vulkanPresented").toBool();}));
    auto stable = [&] {
        return view->property("textureUploadBytes").isValid() &&
               view->property("textureUploadBytes").toLongLong()==0 && view->property("vulkanPresented").toBool();
    };
    ASSERT_TRUE(QTest::qWaitFor(stable,1500));
    // Detect even a single upload between two event loop iterations.
    struct Probe : QObject {
        bool uploaded{};
        bool eventFilter(QObject* obj,QEvent* ev) override {
            if (ev->type()==QEvent::DynamicPropertyChange &&
                static_cast<QDynamicPropertyChangeEvent*>(ev)->propertyName()=="textureUploadBytes" &&
                obj->property("textureUploadBytes").toLongLong()>0) uploaded=true;
            return false;
        }
    } probe;
    view->installEventFilter(&probe);
    const auto before = nav->text();
    QTest::keyClick(view,Qt::Key_V);
    ASSERT_TRUE(QTest::qWaitFor([&]{return nav->text()!=before && probe.uploaded;},1000));
    EXPECT_TRUE(QTest::qWaitFor(stable,1000));
    QTest::keyClick(view,Qt::Key_F5);
}

TEST_F(EditorLayoutTest, VulkanWorldWalkPreservesHudAndReturnsToFourViews) {
    if (QApplication::platformName() != "windows") GTEST_SKIP();
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",true);
    prefs.setValue("extensions/viewRenderer","vulkan");
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(editor && view && top);
    auto* navigation = view->findChild<QLabel*>("walkNavigation");
    ASSERT_TRUE(navigation);
    QTest::qWait(150);
    const bool visible = top->isVisible();
    for (int pass=0;pass<2;++pass) {
        view->setFocus();
        QTest::keyClick(view,Qt::Key_F5);
        QTest::qWait(120);
        ASSERT_TRUE(editor->walkingPosition());
        ASSERT_TRUE(navigation->isVisible());
        ASSERT_FALSE(navigation->text().isEmpty());
        view->repaint();
        EXPECT_TRUE(view->property("vulkanPresented").toBool());
        EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
        if (qEnvironmentVariableIsSet("GAMS_QA_CHECK_DESKTOP") && window.isActiveWindow()) {
            QTest::qWait(80);
            auto* screen = navigation->screen();
            const auto pos = navigation->mapToGlobal(QPoint()) - screen->geometry().topLeft();
            const auto visible = screen->grabWindow(0,pos.x(),pos.y(),
                navigation->width(),navigation->height()).toImage();
            ASSERT_FALSE(visible.isNull());
            int background = 0, text = 0;
            for (int y=0;y<visible.height();++y) for (int x=0;x<visible.width();++x) {
                const auto pixel = visible.pixel(x,y);
                if (pixel == qRgb(22,61,82)) ++background;
                if (qGray(pixel)>205) ++text;
            }
            std::cout << "walk HUD pixels " << background << " " << text << std::endl;
            EXPECT_GT(background,100);
            EXPECT_GT(text,12);
        }
        QTest::keyClick(view,Qt::Key_F5);
        QTest::qWait(120);
        EXPECT_FALSE(editor->walkingPosition());
        EXPECT_FALSE(navigation->isVisible());
        EXPECT_EQ(top->isVisible(),visible);
        EXPECT_TRUE(view->property("vulkanPresented").toBool());
    }
}

TEST_F(EditorLayoutTest, FixedCameraViewportBenchmark) {
    const auto path = qEnvironmentVariable("GAMS_SYNTHETIC_VIEW_BENCHMARK");
    if (path.isEmpty()) GTEST_SKIP() << "Opt-in native viewport benchmark";
    const bool native = qEnvironmentVariableIsSet("GAMS_BENCH_NATIVE");
    const int externalMs = qEnvironmentVariableIntValue("GAMS_BENCH_EXTERNAL_MS");
    if (native) {
        prefs.setValue("editor/render/nativePixels",true);
        prefs.setValue("editor/render/antialias",false);
        prefs.setValue("editor/render/powerSaving",false);
    }
    if (qEnvironmentVariableIsSet("GAMS_BENCH_DIRECT"))
        prefs.setValue("editor/render/directPresent",qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT") != 0);
    if (externalMs) {
        prefs.setValue("editor/render/farClip",32768);
        prefs.setValue("editor/bar/transparentToolTextures",true);
        prefs.setValue("editor/bar/opacity",true);
        prefs.setValue("editor/bar/sky",true);
    }
    const bool rich = qEnvironmentVariableIsSet("GAMS_BENCH_RICH");
    const bool profile = qEnvironmentVariableIsSet("GAMS_BENCH_MAP");
    if (profile || rich) {
        prefs.setValue("editor/render/filter", true);
        prefs.setValue("editor/render/modelDistance", 0);
        prefs.setValue("editor/render/animateModels", qEnvironmentVariableIntValue("GAMS_BENCH_ANIM") != 0);
    }
    prefs.setValue("editor/render/animateTextures", false);
    prefs.setValue("editor/render/limitFps", false);
    for (const auto& name : {"largeCache","batchTextures","spatialCulling"}) {
        const auto key = QByteArray("GAMS_BENCH_")+name;
        if (qEnvironmentVariableIsSet(key)) prefs.setValue(QString("editor/render/")+name,qEnvironmentVariableIntValue(key)!=0);
    }
    if (qEnvironmentVariableIsSet("GAMS_BENCH_STATIC"))
        prefs.setValue("extensions/staticBrushCache", qEnvironmentVariableIntValue("GAMS_BENCH_STATIC") != 0);
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    QElapsedTimer loading;
    loading.start();
    ASSERT_TRUE(studio->openMap(path));
    std::cout << "open_ms=" << loading.nsecsElapsed()/1.e6 << std::endl;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    if (rich) {
        const QDir assets = QFileInfo(path).absoluteDir();
        ASSERT_TRUE(editor->setWads({assets.filePath("workshop.wad"), assets.filePath("detail.wad")}).isEmpty());
        editor->setModelRoots({assets.absolutePath()}, {});
    }
    if (profile) {
        const QDir dir = QFileInfo(path).absoluteDir();
        QStringList wads;
        for (const auto& file : dir.entryList({"*.wad"}, QDir::Files)) wads << dir.filePath(file);
        for (const auto& warning : editor->setWads(wads)) std::cout << warning.toStdString() << std::endl;
        editor->setModelRoots({dir.absolutePath()}, {});
    }
    const auto& scene = editor->brushScene();
    const bool crowd = qEnvironmentVariableIsSet("GAMS_BENCH_CROWD");
    if (crowd) {
        // The complete text would exceed maxMapNodes. Populate only the
        // transient point array of this test-owned editor, never its draft.
        ASSERT_EQ(scene.points.size(),8192+32768);
        auto& points = const_cast<BrushScene&>(scene).points;
        for (int j=0; j<32768; ++j) {
            auto& sprite = points[8192+j];
            ASSERT_EQ(sprite.classname,"env_sprite");
            sprite.renderMode = j%3 ? 2 : 5;
            sprite.renderAmount = 75+j%181;
        }
    }
    QSet<QString> textures;
    int faces = 0, triangles = 0;
    QVector3D lo(1e9,1e9,1e9), hi = -lo;
    for (const auto& brush : scene.brushes) {
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], brush.low[k]);
            hi[k] = std::max(hi[k], brush.high[k]);
        }
        for (const auto& face : brush.faces) {
            ++faces;
            triangles += std::max(0, int(face.vertices.size()) - 2);
            textures.insert(face.texture.toUpper());
        }
    }
    std::cout << "brushes=" << scene.brushes.size() << " faces=" << faces << " triangles=" << triangles
              << " textures=" << textures.size() << " points=" << scene.points.size() << " omitted=" << scene.omitted
              << " bounds=" << lo.x() << "," << lo.y() << "," << lo.z() << "/" << hi.x() << "," << hi.y() << "," << hi.z() << std::endl;
    editor->frame();
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view && view->isVisible());
    const auto oldFlags = view->windowFlags();
    const auto restoreView = qScopeGuard([&] {
        if (native) { view->hide(); view->setWindowFlags(oldFlags); }
    });
    auto positionCamera = [&] {
        editor->frame();
        if (!rich) return;
        // Move from the framed overview to the same close-up in the synthetic grid.
        const auto pos = view->rect().center();
        QWheelEvent move(pos, view->mapToGlobal(pos), {}, QPoint(0, 380 * 120),
                         Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view, &move);
    };
    if (rich || profile) {
        if (native) {
            view->setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
            view->setWindowTitle("GAMS camera benchmark");
            view->setFixedSize(1920,1080);
            view->move(0,0);
            view->show();
            view->raise();
            view->activateWindow();
            view->setFocus();
        } else view->setFixedSize(profile ? QSize(896, 504) : QSize(960, 540));
        auto* modes = view->findChild<QComboBox*>("viewportModePicker");
        ASSERT_TRUE(modes);
        const int mode = qEnvironmentVariableIsSet("GAMS_BENCH_MODE") ? qEnvironmentVariableIntValue("GAMS_BENCH_MODE") : 6;
        modes->activated(modes->findData(mode));
        positionCamera();
        view->repaint();
        std::cout << "mode=" << mode << " first_paint_ms=" << loading.nsecsElapsed()/1.e6 << std::endl;
    }
    QTest::qWait(500);
    const auto devices = window.findChild<QPlainTextEdit*>("console")->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
    ASSERT_FALSE(devices.isEmpty());
    std::cout << devices.last().toStdString() << std::endl;
    ASSERT_TRUE(devices.last().contains("Vulkan"));
    if (native) {
        const auto pixels = view->property("gpuFrameSize").toSize();
        std::cout << "GPU target " << pixels.width() << "x" << pixels.height() << std::endl;
        ASSERT_EQ(pixels,QSize(1920,1080));
        ASSERT_EQ(view->devicePixelRatioF(),1.0);
    }
    struct PaintCounter : QObject {
        int paints{}, monitored{}, fallback{};
        bool monitor{};
        QElapsedTimer clock;
        std::vector<qint64> samples;
        bool eventFilter(QObject* view, QEvent* event) override {
            if (event->type() == QEvent::Paint) {
                ++paints;
                if (clock.isValid()) samples.push_back(clock.nsecsElapsed());
                if (monitor) {
                    ++monitored;
                    if (!view->property("vulkanPresented").toBool() ||
                        view->property("presentationReadBytes").toLongLong() != 0) ++fallback;
                }
            }
            return false;
        }
    } counter;
    view->installEventFilter(&counter);
    auto draw = [&] {
        view->repaint();
        QApplication::processEvents();
    };
    if (externalMs > 0) {
        const int fov = qEnvironmentVariableIntValue("GAMS_BENCH_FOV");
        editor->setPerspectivePose({-16,0,64},0,0,fov ? fov : 73);
        for (int i=0;i<30;++i) draw();
        std::cout << "Vulkan presentation " << view->property("vulkanPresented").toBool()
                  << " read " << view->property("presentationReadBytes").toLongLong() << std::endl;
        if (qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT")) {
            ASSERT_TRUE(view->property("vulkanPresented").toBool());
            ASSERT_EQ(view->property("presentationReadBytes").toLongLong(), 0);
        }
        counter.monitor = qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT") != 0;
        std::cout << "external ready" << std::endl;
        QEventLoop loop;
        const auto idleLog = qEnvironmentVariable("GAMS_BENCH_IDLE_TIMING");
        if (!idleLog.isEmpty()) counter.clock.start();
        QTimer::singleShot(externalMs,&loop,&QEventLoop::quit);
        loop.exec();
        if (crowd) {
            ASSERT_EQ(scene.points.size(),8192+32768);
            for (int j=0; j<32768; ++j) {
                ASSERT_EQ(scene.points[8192+j].renderMode,j%3 ? 2 : 5);
                ASSERT_EQ(scene.points[8192+j].renderAmount,75+j%181);
            }
        }
        if (!idleLog.isEmpty()) {
            const auto duration = counter.clock.nsecsElapsed();
            counter.clock.invalidate();
            QFile csv(idleLog);
            ASSERT_TRUE(csv.open(QIODevice::NewOnly | QIODevice::WriteOnly));
            QTextStream times(&csv);
            times << "paint_ns\n";
            for (const auto ns : counter.samples) times << ns << '\n';
            std::cout << "idle count " << counter.samples.size() << " ns " << duration << std::endl;
            EXPECT_FALSE(counter.samples.empty());
        }
        const auto motionLog = qEnvironmentVariable("GAMS_BENCH_MOTION_TIMING");
        if (!motionLog.isEmpty()) {
            // Repeat the same path at every speed. Keep animation on the editor clock.
            constexpr int steps = 360;
            std::array<qint64,steps+1> times{};
            const int before = counter.paints;
            QElapsedTimer motion;
            motion.start();
            for (int i=1; i<=steps; ++i) {
                const float t = qDegreesToRadians(float(i));
                editor->setPerspectivePose({-16+40*std::sin(t), 32*std::sin(2*t), 64+8*std::sin(t)},
                                           12*std::sin(t), 4*std::sin(2*t), fov ? fov : 73);
                view->repaint();
                times[i] = motion.nsecsElapsed();
            }
            ASSERT_EQ(counter.paints-before,steps);
            QFile csv(motionLog);
            ASSERT_TRUE(csv.open(QIODevice::NewOnly | QIODevice::WriteOnly));
            QTextStream stream(&csv);
            stream << "step,elapsed_ns\n";
            for (int i=1; i<=steps; ++i) stream << i << ',' << times[i]-times[i-1] << '\n';
            std::cout << "motion count " << steps << " ns " << times.back() << std::endl;
        }
        std::cout << "external paints " << counter.paints << " checked " << counter.monitored
                  << " fallback " << counter.fallback << std::endl;
        if (counter.monitor) {
            EXPECT_EQ(counter.fallback, 0);
            EXPECT_TRUE(view->property("vulkanPresented").toBool());
        }
        return;
    }
    QElapsedTimer warm;
    warm.start();
    const auto warmMs = qEnvironmentVariableIntValue("GAMS_BENCH_WARM_MS");
    for (int i = 0; i < 30 || warm.elapsed()<warmMs; ++i) draw();
    QList<qint64> intervals, clicks;
    intervals.reserve(720);
    for (int round = 0; round < 3; ++round) {
        QElapsedTimer timer;
        counter.paints = 0;
        timer.start();
        qint64 last = 0;
        for (int i = 0; i < 240; ++i) {
            draw();
            const auto now = timer.nsecsElapsed();
            intervals.append(now - last);
            last = now;
        }
        std::cout << view->width() << "x" << view->height() << " 240 repaints, ms " << timer.nsecsElapsed()/1.e6 << " viewport paints " << counter.paints << std::endl;
        EXPECT_GE(counter.paints, 240);
    }
    const auto capture = qEnvironmentVariable("GAMS_VIEW_BENCHMARK_IMAGE");
    if (!capture.isEmpty()) ASSERT_TRUE(view->grab().save(capture));
    QList<qint64> turns;
    if (rich || profile) {
        const auto center = view->rect().center();
        QTest::mousePress(view, Qt::RightButton, {}, center);
        counter.paints = 0;
        QElapsedTimer timer;
        timer.start();
        qint64 last = 0;
        const auto sampleMs = qEnvironmentVariableIntValue("GAMS_BENCH_TURN_MS");
        for (int i = 1; i <= 240 || timer.elapsed()<sampleMs; ++i) {
            const auto at = center + QPoint(2 * (30 - std::abs(i % 60 - 30)), 0);
            QMouseEvent move(QEvent::MouseMove, at, view->mapToGlobal(at), Qt::NoButton, Qt::RightButton, {});
            QApplication::sendEvent(view, &move);
            view->repaint();
            const auto now = timer.nsecsElapsed();
            turns.append(now - last);
            last = now;
        }
        EXPECT_GE(counter.paints, 240);
        QTest::mouseRelease(view, Qt::RightButton, {}, center);
        // Re-frame to avoid accumulating fractional yaw changes before the picking test.
        positionCamera();
        QTest::qWait(500);
        draw();
        if (!capture.isEmpty()) EXPECT_EQ(view->grab().toImage().convertToFormat(QImage::Format_RGB32),
                                         QImage(capture).convertToFormat(QImage::Format_RGB32));
    }
    // Measure the synchronous mouse handler separately from the next repaint.
    QList<int> selections;
    for (int i = 0; i < 100; ++i) {
        const QPoint at = rich && i % 2 ? QPoint(480, 337) :
            QPoint(view->width() * (i % 2 ? 1 : 2) / 4, view->height() / 2);
        QElapsedTimer timer;
        timer.start();
        QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at, 0);
        clicks.append(timer.nsecsElapsed());
        selections.append(editor->selectedEntity());
        draw();
    }
    const auto output = qEnvironmentVariable("GAMS_BENCH_CSV");
    if (!output.isEmpty()) {
        QFile file(output);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QTextStream stream(&file);
        stream << "stage,ns\n";
        for (auto ns : intervals) stream << "fixed," << ns << '\n';
        for (auto ns : turns) stream << "turn," << ns << '\n';
        for (auto ns : clicks) stream << "click," << ns << '\n';
        if (qEnvironmentVariableIsSet("GAMS_BENCH_ROUTE")) {
            QTest::keyClick(view, Qt::Key_Escape);
            const auto center = view->rect().center();
            for (const auto stage : {QStringLiteral("spin"), QStringLiteral("forward"), QStringLiteral("climb")}) {
                positionCamera();
                draw();
                const bool spin = stage == "spin";
                auto moveMouse = [&](QPoint delta) {
                    const auto at = center + delta;
                    QMouseEvent move(QEvent::MouseMove, at, view->mapToGlobal(at),
                                     Qt::NoButton, Qt::RightButton, {});
                    QApplication::sendEvent(view, &move);
                };
                if (spin || stage == "climb")
                    QTest::mousePress(view, Qt::RightButton, {}, center);
                if (stage == "climb") {
                    moveMouse({0,-500});
                    QTest::mouseRelease(view, Qt::RightButton, {}, center);
                }
                counter.paints = 0;
                for (int i=1; i<=240; ++i) {
                    QElapsedTimer clock;
                    clock.start();
                    if (spin) {
                        moveMouse({qRound(i*360./(240*.35)),0});
                    } else {
                        QWheelEvent wheel(center, view->mapToGlobal(center), {},
                                          QPoint(0, stage == "climb" ? 360 : 120),
                                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                        QApplication::sendEvent(view, &wheel);
                    }
                    view->repaint();
                    const auto elapsed = clock.nsecsElapsed();
                    stream << stage << ',' << elapsed << '\n';
                    if (!capture.isEmpty() && i%60 == 0)
                        ASSERT_TRUE(view->grab().save(capture+"-"+stage+QString::number(i)+".png"));
                }
                EXPECT_GE(counter.paints,240);
                if (spin) QTest::mouseRelease(view, Qt::RightButton, {}, center);
            }
        }
    }
    auto report = [](const char* name, QList<qint64> samples) {
        std::sort(samples.begin(), samples.end());
        const auto n = samples.size();
        std::cout << name << " n=" << n << " median_us=" << (samples[n/2-1]+samples[n/2])/2000.
                  << " p95_us=" << samples[(95*n+99)/100-1]/1000. << std::endl;
    };
    report("repaint", intervals);
    if (!turns.isEmpty()) {
        report("turn", turns);
        std::cout << "turns_per_second=" << turns.size() * 1.e9 /
            std::accumulate(turns.cbegin(), turns.cend(), qint64{}) << std::endl;
    }
    report("click", clicks);
    std::cout << "repaints_per_second=" << intervals.size() * 1.e9 /
        std::accumulate(intervals.cbegin(), intervals.cend(), qint64{}) << std::endl;
    std::cout << "Selected entity ids " << selections[0] << ", " << selections[1] << std::endl;
    if (rich) {
        EXPECT_EQ(selections[0], 0);
        EXPECT_EQ(selections[1], 90);
    }
    for (int i = 2; i < selections.size(); ++i) EXPECT_EQ(selections[i], selections[i % 2]);
}

TEST_F(EditorLayoutTest, LanguageFixDistinguishesCommandsAndKeepsKeyHints) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings settings(tmp.filePath("language.ini"), QSettings::IniFormat);
    const auto version = QCoreApplication::applicationVersion();
    const auto restore = qScopeGuard([&] {
        QCoreApplication::setApplicationVersion(version);
        loadUiLanguage(prefs);
    });
    QCoreApplication::setApplicationVersion("0.1.0-beta.24-fix.1");
    QFile file(tmp.filePath("broken.mdl"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write("IDST"), 4);
    file.close();
    for (const auto& code : QStringList{"zh-CN", "en", "ru", "ja", "ko"}) {
        SCOPED_TRACE(code.toStdString());
        settings.setValue(languageSetting, code);
        loadUiLanguage(settings);
        EXPECT_EQ(studioTitle(), "GoldSrc AI Map Studio " + uiText("Beta版 %1 Fix %2").arg(24).arg(1));
        EXPECT_EQ(QCoreApplication::applicationVersion(), "0.1.0-beta.24-fix.1");
        EXPECT_NE(uiText("逆时针旋转 90°"), uiText("顺时针旋转 90°"));
        EXPECT_NE(uiText("地图属性…"), uiText("地图资源索引…"));
        EXPECT_NE(uiText("顶点已改变，请重新选择。"), uiText("顶点超出编辑范围。"));
        EXPECT_NE(uiText("对齐到视图"), uiText("适应视图"));
        EXPECT_NE(uiText("保存地图"), uiText("已存点"));
        EXPECT_TRUE(uiText("已保存 F9 编译选项").contains("F9"));
        EXPECT_FALSE(uiText("已保存 ").contains("F9"));
        EXPECT_TRUE(uiText("在 2D 视图中自动确认选择").contains("2D"));
        const auto result = loadVisualPreview(file.fileName());
        ASSERT_TRUE(std::holds_alternative<Error>(result));
        const auto& message = std::get<Error>(result).message;
        EXPECT_TRUE(message.contains("244"));
        if (code != "zh-CN") {
            EXPECT_FALSE(message.contains("文件头"));
            EXPECT_FALSE(studioTitle().contains("Beta版"));
        }
    }
}

TEST_F(EditorLayoutTest, LanguagePreferenceUpdatesOpenPagesAndManual) {
    const auto previousVersion = QCoreApplication::applicationVersion();
    const auto restoreVersion = qScopeGuard([&] { QCoreApplication::setApplicationVersion(previousVersion); });
    QCoreApplication::setApplicationVersion("0.1.0-beta.24-fix.1");
    QVariantMap original;
    for (const auto& key : prefs.allKeys()) original.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = original.cbegin(); it != original.cend(); ++it) prefs.setValue(it.key(), it.value());
        loadUiLanguage(prefs);
    });
    prefs.clear();
    prefs.setValue(languageSetting, "unsupported");
    loadUiLanguage(prefs);
    EXPECT_EQ(uiLanguage(), "zh-CN");
    Window window;
    window.show();
    QTemporaryDir mapDir;
    ASSERT_TRUE(mapDir.isValid());
    QFile map(mapDir.filePath("Beta版 24 保存地图.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_GT(map.write("{\n\"classname\" \"worldspawn\"\n}\n"), 0);
    map.close();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->openMap(map.fileName()));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft && draft->addBox({0,0,0}, {32,32,32}, "GRID"));
    studio->refreshDraft();
    const auto revision = draft->revision();
    const auto bytes = draft->document().originalBytes();
    window.findChild<QAction*>("open_entityManager")->trigger();
    window.findChild<QTabWidget*>("entityManager")->setCurrentIndex(1);
    auto* manual = window.findChild<QAction*>("openReferenceManual");
    ASSERT_TRUE(manual);
    manual->trigger();
    auto* dialog = window.findChild<QDialog*>("gamsReferenceManual");
    ASSERT_TRUE(dialog);
    auto* tabs = dialog->findChild<QTabWidget*>();
    auto* search = dialog->findChild<QLineEdit*>("manualSearch");
    ASSERT_TRUE(tabs && search);
    tabs->setCurrentIndex(1);
    search->setText("-onlyents");
    const auto titleSuffix = window.windowTitle().mid(studioTitle().size());
    ASSERT_TRUE(titleSuffix.contains("Beta版 24 保存地图.map[*]")) << titleSuffix.toStdString();
    const QStringList codes{"ru","ja","ko","en"};
    auto* walkButton = window.findChild<QPushButton*>("walkPreviewButton");
    ASSERT_TRUE(walkButton);
    const QStringList headings{"Проекты и инструменты","プロジェクトとツール","프로젝트와 도구","Projects and tools"};
    const QStringList options{"Настройки GAMS…","GAMS の設定…","GAMS 설정…","Configure GAMS…"};
    inspectDialog(window, "configureStudio", [&](QDialog& config) {
        auto* language = config.findChild<QComboBox*>(languageSetting);
        auto* buttons = config.findChild<QDialogButtonBox*>();
        auto* configPages = config.findChild<QTabWidget*>("configurationTabs");
        ASSERT_TRUE(language && buttons && configPages);
        ASSERT_EQ(language->count(), 5);
        for (int i = 0; i < codes.size(); ++i) {
            language->setCurrentIndex(language->findData(codes[i]));
            QApplication::processEvents();
            EXPECT_EQ(uiLanguage(), codes[i]);
            EXPECT_EQ(window.windowTitle().toStdString(), (studioTitle() + titleSuffix).toStdString());
            EXPECT_TRUE(window.isWindowModified());
            EXPECT_EQ(walkButton->text(), uiText("行走预览  F5") + " · CS");
            EXPECT_EQ(config.windowTitle(), uiText("配置 GAMS"));
            EXPECT_EQ(configPages->tabText(0), uiText("常规"));
            EXPECT_EQ(buttons->button(QDialogButtonBox::Apply)->text(), uiText("应用"));
            if (codes[i] == "ru") {
                auto* option = config.findChild<QCheckBox*>("editor/primitive/fractional");
                ASSERT_TRUE(option);
                EXPECT_GT(option->heightForWidth(145), option->sizeHint().height());
            }
            EXPECT_GE(buttons->button(QDialogButtonBox::Apply)->width(),
                      buttons->button(QDialogButtonBox::Apply)->fontMetrics().horizontalAdvance(uiText("应用")));
            EXPECT_EQ(studio->window()->windowTitle(), uiText("实体管理"));
            EXPECT_TRUE(studio->isVisible());
            EXPECT_EQ(QCoreApplication::translate("QPlatformTheme", "Cancel"), uiText("取消"));
            EXPECT_EQ(window.findChild<QAction*>("configureStudio")->text(), options[i]);
            EXPECT_EQ(dialog->windowTitle(), uiText("GAMS 参考手册"));
            EXPECT_EQ(tabs->currentIndex(), 1);
            EXPECT_EQ(tabs->tabText(1), headings[i]);
            EXPECT_EQ(search->text(), "-onlyents");
            auto* hits = dialog->findChild<QListWidget*>("manualSearchResults");
            ASSERT_TRUE(hits && hits->count());
            EXPECT_TRUE(hits->item(0)->text().contains(tabs->tabText(hits->item(0)->data(Qt::UserRole).toInt())));
            for (int j = 0; j < tabs->count(); ++j) {
                auto* page = qobject_cast<QTextBrowser*>(tabs->widget(j));
                ASSERT_TRUE(page);
                EXPECT_TRUE(page->source().path().startsWith("/manual/" + codes[i] + "/"));
                EXPECT_GT(page->toPlainText().size(), 150);
            }
            EXPECT_EQ(studio->activeDraft(), draft);
            EXPECT_EQ(draft->revision(), revision);
            EXPECT_EQ(draft->document().originalBytes(), bytes);
            EXPECT_TRUE(draft->dirty());
        }
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    EXPECT_EQ(uiLanguage(), "zh-CN");
    EXPECT_EQ(prefs.value(languageSetting).toString(), "unsupported");
    EXPECT_EQ(tabs->tabText(1), QStringLiteral("工程与工具"));
    inspectDialog(window, "configureStudio", [&](QDialog& config) {
        auto* language = config.findChild<QComboBox*>(languageSetting);
        auto* buttons = config.findChild<QDialogButtonBox*>();
        ASSERT_TRUE(language && buttons);
        language->setCurrentText("English");
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(prefs.value(languageSetting).toString(), "en");
        language->setCurrentText("한국어");
        config.reject();
    });
    EXPECT_EQ(uiLanguage(), "en");
    loadUiLanguage(prefs);
    EXPECT_EQ(uiLanguage(), "en");
    const QStringList phrases{"sample room", "MCP server", "Ctrl+Shift+G", "Ctrl+Tab",
                              "Shift+T", "cordon", "-onlyents", "Ctrl+Shift+P"};
    ASSERT_EQ(tabs->count(), phrases.size());
    for (int i = 0; i < phrases.size(); ++i) {
        auto* page = qobject_cast<QTextBrowser*>(tabs->widget(i));
        ASSERT_TRUE(page);
        EXPECT_TRUE(page->source().path().startsWith("/manual/en/"));
        EXPECT_TRUE(page->toPlainText().contains(phrases[i], Qt::CaseInsensitive));
    }
    tabs->setCurrentIndex(0);
    auto* start = qobject_cast<QTextBrowser*>(tabs->widget(0));
    dialog->resize(820, 500);
    QApplication::processEvents();
    const auto wideHeight = start->document()->size().height();
    dialog->resize(460, 500);
    QApplication::processEvents();
    EXPECT_GT(start->document()->size().height(), wideHeight);
    start->anchorClicked(QUrl("projects.md"));
    EXPECT_EQ(tabs->tabText(tabs->currentIndex()), "Projects and tools");
    auto* field = dialog->findChild<QLineEdit*>("manualSearch");
    ASSERT_TRUE(field);
    field->setText("-onlyents");
    QTest::keyClick(field, Qt::Key_Return);
    EXPECT_EQ(tabs->tabText(tabs->currentIndex()), "Compiler guide");
    EXPECT_EQ(qobject_cast<QTextBrowser*>(tabs->currentWidget())->textCursor().selectedText(), "-onlyents");
}
TEST_F(EditorLayoutTest, LanguageReviewDescribesChangesAndKeepsCommandsDistinct) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings settings(tmp.filePath("locale.ini"), QSettings::IniFormat);
    const auto restore = qScopeGuard([&] { loadUiLanguage(prefs); });
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"a\" \"1\"\n\"b\" \"2\"\n}\n").value());
    ASSERT_TRUE(draft.apply(draft.revision(), {
        {PairAction::Remove, 0, draft.pairId(0, 1), {}, {}},
        {PairAction::Set, 0, draft.pairId(0, 2), "b", "3"},
        {PairAction::Append, 0, 0, "c", "4"}}));
    const auto disk = inspectDiskSource(tmp.filePath("missing.map"));
    for (const QString& code : QStringList{"zh-CN", "en", "ru", "ja", "ko"}) {
        SCOPED_TRACE(code.toStdString());
        settings.setValue(languageSetting, code);
        loadUiLanguage(settings);
        MapReview review(draft, disk, {}, nullptr);
        auto* table = review.findChild<QTableView*>("mapChangeTable");
        ASSERT_TRUE(table);
        auto* model = table->model();
        ASSERT_EQ(model->rowCount(), 3);
        QStringList statuses;
        for (int i = 0; i < model->rowCount(); ++i)
            statuses << model->index(i, 0).data().toString();
        const QStringList expected = code == "ru" ? QStringList{"Добавлено", "Удалено", "Изменено"}
                                   : code == "ja" ? QStringList{"追加済み", "削除済み", "変更済み"}
                                   : code == "ko" ? QStringList{"추가됨", "삭제됨", "수정됨"}
                                   : code == "en" ? QStringList{"Added", "Deleted", "Modified"}
                                                  : QStringList{"已新增", "已删除", "已修改"};
        for (const auto& status : expected) EXPECT_TRUE(statuses.contains(status)) << status.toStdString();
        EXPECT_FALSE(statuses.contains(uiText("删除")));
        EXPECT_NE(uiText("播放"), uiText("显示"));
        EXPECT_EQ(uiText("对象属性…"), uiText("对象属性") + "…");
        EXPECT_EQ(uiText("实体报告…"), uiText("实体报告") + "…");
        EXPECT_EQ(uiText("模型绘制负载…"), uiText("模型绘制负载") + "…");
        if (code == "ru") {
            EXPECT_EQ(uiText("翻转对象"), "Отразить объекты");
            EXPECT_EQ(uiText("有冲突"), "Конфликт");
            EXPECT_EQ(uiText("播放"), "Воспроизвести");
        }
        if (code == "en") EXPECT_EQ(uiText("虚线网格"), "Dashed grid");
    }
}

TEST_F(EditorLayoutTest, LanguageCatalogsCoverDesktopStringsAndCompilerHelp) {
    // Comparing catalogs with each other cannot detect a key missing in every language.
    QMap<QString, QString> required;
    QDirIterator files(QStringLiteral(GAMS_SOURCE_DIR "/apps/desktop"), {"*.cpp", "*.h"}, QDir::Files);
    const QRegularExpression literal(R"rx(\buiText\(\s*((?:"(?:\\.|[^"\\])*"\s*)+)\))rx");
    const QRegularExpression fragment(R"rx("(?:\\.|[^"\\])*")rx");
    const QRegularExpression han(R"(\p{Han})");
    while (files.hasNext()) {
        QFile file(files.next());
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        const auto source = QString::fromUtf8(file.readAll());
        auto collect = [&](const QRegularExpression& pattern) {
            auto matches = pattern.globalMatch(source);
            while (matches.hasNext()) {
                const auto strings = matches.next().captured(1);
                auto parts = fragment.globalMatch(strings);
                QString key;
                while (parts.hasNext()) {
                    const auto quoted = parts.next().captured().toUtf8();
                    const auto parsed = QJsonDocument::fromJson("[" + quoted + "]").array();
                    ASSERT_EQ(parsed.size(), 1) << quoted.constData();
                    key += parsed.first().toString();
                }
                if (key.contains(han)) required.insert(key, file.fileName());
            }
        };
        collect(literal);
        if (file.fileName().endsWith("/compiler_parameters.cpp")) {
            collect(QRegularExpression(R"rx("-[\w-]+",\s*("[^"]+"))rx"));
            collect(QRegularExpression(R"rx(Input::(?:Text|Numbers),\s*("[^"]+"))rx"));
        }
        if (file.fileName().endsWith("/stroke_extension.cpp"))
            collect(QRegularExpression(R"rx(\binvalid\(("[^"]+")\))rx"));
        if (file.fileName().endsWith("/map_editor.cpp"))
            collect(QRegularExpression(R"rx(\breturn\s+("[^"\n]+");)rx"));
    }
    ASSERT_TRUE(required.contains("添加参数"));
    ASSERT_TRUE(required.contains("设置这个阶段使用的工作线程数，可填 1 到 256。"));
    for (const QString& code : QStringList{"en", "ru", "ja", "ko"}) {
        QFile file(":/i18n/" + code + ".json");
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        const auto dict = QJsonDocument::fromJson(bytes).object();
        const QRegularExpression member(R"rx("(?:\\.|[^"\\])*"\s*:)rx");
        EXPECT_EQ(QString::fromUtf8(bytes).count(member), dict.size()) << code.toStdString();
        QStringList missing;
        for (auto it = required.cbegin(); it != required.cend(); ++it)
            if (dict.value(it.key()).toString().trimmed().isEmpty())
                missing << it.value() + " — " + it.key();
        EXPECT_TRUE(missing.isEmpty()) << code.toStdString() << ": " << missing.size() << " missing\n"
                                       << missing.mid(0, 10).join('\n').toStdString();
    }
}
TEST_F(EditorLayoutTest, LanguageCompilerHelpAndStatusMessagesUseTheSelectedLanguage) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings settings(tmp.filePath("locale.ini"), QSettings::IniFormat);
    const auto restore = qScopeGuard([&] { loadUiLanguage(prefs); });
    const QRegularExpression han(R"(\p{Han})");
    for (const QString& code : QStringList{"en", "ru"}) {
        SCOPED_TRACE(code.toStdString());
        settings.setValue(languageSetting, code);
        loadUiLanguage(settings);
        const bool ru = code == "ru";
        EXPECT_EQ(uiText(" 分钟"), ru ? " мин" : " min");
        EXPECT_EQ(uiText("已保存 ") + "room.map", ru ? "Сохранено: room.map" : "Saved room.map");
        EXPECT_EQ(uiText("已保存 F9 编译选项"), ru ? "Параметры сборки F9 сохранены" : "F9 build options saved");
        EXPECT_EQ(uiText("滚轮向上"), ru ? "Колесо мыши вверх" : "Wheel up");
        for (const auto family : {Family::SDHLT, Family::UnifiedHLTools}) {
            CompileOptions dialog(settings, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {},
                                  {}, [family] {
                return QMap<Stage, Family>{{Stage::CSG, family}, {Stage::BSP, family},
                                          {Stage::VIS, family}, {Stage::RAD, family}};
            });
            auto* stages = dialog.findChild<QComboBox*>("compilerParameterStage");
            auto* options = dialog.findChild<QComboBox*>("compilerParameterOption");
            auto* help = dialog.findChild<QLabel*>("compilerParameterDescription");
            auto* add = dialog.findChild<QPushButton*>("compilerParameterAdd");
            ASSERT_TRUE(stages && options && help && add);
            EXPECT_EQ(add->text(), ru ? "Добавить параметр" : "Add parameter");
            ASSERT_EQ(stages->count(), 4);
            for (int i = 0; i < stages->count(); ++i) {
                stages->setCurrentIndex(i);
                ASSERT_GT(options->count(), 0);
                for (int j = 0; j < options->count(); ++j) {
                    options->setCurrentIndex(j);
                    EXPECT_FALSE(help->text().isEmpty() || help->text().contains(han))
                        << options->currentText().toStdString();
                }
            }
        }
    }
}
TEST_F(EditorLayoutTest, LanguageResourcesHaveMatchingKeysArgumentsAndChapterLinks) {
    auto dictionary = [](const QString& language) {
        QFile file(":/i18n/" + language + ".json");
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject{};
        return QJsonDocument::fromJson(file.readAll()).object();
    };
    auto tokens = [](const QString& source) {
        static const QRegularExpression pattern(R"(%[1-9]\d*|\(\*[^)]*\)|;;|\n|\t|(?<![A-Za-z0-9])(?:F[1-9]\d?|Esc|Ctrl|Shift|Alt)(?![A-Za-z0-9]))");
        QStringList found;
        auto matches = pattern.globalMatch(source);
        while (matches.hasNext()) found.append(matches.next().captured());
        found.sort();
        return found;
    };
    const auto english = dictionary("en");
    ASSERT_FALSE(english.isEmpty());
    const QStringList chapters{"getting-started", "projects", "objects", "views", "materials", "toolbars", "compiler", "shortcuts"};
    for (const QString& code : QStringList{"zh-CN", "en", "ru", "ja", "ko"}) {
        SCOPED_TRACE(code.toStdString());
        if (code != "zh-CN") {
            const auto dict = dictionary(code);
            ASSERT_EQ(dict.keys(), english.keys());
            const QRegularExpression han(R"(\p{Han})");
            for (auto it = dict.begin(); it != dict.end(); ++it) {
                const auto translation = it.value().toString();
                EXPECT_FALSE(translation.trimmed().isEmpty()) << it.key().toStdString();
                if (code == "en" || code == "ru") {
                    EXPECT_EQ(tokens(translation), tokens(it.key())) << it.key().toStdString();
                    EXPECT_FALSE(translation.contains(han)) << it.key().toStdString();
                }
                EXPECT_EQ(tokens(translation), tokens(english[it.key()].toString())) << it.key().toStdString();
            }
        }
        const auto directory = code == "zh-CN" ? QString(":/manual/") : ":/manual/" + code + "/";
        for (const auto& chapter : chapters) {
            QFile file(directory + chapter + ".md");
            ASSERT_TRUE(file.open(QIODevice::ReadOnly)) << chapter.toStdString();
            const auto markdown = QString::fromUtf8(file.readAll());
            EXPECT_TRUE(markdown.startsWith("# "));
            if (code == "zh-CN" || code == "en" || code == "ru") {
                if (chapter == "shortcuts") {
                    EXPECT_TRUE(markdown.contains("Ctrl+Shift+D"));
                    EXPECT_TRUE(markdown.contains(QRegularExpression(R"(Ctrl\+F(?![0-9]))")));
                } else if (chapter == "compiler") {
                    for (const auto* term : {"worldspawn", "ORIGIN", "PVS", "func_door_rotating"})
                        EXPECT_TRUE(markdown.contains(term)) << term;
                } else if (chapter == "views") {
                    EXPECT_TRUE(markdown.contains("Half-Life"));
                    EXPECT_TRUE(markdown.contains("CS 1.6"));
                }
            }
            static const QRegularExpression link(R"(\]\(([^)#]+\.md)\))");
            auto links = link.globalMatch(markdown);
            while (links.hasNext()) EXPECT_TRUE(QFile::exists(directory + links.next().captured(1)));
        }
    }
}
TEST_F(EditorLayoutTest, LocalizedManualPreservesCommandsAndResourceNames) {
    const QMap<QString, QStringList> required{
        {"getting-started", {"Ctrl+O", "MCP", "F1"}},
        {"projects", {"Ctrl+S", ".bak"}},
        {"views", {"Vulkan", "zhlt_texturestep", "45°"}},
        {"toolbars", {"F5", "Ctrl+Shift+H", "SKIP"}},
        {"shortcuts", {"Ctrl+Shift+D", "Ctrl+Shift+G"}},
        {"objects", {"env_sound", "gams_kz.wad", "kz_start", "F11"}},
        {"materials", {"11025", "IDST", "Ctrl+Shift+S", "gams_textures", "ambient_generic"}},
        {"compiler", {"F9", "worldspawn", "PVS", "func_door_rotating", "level.prt", "models/gams/"}}
    };
    for (const auto* prefix : {":/manual/", ":/manual/en/", ":/manual/ru/", ":/manual/ja/", ":/manual/ko/"}) {
        for (auto it = required.cbegin(); it != required.cend(); ++it) {
            QFile file(QString::fromLatin1(prefix) + it.key() + ".md");
            SCOPED_TRACE(file.fileName().toStdString());
            ASSERT_TRUE(file.open(QIODevice::ReadOnly));
            const auto text = QString::fromUtf8(file.readAll());
            for (const auto& term : it.value())
                EXPECT_TRUE(text.contains(term)) << term.toStdString();
        }
    }
}

TEST_F(EditorLayoutTest, CompilerManualMatchesParameterPickerForEveryStage) {
    QMap<QString, QStringList> expected;
    for (const auto family : {Family::SDHLT, Family::UnifiedHLTools}) {
        CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, {}, [family] {
            return QMap<Stage, Family>{{Stage::CSG, family}, {Stage::BSP, family}, {Stage::VIS, family}, {Stage::RAD, family}};
        });
        auto* stage = dialog.findChild<QComboBox*>("compilerParameterStage");
        auto* option = dialog.findChild<QComboBox*>("compilerParameterOption");
        ASSERT_TRUE(stage && option);
        const auto tool = family == Family::SDHLT ? QStringLiteral("SDHLT") : QStringLiteral("HLTools");
        for (const auto& name : stageNames) {
            stage->setCurrentText(name);
            ASSERT_EQ(stage->currentText(), name);
            ASSERT_GT(option->count(), 0);
            for (int i = 0; i < option->count(); ++i)
                expected[tool + "/" + name].append(option->itemText(i));
        }
    }
    for (auto& flags : expected) flags.sort();

    for (const auto* prefix : {":/manual/", ":/manual/en/", ":/manual/ru/", ":/manual/ja/", ":/manual/ko/"}) {
        SCOPED_TRACE(prefix);
        QFile file(QString::fromLatin1(prefix) + "compiler.md");
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        QMap<QString, QStringList> actual;
        // The reference columns give the switch, SDHLT stages, HLTools stages and localized help.
        const QRegularExpression row(R"(^\| `(-[a-z0-9]+)` \| ([^|]+) \| ([^|]+) \| (.+) \|$)");
        while (!file.atEnd()) {
            const auto match = row.match(QString::fromUtf8(file.readLine()).trimmed());
            if (!match.hasMatch()) continue;
            EXPECT_FALSE(match.captured(4).trimmed().isEmpty());
            for (int column : {2, 3}) {
                const auto tool = column == 2 ? QStringLiteral("SDHLT") : QStringLiteral("HLTools");
                const auto stages = match.captured(column);
                if (stages == "—") continue;
                for (const auto& name : stages == "ALL" ? stageNames : stages.split(' '))
                    actual[tool + "/" + name].append(match.captured(1));
            }
        }
        for (auto& flags : actual) flags.sort();
        EXPECT_EQ(actual.keys(), expected.keys());
        for (const auto& key : expected.keys())
            EXPECT_EQ(actual.value(key).join(' ').toStdString(), expected.value(key).join(' ').toStdString())
                << key.toStdString();
    }
}

TEST_F(EditorLayoutTest, HelpMenuAndF1OpenBundledManual) {
    Window window;
    window.show();
    window.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    auto* action = window.findChild<QAction*>("openReferenceManual");
    ASSERT_TRUE(action);
    EXPECT_EQ(action->text(), QStringLiteral("GAMS 参考手册…"));
    QTest::keyClick(&window, Qt::Key_F1);
    QApplication::processEvents();
    auto* dialog = window.findChild<QDialog*>("gamsReferenceManual");
    ASSERT_TRUE(dialog && dialog->isVisible());
    auto* chapters = dialog->findChild<QTabWidget*>();
    ASSERT_TRUE(chapters);
    const QList<QPair<QString, QString>> sections{
        {"使用入门", "示例房间"}, {"工程与工具", "再次导出 MAP 副本"}, {"对象编辑", "按编号或坐标定位"},
        {"视图与窗口", "恢复初始四视图布局"}, {"纹理与资源", "自动转换并添加"},
        {"工具栏", "制图工具栏"}, {"编译器手册", "manifest.json"}, {"快捷键速查", "Ctrl+Shift+P"}};
    ASSERT_EQ(chapters->count(), sections.size());
    EXPECT_EQ(chapters->currentIndex(), 0);
    auto* indexPage = qobject_cast<QTextBrowser*>(chapters->currentWidget());
    ASSERT_TRUE(indexPage);
    ASSERT_TRUE(indexPage->find("工程与工具"));
    auto cursor = indexPage->textCursor();
    cursor.setPosition(cursor.selectionStart() + 1);
    const auto linkPosition = indexPage->cursorRect(cursor).center();
    ASSERT_FALSE(indexPage->anchorAt(linkPosition).isEmpty());
    QTest::mouseClick(indexPage->viewport(), Qt::LeftButton, Qt::NoModifier, linkPosition);
    EXPECT_EQ(chapters->tabText(chapters->currentIndex()), QStringLiteral("工程与工具"));
    for (int i = 0; i < chapters->count(); ++i) {
        const auto& [title, phrase] = sections.at(i);
        SCOPED_TRACE(title.toStdString());
        EXPECT_EQ(chapters->tabText(i), title);
        chapters->setCurrentIndex(i);
        auto* page = qobject_cast<QTextBrowser*>(chapters->currentWidget());
        ASSERT_TRUE(page && page->isVisible());
        EXPECT_EQ(page->source().scheme(), "qrc");
        EXPECT_TRUE(page->toPlainText().contains(phrase)) << phrase.toStdString();
    }
    dialog->close();
    action->trigger();
    EXPECT_TRUE(dialog->isVisible());
    EXPECT_EQ(chapters->tabText(chapters->currentIndex()), QStringLiteral("快捷键速查"));
}
TEST_F(EditorLayoutTest, ManualSearchJumpsToMatchingParagraphAndTableRow) {
    Window window;
    window.show();
    trigger(window, "openReferenceManual");
    auto* dialog = window.findChild<QDialog*>("gamsReferenceManual");
    ASSERT_TRUE(dialog && QTest::qWaitForWindowActive(dialog));
    auto* field = dialog->findChild<QLineEdit*>("manualSearch");
    auto* results = dialog->findChild<QListWidget*>("manualSearchResults");
    auto* empty = dialog->findChild<QLabel*>("manualSearchEmpty");
    auto* chapters = dialog->findChild<QTabWidget*>();
    ASSERT_TRUE(field && results && empty && chapters);
    EXPECT_FALSE(results->isVisible());
    field->setText("运行地图");
    auto menus = results->findItems("编译器手册", Qt::MatchStartsWith);
    ASSERT_FALSE(menus.isEmpty());
    results->scrollToItem(menus.first());
    QTest::mouseClick(results->viewport(), Qt::LeftButton, Qt::NoModifier,
                      results->visualItemRect(menus.first()).center());
    auto* page = qobject_cast<QTextBrowser*>(chapters->currentWidget());
    ASSERT_TRUE(page);
    EXPECT_EQ(chapters->tabText(chapters->currentIndex()), QStringLiteral("编译器手册"));
    EXPECT_EQ(page->textCursor().selectedText(), QStringLiteral("运行地图"));
    EXPECT_FALSE(page->textCursor().currentTable());
    QTest::keyClick(page, Qt::Key_F, Qt::ControlModifier);
    EXPECT_TRUE(field->hasFocus());
    EXPECT_EQ(field->selectedText(), QStringLiteral("运行地图"));
    field->setText("放大镜");
    EXPECT_FALSE(results->findItems("工具栏", Qt::MatchStartsWith).isEmpty());
    field->setText("-aorays");
    auto parameters = results->findItems("编译器手册", Qt::MatchStartsWith);
    ASSERT_EQ(parameters.size(), 1);
    EXPECT_TRUE(parameters.first()->text().contains("RAD"));
    EXPECT_TRUE(parameters.first()->text().contains("射线数"));
    results->setCurrentItem(parameters.first());
    QTest::keyClick(field, Qt::Key_Return);
    EXPECT_EQ(page->textCursor().selectedText(), QStringLiteral("-aorays"));
    EXPECT_TRUE(page->textCursor().currentTable());
    EXPECT_TRUE(page->viewport()->rect().intersects(page->cursorRect()));
    field->setText("  ctrl + shift ＋ p  ");
    auto keys = results->findItems("快捷键速查", Qt::MatchStartsWith);
    ASSERT_EQ(keys.size(), 1);
    EXPECT_TRUE(keys.first()->text().contains("导出消息"));
    results->setCurrentItem(keys.first());
    QTest::keyClick(field, Qt::Key_Return);
    page = qobject_cast<QTextBrowser*>(chapters->currentWidget());
    ASSERT_TRUE(page);
    EXPECT_EQ(chapters->tabText(chapters->currentIndex()), QStringLiteral("快捷键速查"));
    EXPECT_EQ(page->textCursor().selectedText(), QStringLiteral("Ctrl+Shift+P"));
    EXPECT_TRUE(page->textCursor().currentTable());
    EXPECT_TRUE(page->viewport()->rect().intersects(page->cursorRect()));
    field->setText("[找不到的操作]");
    EXPECT_EQ(results->count(), 0);
    EXPECT_TRUE(empty->isVisible());
    field->clear();
    EXPECT_FALSE(results->isVisible());
    EXPECT_FALSE(empty->isVisible());
    EXPECT_EQ(page, chapters->currentWidget());
}
TEST_F(EditorLayoutTest, ViewToolbarOmitsDuplicateFiltersAndCommandBarSyncsWithDock) {
    Window window;
    auto* view = window.findChild<QToolBar*>("viewToolsBar");
    auto* commands = window.findChild<QToolBar*>("mapFileBar");
    ASSERT_TRUE(view && commands);
    // Keep buttons out of the overflow menu even on high-DPI test desktops.
    commands->setMinimumWidth(commands->sizeHint().width() + 40);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    const auto actions = view->actions();
    const auto names = std::find_if(actions.cbegin(), actions.cend(), [view](QAction* action) {
        auto* widget = view->widgetForAction(action);
        return widget && widget->objectName() == "showEntityNames";
    });
    ASSERT_NE(names, actions.cend());
    ASSERT_NE(names + 1, actions.cend());
    auto* fit = view->widgetForAction(*(names + 1));
    ASSERT_TRUE(fit);
    EXPECT_EQ(fit->objectName(), "lessonFitMap");
    auto* dock = window.findChild<QDockWidget*>("mapFilterDock");
    ASSERT_TRUE(dock);
    const auto checks = dock->findChildren<QCheckBox*>();
    for (const auto* id : {"displayGroup1", "displayGroup2", "displayGroup4", "displayGroup8"}) {
        auto* action = window.findChild<QAction*>(id);
        ASSERT_TRUE(action && action->isCheckable()) << id;
        const auto check = std::find_if(checks.cbegin(), checks.cend(), [action](auto* box) {
            return box->text() == action->text();
        });
        ASSERT_NE(check, checks.cend()) << id;
        auto* button = qobject_cast<QToolButton*>(commands->widgetForAction(action));
        ASSERT_TRUE(button && button->isVisible()) << id;
        const bool checked = action->isChecked();
        QTest::mouseClick(button, Qt::LeftButton);
        EXPECT_NE(action->isChecked(), checked) << id;
        EXPECT_EQ((*check)->isChecked(), !checked) << id;
        (*check)->click();
        EXPECT_EQ(button->isChecked(), checked) << id;
    }
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) {
        const auto bounds = view->widgetForAction(*names)->geometry().united(fit->geometry());
        EXPECT_TRUE(view->grab(bounds.adjusted(-100, 0, 110, 0)).save(QDir(dir).filePath("view-toolbar.png")));
    }
}
TEST_F(EditorLayoutTest, MapToolPictogramsRemainDistinctAtToolbarSize) {
    prefs.setValue("appearance/theme", "dark");
    Window window;
    auto* bar = window.findChild<QToolBar*>("mapFileBar");
    ASSERT_TRUE(bar);
    QList<QImage> seen;
    for (const char* id : {"hollowBrush", "barFaceAxes", "barVertexCheck", "barCoplanar", "barWeld",
                           "barToolTransparency", "barOpacity", "barLinks", "barSoundRange", "barModels", "barSky", "barAnimation",
                           "openQuestions"}) {
        auto* action = window.findChild<QAction*>(id);
        ASSERT_TRUE(action && bar->actions().contains(action)) << id;
        const auto icon = action->icon().pixmap(bar->iconSize()).toImage().convertToFormat(QImage::Format_ARGB32);
        ASSERT_FALSE(icon.isNull()) << id;
        QSet<QRgb> colors;
        for (int y = 0; y < icon.height(); ++y)
            for (int x = 0; x < icon.width(); ++x)
                if (qAlpha(icon.pixel(x,y)) == 255) colors.insert(icon.pixel(x,y));
        EXPECT_GT(colors.size(), 1) << id;
        EXPECT_FALSE(seen.contains(icon)) << id;
        EXPECT_FALSE(action->toolTip().isEmpty()) << id;
        seen.append(icon);
    }
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) {
        openRoom(window);
        window.resize(2180, 780);
        QApplication::processEvents();
        const auto first = bar->actionGeometry(window.findChild<QAction*>("barMoveLock"));
        const auto last = bar->actionGeometry(window.findChild<QAction*>("displayGroup8"));
        ASSERT_TRUE(first.isValid() && last.isValid());
        EXPECT_TRUE(bar->grab(first.united(last).adjusted(-2,-2,2,2))
                        .save(QDir(dir).filePath("map-tool-icons.png")));
    }
}
TEST_F(EditorLayoutTest, MapAssistantIconReopensTheCurrentDockAtEndOfToolbar) {
    MapWorkspace host;
    host.resize(1920, 1040);
    host.show();
    QApplication::processEvents();
    auto* window = host.activeDocument();
    ASSERT_TRUE(window);
    auto* bar = window->findChild<QToolBar*>("mapFileBar");
    auto* action = window->findChild<QAction*>("openQuestions");
    ASSERT_TRUE(bar && action);
    ASSERT_EQ(bar->actions().last(), action);
    auto* button = qobject_cast<QToolButton*>(bar->widgetForAction(action));
    ASSERT_TRUE(button && button->isVisible());
    EXPECT_EQ(button->toolTip(), uiText("地图助手"));
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) {
        const auto area = button->geometry().adjusted(-260, -2, 8, 2).intersected(bar->rect());
        EXPECT_TRUE(bar->grab(area).save(QDir(dir).filePath("assistant-toolbar.png")));
    }
    auto* dock = window->findChild<QDockWidget*>("assistantQuestions");
    ASSERT_TRUE(dock);
    dock->close();
    ASSERT_FALSE(dock->isVisible());
    QTest::mouseClick(button, Qt::LeftButton);
    EXPECT_TRUE(dock->isVisible());
    QTest::mouseClick(button, Qt::LeftButton);
    EXPECT_TRUE(dock->isVisible());
    EXPECT_EQ(window->findChildren<QDockWidget*>("assistantQuestions").size(), 1);
}

TEST_F(EditorLayoutTest, ClassicCommandBarChangesPixelsVisibilityAndExports) {
    Window window;
    openRoom(window);
    window.resize(1810, 900);
    QApplication::processEvents();
    auto* bar = window.findChild<QToolBar*>("mapFileBar");
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* top = editor->findChild<QWidget*>("topView");
    for (auto id :
         {"barGrid2d",       "barGrid3d",      "barSnap",        "smallerGrid",         "largerGrid",
          "barUvGrid",       "loadViewLayout", "saveViewLayout", "transformComponents", "barAlign0",
          "barFlip1",        "turnBrushLeft",  "hollowBrush", "carveBrush",     "mergeBrushes",        "groupBrushes",
          "barIgnoreGroups", "barHide",        "barIsolate",     "barReveal",           "cutSelection",
          "copyBrush",       "pasteBrush",     "barCordon",      "barCordonEdit",       "barCenterOnly",
          "barAuto2d",       "barAuto3d",      "barMoveLock",    "barScaleLock",        "barUvLock",
          "barFaceAxes",     "barVertexCheck", "barWeld",        "barCoplanar",         "compileEditorDraft",
          "barMasked",       "barToolTransparency", "barOpacity", "barLinks", "barModels", "barSky",
          "barAnimation",    "displayGroup1",  "displayGroup2",  "displayGroup4",       "displayGroup8"}) {
        auto* a = window.findChild<QAction*>(id);
        ASSERT_TRUE(a) << id;
        EXPECT_TRUE(bar->actions().contains(a)) << id;
        EXPECT_FALSE(a->icon().isNull()) << id;
    }
    const auto before = draft.document().originalBytes();
    const auto rev = draft.revision();
    auto* tools = window.findChild<QAction*>("barToolTransparency");
    ASSERT_TRUE(tools->isCheckable());
    EXPECT_TRUE(tools->toolTip().contains("AAATRIGGER, BEVEL, CLIP, HINT, ORIGIN, SKIP"));
    const bool initial = tools->isChecked();
    tools->trigger();
    EXPECT_NE(tools->isChecked(), initial);
    tools->trigger();
    const auto image = camera->grab().toImage();
    auto* gridButton =
        qobject_cast<QToolButton*>(bar->widgetForAction(window.findChild<QAction*>("barGrid3d")));
    ASSERT_TRUE(gridButton && gridButton->isVisible());
    QTest::mouseClick(gridButton, Qt::LeftButton);
    EXPECT_NE(image, camera->grab().toImage());
    trigger(window, "barGrid3d");
    EXPECT_EQ(image, camera->grab().toImage());
    trigger(window, "barUvGrid");
    EXPECT_NE(image, camera->grab().toImage());
    trigger(window, "barUvGrid");
    const auto gridImage = top->grab().toImage();
    trigger(window, "barGrid2d");
    EXPECT_NE(gridImage, top->grab().toImage());
    trigger(window, "barGrid2d");
    editor->locateEntity(draft.entityIdAt(2), false);
    trigger(window, "barHide");
    EXPECT_TRUE(editor->isEntityHidden(draft.entityIdAt(2)));
    trigger(window, "barReveal");
    EXPECT_FALSE(editor->isEntityHidden(draft.entityIdAt(2)));
    EXPECT_EQ(draft.revision(), rev);
    EXPECT_EQ(draft.document().originalBytes(), before);
    QTemporaryDir dir;
    const auto first = dir.filePath("room.map");
    auto copy = PendingMapCopy::prepare(draft, rev, first);
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value()->publish(draft));
    trigger(window, "repeatMapExport");
    EXPECT_EQ(draft.lastCopy(), dir.filePath("room-export-1.map"));
    trigger(window, "repeatMapExport");
    EXPECT_EQ(draft.lastCopy(), dir.filePath("room-export-2.map"));
    trigger(window, "barGrid3d");
    trigger(window, "barUvGrid");
    capture(window, "classic-command-bar.png");
    const auto firstCamera = camera->grab().toImage();
    top->setFocus();
    QTest::keySequence(top, QKeySequence("Shift+C"));
    const auto origin = top->rect().center();
    QTest::mousePress(top, Qt::LeftButton, {}, origin);
    QTest::mouseRelease(top, Qt::LeftButton, {}, origin + QPoint(45, 12));
    EXPECT_NE(firstCamera, camera->grab().toImage());
    EXPECT_EQ(draft.revision(), rev);
    trigger(window, "barGrid3d");
    trigger(window, "barUvGrid");
}
TEST_F(EditorLayoutTest, MergeAndCordonRunFromToolbarAndUndoOnce) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {32, 32, 32}, "BRICK"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {64, 32, 32}, "WOOD"));
    studio->refreshDraft();
    auto before = draft.document().originalBytes();
    auto rev = draft.revision();
    editor->locateEntity(draft.entityIdAt(0), false);
    EXPECT_EQ(w.findChild<QAction*>("mergePreservingShape"), nullptr);
    ASSERT_TRUE(w.findChild<QAction*>("mergeBrushes")->isEnabled());
    trigger(w, "mergeBrushes");
    ASSERT_EQ(draft.revision(), rev + 1);
    const auto merged = BrushScene::build(draft);
    ASSERT_EQ(merged.brushes.size(), 1);
    EXPECT_NEAR(merged.brushes.first().high.x(), 64, 0.001);
    EXPECT_EQ(merged.brushes.first().faces.size(), 6);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), before);
    inspectDialog(w, "barCordonEdit", [&](QDialog& d) {
        const auto spins = d.findChildren<QSpinBox*>();
        ASSERT_EQ(spins.size(), 6);
        spins[0]->setValue(100);
        spins[3]->setValue(200);
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_TRUE(w.findChild<QAction*>("barCordon")->isChecked());
    trigger(w, "barCordon");
    EXPECT_EQ(draft.document().originalBytes(), before);
}
TEST_F(EditorLayoutTest, HiddenBrushFollowsItsGeometryWhenEarlierBrushIsDeleted) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    auto& draft = *studio->activeDraft();
    const int world = draft.entityIdAt(0);
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(draft.addBox({64. * i, 0, 0}, {64. * i + 32, 32, 32}, "WALL"));
    studio->refreshDraft();
    inspectDialog(w, "goToBrush", [&](QDialog& d) {
        d.findChild<QSpinBox*>("sourceBrushNumber")->setValue(1);
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    trigger(w, "barHide");
    ASSERT_TRUE(draft.removeBrush(world, 0));
    studio->refreshDraft();
    // The original second brush is now number zero. Only the last box can be selected.
    inspectDialog(w, "goToBrush", [&](QDialog& d) {
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        EXPECT_TRUE(d.isVisible());
    });
    inspectDialog(w, "goToBrush", [&](QDialog& d) {
        d.findChild<QSpinBox*>("sourceBrushNumber")->setValue(1);
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        EXPECT_FALSE(d.isVisible());
    });
    trigger(w, "barReveal");
    editor->locateEntity(world, false);
    EXPECT_TRUE(w.findChild<QAction*>("mergeBrushes")->isEnabled());
}
TEST(CommandBarGeometry, SixLocalSkyFacesSupportRawAndRleImages) {
    QTemporaryDir root;
    QDir assets(root.path());
    ASSERT_TRUE(assets.mkpath("gfx/env"));
    const QStringList suffixes{"rt", "lf", "bk", "ft", "up", "dn"};
    const QVector3D directions[]{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int i = 0; i < suffixes.size(); ++i) {
        QByteArray tga(18, char(0));
        tga[2] = i % 2 ? 10 : 2;
        tga[12] = 1;
        tga[14] = 1;
        tga[16] = 24;
        if (i % 2)
            tga.append(char(-128));
        tga.append(char(20)).append(char(30)).append(char(40 + i));
        QFile file(assets.filePath("gfx/env/synth" + suffixes[i] + ".tga"));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        ASSERT_EQ(file.write(tga), tga.size());
    }
    EditorSky sky;
    sky.load({root.path()}, "synth");
    ASSERT_TRUE(sky.available());
    for (int i = 0; i < suffixes.size(); ++i)
        EXPECT_EQ(sky.sample(directions[i]), qRgb(40 + i, 30, 20));
    ASSERT_TRUE(QFile::remove(assets.filePath("gfx/env/synthft.tga")));
    sky.load({root.path()}, "synth");
    EXPECT_FALSE(sky.available());
}
TEST(CommandBarGeometry, SkyOpacityAndMixedToolFaceFiltersAffectOnlyTheirPass) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    ASSERT_TRUE(draft.addBox({30, -40, -40}, {60, 40, 40}, "SKY"));
    auto scene = BrushScene::build(draft);
    EditorCamera camera;
    camera.eye = {0, 0, 0};
    camera.yaw = 0;
    camera.pitch = 0;
    const QSize size{160, 120};
    auto image = [&](int filtered = 0) { return renderMap(scene, camera, size, {}, -1, -1, filtered); };
    const auto normal = image();
    camera.dynamicSky = true;
    EXPECT_NE(normal, image());
    camera.dynamicSky = false;
    auto& solid = scene.brushes.first();
    solid.renderMode = 2;
    solid.renderAmount = 75;
    camera.entityOpacity = true;
    EXPECT_NE(normal, image());
    const auto constantOpacity = image();
    solid.renderEffect = 3;
    camera.animationFrame = 4;
    EXPECT_NE(constantOpacity, image());
    camera.animationFrame = -1;
    EXPECT_EQ(constantOpacity, image());
    camera.entityOpacity = false;
    for (auto& f : solid.faces)
        if (f.inward.x() > .99)
            f.texture = "CLIP";
    EXPECT_EQ(normal, image());
    EXPECT_NE(normal, image(ClipGroup));
}
TEST(CommandBarGeometry, TextureLocksVertexWeldAndFaceAxesChangeTheResult) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {64, 64, 64}, "GRID"));
    const int world = draft.entityIdAt(0);
    const BrushKeys keys{{world, 0}};
    auto original = BrushScene::build(draft);
    const auto& face = original.brushes[0].faces[0];
    const auto p = face.vertices[0], delta = face.u.normalized() * 16;
    auto texel = [](const BrushSurface& f, QVector3D at) {
        return QVector3D::dotProduct(f.u, at) + f.shift.x();
    };
    for (bool lock : {false, true}) {
        ASSERT_TRUE(BrushSelection::transform(draft, original, keys, delta, 0, 1, 0, lock));
        const auto moved = BrushScene::build(draft);
        const auto expected = texel(face, lock ? p : p + delta);
        EXPECT_NEAR(texel(moved.brushes[0].faces[0], p + delta), expected, 1e-4);
        ASSERT_TRUE(draft.undo());
    }
    const auto& box = original.brushes.first();
    auto corners = brushCorners(box);
    const auto a = corners.first(), b = box.faces.first().vertices[1];
    const auto c = a == b ? box.faces.first().vertices[2] : b;
    EXPECT_FALSE(BrushReshape::drag(draft, box, {a}, c - a, true, false));
    auto locked = BrushReshape::drag(draft, box, {a}, {8, 4, 3}, false, true, true);
    ASSERT_TRUE(locked) << locked.error().message.toStdString();
    EXPECT_TRUE(locked.value().commit(draft));
    ASSERT_TRUE(draft.undo());
    const QVector3D corner(64,64,64), raised(0,0,16);
    auto peak = BrushReshape::drag(draft, box, {corner}, raised);
    ASSERT_TRUE(peak);
    ASSERT_TRUE(peak.value().commit(draft));
    const auto peaked = BrushScene::build(draft).brushes.first();
    EXPECT_FALSE(BrushReshape::drag(draft, peaked, {corner+raised}, -raised, true, true, false, false));
    EXPECT_TRUE(BrushReshape::drag(draft, peaked, {corner+raised}, -raised, true, true, false, true));
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {0, 0, 0}, {64, 48, 32}, 2, 4, "GRID", false, true));
    const auto wedge = BrushScene::build(draft).brushes.last();
    for (const auto& f : wedge.faces) {
        EXPECT_NEAR(QVector3D::dotProduct(f.u, f.inward), 0, 1e-5);
        EXPECT_NEAR(QVector3D::dotProduct(f.v, f.inward), 0, 1e-5);
    }
}
TEST_F(EditorLayoutTest, RayPreviewRequiresHardwareAcrossMenusShortcutsAndSavedLayouts) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* current = window.findChild<QAction*>("layoutMode10");
    auto* create = window.findChild<QAction*>("newLayoutView10");
    auto* mdi = window.findChild<QMdiArea*>("independentViews");
    ASSERT_TRUE(camera && current && create && mdi);
    auto check = [&](bool available) {
        auto* menu = qobject_cast<QMenu*>(current->parent());
        ASSERT_TRUE(menu);
        menu->aboutToShow();
        EXPECT_EQ(current->isEnabled(), available);
        EXPECT_EQ(create->isEnabled(), available);
        const auto reason = uiText("当前显卡不支持硬件光追");
        for (auto* action : {current, create})
            EXPECT_EQ(action->toolTip() == reason, !available);
        for (auto* picker : editor->findChildren<QComboBox*>("viewportModePicker")) {
            auto index = picker->model()->index(picker->findData(10), 0);
            ASSERT_TRUE(index.isValid());
            EXPECT_EQ(index.flags().testFlag(Qt::ItemIsEnabled), available);
            EXPECT_EQ(index.flags().testFlag(Qt::ItemIsSelectable), available);
            EXPECT_EQ(index.data(Qt::ToolTipRole).toString(), available ? QString{} : reason);
        }
    };
    const bool supported = bool(WalkGpu(BrushApi::Vulkan).rayDevice());
    RecordProperty("hardwareRayQuery", supported ? "true" : "false");
    camera->setFocus();
    check(supported);
    if (supported) {
        trigger(window, "layoutMode10");
        EXPECT_EQ(camera->property("viewMode").toInt(), 10);
        auto* log = window.findChild<QPlainTextEdit*>("console");
        ASSERT_TRUE(log);
        EXPECT_TRUE(QTest::qWaitFor([&] { return log->toPlainText().contains(uiText(" · Vulkan 硬件光追")); }));
    }
    editor->setViewRenderer(ViewRenderer::Software);
    check(false);
    if (supported) EXPECT_EQ(camera->property("viewMode").toInt(), 9);
    trigger(window, "layoutMode9");
    QTest::keyClick(camera, Qt::Key_Tab);
    EXPECT_EQ(camera->property("viewMode").toInt(), 4);
    auto* picker = camera->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(picker);
    picker->activated(picker->findData(10));
    EXPECT_EQ(camera->property("viewMode").toInt(), 4);
    QTest::keyClick(camera, Qt::Key_Backtab);
    EXPECT_EQ(camera->property("viewMode").toInt(), 9);
    trigger(window, "newLayoutView10");
    EXPECT_TRUE(mdi->subWindowList().isEmpty());
    trigger(window, "saveViewLayout");
    const auto key = QStringLiteral("editor/layout/defaultV1");
    auto state = prefs.value(key).toMap();
    state["types"] = QVariantList{10, 1, 2, 3};
    state["seeded"] = true;
    state["windows"] = QVariantList{QVariantMap{{"type", 10}}};
    prefs.setValue(key, state);
    trigger(window, "loadViewLayout");
    EXPECT_EQ(camera->property("viewMode").toInt(), 9);
    ASSERT_EQ(mdi->subWindowList().size(), 1);
    auto* sub = mdi->subWindowList().first();
    EXPECT_EQ(sub->widget()->property("viewMode").toInt(), 9);
    EXPECT_EQ(sub->windowTitle(), sub->widget()->accessibleName());
    check(false);
    editor->setViewRenderer(ViewRenderer::Vulkan);
    check(supported);
}
TEST_F(EditorLayoutTest, DisabledRayPreviewExplainsHardwareRequirementOnHover) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    editor->setViewRenderer(ViewRenderer::Software);
    window.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    const auto reason = uiText("当前显卡不支持硬件光追");
    // The QWidget overload can rely on the shared system cursor. Send the
    // same moves through the popup's QWindow so the test owns the input.
    auto moveMouse = [](QWidget* target, QPoint point) {
        auto* popup = target->window();
        QTest::mouseMove(popup->windowHandle(), target->mapTo(popup, point));
    };
    auto hover = [&](QWidget* target, const QRect& row) {
        ASSERT_TRUE(target->rect().contains(row.center()));
        moveMouse(target, row.center() - QPoint(20, 0));
        QTest::qWait(150);
        moveMouse(target, row.center());
        // Dispatch the platform's hover request for the same position. The
        // tooltip itself must still be produced and dismissed by the widget.
        QHelpEvent request(QEvent::ToolTip, row.center(), target->mapToGlobal(row.center()));
        QApplication::sendEvent(target, &request);
        EXPECT_TRUE(QTest::qWaitFor([&] { return QToolTip::isVisible() && QToolTip::text() == reason; }, 3000))
            << QToolTip::text().toStdString();
        moveMouse(target, QPoint(row.center().x(), row.top() - 5));
        EXPECT_TRUE(QTest::qWaitFor([] { return !QToolTip::isVisible(); }, 1500));
    };
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    auto* picker = camera->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(picker);
    QTest::mouseClick(picker, Qt::LeftButton, {}, QPoint(picker->width() - 8, picker->height() / 2));
    auto* list = picker->view();
    ASSERT_TRUE(QTest::qWaitFor([&] { return list->isVisible(); }));
    QTest::qWait(QApplication::doubleClickInterval() + 20);
    const auto index = picker->model()->index(picker->findData(10), 0);
    ASSERT_FALSE(index.flags().testFlag(Qt::ItemIsEnabled));
    list->scrollTo(index);
    hover(list->viewport(), list->visualRect(index));
    picker->hidePopup();
    for (const auto* id : {"layoutMode10", "newLayoutView10"}) {
        SCOPED_TRACE(id);
        auto* action = window.findChild<QAction*>(id);
        ASSERT_TRUE(action);
        auto* menu = qobject_cast<QMenu*>(action->parent());
        ASSERT_TRUE(menu);
        menu->popup(window.mapToGlobal(QPoint(100, 100)));
        ASSERT_TRUE(QTest::qWaitForWindowExposed(menu));
        // The native popup can be exposed before it starts receiving mouse moves.
        auto* first = menu->actions().first();
        const auto start = menu->actionGeometry(first).center();
        for (int x = -10; x <= 10 && menu->activeAction() != first; ++x) {
            moveMouse(menu, start + QPoint(x, 0));
            QTest::qWait(40);
        }
        ASSERT_EQ(menu->activeAction(), first);
        ASSERT_FALSE(action->isEnabled());
        hover(menu, menu->actionGeometry(action));
        menu->close();
    }
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language, window); });
    ASSERT_TRUE(switchUiLanguage(language == "en" ? "zh-CN" : "en", window));
    const auto translated = uiText("当前显卡不支持硬件光追");
    EXPECT_NE(translated, reason);
    EXPECT_EQ(index.data(Qt::ToolTipRole).toString(), translated);
    for (const auto* id : {"layoutMode10", "newLayoutView10"})
        EXPECT_EQ(window.findChild<QAction*>(id)->toolTip(), translated);
}
TEST_F(EditorLayoutTest, IndependentRayPreviewReturnsToTraditionalIfDeviceCreationFails) {
    Window window;
    openRoom(window);
    auto* create = window.findChild<QAction*>("newLayoutView10");
    auto* mdi = window.findChild<QMdiArea*>("independentViews");
    auto* log = window.findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(create && mdi && log);
    if (!create->isEnabled()) GTEST_SKIP() << "Requires an initially available ray device";
    const auto previous = qgetenv("QT_VK_PHYSICAL_DEVICE_INDEX");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("QT_VK_PHYSICAL_DEVICE_INDEX");
        else qputenv("QT_VK_PHYSICAL_DEVICE_INDEX", previous);
    });
    // The primary viewport already owns its device. Only new views see the invalid adapter.
    qputenv("QT_VK_PHYSICAL_DEVICE_INDEX", "99");
    trigger(window, "newLayoutView10");
    ASSERT_TRUE(mdi->currentSubWindow());
    auto* view = mdi->currentSubWindow()->widget();
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("viewMode").toInt() == 9; }));
    EXPECT_FALSE(create->isEnabled());
    EXPECT_FALSE(window.findChild<QAction*>("layoutMode10")->isEnabled());
    EXPECT_TRUE(log->toPlainText().contains(uiText("硬件光追不可用，已切换到传统光照预览。")));
}
TEST_F(EditorLayoutTest, FourViewsSplitMaximizeRenderAndReturnFromWalking) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* columns = editor->findChild<QSplitter*>("viewColumns");
    ASSERT_TRUE(top && camera && columns);
    trigger(window, "equalizeViews");
    EXPECT_LE(qAbs(top->width() - camera->width()), 2);
    const int available = columns->width();
    auto* handle = columns->handle(1);
    const auto begin = handle->rect().center();
    QTest::mousePress(handle, Qt::LeftButton, {}, begin);
    QTest::mouseMove(handle, begin + QPoint(75, 0));
    QTest::mouseRelease(handle, Qt::LeftButton, {}, begin + QPoint(75, 0));
    EXPECT_GT(camera->width(), available / 2 + 30);
    EXPECT_LE(qAbs(camera->width() - editor->findChild<QWidget*>("frontView")->width()), 2);
    const auto split = columns->sizes();
    top->setFocus();
    QTest::mouseMove(top, top->rect().center());
    EXPECT_TRUE(window.findChild<QLabel*>("viewCoordinates")->text().contains("缩放"));
    QTest::keyClick(top, Qt::Key_Z, Qt::ShiftModifier);
    ASSERT_TRUE(top->isVisible());
    ASSERT_FALSE(camera->isVisible());
    const auto at = top->rect().center();
    QWheelEvent wheel(at, top->mapToGlobal(at), {}, {0, 120}, {}, {}, Qt::NoScrollPhase, false);
    QApplication::sendEvent(top, &wheel);
    const auto zoomed = top->grab().toImage();
    editor->preview();
    ASSERT_TRUE(editor->walkingPosition());
    EXPECT_TRUE(camera->isVisible());
    editor->stopPreview();
    EXPECT_TRUE(top->isVisible());
    EXPECT_FALSE(camera->isVisible());
    EXPECT_EQ(top->grab().toImage(), zoomed);
    trigger(window, "maximizeView");
    EXPECT_EQ(columns->sizes(), split);
    QTest::keyClick(top, Qt::Key_4, Qt::ControlModifier);
    EXPECT_LE(qAbs(top->width() - camera->width()), 2);
    camera->setFocus();
    editor->frame();
    const auto shaded = camera->grab().toImage();
    const bool rayEnabled = window.findChild<QAction*>("layoutMode10")->isEnabled();
    for (int mode : {4, 5, 6, 7, 8, 9, 10, 1, 2, 3, 0}) {
        if (mode == 10 && !rayEnabled) continue;
        trigger(window, qPrintable(QString("layoutMode%1").arg(mode)));
        EXPECT_EQ(camera->property("viewMode").toInt(), mode);
        if (mode >= 4) EXPECT_NE(camera->grab().toImage(), shaded);
        if (!qEnvironmentVariableIsEmpty("GAMS_LAYOUT_SCREENSHOTS") && (mode == 0 || mode >= 4)) {
            const auto folder = QDir(qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"));
            EXPECT_TRUE(camera->grab().save(folder.filePath(QString("perspective-%1.png").arg(mode))));
        }
    }
    camera->setFocus();
    for (int next : {7, 8, 9, 10, 4, 5, 6, 0}) {
        if (next == 10 && !rayEnabled) continue;
        QTest::keyClick(camera, Qt::Key_Tab);
        EXPECT_EQ(camera->property("viewMode").toInt(), next);
        EXPECT_EQ(top->property("viewMode").toInt(), 1);
    }
    capture(window, "four-views.png");
}
TEST_F(EditorLayoutTest, DenseGridKeepsItsOutlineAndDropsCachedGeometryOnMapChange) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-64, -48, -16}, {64, 48, 16}, "GRID"));
    const auto source = draft.document().originalBytes();
    const auto begin = source.indexOf('{', source.indexOf("worldspawn"));
    const auto end = source.indexOf('}', begin);
    ASSERT_GT(begin, 0);
    ASSERT_GT(end, begin);
    const auto brush = source.mid(begin, end - begin + 1) + '\n';
    const auto dense = dir.filePath("stack.map"), sparse = dir.filePath("single.map");
    ASSERT_TRUE(writeFile(dense, source.first(begin) + brush.repeated(270) + source.sliced(end + 1)));
    ASSERT_TRUE(writeFile(sparse, source));
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(studio && top);
    const auto wires = [&](const QImage& image) {
        QRegion result;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x,y).rgb() == qRgb(149,186,202)) result += QRect(x,y,1,1);
        return result;
    };
    ASSERT_TRUE(studio->openMap(sparse));
    const auto original = wires(top->grab().toImage());
    ASSERT_FALSE(original.isEmpty());
    ASSERT_TRUE(studio->openMap(dense));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(editor);
    const auto mesh = editor->brushScene().brushes;
    editor->setModelRoots({QFileInfo(dense).absolutePath()}, {});
    editor->frame();
    EXPECT_TRUE(mesh.isSharedWith(editor->brushScene().brushes));
    const auto cached = wires(top->grab().toImage());
    editor->setModelRoots({}, {});
    EXPECT_TRUE(cached == wires(top->grab().toImage()));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    const auto pos = camera->rect().center();
    QWheelEvent step(pos,camera->mapToGlobal(pos),{},QPoint(0,120),
                     Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(camera,&step);
    QTest::qWait(40);
    const auto moved = wires(top->grab().toImage());
    EXPECT_FALSE((moved & cached).isEmpty());
    EXPECT_TRUE(moved == wires(top->grab().toImage()));
    EXPECT_NEAR(cached.boundingRect().width(), original.boundingRect().width(), 2);
    EXPECT_NEAR(cached.boundingRect().height(), original.boundingRect().height(), 2);
    EXPECT_FALSE((original & cached).isEmpty());
    ASSERT_TRUE(studio->activeDraft()->addBox({-24, -16, -8}, {24, 16, 8}, "GRID"));
    studio->refreshDraft();
    EXPECT_FALSE((wires(top->grab().toImage()) - cached).isEmpty());
}
TEST_F(EditorLayoutTest, DenseGridFollowsFastCameraWithoutRebuildingTheFullProjection) {
    const auto previous = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = window.findChild<QWidget*>("topView");
    auto* camera = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(editor && studio && top && camera);
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","dense-camera-test");
    prefs.setValue("editor/grid/followCamera",true);
    editor->restoreConfiguration(prefs);
    for (int i=0;i<2;++i)
        ASSERT_TRUE(studio->activeDraft()->addPrimitive(BrushPrimitive::Mountain,
            {-1024.,i*256.,0.},{1024.,i*256.+240.,128.},2,24,"GRID",false,false,1.,42+i));
    studio->refreshDraft();
    editor->frame();
    QTest::qWait(200);
    auto builds = [&]{ return top->property("gridWireBuilds").toInt(); };
    auto jump = [&](float x) {
        editor->setPerspectivePose({x-24,0,96},0,0,85);
        const auto at = camera->rect().center();
        QWheelEvent wheel(at,camera->mapToGlobal(at),{},{0,120},{},{},Qt::NoScrollPhase,false);
        QApplication::sendEvent(camera,&wheel);
        return top->grab().toImage();
    };
    jump(-830.25f);
    QTest::qWait(220);
    const auto left = top->grab().toImage();
    const auto count = builds();
    ASSERT_GT(count,0);
    EXPECT_NE(jump(830.5f),left);
    EXPECT_EQ(builds(),count);
    QTest::qWait(220);
    EXPECT_GT(builds(),count);
    jump(-830.25f);
    QTest::qWait(220);
    EXPECT_EQ(left,top->grab().toImage());
}
TEST_F(EditorLayoutTest, DenseGridReusesWireAcrossPanAndPrimitivePreviewButNotZoom) {
    const auto previous = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(editor && studio && top);
    auto& d = *studio->activeDraft();
    for (int i=0; i<2; ++i)
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain,{-512.,i*256.,0.},{512.,i*256.+240.,128.},
                                   2,24,"GRID",false,false,1.,42+i));
    studio->refreshDraft();
    editor->frame();
    QTest::qWait(200);
    auto sample = [&]{return top->grab().toImage();};
    auto builds = [&]{return top->property("gridWireBuilds").toInt();};
    const auto original = sample();
    const int initial = builds();
    EXPECT_GT(initial,0);
    const auto center = top->rect().center();
    QTest::mousePress(top,Qt::MiddleButton,{},center);
    const auto offset = center+QPoint(14,7);
    QMouseEvent move(QEvent::MouseMove,offset,top->mapToGlobal(offset),Qt::NoButton,Qt::MiddleButton,{});
    QApplication::sendEvent(top,&move);
    QTest::mouseRelease(top,Qt::MiddleButton,{},offset);
    EXPECT_NE(sample(),original);
    if (top->devicePixelRatioF()==1.) EXPECT_EQ(builds(),initial);
    editor->frame();
    QTest::qWait(180);
    EXPECT_EQ(sample(),original);
    QWheelEvent wheel(center,top->mapToGlobal(center),{},{0,120},{},{},Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&wheel);
    EXPECT_NE(sample(),original);
    EXPECT_GT(builds(),initial);
    // Panning the zoomed top view must leave the front projection unchanged,
    // including after the delayed detail redraw.
    auto* front = window.findChild<QWidget*>("frontView");
    ASSERT_TRUE(front);
    QTest::qWait(200);
    const auto frontBefore = front->grab().toImage();
    const auto topBefore = sample();
    const int frontBuilds = front->property("gridWireBuilds").toInt();
    QTest::mousePress(top,Qt::MiddleButton,{},center);
    QApplication::sendEvent(top,&move);
    QTest::mouseRelease(top,Qt::MiddleButton,{},offset);
    EXPECT_NE(sample(),topBefore);
    EXPECT_EQ(front->grab().toImage(),frontBefore);
    EXPECT_EQ(front->property("gridWireBuilds").toInt(),frontBuilds);
    QTest::qWait(200);
    const auto settled = front->grab().toImage();
    EXPECT_EQ(settled,frontBefore);
    EXPECT_EQ(front->property("gridWireBuilds").toInt(),frontBuilds);
    EXPECT_EQ(front->grab().toImage(),settled);
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
    editor->findChild<QComboBox*>("brushPrimitive")->setCurrentText("山体");
    const auto before = sample();
    const int count = builds();
    QTest::mousePress(top,Qt::LeftButton,{},center-QPoint(50,30));
    QTest::mouseMove(top,center+QPoint(50,30));
    QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(50,30));
    EXPECT_NE(sample(),before);
    EXPECT_EQ(builds(),count);
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(sample(),before);
}
TEST(WireRasterTest, InteriorStrokesMatchQtIndividually) {
    QImage actual(68,68,QImage::Format_ARGB32_Premultiplied);
    QImage expected(actual.size(),actual.format());
    const QColor color(149,186,202);
    QPen pen(color);
    pen.setCosmetic(true);
    std::mt19937 random(1217);
    const auto coordinate = [&] { return 2. + (random()%(64*64))/64.; };
    for (int i=0;i<4096;++i) {
        QPointF a(coordinate(),coordinate()), b(coordinate(),coordinate());
        if (i%8==0) b.setX(a.x());
        if (i%8==1) b.setY(a.y());
        if (a==b) continue;
        actual.fill(0);
        expected.fill(0);
        ASSERT_TRUE(WireRaster(actual,color.rgba()).line(a,b));
        QPainter painter(&expected);
        painter.setPen(pen);
        const QLineF line(a,b);
        painter.drawLines(&line,1);
        painter.end();
        ASSERT_EQ(actual,expected) << a.x() << "," << a.y() << " to " << b.x() << "," << b.y();
    }
    pen.setWidth(4);
    for (int i=0;i<256;++i) {
        const QPointF p(3.+i/256.,64.-i/256.);
        actual.fill(0);
        expected.fill(0);
        const bool drawn = WireRaster(actual,color.rgba()).vertex(p);
        ASSERT_EQ(drawn,std::abs(i-128)>8);
        if (drawn) {
            QPainter painter(&expected);
            painter.setPen(pen);
            painter.drawPoints(&p,1);
        }
        ASSERT_EQ(actual,expected) << i;
    }
}

TEST(WireRasterTest, VertexHandlesKeepQtOutlineAndOverlapOrder) {
    QImage actual(32,32,QImage::Format_ARGB32_Premultiplied);
    actual.fill(0);
    QImage expected = actual.copy();
    const QColor border(51,46,38);
    WireRaster raster(actual,border.rgba());
    QPainter painter(&expected);
    painter.setPen(border);
    for (int i=0;i<256;++i) {
        const QPointF point(9.5+i%10+i/256.,19.5-i%7-i/256.);
        const auto color = i%2 ? QColor(Qt::white) : QColor(255,219,73);
        ASSERT_TRUE(raster.handle(point,color.rgba()));
        painter.setBrush(color);
        painter.drawRect(QRectF(point-QPointF(3.5,3.5),QSizeF(7,7)));
        ASSERT_EQ(actual,expected) << i;
    }
    EXPECT_FALSE(raster.handle({3,17},Qt::white));
    EXPECT_FALSE(raster.handle({18,30},Qt::white));
    EXPECT_EQ(actual,expected);
}
TEST(WireRasterTest, DenseSelectedInteriorsCoverCrossingBordersAndClipAtPaneEdges) {
    const auto red = qRgb(246,84,82), border = qRgb(51,46,38);
    for (double scale : {1.,1.25,1.5,1.75,2.}) {
        QImage layer(96,96,QImage::Format_ARGB32_Premultiplied);
        layer.setDevicePixelRatio(scale);
        layer.fill(Qt::white);
        const QPointF offset(.25,.5);
        QList<QPointF> points(512,QPointF(16,16));
        points << QPointF(20,16) << QPointF(16,20) << QPointF(0,0) << QPointF(95,95)/scale;
        ASSERT_TRUE(VertexStamps::drawSelection(layer,offset,points,border,red));
        for (auto p : std::as_const(points)) {
            const auto pixel = (p*scale+offset).toPoint();
            EXPECT_EQ(layer.pixel(qMin(95,pixel.x()),qMin(95,pixel.y())),red);
        }
        EXPECT_EQ(layer.pixel(64,64),qRgb(255,255,255));
    }
}
TEST(WireRasterTest, ScaledVertexStampsMatchQtAtEverySubpixelPosition) {
    VertexStamps cache;
    const QColor border(51,46,38);
    const std::array<QColor,3> colors{Qt::white,QColor(255,219,73),QColor(246,84,82)};
    for (double scale : {1.25,1.5,1.75,2.,1.25}) {
        SCOPED_TRACE(scale);
        ASSERT_TRUE(cache.supports(scale));
        QImage actual(36,36,QImage::Format_ARGB32_Premultiplied);
        actual.setDevicePixelRatio(scale);
        actual.fill(0);
        QImage expected = actual.copy();
        QPainter painter(&expected);
        painter.setPen(border);
        for (int i=0;i<4096;++i) {
            const QPointF center(16.+(i&63)/64.,16.+(i>>6)/64.);
            for (const auto& color : colors) {
                ASSERT_TRUE(cache.draw(actual,center,border.rgba(),color.rgba()));
                painter.setBrush(color);
                painter.drawRect(QRectF(center/scale-QPointF(3.5,3.5),QSizeF(7,7)));
                ASSERT_EQ(actual,expected) << i;
            }
        }
        for (auto p : {QPointF(-5,5),QPointF(0,16),QPointF(16,34),QPointF(39,12)})
            EXPECT_FALSE(cache.draw(actual,p,border.rgba(),qRgb(255,255,255)));
        EXPECT_EQ(actual,expected);
    }
}
TEST(WireRasterTest, DefersClippingAndCollapsedLinesWithoutWriting) {
    QImage layer(32,32,QImage::Format_ARGB32_Premultiplied);
    layer.fill(0);
    const QImage blank = layer.copy();
    WireRaster raster(layer,qRgb(149,186,202));
    const QPointF center(16,16);
    for (QPointF point : {QPointF(-1,8),QPointF(12,1.99),QPointF(30,4),QPointF(18,32)}) {
        EXPECT_FALSE(raster.line(point,center));
        EXPECT_FALSE(raster.line(center,point));
        EXPECT_FALSE(raster.vertex(point));
    }
    EXPECT_FALSE(raster.line(center,center+QPointF(.001,0)));
    EXPECT_EQ(layer,blank);
}

TEST_F(EditorLayoutTest, DenseGridSideZoomMatchesSerialDrawingAtEveryStep) {
    const auto previous = qgetenv("GAMS_VIEW_TRACE");
    auto* pool = QThreadPool::globalInstance();
    const auto threads = pool->maxThreadCount();
    const auto restore = qScopeGuard([&] {
        pool->setMaxThreadCount(threads);
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/grid/vertices",true);
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    // The XZ side projection retains its original object name.
    auto* side = window.findChild<QWidget*>("frontView");
    ASSERT_TRUE(editor && studio && side);
    const QByteArray start = "{\n\"classname\" \"worldspawn\"\n";
    const auto empty = MapDocument::parse(start+"}\n");
    ASSERT_TRUE(empty);
    QByteArray bytes = start;
    // XY collapses the vertical edges. Keep enough ridges for even that
    // projection to enter the parallel renderer after deduplication.
    for (int i=0;i<112;++i) {
        MapDraft ridge(empty.value());
        const double x = (i%8-4)*600., y = (i/8)*400.;
        ASSERT_TRUE(ridge.addPrimitive(BrushPrimitive::Mountain,{x,y,0.},{x+576.,y+384.,256.+i},
                                       2,32,"GRID",false,false,1.,42+i));
        const auto& doc = ridge.document();
        const auto& brushes = doc.entities().first().brushes;
        bytes += doc.view({brushes.first().span.begin,brushes.last().span.end});
        bytes += '\n';
    }
    QTemporaryDir dir;
    const auto path = dir.filePath("ridges.map");
    ASSERT_TRUE(writeFile(path,bytes+"}\n"));
    ASSERT_TRUE(studio->openMap(path));
    auto zoom = [&](QWidget* pane, int workers) {
        pool->setMaxThreadCount(workers);
        editor->frame();
        const QPointF anchor(pane->width()*.61,pane->height()*.46);
        QList<QImage> frames;
        for (int delta : {120,120,240,-120,-240}) {
            QWheelEvent wheel(anchor,pane->mapToGlobal(anchor),{},{0,delta},{},{},Qt::NoScrollPhase,false);
            QApplication::sendEvent(pane,&wheel);
            frames.append(pane->grab().toImage());
        }
        return frames;
    };
    const auto reference = zoom(side,1);
    EXPECT_EQ(side->property("gridWireSlices").toInt(),1);
    EXPECT_NE(reference.first(),reference.at(2));
    auto allocations = [&] { return side->property("gridWireAllocations").toInt(); };
    const int before = allocations();
    const auto releases = [&] { return side->property("gridWireReleases").toInt(); };
    const int released = releases();
    const auto parallel = zoom(side,4);
    EXPECT_EQ(allocations(),before+1);
    // Linked views can occupy the GUI thread past the 150 ms timer deadline.
    ASSERT_TRUE(QTest::qWaitFor([&] { return releases() == released+1; }, 5000));
    EXPECT_EQ(zoom(side,4).last(),reference.last());
    EXPECT_EQ(allocations(),before+2);
    EXPECT_GT(side->property("gridWireSlices").toInt(),1);
    ASSERT_EQ(parallel.size(),reference.size());
    for (int i=0;i<parallel.size();++i) EXPECT_EQ(parallel[i],reference[i]) << i;
    // Reuse the exact zoom and anchor. The old vertex coverage must disappear
    // when markers are hidden and be rebuilt when they return.
    auto setVertices = [&](bool enabled) {
        prefs.setValue("editor/grid/vertices",enabled);
        editor->restoreConfiguration(prefs);
        return side->grab().toImage();
    };
    const auto hidden = setVertices(false);
    EXPECT_NE(hidden,reference.last());
    EXPECT_EQ(setVertices(true),reference.last());
    EXPECT_EQ(setVertices(false),hidden);
    const auto lines = zoom(side,1);
    EXPECT_EQ(lines.last(),hidden);
    EXPECT_EQ(side->property("gridWireSlices").toInt(),1);
    // Compare every zoom step without vertex markers. A different partition
    // must still draw the last partial block and preserve crossing lines.
    const auto parallelLines = zoom(side,3);
    EXPECT_GT(side->property("gridWireSlices").toInt(),1);
    ASSERT_EQ(parallelLines.size(),lines.size());
    for (int i=0;i<lines.size();++i) EXPECT_EQ(parallelLines[i],lines[i]) << i;
    // Zoom into empty space above the ridges, then frame the map again.
    EXPECT_EQ(setVertices(true),reference.last());
    const auto builds = side->property("gridWireBuilds").toInt();
    const QPointF sky(side->width()*.5,4.);
    QWheelEvent away(sky,side->mapToGlobal(sky),{},{0,1440},{},{},Qt::NoScrollPhase,false);
    QApplication::sendEvent(side,&away);
    const auto emptyView = side->grab().toImage();
    EXPECT_NE(emptyView,reference.last());
    EXPECT_EQ(side->property("gridWireBuilds").toInt(),builds);
    EXPECT_EQ(setVertices(false),emptyView);
    setVertices(true);
    EXPECT_EQ(zoom(side,4).last(),reference.last());
    // XY and YZ have different visible blocks and different amounts of
    // overdraw. The order workers finish in must not change any pixels.
    auto compareProjection = [&](QWidget* pane) {
        ASSERT_TRUE(pane);
        for (bool vertices : {false,true}) {
            SCOPED_TRACE(vertices);
            prefs.setValue("editor/grid/vertices",vertices);
            editor->restoreConfiguration(prefs);
            const auto serial = zoom(pane,1);
            EXPECT_EQ(pane->property("gridWireSlices").toInt(),1);
            const auto shared = zoom(pane,4);
            EXPECT_GT(pane->property("gridWireSlices").toInt(),1);
            ASSERT_EQ(shared.size(),serial.size());
            for (int i=0;i<serial.size();++i) EXPECT_EQ(shared[i],serial[i]) << i;
        }
    };
    for (auto* name : {"topView","sideView"}) {
        SCOPED_TRACE(name);
        compareProjection(window.findChild<QWidget*>(name));
    }
    // The maximized YZ projection has a different device origin and clip.
    auto* front = window.findChild<QWidget*>("sideView");
    ASSERT_TRUE(front);
    front->setFocus();
    trigger(window,"maximizeView");
    ASSERT_TRUE(front->isVisible());
    ASSERT_FALSE(side->isVisible());
    SCOPED_TRACE("maximized YZ");
    compareProjection(front);
    trigger(window,"maximizeView");
}
TEST_F(EditorLayoutTest, DenseGridAppendMatchesRebuiltProjectionAndUndo) {
    const auto previous = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    prefs.setValue("extensions/viewRenderer","vulkan");
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(editor && studio && top);
    MapDraft seed(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0;i<2;++i)
        ASSERT_TRUE(seed.addPrimitive(BrushPrimitive::Mountain,{-512.,i*512.-384.,0.},
                                      {512.,i*512.-128.,128.},2,24,"GRID",false,false,1.,42+i));
    QTemporaryDir dir;
    const auto path = dir.filePath("dense.map");
    ASSERT_TRUE(writeFile(path,seed.document().originalBytes()));
    ASSERT_TRUE(studio->openMap(path));
    editor->frame();
    QTest::qWait(200);
    auto sample = [&]{ return top->grab().toImage(); };
    auto builds = [&]{ return top->property("gridWireBuilds").toInt(); };
    const auto before = sample();
    const int initial = builds();
    ASSERT_GT(initial,0);
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-80,-70,10},{100,60,100},"GRID"));
    studio->refreshDraft();
    const auto after = sample();
    EXPECT_NE(after,before);
    EXPECT_EQ(builds(),initial);
    ASSERT_TRUE(draft.addBox({180,-70,10},{260,60,100},"GRID"));
    studio->refreshDraft();
    EXPECT_NE(sample(),after);
    EXPECT_EQ(builds(),initial);
    ASSERT_TRUE(draft.undo());
    studio->refreshDraft();
    EXPECT_EQ(sample(),after);
    EXPECT_GT(builds(),initial);
    ASSERT_TRUE(draft.undo());
    studio->refreshDraft();
    EXPECT_EQ(sample(),before);
}
TEST_F(EditorLayoutTest, WalkHidesToolWallsWithoutChangingTheEditorOrCollision) {
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/render/directPresent",false);
    prefs.setValue("editor/navigation/walkMouseLook",false);
    Window window;
    window.resize(1280,800);
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    QString renderer;
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    const auto reset = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* view = window.findChild<QWidget*>("cameraView");
    auto* tools = window.findChild<QAction*>("barToolTransparency");
    ASSERT_TRUE(editor && studio && view && tools);
    auto* picker = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(picker);
    picker->activated(picker->findData(6));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-256,-256,-16},{256,256,0},"GAMS_RELAY"));
    ASSERT_TRUE(draft.addBox({128,-192,0},{144,192,192},"GAMS_RELAY"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_player_start"},{"origin","0 0 37"}}));
    studio->refreshDraft();
    ASSERT_TRUE(editor->setWads({QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad")}).isEmpty());
    const auto captureWall = [&](const QString& phase) {
        SCOPED_TRACE(phase.toStdString());
        QTest::qWait(80);
        const auto shot = view->grab().toImage();
        const auto path = qEnvironmentVariable("GAMS_WALK_TOOL_SHOTS");
        if (!path.isEmpty()) EXPECT_TRUE(shot.save(path+"/"+phase+".png"));
        EXPECT_TRUE(renderer.contains("Vulkan")) << renderer.toStdString();
        EXPECT_EQ(renderer.contains("F5"),editor->walkingPosition().has_value());
        return shot.copy(shot.width()/3,shot.height()/3,shot.width()/3,shot.height()/8);
    };
    editor->setPerspectivePose({0,0,54},0,0,85);
    const auto plainEditor = captureWall("editor-wall");
    editor->preview();
    ASSERT_TRUE(editor->walkingPosition());
    const auto plainWalk = captureWall("walk-wall");
    editor->stopPreview();
    ASSERT_TRUE(draft.addBox({48,-160,0},{56,160,160},"cLiP"));
    studio->refreshDraft();
    const auto revision = draft.revision();
    EXPECT_TRUE(editor->brushScene().blocksCamera({52,0,37}));
    for (bool cache : {false,true}) {
        tools->setChecked(cache);
        editor->setStaticBrushCacheEnabled(cache);
        editor->setPerspectivePose({0,0,54},0,0,85);
        const auto suffix = cache ? "-cached" : "-stream";
        const auto before = captureWall(QString("editor-clip")+suffix);
        EXPECT_NE(before,plainEditor);
        editor->preview();
        ASSERT_TRUE(editor->walkingPosition());
        EXPECT_EQ(captureWall(QString("walk-clip")+suffix),plainWalk);
        editor->stopPreview();
        EXPECT_EQ(captureWall(QString("restored")+suffix),before);
        EXPECT_EQ(tools->isChecked(),cache);
    }
    EXPECT_EQ(draft.revision(),revision);
}

TEST_F(EditorLayoutTest, TexturedWalkReusesWorldAndHonoursCacheSwitch) {
    if (QApplication::platformName()!="windows") GTEST_SKIP();
    const auto previous = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE"); else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/navigation/walkMouseLook",false);
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(editor && view);
    auto* picker = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(picker);
    picker->activated(picker->findData(6));
    // The room fixture has a light and a RAD file. Preserve its live pass.
    editor->setStaticBrushCacheEnabled(true);
    editor->preview();
    QTest::qWait(100);
    view->repaint();
    EXPECT_GT(view->property("geometryUploadBytes").toLongLong(),0);
    editor->stopPreview();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    QTemporaryDir dir;
    MapDraft unlit(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(unlit.addBox({-256,-256,-16},{256,256,0},"GRID"));
    ASSERT_TRUE(unlit.addBox({96,-128,0},{112,128,160},"GRID"));
    auto path = dir.filePath("unlit.map");
    ASSERT_TRUE(writeFile(path,unlit.document().originalBytes()));
    ASSERT_TRUE(studio->openMap(path));
    editor->setPreviewRadPath({});
    for (bool cache : {true,false,true}) {
        editor->setStaticBrushCacheEnabled(cache);
        editor->setPerspectivePose({0,0,64},0,0,85);
        picker->activated(picker->findData(6));
        view->repaint();
        editor->preview();
        ASSERT_TRUE(editor->walkingPosition());
        // The first walk frame must reuse the unlit textured editor mesh.
        QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        if (cache) EXPECT_EQ(view->property("geometryUploadBytes").toLongLong(),0);
        QTest::qWait(100);
        view->repaint();
        view->repaint();
        const auto bytes = view->property("geometryUploadBytes");
        ASSERT_TRUE(bytes.isValid());
        if (cache) EXPECT_EQ(bytes.toLongLong(),0);
        else EXPECT_GT(bytes.toLongLong(),0);
        editor->stopPreview();
    }
}
TEST_F(EditorLayoutTest, ZoomAtExactGridCenterRepaintsOnlyThatProjection) {
    Window window;
    openRoom(window);
    auto* top = window.findChild<QWidget*>("topView");
    auto* front = window.findChild<QWidget*>("frontView");
    auto* side = window.findChild<QWidget*>("sideView");
    auto* camera = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(top && front && side && camera);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    struct PaintCounter : QObject {
        QHash<QObject*, int> counts;
        bool eventFilter(QObject* obj, QEvent* event) override {
            if (event->type() == QEvent::Paint) ++counts[obj];
            return false;
        }
    } paints;
    for (auto* pane : {top, front, side, camera}) pane->installEventFilter(&paints);
    const QPointF anchor(top->width() * .5, top->height() * .5);
    QWheelEvent wheel(anchor, top->mapToGlobal(anchor), {}, {0, 120}, {}, {}, Qt::NoScrollPhase, false);
    QApplication::sendEvent(top, &wheel);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
    EXPECT_GT(paints.counts.value(top), 0);
    EXPECT_EQ(paints.counts.value(front), 0);
    EXPECT_EQ(paints.counts.value(side), 0);
    EXPECT_EQ(paints.counts.value(camera), 0);
}
TEST_F(EditorLayoutTest, PlayerClearanceChecksUnsavedSpawnsAndLocatesTeleportObstacles) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto spawn = draft->createPoint(draft->revision(),{{"classname","info_player_deathmatch"},{"origin","120 0 48"}});
    ASSERT_TRUE(spawn);
    ASSERT_TRUE(draft->createPoint(draft->revision(),{{"classname","info_teleport_destination"},
        {"origin","0 0 56"},{"targetname","high_exit"}}));
    ASSERT_TRUE(draft->createPoint(draft->revision(),{{"classname","info_teleport_destination"},
        {"origin","16 0 0"},{"targetname","floor_exit"}}));
    studio->refreshDraft();
    const auto revision = draft->revision();
    const auto before = draft->document().originalBytes();
    for (bool obstacle : {false,true}) {
        inspectDialog(window,"checkPlayerClearance",[&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("clearanceTable");
            auto* filter = dialog.findChild<QCheckBox*>("clearanceProblems");
            auto* go = dialog.findChild<QPushButton*>("locatePlayerSite");
            auto* block = dialog.findChild<QPushButton*>("locatePlayerObstacle");
            ASSERT_TRUE(table && filter && go && block);
            ASSERT_TRUE(QTest::qWaitFor([&] {return table->rowCount()==4;}));
            EXPECT_TRUE(table->item(0,2)->text().contains("info_player_deathmatch"));
            EXPECT_EQ(table->item(1,3)->text(),"high_exit");
            EXPECT_EQ(table->item(1,0)->text(),uiText("卡墙风险"));
            EXPECT_EQ(table->item(2,0)->text(),uiText("未见阻挡"));
            table->setCurrentCell(2,0);
            EXPECT_FALSE(block->isEnabled());
            const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
            if (!screenshots.isEmpty())
                EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("player-clearance.png")));
            filter->setChecked(true);
            EXPECT_TRUE(table->isRowHidden(2) && table->isRowHidden(3));
            table->setCurrentCell(obstacle?1:0,0);
            ASSERT_TRUE(block->isEnabled() && go->isEnabled());
            (obstacle?block:go)->click();
        });
        EXPECT_EQ(editor->selectedEntity(), obstacle?draft->entityIdAt(0):spawn.value());
        EXPECT_EQ(draft->revision(),revision);
        EXPECT_EQ(draft->document().originalBytes(),before);
    }
}
TEST_F(EditorLayoutTest, EntityGraphFollowsTimedOutputsAndLocatesWithoutEdits) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","0 0 32"},{"target","sequence"}},
        {{"classname","trigger_relay"},{"origin","8 0 32"},{"targetname","switch"},{"target","sequence"}},
        {{"classname","multi_manager"},{"origin","16 0 32"},{"targetname","sequence"},
         {"lights#1","0.5"},{"switch","2"},{"missing","4"}},
        {{"classname","light"},{"origin","32 0 64"},{"targetname","lights"}},
        {{"classname","light"},{"origin","48 0 64"},{"targetname","lights"}}
    });
    ASSERT_TRUE(ids);
    studio->refreshDraft();
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    editor->locateEntity(ids.value()[2], false);
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* back = dialog.findChild<QPushButton*>("graphBack");
        auto* locate = dialog.findChild<QPushButton*>("graphLocate");
        auto* next = dialog.findChild<QToolButton*>("graphOutNext");
        ASSERT_TRUE(center && back && locate && next);
        EXPECT_TRUE(center->text().contains("multi_manager"));
        EXPECT_FALSE(back->isEnabled());
        const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!screenshots.isEmpty())
            EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("entity-graph.png")));
        const auto incoming = dialog.findChildren<QAbstractButton*>("graphIn");
        ASSERT_FALSE(incoming.isEmpty());
        EXPECT_TRUE(incoming.first()->text().contains("target = sequence"));
        EXPECT_TRUE(incoming.first()->text().contains("(0 0 32)"));
        auto findTarget = [&](const QString& text) -> QAbstractButton* {
            for (int page = 0; page < 4; ++page) {
                for (auto* card : dialog.findChildren<QAbstractButton*>("graphOut"))
                    if (card->isVisible() && card->text().contains(text)) return card;
                if (!next->isVisible() || !next->isEnabled()) return nullptr;
                next->click();
            }
            return nullptr;
        };
        auto* first = findTarget("#" + QString::number(ids.value()[3]));
        ASSERT_TRUE(first);
        EXPECT_TRUE(first->text().contains("lights#1 = 0.5 s"));
        EXPECT_TRUE(first->text().contains(uiText("同名 %1 项").arg(2)));
        auto* missing = findTarget("missing");
        ASSERT_TRUE(missing);
        EXPECT_FALSE(missing->isEnabled());
        EXPECT_TRUE(missing->text().contains(uiText("未找到对应的 targetname。")));
        incoming.first()->click();
        EXPECT_TRUE(center->text().contains("trigger_auto"));
        auto* manager = findTarget("sequence");
        ASSERT_TRUE(manager);
        manager->click();
        auto* relay = findTarget("trigger_relay");
        ASSERT_TRUE(relay);
        relay->click();
        EXPECT_TRUE(center->text().contains("switch"));
        back->click();
        EXPECT_TRUE(center->text().contains("multi_manager"));
        auto* second = findTarget("#" + QString::number(ids.value()[4]));
        ASSERT_TRUE(second);
        second->click();
        EXPECT_TRUE(incoming.first()->text().contains("lights#1 = 0.5 s"));
        locate->click();
    });
    EXPECT_EQ(editor->selectedEntity(), ids.value()[4]);
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), before);
}
TEST_F(EditorLayoutTest, EntityGraphSearchPagingAndSpecialReferences) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_relay"},{"origin","0 0 16"},{"targetname","relay"},
         {"master","relay"},{"killtarget","!activator"},{"target","bank"}},
        {{"classname","light"},{"targetname","bank"},{"origin","0 0 32"}},
        {{"classname","light"},{"targetname","bank"},{"origin","0 0 40"}},
        {{"classname","light"},{"targetname","bank"},{"origin","0 0 48"}},
        {{"classname","light"},{"targetname","bank"},{"origin","0 0 56"}},
        {{"classname","light"},{"targetname","bank"},{"origin","0 0 64"}},
        {{"classname","light"},{"targetname","bank"},{"origin","0 0 72"}}
    });
    ASSERT_TRUE(ids);
    studio->refreshDraft();
    editor->locateEntity(draft->entityIdAt(2), false);
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* search = dialog.findChild<QLineEdit*>("graphSearch");
        auto* matches = dialog.findChild<QComboBox*>("graphMatches");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* next = dialog.findChild<QToolButton*>("graphOutNext");
        auto* prev = dialog.findChild<QToolButton*>("graphOutPrev");
        ASSERT_TRUE(search && matches && center && next && prev);
        EXPECT_FALSE(dialog.findChild<QAbstractButton*>("graphIn")->isVisible());
        EXPECT_FALSE(dialog.findChild<QAbstractButton*>("graphOut")->isVisible());
        search->setText("no_such_name");
        EXPECT_EQ(matches->count(), 0);
        search->setText("RELAY");
        EXPECT_EQ(matches->count(), 1);
        QTest::keyClick(search, Qt::Key_Return);
        EXPECT_TRUE(center->text().contains("trigger_relay"));
        ASSERT_TRUE(next->isVisible());
        QStringList fields;
        for (int page = 0; page < 8; ++page) {
            for (auto* card : dialog.findChildren<QAbstractButton*>("graphOut"))
                if (card->isVisible()) fields << card->text();
            if (!next->isEnabled()) break;
            next->click();
        }
        ASSERT_EQ(fields.size(), 8);
        EXPECT_TRUE(fields[0].contains("master = relay"));
        EXPECT_TRUE(fields[0].contains(uiText("引用自身")));
        EXPECT_TRUE(fields[1].contains("killtarget = !activator"));
        EXPECT_TRUE(fields[1].contains(uiText("动态目标")));
        EXPECT_EQ(fields.filter("target = bank").size(), 6);
        EXPECT_TRUE(prev->isEnabled());
        prev->click();
        EXPECT_TRUE(next->isEnabled());
        search->setText("#" + QString::number(ids.value().last()));
        QTest::keyClick(search, Qt::Key_Return);
        EXPECT_TRUE(center->text().contains("bank"));
        EXPECT_FALSE(next->isVisible());
    });
    EXPECT_EQ(editor->selectedEntity(), draft->entityIdAt(2));
}
TEST_F(EditorLayoutTest, EntityGraphReadsFgdAndRejectsStaleLocation) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QFile fgd(dir.filePath("links.fgd"));
    ASSERT_TRUE(fgd.open(QIODevice::WriteOnly));
    fgd.write("@PointClass = graph_probe [\n"
              "  receiver(target_destination) : \"Receiver\"\n"
              "  alias(target_source) : \"Alias\"\n]\n");
    fgd.close();
    ASSERT_TRUE(studio->importFgd(fgd.fileName()));
    auto* draft = studio->activeDraft();
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","graph_probe"},{"origin","0 0 16"},{"receiver","lamp"}},
        {{"classname","graph_probe"},{"origin","0 0 32"},{"alias","lamp"}}
    });
    ASSERT_TRUE(ids);
    studio->refreshDraft();
    editor->locateEntity(ids.value().first(), false);
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* receiver = dialog.findChild<QAbstractButton*>("graphOut");
        auto* locate = dialog.findChild<QPushButton*>("graphLocate");
        ASSERT_TRUE(receiver && receiver->isEnabled() && locate);
        EXPECT_TRUE(receiver->text().contains("receiver = lamp"));
        receiver->click();
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(center);
        EXPECT_TRUE(center->text().contains("lamp"));
        ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname","light"},{"origin","8 16 32"}}));
        locate->click();
    });
    EXPECT_EQ(editor->selectedEntity(), ids.value().first());
}
TEST_F(EditorLayoutTest, EntityGraphEditsCardRefreshesLinksAndUndoesOnlyDialogChanges) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_relay"},{"origin","0 0 16"},{"targetname","switch"},{"target","lamp"}},
        {{"classname","light"},{"origin","0 0 32"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    studio->refreshDraft();
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    editor->locateEntity(ids.value().last(), false);
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* receiver = dialog.findChild<QAbstractButton*>("graphOut");
        auto* sender = dialog.findChild<QAbstractButton*>("graphIn");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* matches = dialog.findChild<QComboBox*>("graphMatches");
        ASSERT_TRUE(center && receiver && sender && undo && matches);
        ASSERT_TRUE(sender->isVisible());
        sender->click();
        ASSERT_TRUE(receiver->isVisible() && receiver->isEnabled());
        EXPECT_FALSE(undo->isEnabled());
        const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        auto captureDialog = [&](QWidget& widget, const QString& name) {
            if (!screenshots.isEmpty())
                EXPECT_TRUE(widget.grab().save(QDir(screenshots).filePath(name + ".png")));
        };
        auto change = [&](QString key, QString value, bool accept) {
            auto* props = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(props && props != &dialog);
            const auto close = qScopeGuard([&] { if (props->isVisible()) props->reject(); });
            EXPECT_EQ(props->objectName(), "objectProperties");
            auto* table = props->findChild<QTableWidget*>("mapFields");
            auto* buttons = props->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(table && buttons);
            const auto rows = table->findItems(key, Qt::MatchExactly);
            ASSERT_FALSE(rows.isEmpty());
            table->item(rows.first()->row(), 1)->setText(value);
            if (value == "new_lamp") captureDialog(*props, "properties");
            buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        };
        auto doubleClick = [&](QAbstractButton* card, const QString& key, const QString& value, bool accept) {
            QTest::mouseClick(card, Qt::LeftButton);
            QTimer::singleShot(0, &dialog, [&, key, value, accept] { change(key, value, accept); });
            QTest::mouseDClick(card, Qt::LeftButton);
        };
        doubleClick(receiver, "targetname", "new_lamp", true);
        ASSERT_EQ(draft->firstValue(ids.value().last(), "targetname"), "new_lamp");
        EXPECT_EQ(draft->revision(), revision + 1);
        EXPECT_TRUE(center->text().contains("switch"));
        EXPECT_TRUE(receiver->text().contains(uiText("未找到对应的 targetname。")));
        EXPECT_FALSE(receiver->isEnabled());
        EXPECT_GE(matches->findText("new_lamp", Qt::MatchContains), 0);
        ASSERT_TRUE(undo->isEnabled());
        captureDialog(dialog, "after-edit");
        ASSERT_TRUE(QTest::qWaitFor([&] { return dialog.isActiveWindow(); }));
        QTest::keyClick(&dialog, Qt::Key_Z, Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor([&] { return draft->revision() == revision + 2; }));
        EXPECT_EQ(draft->document().originalBytes(), before);
        EXPECT_TRUE(receiver->isEnabled());
        EXPECT_LT(matches->findText("new_lamp", Qt::MatchContains), 0);
        EXPECT_FALSE(undo->isEnabled());
        QTest::keyClick(&dialog, Qt::Key_Z, Qt::ControlModifier);
        EXPECT_EQ(draft->revision(), revision + 2);
        doubleClick(center, "target", "cancelled", false);
        EXPECT_EQ(draft->revision(), revision + 2);
        EXPECT_EQ(draft->document().originalBytes(), before);
        doubleClick(center, "targetname", "new_switch", true);
        EXPECT_TRUE(center->text().contains("new_switch"));
        doubleClick(receiver, "targetname", "second_lamp", true);
        EXPECT_FALSE(receiver->isEnabled());
        undo->click();
        EXPECT_TRUE(receiver->isEnabled());
        EXPECT_TRUE(center->text().contains("new_switch"));
        undo->click();
        EXPECT_FALSE(undo->isEnabled());
        EXPECT_EQ(draft->document().originalBytes(), before);
        QTest::mouseClick(receiver, Qt::LeftButton);
        ASSERT_TRUE(QTest::qWaitFor([&] { return center->text().contains("lamp"); }));
        ASSERT_TRUE(sender->isVisible() && sender->isEnabled());
        auto menuAction = [&](const QString& text, bool edit) {
            QTimer::singleShot(0, &dialog, [&, text, edit] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                ASSERT_TRUE(menu);
                const auto close = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
                for (auto* action : menu->actions()) {
                    if (action->text() != text) continue;
                    menu->setActiveAction(action);
                    if (edit)
                        QTimer::singleShot(0, &dialog, [&] { change("target", "other", true); });
                    QTest::keyClick(menu, Qt::Key_Return);
                    return;
                }
                ADD_FAILURE() << "Graph context action missing";
            });
            const auto pos = sender->rect().center();
            QContextMenuEvent event(QContextMenuEvent::Mouse, pos, sender->mapToGlobal(pos));
            QApplication::sendEvent(sender, &event);
        };
        menuAction(uiText("属性…"), true);
        EXPECT_EQ(draft->firstValue(ids.value().first(), "target"), "other");
        EXPECT_FALSE(sender->isVisible());
        EXPECT_TRUE(center->text().contains("lamp"));
        undo->click();
        ASSERT_TRUE(sender->isVisible());
        EXPECT_EQ(draft->document().originalBytes(), before);
        menuAction(uiText("在地图中定位"), false);
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
    });
    EXPECT_EQ(editor->selectedEntity(), ids.value().first());
    EXPECT_EQ(draft->document().originalBytes(), before);
}
void graphDrag(QWidget* from, QWidget* to, const QString& capture = {}) {
    auto* board = from->parentWidget();
    const auto start = QPoint(from->width() - 10, from->height() / 2);
    const auto end = from->mapFromGlobal(to->mapToGlobal(QPoint(9, to->height() / 2)));
    QTest::mousePress(from, Qt::LeftButton, {}, start);
    QMouseEvent move(QEvent::MouseMove, end, from->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, {});
    QApplication::sendEvent(from, &move);
    if (!capture.isEmpty()) EXPECT_TRUE(board->window()->grab().save(capture));
    QTest::mouseRelease(from, Qt::LeftButton, {}, end);
}
QPoint graphWirePoint(QWidget* from, QWidget* to) {
    return QPoint((from->geometry().right() + to->x() - 7) / 2,
                  (from->geometry().center().y() + to->geometry().center().y()) / 2);
}
void graphDelay(QWidget* board, QPoint pos, const QString& seconds) {
    QTimer::singleShot(0, board, [seconds] {
        auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(input);
        input->setTextValue(seconds);
        input->accept();
    });
    QTest::mouseDClick(board, Qt::LeftButton, {}, pos);
}
void graphDetach(QWidget* board, QPoint pos, bool shared = false) {
    QTimer::singleShot(0, board, [board, shared] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu);
        const auto guard = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
        ASSERT_EQ(menu->actions().last()->text(), uiText("断开连接"));
        menu->setActiveAction(menu->actions().last());
        if (shared) QTimer::singleShot(0, board, [] {
            auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(warning);
            warning->button(QMessageBox::No)->click();
        });
        QTest::keyClick(menu, Qt::Key_Return);
    });
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, board->mapToGlobal(pos));
    QApplication::sendEvent(board, &event);
}
TEST_F(EditorLayoutTest, EntityGraphDragsButtonToDoorChangesDelayDisconnectsAndRedoes) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const int world = draft->entityIdAt(0);
    const int index = int(draft->document().entities().first().brushes.size());
    ASSERT_TRUE(draft->addBox({0,0,0}, {16,16,32}, "GRID"));
    auto button = gams::fixtures::bindBrush(*draft, world, index, "func_button");
    ASSERT_TRUE(button);
    ASSERT_TRUE(draft->addBox({32,0,0}, {64,16,64}, "GRID"));
    auto door = gams::fixtures::bindBrush(*draft, world, index, "func_door");
    ASSERT_TRUE(door);
    const auto from = button.value().first, to = door.value().first;
    studio->refreshDraft();
    editor->locateEntity(from, false);
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* target = dialog.findChild<QAbstractButton*>("graphOut");
        auto* pin = dialog.findChild<QAbstractButton*>("graphPin");
        auto* add = dialog.findChild<QPushButton*>("graphAdd");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* redo = dialog.findChild<QPushButton*>("graphRedo");
        auto* status = dialog.findChild<QLabel*>("graphStatus");
        ASSERT_TRUE(board && center && target && pin && add && undo && redo && status);
        ASSERT_TRUE(center->text().contains("func_button"));
        QTimer::singleShot(0, &dialog, [&] {
            auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(picker && picker != &dialog);
            const auto guard = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
            auto* query = picker->findChild<QLineEdit*>("graphPickSearch");
            auto* list = picker->findChild<QListView*>("graphPickList");
            ASSERT_TRUE(query && list);
            query->setText("FUNC_DOOR");
            ASSERT_EQ(list->model()->rowCount(), 1);
            picker->accept();
        });
        add->click();
        ASSERT_TRUE(pin->isVisible() && pin->text().contains("func_door"));
        graphDrag(pin, center);
        EXPECT_TRUE(status->text().contains("func_door"));
        EXPECT_EQ(draft->revision(), revision);
        auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        graphDrag(center, pin, screenshots.isEmpty() ? QString() : QDir(screenshots).filePath("drag.png"));
        ASSERT_EQ(draft->revision(), revision + 1);
        const auto name = draft->firstValue(to, "targetname");
        EXPECT_TRUE(name.startsWith("door_"));
        EXPECT_EQ(draft->firstValue(from, "target"), name);
        EXPECT_TRUE(target->isVisible() && target->text().contains(name));
        EXPECT_FALSE(pin->isVisible());
        const auto connected = draft->document().originalBytes();
        undo->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        ASSERT_TRUE(pin->isVisible() && redo->isEnabled());
        ASSERT_TRUE(QTest::qWaitFor([&] { return dialog.isActiveWindow(); }));
        QTest::keyClick(&dialog, Qt::Key_Y, Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor([&] { return draft->revision() == revision + 3; }));
        EXPECT_EQ(draft->document().originalBytes(), connected);
        const auto pos = graphWirePoint(center, target);
        graphDelay(board, pos, "-1");
        EXPECT_EQ(draft->revision(), revision + 3);
        graphDelay(board, pos, "1.25");
        ASSERT_EQ(draft->firstValue(from, "delay"), "1.25");
        EXPECT_TRUE(target->text().contains("1.25 s"));
        if (!screenshots.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("connected.png")));
        graphDetach(board, pos);
        EXPECT_TRUE(draft->firstValue(from, "target").isEmpty());
        EXPECT_EQ(draft->firstValue(from, "delay"), "1.25");
        EXPECT_EQ(draft->firstValue(to, "targetname"), name);
        ASSERT_TRUE(pin->isVisible() && !target->isVisible());
        undo->click();
        EXPECT_EQ(draft->firstValue(from, "target"), name);
        undo->click();
        EXPECT_EQ(draft->document().originalBytes(), connected);
        graphDelay(board, pos, "2");
        EXPECT_FALSE(redo->isEnabled());
        undo->click();
        undo->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname","light"},{"origin","0 0 64"}}));
        graphDrag(center, pin);
        EXPECT_TRUE(draft->firstValue(to, "targetname").isEmpty());
        EXPECT_EQ(dialog.result(), QDialog::Rejected);
    });
}
TEST_F(EditorLayoutTest, EntityGraphEditsOnlyChosenTimedPairAndProtectsSharedTargets) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","multi_manager"},{"origin","0 0 16"},{"lamp","1"},{"lamp#1","2"}},
        {{"classname","light"},{"origin","0 0 32"},{"targetname","lamp"}},
        {{"classname","light"},{"origin","0 0 48"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    studio->refreshDraft();
    const auto manager = ids.value().first();
    editor->locateEntity(ids.value().last(), false);
    const auto before = draft->document().originalBytes();
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto incoming = dialog.findChildren<QAbstractButton*>("graphIn");
        auto* next = dialog.findChild<QToolButton*>("graphInNext");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        ASSERT_TRUE(board && center && next && undo && incoming.size() >= 2);
        if (!incoming[1]->isVisible()) next->click();
        auto* card = incoming[1]->isVisible() ? incoming[1] : incoming[0];
        ASSERT_TRUE(card->text().contains("lamp#1"));
        if (incoming[1]->isVisible()) {
            const QPoint overlap(center->x() - 8, center->geometry().center().y());
            QTest::mouseMove(board, overlap);
            EXPECT_NE(board->cursor().shape(), Qt::PointingHandCursor);
        }
        const auto pos = graphWirePoint(card, center);
        graphDelay(board, pos, "4.5");
        EXPECT_EQ(draft->firstValue(manager, "lamp"), "1");
        EXPECT_EQ(draft->firstValue(manager, "lamp#1"), "4.5");
        const auto rev = draft->revision();
        graphDetach(board, pos, true);
        EXPECT_EQ(draft->revision(), rev);
        undo->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
    });
}
TEST_F(EditorLayoutTest, EntityGraphAddsTimedOutputOnLaterPageAndRefusesToOverwriteTarget) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","multi_manager"},{"origin","0 0 16"},{"a","1"},{"b","2"},{"c","3"},{"d","4"},{"e","5"}},
        {{"classname","trigger_relay"},{"origin","0 0 32"}},
        {{"classname","trigger_auto"},{"origin","0 0 48"},{"target","keep_me"}}
    });
    ASSERT_TRUE(ids);
    studio->refreshDraft();
    const auto before = draft->document().originalBytes();
    editor->locateEntity(ids.value().first(), false);
    inspectDialog(window, "entityGraph", [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* add = dialog.findChild<QPushButton*>("graphAdd");
        auto* prev = dialog.findChild<QToolButton*>("graphOutPrev");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* status = dialog.findChild<QLabel*>("graphStatus");
        ASSERT_TRUE(board && center && add && prev && undo && status);
        QTimer::singleShot(0, &dialog, [&] {
            auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(picker && picker != &dialog);
            const auto guard = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
            auto* query = picker->findChild<QLineEdit*>("graphPickSearch");
            auto* list = picker->findChild<QListView*>("graphPickList");
            ASSERT_TRUE(query && list);
            query->setText("trigger_");
            list->selectAll();
            picker->accept();
        });
        add->click();
        auto* relay = dialog.findChild<QAbstractButton*>("graphPin");
        auto* automatic = relay;
        for (auto* pin : dialog.findChildren<QAbstractButton*>("graphPin")) {
            if (pin->text().contains("trigger_relay")) relay = pin;
            if (pin->text().contains("trigger_auto")) automatic = pin;
        }
        ASSERT_TRUE(relay && automatic && relay != automatic);
        graphDrag(automatic, center);
        EXPECT_TRUE(status->text().contains("keep_me"));
        EXPECT_EQ(draft->document().originalBytes(), before);
        graphDrag(center, relay);
        ASSERT_TRUE(prev->isEnabled() && prev->isVisible());
        const auto name = draft->firstValue(ids.value()[1], "targetname");
        ASSERT_TRUE(name.startsWith("relay_"));
        ASSERT_EQ(draft->firstValue(ids.value()[0], name), "0");
        QAbstractButton* output = nullptr;
        for (auto* card : dialog.findChildren<QAbstractButton*>("graphOut"))
            if (card->isVisible() && card->text().contains(name)) output = card;
        ASSERT_TRUE(output);
        const auto pos = graphWirePoint(center, output);
        graphDelay(board, pos, "0.7");
        EXPECT_EQ(draft->firstValue(ids.value()[0], name), "0.7");
        graphDetach(board, pos);
        EXPECT_EQ(managerOutputs(*draft, ids.value()[0]).size(), 5);
        EXPECT_EQ(draft->firstValue(ids.value()[1], "targetname"), name);
        for (int i = 0; i < 3; ++i) undo->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
    });
}
TEST_F(EditorLayoutTest, ReportFiltersLocatesHidesAndEditsWorldAtomically) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = draft->document().originalBytes();
    const auto originalRevision = draft->revision();
    const int light = draft->entityIdAt(2);
    inspectEntities(window, [&](QWidget& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("reportEntities");
        ASSERT_TRUE(table);
        EXPECT_EQ(table->rowCount(),3);
        auto* count = dialog.findChild<QLabel*>("reportEntityCount");
        auto* classes = dialog.findChild<QComboBox*>("reportClassFilter");
        ASSERT_TRUE(count && classes);
        EXPECT_TRUE(count->text().contains("3 / 共 3"));
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!shots.isEmpty()) EXPECT_TRUE(dialog.grab().save(shots+"/entity-report.png"));
        classes->setCurrentText("worldspawn");
        EXPECT_EQ(table->rowCount(),1);
        EXPECT_TRUE(count->text().contains("1 / 共 3"));
        classes->setCurrentIndex(0);
        dialog.findChild<QLineEdit*>("entitySearch")->setText("_light");
        ASSERT_EQ(table->rowCount(),1);
        ASSERT_EQ(table->item(0,0)->data(Qt::UserRole).toInt(),light);
        auto click = [&](QString text) {
            for (auto* button : dialog.findChildren<QPushButton*>()) {
                if (button->text()==text) { button->click(); return; }
            }
            ADD_FAILURE() << text.toStdString();
        };
        click("隐藏");
        EXPECT_TRUE(editor->isEntityHidden(light));
        auto* hidden = dialog.findChild<QCheckBox*>("includeHiddenEntities");
        hidden->setChecked(false);
        EXPECT_EQ(table->rowCount(),0);
        EXPECT_TRUE(count->text().contains("0 / 共 3"));
        hidden->setChecked(true);
        click("转到");
    });
    EXPECT_EQ(editor->selectedEntity(), light);
    EXPECT_FALSE(editor->isEntityHidden(light));
    EXPECT_EQ(draft->revision(),originalRevision);
    for (bool accept : {false,true}) inspectDialog(window,"mapProperties",[&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(table);
        for (auto* button : dialog.findChildren<QPushButton*>()) if (button->text()=="添加属性") button->click();
        const int row = table->rowCount()-1;
        table->setFocus();
        table->item(row,0)->setText("message");
        table->item(row,1)->setText("QA room");
        auto* buttons = dialog.findChild<QDialogButtonBox*>();
        buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        EXPECT_EQ(draft->revision(), originalRevision + (accept ? 1 : 0));
    });
    EXPECT_EQ(draft->firstValue(draft->entityIdAt(0),"message"),"QA room");
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(),before);
}
TEST_F(EditorLayoutTest, ToolRailSwitchesObjectAndTextureControls) {
    Window window;
    openRoom(window);
    auto* dock = window.findChild<QDockWidget*>("mapPropertiesDock");
    auto* rail = window.findChild<QToolBar*>("mapToolsBar");
    auto* point = dock->findChild<QComboBox*>("editorPointClass");
    auto* shape = dock->findChild<QComboBox*>("brushPrimitive");
    auto* texture = dock->findChild<QLineEdit*>("toolMaterial");
    ASSERT_TRUE(point && shape && texture && rail);
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = draft->revision();
    auto select = [&](QString name) {
        for (auto* action : rail->actions()) {
            if (action->text() != name) continue;
            action->trigger();
            QApplication::processEvents();
            return;
        }
        ADD_FAILURE() << name.toStdString();
    };
    select("放置实体");
    EXPECT_TRUE(point->isVisible());
    EXPECT_FALSE(shape->isVisible());
    capture(window, "tool-entity.png");
    point->setCurrentText("info_target");
    select("绘制方块");
    EXPECT_TRUE(shape->isVisible());
    EXPECT_FALSE(point->isVisible());
    shape->setCurrentIndex(2);
    capture(window, "tool-solid.png");
    select("纹理应用模式");
    auto* palette = window.findChild<QDockWidget*>("mapTextureDock");
    ASSERT_TRUE(palette && palette->isVisible());
    EXPECT_TRUE(dock->findChild<QLabel*>("toolMaterialPreview")->isVisible());
    EXPECT_FALSE(texture->isVisible());
    palette->hide();
    EXPECT_TRUE(texture->isVisible());
    EXPECT_FALSE(shape->isVisible());
    EXPECT_FALSE(point->isVisible());
    texture->setText("BRICK");
    capture(window, "tool-texture.png");
    EXPECT_EQ(window.findChild<QLineEdit*>("activeMaterial")->text(), "BRICK");
    select("放置实体");
    EXPECT_EQ(point->currentText(), "info_target");
    EXPECT_FALSE(texture->isVisible());
    select("绘制方块");
    EXPECT_EQ(shape->currentIndex(), 2);
    EXPECT_EQ(draft->revision(), before);
}
TEST_F(EditorLayoutTest, FloatingPropertiesFollowMapClicksAndUndoThePreviousEntity) {
    Window window;
    window.resize(1280, 800);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto a = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "-80 0 32"},
                                                           {"targetname", "before"}});
    const auto b = draft->createPoint(draft->revision(), {{"classname", "info_target"}, {"origin", "80 0 32"},
                                                           {"targetname", "other"}});
    ASSERT_TRUE(a && b);
    studio->refreshDraft();
    QApplication::processEvents();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top && top->isVisible());
    const auto scale = std::min(2., .82 * std::min(top->width() / 256., top->height() / 128.));
    auto click = [&](int x, int y = 0) {
        QTest::mouseClick(top, Qt::LeftButton, {}, {qRound(top->width() / 2. + x * scale),
                                                     qRound(top->height() / 2. - y * scale)});
        QApplication::processEvents();
    };
    click(-80);
    ASSERT_EQ(editor->selectedEntity(), a.value());
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    trigger(window, "selectionProperties");
    auto* dialog = editor->findChild<QDialog*>("objectProperties");
    ASSERT_TRUE(dialog && dialog->isVisible() && !dialog->isModal());
    EXPECT_EQ(QApplication::activeModalWidget(), nullptr);
    auto currentClass = [&] {
        auto* box = dialog->findChild<QComboBox*>("objectClass");
        return box ? box->currentText() : QString{};
    };
    auto field = [&](const QString& key) -> QTableWidgetItem* {
        auto* table = dialog->findChild<QTableWidget*>("mapFields");
        if (!table) return nullptr;
        const auto rows = table->findItems(key, Qt::MatchExactly);
        return rows.size() == 1 ? table->item(rows.first()->row(), 1) : nullptr;
    };
    ASSERT_EQ(currentClass(), "light");
    auto* table = dialog->findChild<QTableWidget*>("mapFields");
    ASSERT_TRUE(table && field("targetname") && field("_light"));
    field("_light")->setText("255 170 80 200");
    table->setCurrentItem(field("targetname"));
    table->editItem(table->currentItem());
    auto* input = table->findChild<QLineEdit*>();
    ASSERT_TRUE(input);
    input->selectAll();
    QTest::keyClicks(input, "after");
    click(80);
    ASSERT_TRUE(QTest::qWaitFor([&] { return currentClass() == "info_target"; }));
    EXPECT_EQ(editor->selectedEntity(), b.value());
    EXPECT_EQ(draft->firstValue(a.value(), "targetname"), "after");
    EXPECT_EQ(draft->firstValue(a.value(), "_light"), "255 170 80 200");
    EXPECT_EQ(draft->firstValue(b.value(), "targetname"), "other");
    EXPECT_EQ(draft->revision(), revision + 1);
    EXPECT_TRUE(dialog->isVisible());
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) {
        ASSERT_TRUE(QDir().mkpath(dir));
        EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath("entity-b.png")));
    }
    dialog->activateWindow();
    ASSERT_TRUE(QTest::qWaitFor([&] { return dialog->isActiveWindow(); }));
    QTest::keyClick(dialog, Qt::Key_Z, Qt::ControlModifier);
    ASSERT_TRUE(QTest::qWaitFor([&] { return draft->revision() == revision + 2; }));
    EXPECT_EQ(draft->document().originalBytes(), before);
    EXPECT_EQ(editor->selectedEntity(), b.value());
    editor->undo(true);
    click(-80);
    ASSERT_TRUE(QTest::qWaitFor([&] { return currentClass() == "light"; }));
    ASSERT_TRUE(field("targetname"));
    EXPECT_EQ(field("targetname")->text(), "after");
    click(0, 48);
    ASSERT_TRUE(QTest::qWaitFor([&] { return currentClass().isEmpty(); }));
    EXPECT_TRUE(dialog->isVisible());
    EXPECT_TRUE(dialog->findChild<QLabel*>("emptyProperties")->isVisible());
    EXPECT_EQ(draft->revision(), revision + 3);
    click(80);
    EXPECT_EQ(currentClass(), "info_target");
    EXPECT_EQ(editor->findChildren<QDialog*>("objectProperties").size(), 1);
    dialog->reject();
}

TEST_F(EditorLayoutTest, FloatingPropertiesRejectInvalidFlagsAndRefreshAfterMapUndo) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto door = draft->convertBrushes({{draft->entityIdAt(0), 0}}, "func_door");
    ASSERT_TRUE(door && !door.value().isEmpty());
    const auto id = door.value().cbegin()->first;
    const auto point = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "16 0 32"}});
    ASSERT_TRUE(point);
    studio->refreshDraft();
    editor->locateEntity(id, true);
    const auto revision = draft->revision();
    const auto before = draft->document().originalBytes();
    trigger(window, "selectionProperties");
    auto* dialog = editor->findChild<QDialog*>("objectProperties");
    ASSERT_TRUE(dialog && dialog->isVisible());
    auto flags = [&]() -> QTableWidgetItem* {
        auto* table = dialog->findChild<QTableWidget*>("mapFields");
        if (!table) return nullptr;
        const auto keys = table->findItems("spawnflags", Qt::MatchExactly);
        return keys.size() == 1 ? table->item(keys.first()->row(), 1) : nullptr;
    };
    ASSERT_TRUE(flags());
    const auto initial = flags()->text();
    flags()->setText("bad");
    editor->locateEntity(point.value(), false);
    QApplication::processEvents();
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(editor->selectedEntity(), id);
    ASSERT_TRUE(flags());
    EXPECT_EQ(flags()->text(), "bad");
    flags()->setText("64");
    editor->locateEntity(point.value(), false);
    QApplication::processEvents();
    EXPECT_EQ(draft->firstValue(id, "spawnflags"), "64");
    EXPECT_EQ(editor->selectedEntity(), point.value());
    editor->locateEntity(id, false);
    QApplication::processEvents();
    ASSERT_TRUE(flags());
    EXPECT_EQ(flags()->text(), "64");
    window.activateWindow();
    auto* top = editor->findChild<QWidget*>("topView");
    top->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return window.isActiveWindow(); }));
    QTest::keyClick(top, Qt::Key_Z, Qt::ControlModifier);
    ASSERT_TRUE(QTest::qWaitFor([&] { return flags() && flags()->text() == initial; }));
    EXPECT_EQ(editor->selectedEntity(), id);
    EXPECT_EQ(draft->document().originalBytes(), before);
    EXPECT_EQ(draft->revision(), revision + 2);
    dialog->reject();
}

TEST_F(EditorLayoutTest, PropertySourceFollowsClickedFieldAndClassWithoutEditingMap) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto game = dir.filePath("game.fgd"), common = dir.filePath("common.fgd");
    ASSERT_TRUE(writeFile(common, "@BaseClass = Light [power(integer) : \"Power\" : 8 : \"Use <watts> here.\"]"));
    QByteArray schema = "@include \"common.fgd\"\n@PointClass base(Light) = light [mode(choices) : \"Mode\" : 0 = [0 : \"Off\" 1 : \"On\"]]\n"
                        "@PointClass = info_target [power(integer) : \"Power\" : 16]\n";
    for (int i = 0; i < 48; ++i)
        schema += "@PointClass = fixture_" + QByteArray::number(i) + " []\n";
    ASSERT_TRUE(writeFile(game, schema));
    ASSERT_TRUE(studio->importFgds({game}, {}));
    auto* draft = studio->activeDraft();
    auto light = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "16 0 32"},
                                    {"power", "23"}, {"_tb_name", "black wall"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(), true);
    const auto before = draft->revision();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        auto* classes = dialog.findChild<QComboBox*>("objectClass");
        auto* source = dialog.findChild<QLabel*>("objectFieldSource");
        ASSERT_TRUE(table && classes && source);
        auto* details = dialog.findChild<QPlainTextEdit*>("objectFieldHelp");
        ASSERT_TRUE(details);
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        classes->showPopup();
        QApplication::processEvents();
        auto* list = classes->view();
        EXPECT_GT(classes->count(), 48);
        EXPECT_TRUE(classes->currentData(Qt::ToolTipRole).toString().isEmpty());
        EXPECT_TRUE(dialog.findChild<QLabel*>("objectClassSource")->toolTip().contains("game.fgd"));
        EXPECT_GT(list->verticalScrollBar()->maximum(), 0);
        EXPECT_TRUE(QTest::qWaitFor([&] { return list->verticalScrollBar()->isVisible(); }, 1200));
        EXPECT_LE(list->viewport()->height(), 10 * list->sizeHintForRow(0) + 2);
        if (!shots.isEmpty()) EXPECT_TRUE(list->window()->grab().save(QDir(shots).filePath("class-menu.png")));
        list->scrollToBottom();
        EXPECT_GT(list->verticalScrollBar()->value(), 0);
        classes->hidePopup();
        auto click = [&](QString key, int column) {
            auto items = table->findItems(key, Qt::MatchExactly);
            ASSERT_EQ(items.size(), 1);
            auto* cell = table->item(items.first()->row(), column);
            table->scrollToItem(cell);
            QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualItemRect(cell).center());
            QApplication::processEvents();
        };
        click("classname", 0);
        EXPECT_TRUE(source->isVisible());
        EXPECT_TRUE(source->text().contains("game.fgd"));
        click("power", 1);
        EXPECT_TRUE(details->toPlainText().contains("Use <watts> here."));
        EXPECT_TRUE(source->text().contains("common.fgd"));
        EXPECT_TRUE(source->toolTip().contains(QFileInfo(common).canonicalFilePath()));
        if (!shots.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(shots).filePath("field-source.png")));
        auto* help = dialog.findChild<QPushButton*>("objectHelp");
        ASSERT_TRUE(help);
        help->click();
        auto* page = dialog.findChild<QTextBrowser*>("entityHelpPage");
        ASSERT_TRUE(page && page->isVisible());
        EXPECT_TRUE(page->toPlainText().contains("Use <watts> here."));
        EXPECT_TRUE(page->toPlainText().contains("1 = On"));
        page->window()->close();
        click("_tb_name", 0);
        EXPECT_FALSE(details->toPlainText().contains("Use <watts> here."));
        EXPECT_FALSE(source->text().contains(".fgd"));
        EXPECT_TRUE(source->toolTip().isEmpty());
        click("mode", 0);
        EXPECT_TRUE(source->text().contains("game.fgd"));
        click("power", 0);
        dialog.findChild<QPushButton*>("objectSmart")->click();
        EXPECT_TRUE(source->text().contains("common.fgd"));
        classes->setCurrentText("info_target");
        EXPECT_FALSE(details->toPlainText().contains("Use <watts> here."));
        EXPECT_TRUE(details->toPlainText().contains("16"));
        EXPECT_TRUE(source->text().contains("game.fgd"));
        EXPECT_FALSE(source->text().contains("common.fgd"));
        dialog.reject();
    });
    EXPECT_EQ(draft->revision(), before);
}
TEST_F(EditorLayoutTest, ObjectHelpShowsWholeEntityWithoutSelectionAndFollowsStagedClass) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto player = draft->createPoint(draft->revision(), {{"classname", "info_player_start"},
                                          {"origin", "16 0 32"}, {"_tb_layer", "166"}});
    ASSERT_TRUE(player);
    studio->refreshDraft();
    editor->locateEntity(player.value(), true);
    const auto revision = draft->revision();
    QPointer<QDialog> reference;
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* help = dialog.findChild<QPushButton*>("objectHelp");
        auto* classes = dialog.findChild<QComboBox*>("objectClass");
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(help && classes && table);
        table->setCurrentItem(nullptr);
        QTest::mouseClick(help, Qt::LeftButton);
        QApplication::processEvents();
        reference = dialog.findChild<QDialog*>("entityHelp");
        ASSERT_TRUE(reference && reference->isVisible() && !reference->isModal());
        auto* page = reference->findChild<QTextBrowser*>("entityHelpPage");
        auto* search = reference->findChild<QLineEdit*>("entityHelpSearch");
        ASSERT_TRUE(page && page->isReadOnly() && search);
        const auto text = page->toPlainText();
        EXPECT_TRUE(text.contains("info_player_start"));
        EXPECT_TRUE(text.contains("反恐精英出生点"));
        EXPECT_TRUE(text.contains("站立空间"));
        EXPECT_TRUE(text.contains("angles"));
        EXPECT_TRUE(text.contains("origin"));
        EXPECT_TRUE(text.contains("spawnflags"));
        EXPECT_TRUE(text.contains("_tb_layer"));
        EXPECT_FALSE(text.contains("双击属性值进行编辑"));
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!shots.isEmpty()) EXPECT_TRUE(reference->grab().save(QDir(shots).filePath("player-help.png")));
        classes->setCurrentText("cycler_sprite");
        QApplication::processEvents();
        EXPECT_TRUE(page->toPlainText().contains("循环精灵展示"));
        EXPECT_TRUE(page->toPlainText().contains("framerate"));
        EXPECT_TRUE(page->toPlainText().contains("renderfx"));
        EXPECT_FALSE(page->toPlainText().contains("反恐精英出生点"));
        if (!shots.isEmpty()) EXPECT_TRUE(reference->grab().save(QDir(shots).filePath("sprite-help.png")));
        search->setText("快速脉动");
        EXPECT_EQ(page->textCursor().selectedText(), "快速脉动");
        QTest::keyClick(search, Qt::Key_Escape);
        EXPECT_FALSE(reference->isVisible());
        EXPECT_TRUE(dialog.isVisible());
        help->click();
        EXPECT_TRUE(reference->isVisible());
        EXPECT_TRUE(search->text().isEmpty());
        EXPECT_EQ(dialog.findChildren<QDialog*>("entityHelp").size(), 1);
        dialog.reject();
    });
    EXPECT_TRUE(reference.isNull());
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->firstValue(player.value(), "classname"), "info_player_start");
}
TEST_F(EditorLayoutTest, RenderFxClickExplainsOnlyCurrentChoiceBelowTable) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto result = draft->convertBrushes({{draft->entityIdAt(0), 0}}, "func_illusionary");
    ASSERT_TRUE(result && !result.value().isEmpty());
    const auto id = result.value().cbegin()->first;
    studio->refreshDraft();
    editor->locateEntity(id, true);
    const auto revision = draft->revision();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        auto* details = dialog.findChild<QPlainTextEdit*>("objectFieldHelp");
        ASSERT_TRUE(table && details && details->isReadOnly() && details->isVisible());
        const auto rows = table->findItems("renderfx", Qt::MatchExactly);
        ASSERT_EQ(rows.size(), 1);
        auto* key = rows.first();
        auto* value = table->item(key->row(), 1);
        auto* box = qobject_cast<QComboBox*>(table->cellWidget(key->row(), 1));
        ASSERT_TRUE(box);
        for (const auto& tip : {key->toolTip(), value->toolTip(), box->toolTip()}) {
            EXPECT_FALSE(tip.contains("脉动"));
            EXPECT_FALSE(tip.contains('|'));
        }
        table->scrollToItem(key);
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualItemRect(key).center());
        QApplication::processEvents();
        const auto summary = details->toPlainText();
        EXPECT_TRUE(summary.contains("renderfx"));
        EXPECT_TRUE(summary.contains("选择闪烁、脉冲等附加显示效果"));
        EXPECT_TRUE(summary.contains("0 = 正常"));
        EXPECT_FALSE(summary.contains("快速脉动"));
        EXPECT_GT(details->mapTo(&dialog, QPoint()).y(), table->mapTo(&dialog, QPoint(0, table->height())).y());
        const auto size = dialog.size();
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!shots.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(shots).filePath("renderfx.png")));
        auto* help = dialog.findChild<QPushButton*>("objectHelp");
        ASSERT_TRUE(help);
        help->click();
        QApplication::processEvents();
        auto* page = dialog.findChild<QTextBrowser*>("entityHelpPage");
        ASSERT_TRUE(page && page->isVisible());
        EXPECT_TRUE(page->toPlainText().contains("2 = 快速脉动"));
        EXPECT_GT(page->verticalScrollBar()->maximum(), 0);
        EXPECT_GT(page->verticalScrollBar()->value(), 0);
        EXPECT_EQ(details->toPlainText(), summary);
        if (!shots.isEmpty()) EXPECT_TRUE(page->window()->grab().save(QDir(shots).filePath("effect-help.png")));
        page->window()->close();
        EXPECT_EQ(dialog.size(), size);
        table->setCurrentCell(0, 0);
        box->showPopup();
        EXPECT_EQ(details->toPlainText(), summary);
        box->hidePopup();
        value->setText("2");
        EXPECT_TRUE(details->toPlainText().contains("2 = 快速脉动"));
        EXPECT_FALSE(details->toPlainText().contains("0 = 正常"));
        EXPECT_EQ(dialog.size(), size);
        dialog.reject();
    });
    EXPECT_EQ(draft->revision(), revision);
}
TEST_F(EditorLayoutTest, FuncGroupShowsSourceForSelectedPropertyAndCustomKeys) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    const auto zhlt = QStringLiteral(GAMS_SOURCE_DIR "/resources/fgd-locales/zhlt.zh-CN.fgd");
    ASSERT_TRUE(studio->importFgds({csFgdChinese, zhlt}, {}));
    const auto& room = studio->activeDraft()->document();
    const auto brush = room.view(room.entities().first().brushes.first().span).toByteArray();
    const auto path = dir.filePath("group.map");
    const QByteArray map = R"({"classname" "worldspawn"}
        {"classname" "func_group"
        "_tb_type" "_tb_layer"
        "_tb_name" "black wall"
        "_tb_id" "261092"
        "_tb_layer_sort_index" "29"
        )" + brush + "\n}\n";
    ASSERT_TRUE(writeFile(path, map));
    ASSERT_TRUE(studio->openMap(path));
    auto* draft = studio->activeDraft();
    const auto id = draft->entityIdAt(1);
    editor->locateEntity(id, true);
    const auto before = draft->revision();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        auto* classes = dialog.findChild<QComboBox*>("objectClass");
        auto* source = dialog.findChild<QLabel*>("objectFieldSource");
        ASSERT_TRUE(table && classes && source);
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!shots.isEmpty()) {
            classes->showPopup();
            QApplication::processEvents();
            EXPECT_TRUE(classes->view()->window()->grab().save(QDir(shots).filePath("group-list.png")));
            classes->hidePopup();
        }
        const auto custom = table->findItems("_tb_type", Qt::MatchExactly);
        const auto choices = table->findItems("zhlt_noclip", Qt::MatchExactly);
        ASSERT_EQ(custom.size(), 1);
        ASSERT_EQ(choices.size(), 1);
        auto selectRow = [&](QTableWidgetItem* item) {
            table->scrollToItem(item);
            table->setFocus();
            QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualItemRect(item).center());
            QApplication::processEvents();
            EXPECT_EQ(table->currentRow(), item->row());
        };
        selectRow(custom.first());
        EXPECT_EQ(source->text(), uiText("当前 FGD 没有此字段定义。"));
        EXPECT_TRUE(source->toolTip().isEmpty());
        if (!shots.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(shots).filePath("group-custom.png")));
        auto* box = qobject_cast<QComboBox*>(table->cellWidget(choices.first()->row(), 1));
        ASSERT_TRUE(box);
        box->showPopup();
        QApplication::processEvents();
        EXPECT_EQ(source->toolTip(), QFileInfo(zhlt).canonicalFilePath());
        box->hidePopup();
        selectRow(choices.first());
        EXPECT_TRUE(source->text().contains("zhlt.zh-CN.fgd"));
        if (!shots.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(shots).filePath("group-field.png")));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->revision(), before);
}
TEST_F(EditorLayoutTest, ChineseLightDisplaysTranslatedFieldsAndKeepsMapValues) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    auto light = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "16 0 32"}, {"style", "10"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(), true);
    const auto before = draft->document().originalBytes();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        auto* classes = dialog.findChild<QComboBox*>("objectClass");
        ASSERT_TRUE(table && classes);
        EXPECT_EQ(classes->currentText(), "light");
        EXPECT_EQ(classes->toolTip(), "不可见点光源");
        auto* source = dialog.findChild<QLabel*>("objectClassSource");
        ASSERT_TRUE(source);
        EXPECT_TRUE(source->text().contains("counter-strike.zh-CN.fgd"));
        const auto fields = table->findItems("_light", Qt::MatchExactly);
        ASSERT_EQ(fields.size(), 1);
        EXPECT_EQ(fields.first()->data(Qt::UserRole + 1).toString(), "亮度");
        EXPECT_TRUE(fields.first()->toolTip().contains("FGD 默认值"));
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("light-chinese-fgd.png")));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->document().originalBytes(), before);
}
TEST_F(EditorLayoutTest, SlidingDoorChoicesShowZeroDefaultsAndPreserveLegacyValues) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto door = draft->convertBrushes({{draft->entityIdAt(0), 0}}, "func_door");
    ASSERT_TRUE(door && !door.value().isEmpty());
    const auto id = door.value().cbegin()->first;
    ASSERT_TRUE(draft->apply(draft->revision(), {
        {PairAction::Append, id, {}, "locked_sentence", "0"},
        {PairAction::Append, id, {}, "movesnd", ""}
    }));
    studio->refreshDraft();
    editor->locateEntity(id, true);
    const auto before = draft->document().originalBytes();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(table);
        for (const auto& [key, label] : {std::pair{"style", "正常"}, {"zhlt_lightflags", "正常"},
                {"zhlt_noclip", "否"}, {"locked_sentence", "无"}, {"unlocked_sentence", "无"},
                {"locked_sound", "无"}, {"unlocked_sound", "无"}, {"movesnd", "无声"}, {"stopsnd", "无声"}}) {
            SCOPED_TRACE(key);
            const auto rows = table->findItems(key, Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            const auto row = rows.first()->row();
            auto* box = qobject_cast<QComboBox*>(table->cellWidget(row, 1));
            ASSERT_TRUE(box);
            EXPECT_EQ(box->currentText(), label);
            EXPECT_EQ(box->currentData().toString(), "0");
            EXPECT_EQ(box->findText("0"), -1);
            EXPECT_EQ(box->findData(QStringLiteral("")), -1);
            EXPECT_EQ(table->item(row, 1)->text(), qstrcmp(key, "movesnd") == 0 ? "" : "0");
        }
        for (const auto& [key, value] : {std::pair{"speed", "100"}, {"wait", "4"},
                {"health", "0"}, {"lip", "0"}, {"dmg", "0"}, {"delay", "0"}}) {
            const auto rows = table->findItems(key, Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            EXPECT_EQ(table->item(rows.first()->row(), 1)->text(), value);
        }
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST_F(EditorLayoutTest, ChineseWallSwitchesUseYesAndNoWithOriginalValues) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto wall = draft->convertBrushes({{draft->entityIdAt(0), 0}}, "func_wall");
    ASSERT_TRUE(wall && !wall.value().isEmpty());
    const int id = wall.value().cbegin()->first;
    studio->refreshDraft();
    editor->locateEntity(id, true);
    const auto before = draft->document().originalBytes();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(table);
        for (const auto& [key, label] : {std::pair{"zhlt_noclip", "可穿过"}, std::pair{"zhlt_invisible", "不可见"}}) {
            const auto rows = table->findItems(key, Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            EXPECT_EQ(rows.first()->data(Qt::UserRole + 1).toString(), label);
            auto* choices = qobject_cast<QComboBox*>(table->cellWidget(rows.first()->row(), 1));
            ASSERT_TRUE(choices);
            EXPECT_EQ(choices->currentText(), "否");
            EXPECT_EQ(choices->currentData().toString(), "0");
            EXPECT_EQ(choices->findData(QStringLiteral("")), -1);
            const int yes = choices->findText("是");
            ASSERT_GE(yes, 0);
            EXPECT_EQ(choices->itemData(yes).toString(), "1");
            choices->setCurrentIndex(yes);
            choices->activated(yes);
        }
        EXPECT_EQ(draft->document().originalBytes(), before);
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("chinese-wall-switches.png")));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->firstValue(id, "zhlt_noclip"), "1");
    EXPECT_EQ(draft->firstValue(id, "zhlt_invisible"), "1");
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST_F(EditorLayoutTest, ChineseFgdUsesYesAndNoForSwitchesAndKeepsAnimationNames) {
    const auto catalog = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(catalog);
    const auto* sequence = catalog.value().field("hostage_entity", "sequence");
    ASSERT_TRUE(sequence);
    const auto label = [](const FgdField& field, const QString& value) -> QString {
        for (const auto& option : field.options)
            if (option.value == value) return option.label;
        return {};
    };
    for (const auto& [cls, key] : {std::pair{"worldspawn", "newunit"},
                                  std::pair{"game_player_equip", "item_longjump"},
                                  std::pair{"info_compile_parameters", "estimate"},
                                  std::pair{"info_compile_parameters", "verbose"},
                                  std::pair{"info_compile_parameters", "wadautodetect"},
                                  std::pair{"info_compile_parameters", "circus"}}) {
        SCOPED_TRACE(key);
        const auto* field = catalog.value().field(cls, key);
        ASSERT_TRUE(field && field->defaultValue);
        EXPECT_EQ(label(*field, {}), "否");
        EXPECT_EQ(label(*field, "0"), "否");
        EXPECT_EQ(label(*field, "1"), "是");
        EXPECT_EQ(*field->defaultValue, qstrcmp(key, "wadautodetect") == 0 ? "1" : "0");
    }
    EXPECT_EQ(sequence->defaultValue.value_or(QString{}), "27");
    EXPECT_EQ(label(*sequence, "0"), "行走");
    EXPECT_EQ(label(*sequence, "59"), "点头");
    EXPECT_EQ(label(*sequence, "60"), "摇头");
}

TEST_F(EditorLayoutTest, EmptyHostageSequenceDisplaysZeroWhileNewHostagesUseSequence27) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto entity = draft->createPoint(draft->revision(), {{"classname", "hostage_entity"}, {"origin", "0 0 32"}});
    ASSERT_TRUE(entity);
    for (bool legacy : {false, true}) {
        if (legacy)
            ASSERT_TRUE(draft->apply(draft->revision(), {{PairAction::Append, entity.value(), {}, "sequence", ""}}));
        studio->refreshDraft();
        editor->locateEntity(entity.value(), true);
        const auto before = draft->document().originalBytes();
        inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            const auto rows = table->findItems("sequence", Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            const int row = rows.first()->row();
            auto* box = qobject_cast<QComboBox*>(table->cellWidget(row, 1));
            ASSERT_TRUE(box);
            EXPECT_EQ(box->currentData().toString(), legacy ? "0" : "27");
            EXPECT_EQ(box->itemText(box->findData(QStringLiteral("0"))), "行走");
            EXPECT_EQ(box->findData(QStringLiteral("")), -1);
            EXPECT_EQ(table->item(row, 1)->text(), legacy ? "" : "27");
            dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        EXPECT_EQ(draft->document().originalBytes(), before);
    }
}

TEST_F(EditorLayoutTest, ObjectPropertiesShowsCompactOriginAndKeepsExactValue) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* draft = studio->activeDraft();
    const QString raw = "-14.9375 -1.90735e-06 0";
    auto light = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", raw}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(), true);
    const auto revision = draft->revision();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        auto* smart = dialog.findChild<QPushButton*>("objectSmart");
        ASSERT_TRUE(table && smart);
        const auto keys = table->findItems("origin", Qt::MatchExactly);
        ASSERT_EQ(keys.size(), 1);
        auto* value = table->item(keys.first()->row(), 1);
        const auto index = table->indexFromItem(value);
        class TextCapture final : public QProxyStyle {
          public:
            mutable QString text;
            void drawControl(ControlElement element, const QStyleOption* option, QPainter*, const QWidget*) const override {
                if (element == CE_ItemViewItem)
                    text = static_cast<const QStyleOptionViewItem*>(option)->text;
            }
        } capture;
        QWidget paintTarget;
        paintTarget.setStyle(&capture);
        QStyleOptionViewItem option;
        option.widget = &paintTarget;
        QPixmap pixmap(300, 30);
        QPainter painter(&pixmap);
        auto display = [&] {
            table->itemDelegateForIndex(index)->paint(&painter, option, index);
            return capture.text;
        };
        EXPECT_EQ(display(), "-14.94 0 0");
        value->setText("100.00 2.500 3");
        EXPECT_EQ(display(), "100 2.5 3");
        value->setText("1 missing 3");
        EXPECT_EQ(display(), "1 missing 3");
        value->setText(raw);
        smart->setChecked(false);
        EXPECT_EQ(display(), raw);
        smart->setChecked(true);
        table->setCurrentItem(value);
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty())
            EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("origin-display.png")));
        table->editItem(value);
        auto* input = table->findChild<QLineEdit*>();
        ASSERT_TRUE(input);
        EXPECT_EQ(input->text(), raw);
        if (!dir.isEmpty())
            EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("origin-edit.png")));
        QTest::keyClick(input, Qt::Key_Return);
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->firstValue(light.value(), "origin"), raw);
}

TEST_F(EditorLayoutTest, SparseLightShowsEveryFgdFieldInBothModes) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->importFgds(bundledGameFgds("Counter-Strike")));
    auto* draft = studio->activeDraft();
    auto light = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "16 0 32"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(), true);
    const auto revision = draft->revision();
    const auto before = draft->document().originalBytes();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        auto* toggle = dialog.findChild<QPushButton*>("objectSmart");
        ASSERT_TRUE(table && toggle);
        const auto cls = studio->catalog().classes().value("light");
        ASSERT_TRUE(cls.fields.contains("_light") && cls.fields.contains("style") && cls.fields.contains("targetname"));
        for (bool smart : {true, false}) {
            toggle->setChecked(smart);
            for (const auto& field : cls.fields) {
                const auto matches = table->findItems(field.key, Qt::MatchExactly);
                ASSERT_EQ(matches.size(), 1) << field.key.toStdString();
                EXPECT_FALSE(table->isRowHidden(matches.first()->row()));
            }
            const auto row = table->findItems("_light", Qt::MatchExactly).first()->row();
            EXPECT_EQ(table->item(row, 1)->text(), "255 255 255 200");
            EXPECT_TRUE(table->item(row, 0)->toolTip().contains("Brightness"));
        }
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty())
            EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("light-fgd-properties.png")));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST_F(EditorLayoutTest, FgdPropertiesFollowClassAndCommitOnlyEditedValues) {
    QTemporaryDir dir;
    const auto path = dir.filePath("objects.fgd");
    ASSERT_TRUE(writeFile(path, R"(@BaseClass = Shared [title(string) : "Title" : "new"]
        @PointClass base(Shared) = first [oldkey(string) : "Old" : "first" scratch(string)]
        @PointClass base(Shared) = second [newkey(integer) : "New" : 42 spawnflags(flags) = [1 : "A" : 1 4 : "B" : 1]]
    )"));
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->importFgds({path}));
    auto* draft = studio->activeDraft();
    auto entity = draft->createPoint(draft->revision(), {{"classname", "first"}, {"origin", "16 0 32"},
        {"TITLE", "saved"}, {"custom", "kept"}});
    ASSERT_TRUE(entity);
    studio->refreshDraft();
    editor->locateEntity(entity.value(), true);
    const auto before = draft->document().originalBytes();
    for (bool accept : {false, true}) {
        inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            auto* cls = dialog.findChild<QComboBox*>("objectClass");
            ASSERT_TRUE(table && cls);
            auto* summary = editor->findChild<QLabel*>("editorSelectionInfo");
            ASSERT_TRUE(summary);
            EXPECT_TRUE(summary->text().contains("objects.fgd"));
            EXPECT_TRUE(summary->toolTip().contains("objects.fgd"));
            auto value = [&](const QString& key) -> QTableWidgetItem* {
                const auto matches = table->findItems(key, Qt::MatchFixedString);
                return matches.size() == 1 ? table->item(matches.first()->row(), 1) : nullptr;
            };
            ASSERT_TRUE(value("title") && value("scratch") && value("oldkey"));
            EXPECT_EQ(value("title")->text(), "saved");
            value("scratch")->setText("staged");
            cls->setCurrentText("second");
            EXPECT_FALSE(value("oldkey"));
            ASSERT_TRUE(value("newkey") && value("scratch") && value("spawnflags"));
            EXPECT_EQ(value("newkey")->text(), "42");
            EXPECT_EQ(value("scratch")->text(), "staged");
            value("newkey")->setText("64");
            dialog.findChild<QTabWidget*>()->setCurrentIndex(1);
            auto* flagA = dialog.findChild<QCheckBox*>("spawnFlag1");
            auto* flagB = dialog.findChild<QCheckBox*>("spawnFlag4");
            ASSERT_TRUE(flagA && flagB);
            EXPECT_EQ(flagA->text(), "A");
            EXPECT_EQ(flagB->text(), "B");
            EXPECT_TRUE(flagA->isChecked() && flagB->isChecked());
            dialog.findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        if (!accept) EXPECT_EQ(draft->document().originalBytes(), before);
    }
    EXPECT_EQ(draft->firstValue(entity.value(), "classname"), "second");
    EXPECT_EQ(draft->firstValue(entity.value(), "newkey"), "64");
    EXPECT_EQ(draft->firstValue(entity.value(), "scratch"), "staged");
    EXPECT_EQ(draft->firstValue(entity.value(), "TITLE"), "saved");
    EXPECT_EQ(draft->firstValue(entity.value(), "custom"), "kept");
    EXPECT_EQ(draft->document().entities()[draft->rowOfEntity(entity.value())].pairs.size(), 6);
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST_F(EditorLayoutTest, ObjectPropertyChoicesDisplayLabelsAndStoreMapValues) {
    QTemporaryDir dir;
    const auto path = dir.filePath("choices.fgd");
    ASSERT_TRUE(writeFile(path, R"(@BaseClass = RenderFields [
        rendermode(choices) : "Render Mode" : 0 = [0 : "Normal - no light" 5 : "Additive"]
        renderfx(choices) : "Render FX" : 0 = [0 : "Normal" 1 : "Pulse"]
    ]
    @PointClass base(RenderFields) = cycler_sprite [])"));
    Window w;
    openRoom(w);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({path}));
    auto* d = studio->activeDraft();
    auto entity = d->createPoint(d->revision(), {{"classname","cycler_sprite"},{"origin","0 0 16"},{"rendermode","27"}});
    ASSERT_TRUE(entity);
    studio->refreshDraft();
    editor->locateEntity(entity.value(), true);
    for (bool accept : {false,true}) {
        inspectDialog(w,"selectionProperties",[&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            const auto keys = table->findItems("rendermode",Qt::MatchExactly);
            ASSERT_EQ(keys.size(),1);
            const auto row = keys.first()->row();
            const auto fx = table->findItems("renderfx",Qt::MatchExactly);
            ASSERT_EQ(fx.size(),1);
            const auto fxRow = fx.first()->row();
            auto* smart = dialog.findChild<QPushButton*>("objectSmart");
            ASSERT_TRUE(smart);
            smart->click();
            EXPECT_EQ(table->cellWidget(row, 1), nullptr);
            EXPECT_EQ(table->item(row, 1)->text(), "27");
            smart->click();
            auto* choices = qobject_cast<QComboBox*>(table->cellWidget(row, 1));
            auto* effect = qobject_cast<QComboBox*>(table->cellWidget(fxRow, 1));
            ASSERT_TRUE(choices && effect);
            table->setCurrentCell(fxRow, 0);
            EXPECT_EQ(choices->currentData().toString(),"27");
            QTest::mouseClick(choices, Qt::LeftButton, {}, QPoint(choices->width()-8, choices->height()/2));
            ASSERT_TRUE(choices->view()->isVisible());
            auto* list = choices->view();
            const auto option = list->model()->index(choices->findText("Additive"), 0);
            ASSERT_TRUE(option.isValid());
            // Allow the native popup to finish opening before measuring its item.
            QTest::qWait(QApplication::doubleClickInterval() + 10);
            list->scrollTo(option);
            QTRY_VERIFY(list->viewport()->rect().contains(list->visualRect(option).center()));
            const auto position = list->visualRect(option).center();
            QTest::mouseMove(list->viewport(), position);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, position);
            QTRY_VERIFY(!list->isVisible());
            EXPECT_EQ(choices->currentText(), "Additive");
            EXPECT_EQ(table->item(row,1)->text(),"5") << choices->currentData().toString().toStdString();
            EXPECT_EQ(effect->currentData().toString(),"0");
            EXPECT_EQ(table->currentRow(), row);
            dialog.findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        EXPECT_EQ(d->firstValue(entity.value(),"rendermode"),accept ? "5" : "27");
    }
}
TEST_F(EditorLayoutTest, ObjectPropertiesPaletteStagesRenderColorAndKeepsRawRgbEditable) {
    loadUiLanguage(prefs);
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto entity = draft->createPoint(draft->revision(), {{"classname", "cycler"}, {"origin", "0 0 16"}});
    ASSERT_TRUE(entity);
    studio->refreshDraft();
    editor->locateEntity(entity.value(), true);
    const auto revision = draft->revision();
    const auto before = draft->document().originalBytes();
    const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");

    for (int visit = 0; visit < 3; ++visit) {
        inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            auto* smart = dialog.findChild<QPushButton*>("objectSmart");
            ASSERT_TRUE(table && smart);
            const auto keys = table->findItems("rendercolor", Qt::MatchExactly);
            ASSERT_EQ(keys.size(), 1);
            const int row = keys.first()->row();
            auto* value = table->item(row, 1);
            auto* button = qobject_cast<QToolButton*>(table->cellWidget(row, 2));
            ASSERT_TRUE(value && button);
            EXPECT_TRUE(value->flags() & Qt::ItemIsEditable);
            EXPECT_EQ(value->text(), "0 0 0");
            auto swatch = [&] {
                const auto image = button->icon().pixmap(16, 16).toImage();
                return image.isNull() ? QColor{} : image.pixelColor(8, 8);
            };
            EXPECT_EQ(swatch(), QColor(Qt::black));
            auto pick = [&](const QColor& initial, const QColor& selected, bool accept, bool capture = false) {
                bool opened = false;
                QTimer inspect;
                inspect.setSingleShot(true);
                QObject::connect(&inspect, &QTimer::timeout, &dialog, [&] {
                    auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(picker && picker != &dialog);
                    const auto close = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                    ASSERT_EQ(picker->objectName(), "renderColorPicker");
                    opened = true;
                    EXPECT_EQ(picker->parentWidget(), &dialog);
                    EXPECT_EQ(picker->windowTitle(), uiText("选择调色板颜色"));
                    auto* red = picker->findChild<QSpinBox*>("renderColorRed");
                    auto* green = picker->findChild<QSpinBox*>("renderColorGreen");
                    auto* blue = picker->findChild<QSpinBox*>("renderColorBlue");
                    auto* hue = picker->findChild<QSlider*>("renderColorHue");
                    auto* plane = picker->findChild<QWidget*>("renderColorPlane");
                    auto* preview = picker->findChild<QFrame*>("renderColorPreview");
                    auto* buttons = picker->findChild<QDialogButtonBox*>();
                    ASSERT_TRUE(red && green && blue && hue && plane && preview && buttons);
                    const auto rgb = [&] { return QColor(red->value(), green->value(), blue->value()); };
                    const auto previewColor = [&] { return preview->palette().color(QPalette::Window); };
                    EXPECT_EQ(rgb(), initial);
                    EXPECT_EQ(previewColor(), initial);
                    for (auto* channel : {red, green, blue}) {
                        EXPECT_EQ(channel->minimum(), 0);
                        EXPECT_EQ(channel->maximum(), 255);
                    }
                    if (capture) {
                        const QPoint center = hue->rect().center();
                        const auto expectHueColor = [&] {
                            EXPECT_EQ(rgb().rgb(), QColor::fromHsv(hue->value(), 255, 255).rgb());
                            EXPECT_EQ(previewColor(), rgb());
                        };
                        QTest::mousePress(hue, Qt::LeftButton, {}, center);
                        EXPECT_NEAR(hue->value(), 180, 2);
                        expectHueColor();
                        QTest::mouseRelease(hue, Qt::LeftButton, {}, center);
                        QTest::mouseClick(hue, Qt::LeftButton, {}, QPoint(hue->width() - 1, center.y()));
                        EXPECT_EQ(hue->value(), 359);
                        expectHueColor();
                        QTest::mouseClick(hue, Qt::LeftButton, {}, QPoint(0, center.y()));
                        EXPECT_EQ(hue->value(), 0);
                        expectHueColor();
                        red->setValue(0);

                        QStyleOptionSlider slider;
                        slider.initFrom(hue);
                        slider.orientation = hue->orientation();
                        slider.minimum = hue->minimum();
                        slider.maximum = hue->maximum();
                        slider.sliderPosition = hue->sliderPosition();
                        slider.sliderValue = hue->value();
                        const auto start = hue->style()->subControlRect(QStyle::CC_Slider, &slider,
                                                                       QStyle::SC_SliderHandle, hue).center();
                        QTest::mousePress(hue, Qt::LeftButton, {}, start);
                        QMouseEvent drag(QEvent::MouseMove, QPointF(center), QPointF(hue->mapToGlobal(center)),
                                         Qt::NoButton, Qt::LeftButton, {});
                        QApplication::sendEvent(hue, &drag);
                        EXPECT_GT(hue->value(), 0);
                        EXPECT_EQ(rgb().value(), 255);
                        EXPECT_EQ(rgb().saturation(), 255);
                        EXPECT_EQ(previewColor(), rgb());
                        QTest::mouseRelease(hue, Qt::LeftButton, {}, center);
                        hue->setValue(120);
                        EXPECT_EQ(rgb(), QColor(0, 255, 0));
                        QTest::mouseClick(plane, Qt::LeftButton, {}, QPoint(plane->width() - 1, 1));
                        EXPECT_EQ(rgb(), QColor(0, 255, 0));
                        QTest::keyClick(plane, Qt::Key_Down);
                        EXPECT_EQ(rgb(), QColor(0, 250, 0));
                        hue->setValue(240);
                        EXPECT_EQ(rgb(), QColor(0, 0, 250));
                        red->setValue(128);
                        green->setValue(128);
                        blue->setValue(128);
                        hue->setValue(120);
                        EXPECT_EQ(rgb(), QColor(0, 128, 0));
                        EXPECT_EQ(previewColor(), rgb());
                    }
                    if (initial != selected) {
                        const auto typeChannel = [](QSpinBox& channel, int amount) {
                            auto* input = channel.findChild<QLineEdit*>();
                            ASSERT_TRUE(input);
                            input->selectAll();
                            QTest::keyClicks(input, QString::number(amount));
                            EXPECT_EQ(channel.value(), amount);
                        };
                        typeChannel(*red, selected.red());
                        typeChannel(*green, selected.green());
                        typeChannel(*blue, selected.blue());
                        EXPECT_EQ(rgb(), selected);
                        EXPECT_EQ(previewColor(), selected);
                        EXPECT_EQ(hue->value(), selected.hsvHue());
                    }
                    if (capture && !screenshots.isEmpty())
                        EXPECT_TRUE(picker->grab().save(QDir(screenshots).filePath("rendercolor-palette.png")));
                    buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
                });
                table->scrollToItem(value);
                inspect.start(0);
                QTest::mouseClick(button, Qt::LeftButton);
                EXPECT_TRUE(opened);
            };

            if (visit == 0) {
                pick(Qt::black, Qt::black, true);
                EXPECT_EQ(value->text(), "0 0 0");
            } else {
                smart->click();
                ASSERT_EQ(table->cellWidget(row, 2), button);
                table->setCurrentItem(value);
                table->editItem(value);
                auto* rgb = table->findChild<QLineEdit*>();
                ASSERT_TRUE(rgb);
                rgb->selectAll();
                QTest::keyClicks(rgb, "12  34 56");
                QTest::keyClick(rgb, Qt::Key_Return);
                QTRY_COMPARE(value->text(), QStringLiteral("12  34 56"));
                pick(QColor(12, 34, 56), QColor(12, 34, 56), true);
                EXPECT_EQ(value->text(), "12  34 56");
                EXPECT_EQ(swatch(), QColor(12, 34, 56));
                value->setText("256 0 0");
                EXPECT_FALSE(swatch().isValid());
                pick(Qt::black, Qt::red, false);
                EXPECT_EQ(value->text(), "256 0 0");
                smart->click();
                pick(Qt::black, QColor(63, 72, 204), true, visit == 2);
                EXPECT_EQ(value->text(), "63 72 204");
                EXPECT_EQ(swatch(), QColor(63, 72, 204));
                if (visit == 2 && !screenshots.isEmpty())
                    EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("rendercolor-property.png")));
            }
            EXPECT_EQ(draft->revision(), revision);
            dialog.findChild<QDialogButtonBox*>()->button(visit == 1 ? QDialogButtonBox::Cancel : QDialogButtonBox::Ok)->click();
        });
        if (visit < 2) {
            EXPECT_EQ(draft->revision(), revision);
            EXPECT_EQ(draft->document().originalBytes(), before);
        }
    }
    EXPECT_EQ(draft->firstValue(entity.value(), "rendercolor"), "63 72 204");
    EXPECT_EQ(draft->revision(), revision + 1);
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST_F(EditorLayoutTest, ObjectPropertiesLightPalettePreservesBrightnessAndUndo) {
    loadUiLanguage(prefs);
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto light = draft->createPoint(draft->revision(), {{"classname","light"},{"origin","0 0 16"},
                                                              {"_light","255 240 200 150"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(),true);
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    for (bool commit : {false, true}) {
        inspectDialog(window,"selectionProperties",[&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            auto* smart = dialog.findChild<QPushButton*>("objectSmart");
            ASSERT_TRUE(table && smart);
            const auto keys = table->findItems("_light",Qt::MatchExactly);
            ASSERT_EQ(keys.size(),1);
            const auto row = keys.first()->row();
            auto* value = table->item(row,1);
            auto* button = qobject_cast<QToolButton*>(table->cellWidget(row,2));
            ASSERT_TRUE(button && value);
            ASSERT_TRUE(value->flags() & Qt::ItemIsEditable);
            EXPECT_FALSE(table->cellWidget(table->findItems("origin",Qt::MatchExactly).first()->row(),2));
            table->setCurrentItem(value);
            table->scrollToItem(value);
            const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
            if (commit && !screenshots.isEmpty())
                EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("light-property.png")));
            auto pick = [&](QColor initial, QColor selected, bool accept) {
                const auto icon = button->icon().pixmap(16,16).toImage();
                ASSERT_FALSE(icon.isNull());
                EXPECT_EQ(icon.pixelColor(8,8),initial);
                QTimer inspect;
                inspect.setSingleShot(true);
                bool opened = false;
                QObject::connect(&inspect,&QTimer::timeout,&dialog,[&] {
                    auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(picker && picker != &dialog);
                    const auto close = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                    ASSERT_EQ(picker->objectName(),"renderColorPicker");
                    opened = true;
                    auto* r = picker->findChild<QSpinBox*>("renderColorRed");
                    auto* g = picker->findChild<QSpinBox*>("renderColorGreen");
                    auto* b = picker->findChild<QSpinBox*>("renderColorBlue");
                    ASSERT_TRUE(r && g && b);
                    EXPECT_EQ(QColor(r->value(),g->value(),b->value()),initial);
                    r->setValue(selected.red());
                    g->setValue(selected.green());
                    b->setValue(selected.blue());
                    if (accept) picker->accept();
                });
                inspect.start(0);
                button->click();
                EXPECT_TRUE(opened);
            };
            pick(QColor(255,240,200),Qt::red,false);
            EXPECT_EQ(value->text(),"255 240 200 150");
            pick(QColor(255,240,200),QColor(18,90,220),true);
            EXPECT_EQ(value->text(),"18 90 220 150");
            if (!commit) {
                smart->click();
                ASSERT_EQ(button,table->cellWidget(row,2));
                value->setText("12  34 56  1024.50");
                pick(QColor(12,34,56),QColor(12,34,56),true);
                EXPECT_EQ(value->text(),"12  34 56  1024.50");
                pick(QColor(12,34,56),Qt::red,true);
                EXPECT_EQ(value->text().simplified(),"255 0 0 1024.50");
                value->setText("0");
                pick(Qt::white,Qt::blue,true);
                EXPECT_EQ(value->text(),"0 0 255 0");
                value->setText("1 2 3");
                pick(QColor(1,2,3),Qt::green,true);
                EXPECT_EQ(value->text(),"0 255 0");
            }
            EXPECT_EQ(draft->revision(),revision);
            dialog.findChild<QDialogButtonBox*>()->button(commit ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        if (!commit) EXPECT_EQ(draft->document().originalBytes(),before);
    }
    ASSERT_EQ(draft->revision(),revision+1);
    EXPECT_EQ(draft->firstValue(light.value(),"_light"),"18 90 220 150");
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(EditorLayoutTest, ObjectPropertiesShowsFgdColorSwatchWithoutWritingDefaults) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    auto light = draft->createPoint(draft->revision(),{{"classname","light_environment"},{"origin","0 0 16"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(),true);
    const auto before = draft->document().originalBytes();
    inspectDialog(window,"selectionProperties",[&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(table);
        const auto keys = table->findItems("_diffuse_light",Qt::MatchExactly);
        ASSERT_EQ(keys.size(),1);
        auto* button = qobject_cast<QToolButton*>(table->cellWidget(keys.first()->row(),2));
        ASSERT_TRUE(button);
        EXPECT_EQ(button->icon().pixmap(16,16).toImage().pixelColor(8,8),QColor(255,255,128));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(EditorLayoutTest, ObjectPropertiesStagesYawFlagsAndVisibility) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    auto created = draft->createPoint(draft->revision(), {{"classname", "info_player_start"},
        {"origin", "1024 0 64"}, {"angles", "12.5 15.25 34.75"}, {"spawnflags", "1024"}});
    ASSERT_TRUE(created);
    studio->refreshDraft();
    editor->locateEntity(created.value(), true);
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* yaw = dialog.findChild<QDoubleSpinBox*>("objectYaw");
        ASSERT_TRUE(yaw);
        EXPECT_EQ(yaw->text(), QStringLiteral("15°"));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->document().originalBytes(), before);
    EXPECT_EQ(draft->revision(), revision);
    for (bool accept : {false, true}) {
        inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
            auto* pages = dialog.findChild<QTabWidget*>();
            ASSERT_TRUE(pages);
            EXPECT_EQ(pages->tabText(0), "类信息");
            EXPECT_EQ(pages->tabText(1), "标志");
            EXPECT_EQ(pages->tabText(2), "可见组");
            auto* yaw = dialog.findChild<QDoubleSpinBox*>("objectYaw");
            ASSERT_TRUE(yaw);
            EXPECT_EQ(yaw->value(), 15);
            yaw->setValue(90);
            EXPECT_EQ(yaw->text(), QStringLiteral("90°"));
            pages->setCurrentIndex(1);
            QPointer<QWidget> flagPage = pages->currentWidget();
            EXPECT_TRUE(flagPage->findChildren<QLineEdit*>().isEmpty());
            auto flag = [&](quint32 bit) { return flagPage->findChild<QCheckBox*>(QString("spawnFlag%1").arg(bit)); };
            for (int i = 0; i < 24; ++i) ASSERT_TRUE(flag(1u << i));
            QApplication::processEvents();
            ASSERT_TRUE(flagPage);
            EXPECT_EQ(flag(1)->y(), flag(256)->y());
            EXPECT_EQ(flag(1)->y(), flag(65536)->y());
            EXPECT_LT(flag(1)->x(), flag(256)->x());
            EXPECT_LT(flag(256)->x(), flag(65536)->x());
            EXPECT_LT(flag(1)->y(), flag(128)->y());
            EXPECT_TRUE(flag(1024)->isChecked());
            EXPECT_FALSE(flag(1)->isChecked());
            QTest::mouseClick(flag(1), Qt::LeftButton, {}, QPoint(6, flag(1)->height()/2));
            EXPECT_TRUE(flag(1)->isChecked());
            pages->setCurrentIndex(2);
            auto* visible = pages->currentWidget()->findChild<QCheckBox*>();
            ASSERT_TRUE(visible);
            visible->setChecked(false);
            EXPECT_EQ(draft->revision(), revision);
            dialog.findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        EXPECT_EQ(window.centralWidget(), editor);
        EXPECT_EQ(editor->isEntityHidden(created.value()), accept);
        EXPECT_EQ(draft->revision(), revision + int(accept));
    }
    EXPECT_EQ(draft->firstValue(created.value(), "angles"), "12.5 90 34.75");
    EXPECT_EQ(draft->firstValue(created.value(), "spawnflags"), "1025");
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(), before);
}
TEST_F(EditorLayoutTest, UnnamedSpawnFlagsKeepHighBitsAndUntouchedDefaults) {
    Window w;
    openRoom(w);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    auto* draft = studio->activeDraft();
    for (bool hasFlags : {false, true}) {
        PointFields fields{{"classname", "custom_flag_entity"}, {"origin", "0 0 0"}};
        if (hasFlags) fields.emplaceBack("spawnflags", "-2147483648");
        const auto entity = draft->createPoint(draft->revision(), fields);
        ASSERT_TRUE(entity);
        studio->refreshDraft();
        editor->locateEntity(entity.value(), true);
        const auto before = draft->document().originalBytes();
        inspectDialog(w, "selectionProperties", [&](QDialog& dialog) {
            auto* pages = dialog.findChild<QTabWidget*>();
            pages->setCurrentIndex(1);
            auto* page = pages->currentWidget();
            EXPECT_EQ(page->findChildren<QCheckBox*>().size(), hasFlags ? 25 : 24);
            auto* first = page->findChild<QCheckBox*>("spawnFlag1");
            ASSERT_TRUE(first && first->text().isEmpty());
            QTRY_VERIFY(first->isVisibleTo(&dialog) && first->width() > 0);
            EXPECT_FALSE(first->toolTip().isEmpty());
            const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
            if (!hasFlags && !screenshots.isEmpty())
                EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("entity-flags.png")));
            first->click();
            if (hasFlags) {
                auto* high = page->findChild<QCheckBox*>("spawnFlag2147483648");
                ASSERT_TRUE(high && high->isChecked());
            } else {
                first->click();
            }
            dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        if (hasFlags) {
            EXPECT_EQ(draft->firstValue(entity.value(), "spawnflags"), "2147483649");
            ASSERT_TRUE(draft->undo());
        }
        EXPECT_EQ(draft->document().originalBytes(), before);
    }
}
TEST_F(EditorLayoutTest, ObjectPropertiesPicksModelAndSpriteAsRelativeReferences) {
    QTemporaryDir assets, outside;
    ASSERT_TRUE(assets.isValid() && outside.isValid());
    const auto root = QDir(assets.path());
    ASSERT_TRUE(root.mkpath("models/props") && root.mkpath("sprites/effects"));
    const QString model = "models/props/workshop_fan.mdl", sprite = "sprites/effects/beacon.spr";
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), root.filePath(model)));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"), root.filePath(sprite)));
    ASSERT_TRUE(root.mkpath("testmod/models/props"));
    ASSERT_TRUE(writeFile(root.filePath("testmod/liblist.gam"), "game \"Fixture\""));
    const auto modFile = root.filePath("testmod/models/props/picked.mdl");
    ASSERT_TRUE(QFile::copy(root.filePath(model), modFile));
    const QDir pack(outside.path());
    ASSERT_TRUE(pack.mkpath("sprites/effects"));
    const auto packFile = pack.filePath("sprites/effects/picked.spr");
    ASSERT_TRUE(QFile::copy(root.filePath(sprite), packFile));
    const QString outsideFile = outside.filePath("unknown.mdl");
    ASSERT_TRUE(QFile::copy(root.filePath(model), outsideFile));
    const auto originalResources = prefs.value("editor/game/resources");
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([&] {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
        if (originalResources.isValid()) prefs.setValue("editor/game/resources", originalResources);
        else prefs.remove("editor/game/resources");
    });
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", root.path()}});
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* draft = studio->activeDraft();
    for (const QString& relative : {model, sprite}) {
        const bool isModel = relative == model;
        const QString pickedRef = isModel ? "models/props/picked.mdl" : "sprites/effects/picked.spr";
        PointFields fields{{"classname", isModel ? "cycler" : "env_sprite"}, {"origin", "2048 0 1024"}};
        if (!isModel) fields.emplaceBack("model", "sprites/old.spr");
        auto id = draft->createPoint(draft->revision(), fields);
        ASSERT_TRUE(id);
        studio->refreshDraft();
        editor->locateEntity(id.value(), true);
        auto* camera = editor->findChild<QWidget*>("cameraView");
        ASSERT_TRUE(camera);
        // Property feedback can resize the viewport. Compare the asset at the same projection.
        camera->setFixedSize(camera->size());
        const auto marker = camera->grab().toImage();
        const auto before = draft->document().originalBytes();
        const auto revision = draft->revision();
        for (bool accept : {false, true}) {
            inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
                auto* browse = dialog.findChild<QPushButton*>("browseEntityAsset");
                auto* table = dialog.findChild<QTableWidget*>("mapFields");
                ASSERT_TRUE(browse && browse->isVisible() && table);
                auto pick = [&](const QString& file) {
                    QTimer::singleShot(0, &dialog, [&] {
                        auto* chooser = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                        ASSERT_TRUE(chooser);
                        EXPECT_TRUE(chooser->nameFilters().first().contains(isModel ? "*.mdl" : "*.spr"));
                        if (file.isEmpty()) chooser->reject();
                        else {
                            chooser->selectFile(file);
                            QMetaObject::invokeMethod(chooser, "accept");
                        }
                    });
                    if (accept) {
                        const auto keys = table->findItems("model", Qt::MatchExactly);
                        ASSERT_EQ(keys.size(), 1);
                        auto* rowButton = qobject_cast<QToolButton*>(table->cellWidget(keys.first()->row(), 2));
                        ASSERT_TRUE(rowButton && rowButton->isVisible());
                        rowButton->click();
                    } else {
                        browse->click();
                    }
                };
                pick(root.filePath(relative));
                const auto rows = table->findItems("model", Qt::MatchExactly);
                ASSERT_EQ(rows.size(), 1);
                EXPECT_EQ(table->item(rows.first()->row(), 1)->text(), relative);
                table->item(rows.first()->row(), 1)->setText({});
                pick(isModel ? modFile : packFile);
                pick({});
                if (isModel) pick(outsideFile);
                EXPECT_EQ(table->item(rows.first()->row(), 1)->text(), pickedRef);
                EXPECT_EQ(draft->revision(), revision);
                dialog.findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
            });
            if (!accept) EXPECT_EQ(draft->document().originalBytes(), before);
        }
        EXPECT_EQ(draft->firstValue(id.value(), "model"), pickedRef);
        EXPECT_EQ(draft->revision(), revision + 1);
        const auto drawn = camera->grab().toImage();
        EXPECT_NE(drawn, marker);
        if (!isModel)
            EXPECT_TRUE(QTest::qWaitFor([&] { return camera->grab().toImage() != drawn; }, 1500));
        ASSERT_TRUE(draft->undo());
        EXPECT_EQ(draft->document().originalBytes(), before);
        studio->refreshDraft();
        editor->locateEntity(id.value(), true);
        EXPECT_EQ(camera->grab().toImage(), marker);
    }
}
TEST_F(EditorLayoutTest, SingleClickPreviewsModelAndAnimatedSpriteBeforeChoosing) {
    QTemporaryDir files;
    ASSERT_TRUE(files.isValid());
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), files.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"), files.filePath("beacon.spr")));
    ASSERT_TRUE(writeFile(files.filePath("broken.spr"), "broken"));
    ASSERT_TRUE(QDir(files.path()).mkdir("empty"));
    QWidget parent;
    QTimer::singleShot(0, &parent, [&] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        dialog->setViewMode(QFileDialog::Detail);
        auto* tree = dialog->findChild<QTreeView*>("treeView");
        ASSERT_TRUE(tree && tree->isVisible());
        auto click = [&](const QString& name) {
            QModelIndex index;
            ASSERT_TRUE(QTest::qWaitFor([&] {
                const auto* model = tree->model();
                for (int row = 0; row < model->rowCount(tree->rootIndex()); ++row) {
                    index = model->index(row, 0, tree->rootIndex());
                    if (index.data().toString() == name) return true;
                }
                return false;
            }, 3000));
            tree->scrollTo(index);
            QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, tree->visualRect(index).center());
        };
        const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        click("fan.mdl");
        ASSERT_TRUE(QTest::qWaitFor([&] { return dialog->findChild<QWidget*>("mdlViewport"); }, 3000));
        auto* view = dialog->findChild<QWidget*>("mdlViewport");
        EXPECT_GT(view->mapTo(dialog, QPoint()).x(), tree->mapTo(dialog, QPoint()).x() + tree->width() - 1);
        const auto mesh = view->grab().toImage();
        int rendered = 0;
        for (int y = 0; y < mesh.height(); ++y)
            for (int x = 0; x < mesh.width(); ++x)
                if (mesh.pixel(x, y) != mesh.pixel(0, 0)) ++rendered;
        EXPECT_GT(rendered, 100);
        if (!screenshots.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(screenshots).filePath("picker-model.png")));
        click("beacon.spr");
        ASSERT_TRUE(QTest::qWaitFor([&] { return dialog->findChild<QWidget*>("sprCanvas"); }, 3000));
        auto* canvas = dialog->findChild<QWidget*>("sprCanvas");
        EXPECT_FALSE(dialog->findChild<QWidget*>("mdlViewport"));
        const auto first = canvas->grab().toImage();
        EXPECT_TRUE(QTest::qWaitFor([&] { return canvas->grab().toImage() != first; }, 1500));
        if (!screenshots.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(screenshots).filePath("picker-sprite.png")));
        click("fan.mdl");
        click("broken.spr");
        auto* message = dialog->findChild<QLabel*>("resourcePreviewMessage");
        ASSERT_TRUE(message);
        ASSERT_TRUE(QTest::qWaitFor([&] { return message->isVisible() && message->text().contains("broken.spr"); }, 3000));
        EXPECT_FALSE(dialog->findChild<QWidget*>("sprCanvas"));
        EXPECT_FALSE(dialog->findChild<QWidget*>("mdlViewport"));
        click("empty");
        EXPECT_EQ(message->text(), uiText("单击文件查看预览。"));
    });
    EXPECT_TRUE(chooseVisualResource(&parent, files.path(), "MDL / SPR (*.mdl *.spr)").isEmpty());
}

TEST_F(EditorLayoutTest, BrowseButtonsFillIndividualResourceProperties) {
    QTemporaryDir files;
    ASSERT_TRUE(files.isValid());
    const QDir root(files.path());
    ASSERT_TRUE(root.mkpath("models/props") && root.mkpath("sprites/fx") && root.mkpath("sound/ambient"));
    const QString model = "models/props/fan.mdl", sprite = "sprites/fx/beacon.spr", sound = "ambient/chime.wav";
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), root.filePath(model)));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"), root.filePath(sprite)));
    ASSERT_TRUE(writeFile(root.filePath("sound/" + sound), "RIFF"));
    const auto fgd = root.filePath("resources.fgd");
    ASSERT_TRUE(writeFile(fgd, R"(@PointClass = picker [
        piece(studio) : "Fragment"
        beam(sprite) : "Beam" : "sprites/fx/beacon.spr"
        noise(sound) : "Sound"
        note(string) : "Note"
    ])"));
    const auto originalResources = prefs.value("editor/game/resources");
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([&] {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
        if (originalResources.isValid()) prefs.setValue("editor/game/resources", originalResources);
        else prefs.remove("editor/game/resources");
    });
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", root.path()}});
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->importFgds({fgd}));
    auto* draft = studio->activeDraft();
    auto entity = draft->createPoint(draft->revision(), {{"classname", "picker"}, {"origin", "16 0 32"}});
    ASSERT_TRUE(entity);
    studio->refreshDraft();
    editor->locateEntity(entity.value(), true);
    const auto before = draft->revision();
    for (bool accept : {false, true}) {
        inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            auto browse = [&](const QString& key, const QString& file, const QString& expectedFolder,
                              const QStringList& patterns, const QString& expectedValue) {
                const auto keys = table->findItems(key, Qt::MatchExactly);
                ASSERT_EQ(keys.size(), 1);
                const int row = keys.first()->row();
                auto* button = qobject_cast<QToolButton*>(table->cellWidget(row, 2));
                ASSERT_TRUE(button && button->isVisible());
                QTimer::singleShot(0, &dialog, [&] {
                    auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(picker);
                    EXPECT_EQ(picker->directory().canonicalPath(), QDir(root.filePath(expectedFolder)).canonicalPath());
                    for (const auto& pattern : patterns) EXPECT_TRUE(picker->nameFilters().first().contains(pattern));
                    if (file.isEmpty()) picker->reject();
                    else {
                        picker->selectFile(root.filePath(file));
                        QMetaObject::invokeMethod(picker, "accept");
                    }
                });
                button->click();
                EXPECT_EQ(table->item(row, 1)->text(), expectedValue);
            };
            const auto notes = table->findItems("note", Qt::MatchExactly);
            ASSERT_EQ(notes.size(), 1);
            EXPECT_FALSE(table->cellWidget(notes.first()->row(), 2));
            browse("piece", model, "models", {"*.mdl", "*.spr"}, model);
            browse("piece", sprite, "models/props", {"*.mdl", "*.spr"}, sprite);
            browse("piece", {}, "sprites/fx", {"*.mdl", "*.spr"}, sprite);
            browse("beam", sprite, "sprites/fx", {"*.spr"}, sprite);
            browse("noise", "sound/" + sound, "sound", {"*.wav"}, sound);
            EXPECT_EQ(draft->revision(), before);
            dialog.findChild<QDialogButtonBox*>()->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        if (!accept) EXPECT_EQ(draft->revision(), before);
    }
    EXPECT_EQ(draft->firstValue(entity.value(), "piece"), sprite);
    EXPECT_EQ(draft->firstValue(entity.value(), "beam"), sprite);
    EXPECT_EQ(draft->firstValue(entity.value(), "noise"), sound);
    EXPECT_EQ(draft->revision(), before + 1);
}

TEST_F(EditorLayoutTest, CustomSkyBrowserAndCompilePublishOnlyTheSixChosenFaces) {
    QTemporaryDir temp(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/sky-pick-XXXXXX"));
    ASSERT_TRUE(temp.isValid());
    QDir root(temp.path());
    ASSERT_TRUE(root.mkpath("my skies") && root.mkpath("mod"));
    const auto folder = root.filePath("my skies");
    const auto mod = root.filePath("mod");
    for (const auto* file : {"room.map", "grid.wad", "room.rad", "project.gams"})
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/") + file, root.filePath(file)));
    const auto pixel = QByteArray::fromHex("0000020000000000000000000100010018003070ef");
    for (const auto* side : assets::skySides)
        ASSERT_TRUE(writeFile(folder + "/mySky" + side + ".tga", pixel));
    ASSERT_TRUE(writeFile(folder + "/anotherup.tga", pixel));
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", mod}});
    prefs.setValue("editor/build/embedTextures", false);
    Window window;
    window.resize(1240, 800);
    window.show();
    ASSERT_TRUE(window.openProject(root.filePath("project.gams")));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto* draft = studio->activeDraft();
    const auto source = draft->sourcePath();
    const auto initial = draft->document().originalBytes();
    const auto previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
    for (const bool commit : {false, true}) {
        inspectDialog(window, "mapProperties", [&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            auto rows = table->findItems("skyname", Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            const auto row = rows.front()->row();
            table->setCurrentCell(row, 1);
            auto* browse = qobject_cast<QToolButton*>(table->cellWidget(row, 2));
            ASSERT_TRUE(browse);
            QTimer::singleShot(0, &dialog, [&] {
                auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(picker && picker != &dialog);
                const auto close = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                auto* path = picker->findChild<QLineEdit*>("resourcePathSky");
                auto* use = picker->findChild<QPushButton*>("useSkybox");
                auto* status = picker->findChild<QLabel*>("skyStatus");
                auto* select = picker->findChild<QPushButton*>(commit ? "browseSkyFile" : "browseSkyDirectory");
                ASSERT_TRUE(path && !path->isReadOnly() && use && status && select);
                path->setText(folder + "/anotherup.tga");
                QTest::keyClick(path, Qt::Key_Return);
                ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("1/6"); }));
                EXPECT_FALSE(use->isEnabled());
                QTimer::singleShot(0, picker, [&] {
                    auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(files);
                    if (commit) {
                        EXPECT_EQ(files->fileMode(), QFileDialog::ExistingFile);
                        files->selectFile(folder + "/mySkyft.tga");
                    } else {
                        EXPECT_EQ(files->fileMode(), QFileDialog::Directory);
                        files->setDirectory(folder);
                    }
                    static_cast<QDialog*>(files)->accept();
                    if (files->isVisible()) files->reject();
                });
                select->click();
                if (!commit) picker->findChild<QLineEdit*>("skyFilter")->setText("mySky");
                ASSERT_TRUE(QTest::qWaitFor([&] { return use->isEnabled(); })) << status->text().toStdString();
                EXPECT_EQ(QDir::fromNativeSeparators(path->text()), folder);
                EXPECT_TRUE(status->text().contains("mySky"));
                const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
                if (commit && !shots.isEmpty()) EXPECT_TRUE(picker->grab().save(QDir(shots).filePath("sky-custom.png")));
                use->click();
                ASSERT_TRUE(QTest::qWaitFor([&] { return !picker->isVisible(); }));
            });
            browse->click();
            EXPECT_EQ(table->item(row, 1)->text(), "mySky");
            EXPECT_TRUE(skyDirectories(source).isEmpty());
            dialog.findChild<QDialogButtonBox*>()->button(commit ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        if (!commit) {
            EXPECT_TRUE(skyDirectories(source).isEmpty());
            EXPECT_EQ(draft->document().originalBytes(), initial);
        }
    }
    ASSERT_EQ(skyDirectories(source).value("mysky"), folder);
    const auto seed = root.filePath("seed.map");
    auto first = PendingMapCopy::prepare(*draft, draft->revision(), seed);
    ASSERT_TRUE(first && first.value()->publish(*draft));
    trigger(window, "repeatMapExport");
    const auto exported = root.filePath("seed-export-1.map");
    ASSERT_EQ(draft->lastCopy(), exported);
    EXPECT_EQ(draft->sourcePath(), source);
    EXPECT_EQ(skyDirectories(exported).value("mysky"), folder);
    ASSERT_TRUE(MapDocument::read(exported));
    EXPECT_TRUE(skyDirectories(root.filePath("other.map")).isEmpty());
    ASSERT_EQ(assets::mapSkyName(draft->document()), "mySky");
    EXPECT_FALSE(draft->document().originalBytes().contains(folder.toUtf8()));
    EXPECT_FALSE(QDir(mod).exists("gfx"));
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    window.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    inspectDialog(window, "compileEditorDraft", [](QDialog& d) {
        d.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    ASSERT_TRUE(QTest::qWaitFor([&] { return !window.busy(); }, 30000));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    QDir out(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(out.filePath("manifest.json")), log(out.filePath("build.log"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly) && log.open(QIODevice::ReadOnly));
    const auto data = QJsonDocument::fromJson(manifest.readAll()).object();
    ASSERT_EQ(data["status"], "succeeded") << log.readAll().toStdString();
    const auto options = data["options"].toObject();
    EXPECT_EQ(options["package_for_playtest"], false);
    EXPECT_EQ(options["embed_textures"], false);
    EditorSky sky;
    sky.load({}, "mySky", folder);
    EXPECT_TRUE(sky.available());
    ASSERT_EQ(QDir(mod + "/gfx/env").entryList(QDir::Files).size(), 6);
    EXPECT_FALSE(QDir(mod).exists("maps"));
    for (const auto* side : assets::skySides) {
        const auto file = QString("gfx/env/mySky") + side + ".tga";
        for (const auto& base : {mod, out.filePath("snapshot/resources"), out.filePath("package")}) {
            QFile face(QDir(base).filePath(file));
            ASSERT_TRUE(face.open(QIODevice::ReadOnly));
            EXPECT_EQ(face.readAll(), pixel);
        }
    }
    BuildResult result{out.path(), "succeeded", {}, data["package_files"].toObject(), "mySky"};
    EXPECT_TRUE(copyCustomSky(result, mod));
    EXPECT_FALSE(copyCustomSky(result, {}));
    ASSERT_TRUE(root.mkpath("base_schinese") && root.mkpath("base"));
    ASSERT_TRUE(writeFile(root.filePath("base/liblist.gam"), "test"));
    EXPECT_TRUE(copyCustomSky(result, root.filePath("base_schinese")));
    EXPECT_TRUE(root.exists("base/gfx/env/mySkyft.tga"));
    EXPECT_FALSE(root.exists("base_schinese/gfx"));
    ASSERT_TRUE(root.mkpath("second/gfx/env"));
    const auto other = root.filePath("second");
    const auto conflict = other + "/gfx/env/mySkyup.tga";
    ASSERT_TRUE(writeFile(conflict, "keep"));
    const auto rejected = copyCustomSky(result, other);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code, "playtest.conflict");
    EXPECT_EQ(QDir(other + "/gfx/env").entryList(QDir::Files), QStringList{"mySkyup.tga"});
    QFile preserved(conflict);
    ASSERT_TRUE(preserved.open(QIODevice::ReadOnly));
    EXPECT_EQ(preserved.readAll(), "keep");
    ASSERT_TRUE(root.mkdir("cancelled"));
    int checks = 0;
    EXPECT_FALSE(copyCustomSky(result, root.filePath("cancelled"), [&] { return ++checks > 4; }));
    EXPECT_FALSE(root.exists("cancelled/gfx"));
    result.status = "failed";
    EXPECT_FALSE(copyCustomSky(result, root.filePath("cancelled")));
    EXPECT_FALSE(root.exists("cancelled/gfx"));
}

TEST_F(EditorLayoutTest, SkyBrowserChecksFacesBeforeStagingWorldName) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QDir root(tmp.path());
    ASSERT_TRUE(root.mkpath("gfx/env"));
    QByteArray tga = QByteArray::fromHex("000002000000000000000000800080001820");
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x)
            tga.append(char(190 + y / 3)).append(char(95 + y)).append(char(32 + y * 3 / 2));
    for (const auto* side : {"rt", "lf", "bk", "ft", "up", "dn"}) {
        const QString suffix = QString(side) + ".tga";
        ASSERT_TRUE(writeFile(root.filePath("gfx/env/dawn" + suffix), tga));
        if (suffix != "dn.tga") ASSERT_TRUE(writeFile(root.filePath("gfx/env/fog" + suffix), tga));
    }
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", root.path()}});
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto before = draft->document().originalBytes();
    const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (bool commit : {false, true}) {
        inspectDialog(window, "mapProperties", [&](QDialog& dialog) {
            auto* table = dialog.findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            const auto keys = table->findItems("skyname", Qt::MatchExactly);
            ASSERT_EQ(keys.size(), 1);
            const int row = keys.first()->row();
            table->setCurrentCell(row, 1);
            auto* browse = qobject_cast<QToolButton*>(table->cellWidget(row, 2));
            ASSERT_TRUE(browse && browse->isVisible());
            EXPECT_EQ(browse->objectName(), "browseSkybox");
            EXPECT_TRUE(table->item(row, 1)->text().isEmpty());
            if (!screenshots.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("sky-properties.png")));
            table->item(row, 1)->setText("fog");
            for (bool choose : {false, true}) {
                QTimer::singleShot(0, &dialog, [&] {
                    auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(picker && picker != &dialog);
                    const auto close = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                    auto* use = picker->findChild<QPushButton*>("useSkybox");
                    auto* search = picker->findChild<QLineEdit*>("skyFilter");
                    auto* status = picker->findChild<QLabel*>("skyStatus");
                    auto* down = picker->findChild<QLabel*>("skyFace_dn");
                    ASSERT_TRUE(use && search && status && down);
                    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("5/6"); }));
                    EXPECT_FALSE(use->isEnabled());
                    EXPECT_EQ(down->toolTip(), "fogdn.tga");
                    EXPECT_EQ(down->text(), uiText("缺失"));
                    auto checkCross = [&] {
                        const auto tile = [&](const char* side) {
                            return picker->findChild<QLabel*>(QString("skyFace_") + side);
                        };
                        auto* right = tile("rt");
                        ASSERT_TRUE(right);
                        const int edge = right->width();
                        const auto origin = right->mapTo(picker, QPoint());
                        auto check = [&](const char* side, int x, int y) {
                            auto* face = tile(side);
                            ASSERT_TRUE(face);
                            EXPECT_EQ(face->size(), QSize(edge, edge));
                            EXPECT_EQ(face->mapTo(picker, QPoint()), origin + QPoint(x, y) * (edge + 1));
                        };
                        check("lf", -2, 0);
                        check("bk", -1, 0);
                        check("rt", 0, 0);
                        check("ft", 1, 0);
                        check("up", 0, -1);
                        check("dn", 0, 1);
                    };
                    checkCross();
                    if (!screenshots.isEmpty())
                        EXPECT_TRUE(picker->grab().save(QDir(screenshots).filePath("sky-missing.png")));
                    search->setText("daw");
                    search->setText("no match");
                    EXPECT_FALSE(use->isEnabled());
                    const auto originalSize = picker->size();
                    picker->resize(710, 620);
                    checkCross();
                    picker->resize(950, 460);
                    checkCross();
                    picker->resize(originalSize);
                    if (!screenshots.isEmpty())
                        EXPECT_TRUE(picker->grab().save(QDir(screenshots).filePath("sky-cross-empty.png")));
                    auto* reset = picker->findChild<QPushButton*>("resetSky");
                    ASSERT_TRUE(reset);
                    reset->click();
                    EXPECT_TRUE(search->text().isEmpty());
                    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("fog") && status->text().contains("5/6"); }));
                    search->setText("DAWN");
                    ASSERT_TRUE(QTest::qWaitFor([&] { return use->isEnabled(); }));
                    EXPECT_TRUE(status->text().contains("6/6"));
                    EXPECT_FALSE(down->pixmap().isNull());
                    auto* up = picker->findChild<QLabel*>("skyFace_up");
                    ASSERT_TRUE(up && !up->pixmap().isNull());
                    // The synthetic source gets brighter from top to bottom. The poles turn opposite ways.
                    auto brighterOnRight = [](QImage image) {
                        return qRed(image.pixel(image.width() - 1, 0)) > qRed(image.pixel(0, 0));
                    };
                    EXPECT_TRUE(brighterOnRight(up->pixmap().toImage()));
                    EXPECT_FALSE(brighterOnRight(down->pixmap().toImage()));
                    if (!choose) return;
                    const auto path = root.filePath("gfx/env/dawndn.tga");
                    ASSERT_TRUE(writeFile(path, "corrupt"));
                    use->click();
                    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("5/6"); }));
                    EXPECT_EQ(down->text(), uiText("损坏或不支持"));
                    EXPECT_FALSE(use->isEnabled());
                    ASSERT_TRUE(writeFile(path, tga));
                    auto* refresh = picker->findChild<QPushButton*>("refreshSkies");
                    ASSERT_TRUE(refresh);
                    refresh->click();
                    ASSERT_TRUE(QTest::qWaitFor([&] { return use->isEnabled(); }));
                    if (!screenshots.isEmpty())
                        EXPECT_TRUE(picker->grab().save(QDir(screenshots).filePath("sky-browser.png")));
                    use->click();
                    ASSERT_TRUE(QTest::qWaitFor([&] { return !picker->isVisible(); }));
                });
                browse->click();
                EXPECT_EQ(table->item(row, 1)->text(), choose ? "dawn" : "fog");
                EXPECT_EQ(draft->document().originalBytes(), before);
            }
            dialog.findChild<QDialogButtonBox*>()->button(commit ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        if (!commit) EXPECT_EQ(draft->document().originalBytes(), before);
    }
    EXPECT_EQ(draft->firstValue(draft->entityIdAt(0), "skyname"), "dawn");
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(), before);
}
TEST_F(EditorLayoutTest, SoundBrowserStagesOnlyTheChosenSoundProperty) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QDir root(tmp.path());
    ASSERT_TRUE(root.mkpath("sound/ambient"));
    ASSERT_TRUE(writeFile(root.filePath("sound/ambient/fan.wav"), fixture::pcmWave()));
    ASSERT_TRUE(writeFile(root.filePath("sound/ambient/wind.wav"), fixture::pcmWave(40)));
    ASSERT_TRUE(writeFile(root.filePath("sound/ambient/broken.wav"), "invalid"));
    const auto fgd = root.filePath("sounds.fgd");
    ASSERT_TRUE(writeFile(fgd, R"(@PointClass = ambient_generic [
        message(sound) : "WAV 文件路径"
    ]
    @PointClass = bells [
        note(string) : "Text"
        first(sound) : "Bell"
        second(sound) : "Chime"
    ])"));
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", root.path()}});
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->importFgds({fgd}));
    auto* draft = studio->activeDraft();
    for (bool ambient : {true, false}) {
        const QString key = ambient ? "message" : "second";
        const QString old = ambient ? "" : "*ambient/fan.wav";
        auto entity = draft->createPoint(draft->revision(), {{"classname", ambient ? "ambient_generic" : "bells"},
                                                            {"origin", "16 0 32"}, {key, old}});
        ASSERT_TRUE(entity);
        studio->refreshDraft();
        editor->locateEntity(entity.value(), true);
        const auto before = draft->revision();
        for (bool commit : {false, true}) {
            const QString chosen = ambient ? (commit ? "ambient/wind_loop.wav" : "ambient/wind.wav") : "*ambient/wind.wav";
            inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
                auto* table = dialog.findChild<QTableWidget*>("mapFields");
                ASSERT_TRUE(table);
                const auto keys = table->findItems(key, Qt::MatchExactly);
                ASSERT_EQ(keys.size(), 1);
                const int row = keys.first()->row();
                table->setCurrentCell(row, 1);
                auto* browse = dialog.findChild<QPushButton*>("browseEntitySound");
                auto* more = qobject_cast<QToolButton*>(table->cellWidget(row, 2));
                ASSERT_TRUE(browse && browse->isVisible() && more && more->menu());
                auto* action = more->menu()->findChild<QAction*>("chooseEntitySound");
                ASSERT_TRUE(action);
                if (!ambient) {
                    const auto notes = table->findItems("note", Qt::MatchExactly);
                    ASSERT_EQ(notes.size(), 1);
                    EXPECT_FALSE(table->cellWidget(notes.first()->row(), 2));
                }
                const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
                if (ambient && !screenshots.isEmpty())
                    EXPECT_TRUE(dialog.grab().save(QDir(screenshots).filePath("ambient-properties.png")));
                for (bool useFile : {false, true}) {
                    QTimer::singleShot(0, &dialog, [&] {
                        auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        ASSERT_TRUE(picker && picker != &dialog);
                        const auto close = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
                        auto* use = picker->findChild<QPushButton*>("useEntitySound");
                        auto* list = picker->findChild<QListView*>("entitySoundFiles");
                        ASSERT_TRUE(use && list);
                        auto* model = qobject_cast<QFileSystemModel*>(list->model());
                        ASSERT_TRUE(model);
                        EXPECT_EQ(use->isEnabled(), !ambient);
                        if (ambient) {
                            EXPECT_EQ(QDir(model->rootPath()).canonicalPath(), QDir(root.filePath("sound")).canonicalPath());
                            const auto dir = model->index(root.filePath("sound/ambient"));
                            ASSERT_TRUE(dir.isValid());
                            list->activated(dir);
                        } else {
                            EXPECT_EQ(picker->findChild<QLabel*>("soundTitle")->text(), "fan.wav");
                        }
                        auto select = [&](const QString& name) {
                            const auto ix = model->index(root.filePath("sound/ambient/" + name));
                            ASSERT_TRUE(ix.isValid());
                            ASSERT_TRUE(QTest::qWaitFor([&] { return list->visualRect(ix).isValid(); }));
                            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(ix).center());
                        };
                        select("broken.wav");
                        EXPECT_FALSE(use->isEnabled());
                        select("wind.wav");
                        ASSERT_TRUE(use->isEnabled());
                        if (ambient && commit && useFile) {
                            auto* browser = dynamic_cast<SoundBrowser*>(picker->findChild<QWidget*>("entitySoundBrowser"));
                            ASSERT_TRUE(browser);
                            ASSERT_TRUE(browser->saveLoopCopy(root.filePath("sound/ambient/wind_loop.wav")));
                            QTest::qWait(120);
                            EXPECT_EQ(picker->findChild<QLabel*>("soundTitle")->text(), "wind_loop.wav");
                            ASSERT_TRUE(use->isEnabled());
                            if (!screenshots.isEmpty())
                                EXPECT_TRUE(picker->grab().save(QDir(screenshots).filePath("ambient-picker.png")));
                        }
                        if (useFile) use->click();
                        else picker->reject();
                    });
                    if (useFile) browse->click();
                    else action->trigger();
                    EXPECT_EQ(table->item(row, 1)->text(), useFile ? chosen : old);
                    EXPECT_EQ(draft->revision(), before);
                }
                dialog.findChild<QDialogButtonBox*>()->button(commit ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
            });
            if (!commit) EXPECT_EQ(draft->revision(), before);
        }
        EXPECT_EQ(draft->firstValue(entity.value(), key), ambient ? "ambient/wind_loop.wav" : "*ambient/wind.wav");
        EXPECT_EQ(draft->firstValue(entity.value(), "first"), "");
        EXPECT_EQ(draft->revision(), before + 1);
    }
}
TEST_F(EditorLayoutTest, OpeningPlayerPropertiesKeepsMissingAnglesImplicit) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    editor->locateEntity(draft->entityIdAt(1), false);
    inspectDialog(window, "selectionProperties", [&](QDialog& dialog) {
        auto* classes = dialog.findChild<QComboBox*>("objectClass");
        auto* table = dialog.findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(classes && table);
        EXPECT_EQ(classes->currentText(), "info_player_start");
        auto matches = table->findItems("angles", Qt::MatchExactly);
        ASSERT_EQ(matches.size(), 1);
        EXPECT_FALSE(table->isRowHidden(matches.first()->row()));
        EXPECT_EQ(table->item(matches.first()->row(), 1)->text(), "0 0 0");
        auto* yaw = dialog.findChild<QDoubleSpinBox*>("objectYaw");
        ASSERT_TRUE(yaw);
        EXPECT_EQ(yaw->text(), QStringLiteral("0°"));
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("object-properties.png")));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), before);
}
TEST_F(EditorLayoutTest, PointPlacementAndUndoLeaveLegacyStatisticsUntouched) {
    const auto key = "editor/statistics/point";
    prefs.setValue(key, 7);
    {
        Window w;
        openRoom(w);
        EXPECT_FALSE(w.findChild<QAction*>("operationStatistics"));
        auto* top = w.findChild<QWidget*>("topView");
        auto* tool = w.findChild<QComboBox*>("editorTool");
        auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(tool && top && studio && studio->activeDraft());
        const auto* draft = studio->activeDraft();
        const auto before = draft->document().entities().size();
        tool->setCurrentText("放置实体");
        ASSERT_EQ(tool->currentText(), "放置实体");
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
        EXPECT_EQ(draft->document().entities().size(), before + 1);
        EXPECT_EQ(prefs.value(key).toInt(), 7);
        QTest::keyClick(top, Qt::Key_Z, Qt::ControlModifier);
        EXPECT_EQ(draft->document().entities().size(), before);
    }
    Window reopened;
    EXPECT_FALSE(reopened.findChild<QAction*>("operationStatistics"));
    EXPECT_EQ(prefs.value(key).toInt(), 7);
}
TEST_F(EditorLayoutTest, BundledFgdVisualsRenderAndFollowTheActiveConfiguration) {
    const auto paths = bundledGameFgds("Counter-Strike");
    ASSERT_EQ(paths.size(), 1);
    auto catalog = FgdCatalog::readFiles(paths);
    ASSERT_TRUE(catalog);
    QTemporaryDir dir;
    const QByteArray source = R"({"classname" "worldspawn"}
        {"classname" "trigger_camera" "origin" "160 -64 0"}
        {"classname" "ambient_generic" "origin" "160 64 0"}
        {"classname" "trigger_changetarget" "origin" "160 0 0"}
        {"classname" "env_shooter" "origin" "180 0 0"}
        {"classname" "trigger_camera" "origin" "160 0 0" "model" "custom.mdl"}
        {"classname" "ambient_generic" "origin" "160 0 0" "model" "missing.spr"}
        {"classname" "hostage_entity" "origin" "160 0 0"}
        {"classname" "cycler_sprite" "origin" "160 0 0" "model" "custom.spr"})";
    const auto parsed = MapDocument::parse(source);
    ASSERT_TRUE(parsed);
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            dir.filePath("custom.mdl")));
    ASSERT_TRUE(QDir(dir.path()).mkdir("models"));
    ASSERT_TRUE(QFile::copy(dir.filePath("custom.mdl"), dir.filePath("models/hostage.mdl")));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/sdk_signal.spr"),
                            dir.filePath("custom.spr")));
    MapDraft draft(parsed.value(), dir.filePath("visuals.map"));
    const auto scene = BrushScene::build(draft);
    MapModels models;
    models.preloadFgdAssets(paths);
    models.refresh(draft, scene.points, catalog.value());
    auto model = [&](int row) { return models.get(draft.entityIdAt(row)); };
    auto sprite = [&](int row) { return models.sprite(draft.entityIdAt(row)); };
    ASSERT_TRUE(model(1) && sprite(2) && sprite(3) && model(4) && model(5) && model(7));
    EXPECT_TRUE(model(1)->mesh->source.endsWith("/CS/TriggerCamera.mdl"));
    EXPECT_TRUE(sprite(2)->asset->source.endsWith("/CS/AmbientGeneric.spr"));
    EXPECT_TRUE(sprite(2)->editorIcon);
    EXPECT_TRUE(sprite(3)->asset->source.endsWith("/CS/TriggerChangeTarget.spr"));
    EXPECT_TRUE(model(4)->mesh->source.endsWith("/CS/envshooter.mdl"));
    EXPECT_EQ(model(5)->mesh->name, "workshop_fan");
    EXPECT_EQ(model(7)->mesh->name, "workshop_fan");
    EXPECT_FALSE(sprite(6));
    ASSERT_TRUE(sprite(8));
    EXPECT_TRUE(sprite(8)->asset->source.endsWith("/custom.spr"));
    EXPECT_EQ(models.loadReport().rows.size(), 1);
    EXPECT_EQ(draft.document().originalBytes(), source);
    EditorCamera camera;
    camera.eye = {0,0,0};
    camera.yaw = 0;
    camera.pitch = 0;
    for (const auto row : {1, 2}) {
        auto isolated = scene;
        isolated.points.removeIf([&](const ScenePoint& p) { return p.entity != draft.entityIdAt(row); });
        camera.models = nullptr;
        const auto marker = renderMap(isolated, camera, {320,240}, {}, -1, -1);
        camera.models = &models;
        EXPECT_NE(renderMap(isolated, camera, {320,240}, {}, -1, -1), marker);
    }
    models.preloadFgdAssets({});
    models.refresh(draft, scene.points);
    EXPECT_FALSE(model(1));
    EXPECT_FALSE(sprite(2));
    EXPECT_TRUE(model(5));
}
TEST_F(EditorLayoutTest, BundledEditorArtFilesDecode) {
    QDirIterator it(":/fgd/Counter-Strike", {"*.mdl", "*.spr"}, QDir::Files, QDirIterator::Subdirectories);
    int models = 0, sprites = 0;
    while (it.hasNext()) {
        const auto path = it.next();
        SCOPED_TRACE(path.toStdString());
        if (path.endsWith(".mdl")) {
            const auto model = mdl::open(path);
            ASSERT_TRUE(model) << model.error().message.toStdString();
            EXPECT_FALSE(model.value().parts.isEmpty());
            ++models;
        } else {
            const auto sprite = spr::open(path);
            ASSERT_TRUE(sprite) << sprite.error().message.toStdString();
            EXPECT_FALSE(sprite.value().image(0).isNull());
            ++sprites;
        }
    }
    EXPECT_EQ(models, 2);
    EXPECT_EQ(sprites, 50);
}
TEST_F(EditorLayoutTest, MapModelsProjectAnimateAndRespectDistance) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),root.filePath("fan.mdl")));
    const QByteArray data = "{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"origin\" \"80 0 0\"\n\"model\" \"fan.mdl\"\n}\n";
    auto parsed = MapDocument::parse(data);
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value(),root.filePath("test.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_TRUE(models.get(draft.entityIdAt(1)));
    EditorCamera camera;
    camera.yaw=0; camera.pitch=0; camera.eye={0,0,32};
    auto render = [&]{ return renderMap(scene,camera,{320,240},{},-1,-1); };
    const auto marker = render();
    camera.models=&models;
    const auto still = render();
    EXPECT_NE(marker,still);
    const auto* mesh = models.get(draft.entityIdAt(1));
    QPoint sample(-1, -1);
    for (int y = 0; y < still.height() && sample.x() < 0; ++y)
        for (int x = 0; x < still.width(); ++x)
            if (still.pixel(x,y) != still.pixel(0,0) && still.pixel(x,y) != marker.pixel(x,y)) {
                sample = {x, y};
                break;
            }
    ASSERT_GE(sample.x(), 0);
    const auto surface = pickMapSurface(scene, camera, still.size(), sample, {}, 0, RenderStyle::Shaded);
    ASSERT_TRUE(surface);
    const float lens = still.width() * camera.focalRatio;
    const QVector3D ray(1, (160 - sample.x() - .5f) / lens, (120 - sample.y() - .5f) / lens);
    EXPECT_NEAR(surface->position.x(), mesh->hitDistance(camera.eye, ray, 1000.f, 0), .01f);
    EXPECT_NEAR(surface->normal.length(), 1.f, .001f);
    EXPECT_LT(QVector3D::dotProduct(ray, surface->normal), 0.f);
    float expected = 1000.f;
    mesh->faces(0,[&](const auto& vertices,const auto&,const QImage*) {
        if (expected<1000.f) return;
        const auto normal=QVector3D::crossProduct(vertices[1]-vertices[0],vertices[2]-vertices[0]).normalized();
        if (normal.isNull()) return;
        const auto middle=(vertices[0]+vertices[1]+vertices[2])/3;
        expected=mesh->hitDistance(middle+normal*10,-normal,1000.f,0);
    });
    EXPECT_LE(expected,10.001f);
    camera.modelSeconds=0.25;
    EXPECT_NE(still,render());
    camera.modelDistance=20;
    EXPECT_EQ(marker,render());
    EXPECT_FALSE(pickMapSurface(scene, camera, still.size(), sample, {}, 0, RenderStyle::Shaded));
}
TEST_F(EditorLayoutTest, ClickingVisibleModelAwayFromOriginSelectsItInCameraAndGrid) {
    QTemporaryDir root;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), root.filePath("fan.mdl")));
    const auto path = root.filePath("pick.map");
    ASSERT_TRUE(writeFile(path, "{\"classname\" \"worldspawn\"}\n{\"classname\" \"cycler\" \"origin\" \"0 0 0\" \"model\" \"fan.mdl\"}"));
    Window window;
    window.resize(1240, 800);
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->openMap(path));
    QApplication::processEvents();
    QSettings settings(root.filePath("view.ini"), QSettings::IniFormat);
    settings.setValue("editor/grid/models", true);
    settings.setValue("editor/models/precise", false);
    editor->restoreConfiguration(settings);
    // Sample a rendered model pixel. Its name now sits outside the pickable mesh.
    auto* names = editor->findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(names);
    names->setChecked(false);
    const int id = studio->activeDraft()->entityIdAt(1);
    editor->frame();
    for (const auto* pane : {"cameraView", "frontView", "topView"}) {
        SCOPED_TRACE(pane);
        auto* view = editor->findChild<QWidget*>(pane);
        ASSERT_TRUE(view);
        editor->locateEntity(id, true);
        editor->locateEntity(-1, false);
        editor->setEntityHidden(id,true);
        const auto background = view->grab().toImage();
        editor->setEntityHidden(id,false);
        const auto unselected = view->grab().toImage();
        QPoint hit(-1, -1);
        for (int y = 32; y < view->height() - 3 && hit.x() < 0; ++y) {
            for (int x = 3; x < view->width() - 3; ++x) {
                if (QLineF(QPoint(x,y), view->rect().center()).length() < 17) continue;
                if (background.pixel(x,y) != unselected.pixel(x,y)) { hit = {x,y}; break; }
            }
        }
        ASSERT_GE(hit.x(), 0);
        QTest::mouseClick(view, Qt::LeftButton, {}, hit);
        EXPECT_EQ(editor->selectedEntity(), id);
    }
}
TEST_F(EditorLayoutTest, SelectedLightShowsPurpleMarkerInAllFourViews) {
    // An old test build may have left this setting enabled.
    prefs.setValue("editor/render/entityIcons",true);
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->importFgds({}));
    auto* draft = studio->activeDraft();
    auto light = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "2048 0 1024"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->locateEntity(light.value(), true);
    const auto revision = draft->revision();
    for (const auto* name : {"topView", "sideView", "frontView", "cameraView"}) {
        auto* view = editor->findChild<QWidget*>(name);
        ASSERT_TRUE(view);
        EXPECT_TRUE(QTest::qWaitFor([&] {
            const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
            bool lightTile = false, darkTile = false;
            for (int y = 0; y < image.height(); ++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                for (int x = 0; x < image.width(); ++x) {
                    lightTile |= row[x] == qRgb(204, 138, 255);
                    darkTile |= row[x] == qRgb(132, 68, 185);
                    if (lightTile && darkTile) return true;
                }
            }
            return false;
        }, 1500)) << name;
    }
    auto* cameraView = editor->findChild<QWidget*>("cameraView");
    editor->locateEntity(-1, false);
    QPoint sidePixel(-1, -1);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        const auto pixmap = cameraView->grab();
        const auto image = pixmap.toImage().convertToFormat(QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixel(x, y) == qRgb(168, 96, 218)) {
                    sidePixel = (QPointF(x, y) / pixmap.devicePixelRatio()).toPoint();
                    return true;
                }
            }
        }
        return false;
    }, 1500));
    QTest::mouseClick(cameraView, Qt::LeftButton, {}, sidePixel);
    EXPECT_EQ(editor->selectedEntity(), light.value());
    capture(window, "purple-point-cube.png");
    EXPECT_EQ(draft->revision(), revision);
}

TEST_F(EditorLayoutTest, EntityMarkersUseInheritedFgdBoundsColorAndKeepAuthoredSprites) {
    const auto catalog = FgdCatalog::parse(R"fgd(
        @BaseClass size(-6 -12 -4, 6 12 20) color(210 28 112) = Base []
        @PointClass base(Base) iconsprite("fake.spr") = qa_icon []
        @PointClass sprite() = qa_default [ model(sprite) : "Image" : "fake.spr" ]
        @PointClass color(260 -1 0) = qa_bad []
    )fgd");
    ASSERT_TRUE(catalog);
    QTemporaryDir tmp;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/sdk_signal.spr"),tmp.filePath("fake.spr")));
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "qa_icon" "origin" "128 0 0"}
        {"classname" "env_sprite" "origin" "128 56 0" "model" "fake.spr"}
        {"classname" "qa_bad" "origin" "128 -56 0"}
        {"classname" "cycler_sprite" "origin" "-128 0 0" "model" "fake.spr"})").value(),tmp.filePath("scene.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.editorIcons=false;
    models.roots={tmp.path()};
    EXPECT_TRUE(models.preloadLocalFgdAssets(catalog.value()).result().sprites.isEmpty());
    models.refresh(draft,scene.points,catalog.value());
    EXPECT_FALSE(models.sprite(1));
    ASSERT_TRUE(models.sprite(2));
    EXPECT_FALSE(models.sprite(2)->editorIcon);
    ASSERT_TRUE(models.sprite(4));
    EXPECT_FALSE(models.sprite(4)->editorIcon);
    ASSERT_TRUE(models.marker(1) && models.marker(3));
    EXPECT_EQ(models.marker(1)->half,QVector3D(6,12,12));
    EXPECT_EQ(models.marker(1)->center,QVector3D(0,0,8));
    EXPECT_EQ(models.marker(1)->colors[0],qRgb(210,28,112));
    EXPECT_EQ(models.marker(3)->half,QVector3D(8,8,8));
    EXPECT_EQ(models.marker(3)->colors[0],qRgb(220,0,220));
    WalkGpu gpu(BrushApi::Vulkan);
    QImage ids;
    EditorCamera camera{{},0,0};
    camera.models = &models;
    camera.pointIds = &ids;
    const QSize size(480,320);
    const auto frame = renderMapGpu(gpu,scene,camera,size,{},-1,-1,{}, {},RenderStyle::Shaded,false);
    ASSERT_TRUE(gpu.isVulkan() && !frame.isNull() && !ids.isNull());
    const auto pixel = frame.pixelColor(240,124);
    EXPECT_NEAR(pixel.red(),210,1);
    EXPECT_NEAR(pixel.green(),28,1);
    EXPECT_NEAR(pixel.blue(),112,1);
    EXPECT_EQ(ids.pixel(240,124),2u);
    EXPECT_EQ(pickMapPoint(scene,camera,size,{240,124},{},0,RenderStyle::Shaded),1);
    EXPECT_EQ(pickMapPoint(scene,camera,size,{240,182},{},0,RenderStyle::Shaded),-1);
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(frame.save(shots+"/markers.png"));
}

TEST_F(EditorLayoutTest, NearbyEntityNamesRespectDistanceWallsAndToolbar) {
    Window window;
    window.resize(1380,850);
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view = window.findChild<QWidget*>("cameraView");
    auto* names = window.findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(studio && editor && names && view);
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.createPoints(draft.revision(),{
        {{"classname","env_laser"},{"origin","160 -48 0"},{"targetname","laser2"}},
        {{"classname","info_target"},{"origin","160 0 0"},{"targetname","laser3"}},
        {{"classname","ambient_generic"},{"origin","160 48 0"},{"targetname","laser4"}}
    }));
    studio->refreshDraft();
    editor->setViewRenderer(ViewRenderer::Vulkan);
    auto sample = [&](int x, bool on) {
        names->setChecked(on);
        editor->setPerspectivePose({float(x),0,0},0,0,85);
        QTest::qWait(80);
        return view->grab().toImage();
    };
    const auto nearImage = sample(0,true);
    ASSERT_TRUE(view->property("gpuFrameSize").toSize().isValid());
    EXPECT_NE(nearImage,sample(0,false));
    const auto farImage = sample(-400,true);
    EXPECT_EQ(farImage,sample(-400,false));
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) {
        EXPECT_TRUE(nearImage.save(shots+"/near.png"));
        EXPECT_TRUE(farImage.save(shots+"/far.png"));
    }
    ASSERT_TRUE(draft.addBox({64,-120,-80},{80,120,80},"BRICK"));
    studio->refreshDraft();
    const auto wall = sample(0,true);
    EXPECT_EQ(wall,sample(0,false));
}

TEST_F(EditorLayoutTest, PurplePointCubeProjectsFacesAndPicksOnlyVisiblePixels) {
    BrushScene scene;
    const QVector3D origin(100, 0, 0);
    scene.points.append(ScenePoint{7, origin, "light"});
    EditorCamera camera;
    QImage ids;
    camera.pointIds = &ids;
    const QSize size(320, 240);
    auto aim = [&](float yaw, float pitch) {
        camera.yaw = yaw;
        camera.pitch = pitch;
        camera.eye = origin - camera.forward() * 100;
    };
    aim(0, 0);
    const auto front = renderMap(scene, camera, size, {}, -1, -1);
    EXPECT_EQ(front.pixel(160, 120), pointMarkerDark);
    EXPECT_EQ(ids.pixel(160, 120), 8u);
    aim(45, -30);
    for (auto style : {RenderStyle::Shaded, RenderStyle::Textured, RenderStyle::Flat, RenderStyle::Wireframe}) {
        for (bool selected : {false, true}) {
            const auto view = renderMap(scene, camera, size, {}, selected ? 7 : -1, -1, 0, {}, {}, style);
            ASSERT_EQ(view.size(), size);
            EXPECT_NE(view, front);
            QSet<QRgb> colors;
            QRect bounds;
            for (int y = 0; y < size.height(); ++y) {
                for (int x = 0; x < size.width(); ++x) {
                    if (ids.pixel(x,y) != 8u) continue;
                    colors.insert(view.pixel(x,y));
                    bounds |= QRect(x,y,1,1);
                }
            }
            ASSERT_TRUE(bounds.isValid());
            EXPECT_TRUE(colors.contains(pointMarkerLight));
            EXPECT_TRUE(colors.contains(qRgb(168, 96, 218)));
            EXPECT_TRUE(colors.contains(pointMarkerDark));
            EXPECT_EQ(colors.contains(qRgb(255, 69, 69)), selected);
            EXPECT_EQ(ids.pixel(bounds.topLeft()), 0u);
            EXPECT_EQ(ids.pixel(160, 120), 8u);
        }
    }
    EXPECT_FALSE(pickMapSurface(scene, camera, size, {160, 120}, {}, 0, RenderStyle::Shaded));
    aim(0, 0);
    camera.farClip = 100 - pointCubeHalfSize + 1; // Only the front of the cube is in range.
    renderMap(scene, camera, size, {}, -1, -1);
    EXPECT_EQ(ids.pixel(160, 120), 8u);
    camera.farClip = 100 - pointCubeHalfSize - 1;
    renderMap(scene, camera, size, {}, -1, -1);
    EXPECT_EQ(ids.pixel(160, 120), 0u);
    camera.farClip = 0;
    auto map = MapDocument::parse("{\"classname\" \"worldspawn\"}");
    ASSERT_TRUE(map);
    MapDraft draft(map.value(), "cube-test.map");
    ASSERT_TRUE(draft.addBox({80,-32,-32}, {82,32,32}, "GRID"));
    scene.brushes = BrushScene::build(draft).brushes;
    renderMap(scene, camera, size, {}, -1, -1);
    EXPECT_EQ(ids.pixel(160, 120), 0u);
}

TEST_F(EditorLayoutTest, GridDirectionsFollowNameZoomWithoutHidingTeleportMarkers) {
    Window window;
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio && editor && studio->importFgds({csFgdChinese}));
    auto& draft = *studio->activeDraft();
    for (int i=-4;i<=4;++i) {
        for (int j=-4;j<=4;++j) {
            const auto pos = QString("%1 %2 %3").arg(i*128).arg(j*128).arg((i+j)*128);
            ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_teleport_destination"},
                {"origin",pos},{"angles","-30 45 0"}}));
        }
    }
    studio->refreshDraft();
    editor->frame();
    const auto revision = draft.revision();
    auto* names = editor->findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(names);
    names->setChecked(false);
    for (auto id : {"topView","frontView","sideView"}) {
        SCOPED_TRACE(id);
        auto* pane = editor->findChild<QWidget*>(id);
        ASSERT_TRUE(pane);
        const auto at = pane->rect().center();
        const auto zoom = [&](int steps) {
            QWheelEvent wheel(at,pane->mapToGlobal(at),{},{0,steps*120},{},{},Qt::NoScrollPhase,false);
            QApplication::sendEvent(pane,&wheel);
        };
        const auto image = [&](const char* phase) {
            const auto shot = pane->grab().toImage().convertToFormat(QImage::Format_RGB32);
            const auto path = qEnvironmentVariable("GAMS_LINK_SHOTS");
            if (!path.isEmpty()) EXPECT_TRUE(shot.save(path+"/"+id+"-arrows-"+phase+".png"));
            return shot;
        };
        const auto contains = [](const QImage& shot,QRgb color) {
            for (int y=0;y<shot.height();++y) {
                const auto* row = reinterpret_cast<const QRgb*>(shot.constScanLine(y));
                if (std::find(row,row+shot.width(),color)!=row+shot.width()) return true;
            }
            return false;
        };
        zoom(-40);
        const auto floor = .9*std::min(pane->width(),pane->height())/262144.;
        zoom(qRound(std::log(.07/floor)/std::log(1.25)));
        const auto overview = image("far");
        EXPECT_TRUE(contains(overview,teleportMarkerColors[1]));
        EXPECT_FALSE(contains(overview,entityDirectionColor));
        // The same projection should have translucent arrows at a lower threshold.
        prefs.setValue("editor/grid/entityNameZoom",5);
        editor->restoreConfiguration(prefs);
        const auto faded = image("faded");
        EXPECT_NE(faded,overview);
        EXPECT_FALSE(contains(faded,entityDirectionColor));
        prefs.setValue("editor/grid/entityNameZoom",10);
        editor->restoreConfiguration(prefs);
        zoom(8);
        EXPECT_TRUE(contains(image("near"),entityDirectionColor));
        zoom(-8);
        EXPECT_FALSE(contains(image("back"),entityDirectionColor));
        prefs.setValue("editor/grid/entityNameZoom",0);
        editor->restoreConfiguration(prefs);
        EXPECT_TRUE(contains(image("always"),entityDirectionColor));
        prefs.setValue("editor/grid/entityNameZoom",10);
        editor->restoreConfiguration(prefs);
    }
    EXPECT_EQ(draft.revision(),revision);
}

TEST_F(EditorLayoutTest, TeleportDestinationShowsGreenMarkerAndFacingInFourViews) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    const auto teleport = draft->createPoint(draft->revision(), {{"classname", "info_teleport_destination"},
        {"origin", "2048 0 1024"}, {"angles", "-30 180 0"}});
    ASSERT_TRUE(teleport);
    studio->refreshDraft();
    editor->locateEntity(teleport.value(), true);
    const auto stored = draft->document().originalBytes();
    for (const auto* name : {"topView", "sideView", "frontView", "cameraView"}) {
        auto* view = editor->findChild<QWidget*>(name);
        ASSERT_TRUE(view);
        EXPECT_TRUE(QTest::qWaitFor([&] {
            const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
            bool green = false, arrow = false;
            for (int y = 0; y < image.height(); ++y) {
                const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                for (int x = 0; x < image.width(); ++x) {
                    green |= std::find(teleportMarkerColors.begin(), teleportMarkerColors.end(), row[x]) != teleportMarkerColors.end();
                    arrow |= row[x] == entityDirectionColor;
                    if (green && arrow) return true;
                }
            }
            return false;
        }, 1500)) << name;
    }
    capture(window, "teleport-destination-marker.png");
    ASSERT_TRUE(studio->importFgds({}));
    auto* grid = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(grid);
    const auto noFgd = grid->grab().toImage().convertToFormat(QImage::Format_RGB32);
    bool green = false;
    for (int y = 0; y < noFgd.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(noFgd.constScanLine(y));
        green |= std::find(row, row + noFgd.width(), teleportMarkerColors[1]) != row + noFgd.width();
        EXPECT_EQ(std::find(row, row + noFgd.width(), entityDirectionColor), row + noFgd.width());
    }
    EXPECT_TRUE(green);
    EXPECT_EQ(draft->document().originalBytes(), stored);
}

TEST_F(EditorLayoutTest, TeleportArrowProjectsMapAnglesAndRespectsBrushDepth) {
    const auto fgd = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(fgd);
    const auto map = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "INFO_TELEPORT_DESTINATION" "origin" "0 120 0" "angles" "0 180 25"})");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    const int id = draft.entityIdAt(1);
    const auto angles = draft.pairId(id, 2);
    const QSize size(320, 240);
    EditorCamera camera;
    camera.yaw = 90;
    camera.pitch = 0;
    QImage ids;
    camera.pointIds = &ids;
    auto arrowBounds = [&](const BrushScene& scene) {
        const auto frame = renderMap(scene, camera, size, {}, -1, -1);
        QRect bounds;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = 0; x < frame.width(); ++x)
                if (frame.pixel(x, y) == entityDirectionColor) bounds |= QRect(x, y, 1, 1);
        return bounds;
    };
    auto scene = BrushScene::build(draft, &fgd.value());
    ASSERT_EQ(scene.points.size(), 1);
    const auto left = arrowBounds(scene);
    ASSERT_TRUE(left.isValid());
    EXPECT_LT(left.right(), size.width() / 2);
    EXPECT_EQ(ids.pixel(left.center()), quint32(id + 1));
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, id, angles, "angles", "-45 0 0"}}));
    scene = BrushScene::build(draft, &fgd.value());
    const auto upRight = arrowBounds(scene);
    ASSERT_TRUE(upRight.isValid());
    EXPECT_GT(upRight.left(), size.width() / 2);
    EXPECT_LT(upRight.bottom(), size.height() / 2);

    ASSERT_TRUE(draft.addBox({-64, 90, -32}, {64, 92, 32}, "GRID"));
    scene = BrushScene::build(draft, &fgd.value());
    EXPECT_FALSE(arrowBounds(scene).isValid());
    EXPECT_EQ(ids.pixel(upRight.center()), 0u);
}

TEST_F(EditorLayoutTest, EntityFacingReadsExplicitAnglesAndFgdDefaultsOnlyForDeclaredFields) {
    const auto fgd = FgdCatalog::parse(R"(@BaseClass = Facing [angles(string) : "Facing" : "0 180 0"]
        @PointClass base(Facing) = facing_point []
        @SolidClass = legacy_door [angle(integer) : "Direction" : -1]
        @PointClass = no_facing [])");
    const auto map = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "facing_point"}
        {"classname" "facing_point" "angles" "90 0 25"}
        {"classname" "legacy_door"}
        {"classname" "legacy_door" "angles" "0 -2 0"}
        {"classname" "no_facing" "angles" "0 90 0"}
        {"classname" "unknown_entity" "angle" "90"})");
    ASSERT_TRUE(fgd && map);
    MapDraft draft(map.value());
    const auto facing = [&](int row, bool solid = false) {
        return entityFacing(draft, draft.entityIdAt(row), fgd.value(), solid);
    };
    EXPECT_LT((facing(1) - QVector3D(-1, 0, 0)).length(), 1e-5f);
    EXPECT_LT((facing(2) - QVector3D(0, 0, -1)).length(), 1e-5f);
    EXPECT_LT((facing(3, true) - QVector3D(0, 0, 1)).length(), 1e-5f);
    EXPECT_EQ(facing(4, true), QVector3D(0, 0, -1));
    EXPECT_TRUE(facing(5).isNull());
    EXPECT_TRUE(facing(6).isNull());
}

TEST_F(EditorLayoutTest, SelectedFgdDoorShowsDirectionUntilItsFgdIsRemoved) {
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft->addBox({2048, 0, 1024}, {2080, 32, 1056}, "GRID"));
    const auto brush = int(draft->document().entities().first().brushes.size() - 1);
    const auto door = draft->convertBrushes({{draft->entityIdAt(0), brush}}, "func_door");
    ASSERT_TRUE(door && !door.value().isEmpty());
    const auto id = door.value().cbegin()->first;
    ASSERT_TRUE(draft->apply(draft->revision(), {{PairAction::Append, id, 0, "angles", "90 0 0"}}));
    studio->refreshDraft();
    editor->locateEntity(id, true);
    const auto stored = draft->document().originalBytes();
    auto* side = editor->findChild<QWidget*>("sideView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(side && camera);
    const auto viewImage = [](QWidget& view) {
        return view.grab().toImage().convertToFormat(QImage::Format_RGB32);
    };
    const auto arrowBounds = [&](QWidget& view) {
        const auto image = viewImage(view);
        QRect bounds;
        for (int y = 0; y < image.height(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if (row[x] == entityDirectionColor) bounds |= QRect(x, y, 1, 1);
        }
        return bounds;
    };
    ASSERT_TRUE(QTest::qWaitFor([&] { return arrowBounds(*side).isValid(); }, 1500)) << "side view";
    const qreal centerY = side->height() * .5 * side->devicePixelRatioF();
    EXPECT_GT(arrowBounds(*side).top(), centerY);
    const bool visibleInCamera = QTest::qWaitFor([&] { return arrowBounds(*camera).isValid(); }, 1500);
    const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!screenshots.isEmpty())
        EXPECT_TRUE(viewImage(*camera).save(QDir(screenshots).filePath("fgd-selected-door-perspective.png")));
    ASSERT_TRUE(visibleInCamera) << "perspective view";
    capture(window, "fgd-selected-door-direction.png");
    const auto zoomSide = [&](int steps) {
        const QPointF at(side->width()*.5,side->height()*.5);
        QWheelEvent wheel(at,side->mapToGlobal(at),{},{0,steps*120},{},{},Qt::NoScrollPhase,false);
        QApplication::sendEvent(side,&wheel);
    };
    zoomSide(-28);
    EXPECT_TRUE(arrowBounds(*side).isEmpty());
    EXPECT_TRUE(arrowBounds(*camera).isValid());
    zoomSide(28);
    EXPECT_TRUE(arrowBounds(*side).isValid());
    editor->locateEntity(-1, false);
    EXPECT_TRUE(QTest::qWaitFor([&] { return arrowBounds(*side).isEmpty(); }, 1500));
    editor->locateEntity(id, false);
    ASSERT_TRUE(QTest::qWaitFor([&] { return arrowBounds(*side).isValid(); }, 1500));
    ASSERT_TRUE(studio->importFgds({}));
    EXPECT_TRUE(QTest::qWaitFor([&] { return arrowBounds(*side).isEmpty(); }, 1500));
    EXPECT_EQ(draft->document().originalBytes(), stored);
}

TEST_F(EditorLayoutTest, EnvSpriteRendersTimedFramesWithTransparentPixelsAndOcclusion) {
    QTemporaryDir root;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"), root.filePath("signal.spr")));
    auto map = MapDocument::parse("{\"classname\" \"worldspawn\"}\n{\"classname\" \"env_sprite\" \"origin\" \"100 0 0\" "
                                  "\"model\" \"signal.spr\" \"framerate\" \"5\"}");
    ASSERT_TRUE(map);
    MapDraft draft(map.value(), root.filePath("sprite.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft, scene.points);
    ASSERT_TRUE(models.animatedSprites);
    auto* sprite = models.sprite(draft.entityIdAt(1));
    ASSERT_TRUE(sprite);
    EXPECT_EQ(sprite->frameAt(.19), 0);
    EXPECT_EQ(sprite->frameAt(.21), 1);
    EXPECT_EQ(sprite->frameAt(.30), 2);
    EXPECT_EQ(sprite->frameAt(.61), 0);
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.models = &models;
    QImage ids;
    camera.pointIds = &ids;
    auto render = [&] { return renderMap(scene, camera, {320,240}, {}, -1, -1); };
    const auto first = render();
    const auto firstIds = ids;
    camera.spriteSeconds = .3;
    EXPECT_NE(first, render());
    camera.farClip = 50;
    const auto empty = render();
    EXPECT_NE(first, empty);
    int opaque = 0, transparent = 0;
    QPoint solidPixel, hole;
    const auto source = sprite->asset->image(0);
    const auto origin = sprite->asset->frames[0].origin;
    const double zoom = first.width() * camera.focalRatio / 100.;
    for (int y = 0; y < source.height(); ++y) for (int x = 0; x < source.width(); ++x) {
        const QPoint sample(int(160 + (origin.x() + x + .5) * zoom), int(120 + (y - origin.y() + .5) * zoom));
        ASSERT_TRUE(first.rect().contains(sample));
        EXPECT_EQ(ids.pixel(sample), 0u);
        if (qAlpha(source.pixel(x, y))) {
            solidPixel = sample;
            EXPECT_EQ(firstIds.pixel(sample), quint32(draft.entityIdAt(1) + 1));
            ++opaque;
        } else {
            hole = sample;
            EXPECT_EQ(firstIds.pixel(sample), 0u);
            EXPECT_EQ(first.pixel(sample), empty.pixel(sample));
            ++transparent;
        }
    }
    EXPECT_GT(opaque, 100);
    EXPECT_GT(transparent, 100);
    camera.spriteSeconds = 0;
    auto surfaceAt = [&](QPoint pixel) {
        return pickMapSurface(scene, camera, first.size(), pixel, {}, 0, RenderStyle::Shaded);
    };
    EXPECT_FALSE(surfaceAt(solidPixel)); // Beyond far clip.
    camera.farClip = 0;
    ASSERT_TRUE(surfaceAt(solidPixel));
    EXPECT_EQ(pickMapPoint(scene, camera, first.size(), solidPixel, {}, 0, RenderStyle::Shaded), draft.entityIdAt(1));
    EXPECT_EQ(pickMapPoint(scene, camera, first.size(), hole, {}, 0, RenderStyle::Shaded), -1);
    EXPECT_EQ(surfaceAt(solidPixel)->normal, QVector3D(-1,0,0));
    EXPECT_NEAR(surfaceAt(solidPixel)->position.x(), 100.f, .001f);
    EXPECT_FALSE(surfaceAt(hole));
    ASSERT_TRUE(draft.addBox({140,-150,-150},{150,150,150},"GRID"));
    scene = BrushScene::build(draft);
    ASSERT_TRUE(surfaceAt(hole));
    EXPECT_NEAR(surfaceAt(hole)->position.x(), 140.f, .001f);
    ASSERT_TRUE(surfaceAt(solidPixel));
    EXPECT_NEAR(surfaceAt(solidPixel)->position.x(), 100.f, .001f);
    const int id = draft.entityIdAt(1);
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, id, draft.pairId(id, 3), "framerate", "0"}}));
    models.refresh(draft, scene.points);
    ASSERT_FALSE(models.animatedSprites);
    ASSERT_TRUE(models.sprite(id));
    EXPECT_EQ(models.sprite(id)->frameAt(4.), 0);
    ASSERT_TRUE(draft.addBox({40,-70,-70},{60,70,70},"GRID"));
    camera.farClip = 0;
    scene = BrushScene::build(draft);
    const auto blocked = render();
    ASSERT_TRUE(surfaceAt(solidPixel));
    EXPECT_NEAR(surfaceAt(solidPixel)->position.x(), 40.f, .001f);
    scene.points.clear();
    EXPECT_EQ(blocked, render());
}
TEST_F(EditorLayoutTest, PreloadSeparatesWorldViewAndUnresolvedModelCounts) {
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), dir.filePath("fan.mdl")));
    const auto entity = [](const QByteArray& type, const QByteArray& name, int x) -> QByteArray {
        return "{\n\"classname\" \"" + type + "\"\n\"model\" \"" + name + "\"\n\"origin\" \"" +
               QByteArray::number(x) + " 0 0\"\n}\n";
    };
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n" +
        entity("cycler", "fan.mdl", 300) + entity("cycler", "fan.mdl", -300) +
        entity("info_player_start", "fan.mdl", 300) + entity("cycler", "missing.mdl", 300));
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value(), dir.filePath("load.map"));
    MapModels models;
    models.refresh(draft, BrushScene::build(draft).points);
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    const auto report = models.loadReport(&camera, {640, 480});
    ASSERT_EQ(report.rows.size(), 2);
    EXPECT_EQ(report.rows[0].path, "fan.mdl");
    EXPECT_EQ(report.rows[0].instances, 2);
    EXPECT_EQ(report.rows[0].inView, 1);
    EXPECT_GT(report.viewTriangles, 0);
    EXPECT_EQ(report.triangles, report.viewTriangles * 2);
    EXPECT_EQ(report.unresolved, 1);
    EXPECT_EQ(report.rows[1].unresolved, 1);
    camera.yaw = 90;
    EXPECT_EQ(models.loadReport(&camera, {640, 480}).viewTriangles, 0);
}
TEST_F(EditorLayoutTest, PreloadCountsSelectedBodyVariantsOnly) {
    auto asset = std::make_shared<mdl::Model>();
    for (int partIndex = 0; partIndex < 2; ++partIndex) {
        mdl::BodyPart part;
        for (int variant = 0; variant < 2; ++variant) {
            mdl::PartModel sub{};
            sub.triangles.resize((partIndex + 1) * (variant + 1));
            part.models.append(sub);
        }
        asset->parts.append(part);
    }
    MapModel instance;
    instance.mesh = asset;
    for (int body = 0; body < 4; ++body) {
        instance.body = body;
        EXPECT_EQ(instance.triangleCount(), 3 + body);
    }
}
TEST_F(EditorLayoutTest, ModelDragKeepsStationaryGridUntilCommit) {
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            dir.filePath("fan.mdl")));
    const auto path = dir.filePath("drag.map");
    ASSERT_TRUE(writeFile(path,"{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"cycler_sprite\"\n\"origin\" \"0 0 0\"\n\"model\" \"fan.mdl\"\n}\n"));
    const auto saved = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (saved.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",saved);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    prefs.setValue("editor/grid/models",true);
    prefs.setValue("editor/grid/crosshair",true);
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->openMap(path));
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    auto& draft = *studio->activeDraft();
    const auto id = draft.entityIdAt(1);
    const auto before = draft.document().originalBytes();
    studio->selectEntity(id);
    auto* tree = studio->findChild<QTreeWidget*>("mapEntityTree");
    auto* table = studio->findChild<QTableWidget*>("mapPairs");
    ASSERT_TRUE(tree && table && !tree->selectedItems().isEmpty());
    const QPersistentModelIndex selected(tree->indexFromItem(tree->selectedItems().first()));
    const auto center = top->rect().center();
    QTest::mousePress(top,Qt::LeftButton,{},center);
    ASSERT_EQ(editor->selectedEntity(),id);
    QTest::mouseMove(top,center+QPoint(24,0));
    const auto first = top->grab().toImage();
    const int builds = top->property("gridBackdropBuilds").toInt();
    const int scenes = top->property("gridSceneDraws").toInt();
    EXPECT_GT(scenes,0);
    EXPECT_GT(builds,0);
    QTest::mouseMove(top,center+QPoint(96,0));
    EXPECT_NE(first,top->grab().toImage());
    EXPECT_EQ(top->property("gridSceneDraws").toInt(),scenes);
    EXPECT_EQ(top->property("gridBackdropBuilds").toInt(),builds);
    EXPECT_EQ(draft.document().originalBytes(),before);
    const auto labels = editor->brushScene().entityLabels;
    QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(96,0));
    EXPECT_TRUE(labels.isSharedWith(editor->brushScene().entityLabels));
    EXPECT_TRUE(selected.isValid());
    const auto origins = table->findItems("origin",Qt::MatchExactly);
    ASSERT_EQ(origins.size(),1);
    EXPECT_EQ(table->item(origins.first()->row(),1)->text(),draft.firstValue(id,"origin"));
    EXPECT_EQ(editor->brushScene().points.first().position,BrushScene::build(draft).points.first().position);
    EXPECT_NE(draft.firstValue(id,"origin"),"0 0 0");
    EXPECT_EQ(draft.firstValue(id,"model"),"fan.mdl");
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);

    QApplication::processEvents();
    QMimeData clip;
    clip.setData("application/x-gams-map-point",draft.document().view(draft.document().entities().at(1).span).toByteArray());
    editor->beginPaste(&clip);
    // Deliver the same unpressed moves as the benchmark without warping
    // the system cursor. The marker must move independently of the crosshair.
    auto hover = [&](QPoint at) {
        QMouseEvent move(QEvent::MouseMove,at,top->mapToGlobal(at),Qt::NoButton,Qt::NoButton,{});
        QApplication::sendEvent(top,&move);
    };
    hover(center+QPoint(24,0));
    const auto marker = top->grab().toImage();
    const int placed = top->property("gridSceneDraws").toInt();
    hover(center+QPoint(96,0));
    EXPECT_NE(marker,top->grab().toImage());
    EXPECT_EQ(top->property("gridSceneDraws").toInt(),placed);
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST_F(EditorLayoutTest, LargeModelGridReusesOnlyStationaryProjections) {
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            dir.filePath("fan.mdl")));
    const auto path = dir.filePath("large.map");
    ASSERT_TRUE(writeFile(path,"{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"cycler_sprite\"\n\"origin\" \"0 0 0\"\n\"model\" \"fan.mdl\"\n\"scale\" \"12\"\n}\n"));
    const auto saved = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (saved.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",saved);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    prefs.setValue("editor/grid/models",true);
    prefs.setValue("editor/grid/crosshair",false);
    Window window;
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->openMap(path));
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    QTest::qWait(200);
    const auto first = top->grab().toImage();
    const auto hits = [&] { return top->property("largeGridHits").toInt(); };
    const int count = hits();
    EXPECT_EQ(first,top->grab().toImage());
    if (top->devicePixelRatioF()==1) EXPECT_GT(hits(),count);
    const auto center = top->rect().center();
    QWheelEvent zoom(center,top->mapToGlobal(center),{},QPoint(0,-240),
                     Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&zoom);
    QTest::qWait(200);
    const auto smaller = top->grab().toImage();
    EXPECT_NE(smaller,first);
    editor->frame();
    QTest::qWait(200);
    EXPECT_EQ(first,top->grab().toImage());
}

TEST_F(EditorLayoutTest, DISABLED_MdlGridMotion) {
    const auto src = qEnvironmentVariable("GAMS_MDL_GRID_ROUTE");
    if (src.isEmpty()) GTEST_SKIP();
    const int copies = qEnvironmentVariableIntValue("GAMS_MDL_COPIES");
    ASSERT_GE(copies,0);
    ASSERT_LE(copies,18);
    QTemporaryDir dir;
    QFile file(src);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    auto bytes = file.readAll();
    const auto root = QFileInfo(src).absoluteDir();
    auto modelsRoot = root;
    ASSERT_TRUE(modelsRoot.cdUp());
    const auto model = QStringLiteral("models/arte/drift/drift.mdl");
    const auto doc = MapDocument::parse(bytes);
    ASSERT_TRUE(doc);
    ASSERT_GT(doc.value().entities().size(),23);
    const auto stamp = doc.value().view(doc.value().entities().at(23).span).toByteArray();
    ASSERT_TRUE(stamp.contains(model.toUtf8()) && stamp.contains("-1088 -832 344"));
    for (int i=0;i<copies;++i) {
        auto next = stamp;
        next.replace("-1088 -832 344",QByteArray::number((i%6-3)*3584)+" "+QByteArray::number((i/6-1)*3072)+" 344");
        bytes += '\n'+next+'\n';
    }
    const auto path = dir.filePath("motion.map");
    ASSERT_TRUE(writeFile(path,bytes));
    for (auto key : {"editor/grid/models","editor/grid/crosshair","editor/grid/vertices","editor/grid/scrollbars",
                     "editor/render/antialias","editor/render/animateModels","editor/render/animateTextures",
                     "editor/bar/links","editor/bar/transparentToolTextures","editor/bar/opacity","editor/render/dragSelection"})
        prefs.setValue(key,true);
    prefs.setValue("editor/render/modelDistance",2000);
    prefs.setValue("editor/grid/entityNames",false);
    prefs.setValue("editor/render/directPresent",false);
    prefs.setValue("extensions/staticBrushCache",false);
    Window window;
    window.resize(1920,1040);
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    ASSERT_TRUE(studio->openMap(path));
    editor->restoreConfiguration(prefs);
    QStringList wads;
    for (const auto& name : root.entryList({"*.wad"},QDir::Files)) wads.append(root.filePath(name));
    editor->setWads(wads);
    editor->setModelRoots({modelsRoot.absolutePath()},{});
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* step = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(top && camera && step);
    step->setCurrentText("64");
    camera->setFixedSize(671,368);
    QTest::qWait(200);
    auto& d = *studio->activeDraft();
    const int id = d.entityIdAt(23);
    const auto& scene = editor->brushScene();
    ASSERT_EQ(scene.points.size(),175+copies);
    ASSERT_EQ(scene.brushes.size(),4363);
    {
        MapModels models;
        models.roots = {modelsRoot.absolutePath()};
        models.refresh(d,scene.points);
        ASSERT_TRUE(models.get(id));
        qInfo() << "mdl" << copies << scene.points.size() << models.get(id)->gridMesh().triangles.size()
                << models.get(id)->gridMesh().low << models.get(id)->gridMesh().high << models.loadReport().triangles;
    }
    editor->frame();
    editor->locateEntity(id,false);
    editor->centerSelection(false);
    editor->setPerspectivePose({-544,192,1348},45,-10,90);
    QTest::qWait(300);
    qInfo() << "display" << QGuiApplication::platformName() << camera->property("gpuFrameSize") << top->size();
    const bool clipboardOnly = QGuiApplication::platformName()=="offscreen";
    if (!clipboardOnly) {
        ASSERT_TRUE(window.findChild<QPlainTextEdit*>("console")->toPlainText().contains("Vulkan"));
    }
    const auto center = top->rect().center();
    const auto builds = [&] { return top->property("gridBackdropBuilds").toInt(); };
    const auto drag = [&](int mode) {
        const auto revision = d.revision();
        const auto prior = d.document().originalBytes();
        const auto brushes = scene.brushes;
        const auto where = d.firstValue(id,"origin");
        QElapsedTimer clock;
        clock.start();
        if (!mode) {
            QTest::mousePress(top,Qt::LeftButton,{},center);
            ASSERT_EQ(editor->selectedEntity(),id);
        } else if (clipboardOnly) {
            trigger(window,"copyBrush");
            trigger(window,"pasteBrush");
        } else {
            // Exercise Windows Vulkan without touching the desktop clipboard.
            QMimeData clip;
            clip.setData("application/x-gams-map-point",stamp);
            editor->beginPaste(&clip);
        }
        QApplication::processEvents();
        qInfo() << "start" << mode << clock.nsecsElapsed();
        for (int i=1;i<=16;++i) {
            const auto at = center+QPoint(16+i*5,i*2);
            const auto n = builds();
            QMouseEvent move(QEvent::MouseMove,at,top->mapToGlobal(at),Qt::NoButton,
                             mode ? Qt::NoButton : Qt::LeftButton,{});
            clock.restart();
            QApplication::sendEvent(top,&move);
            const auto sent = clock.nsecsElapsed();
            QApplication::processEvents();
            qInfo() << "mdlstep" << mode << i << sent << clock.nsecsElapsed() << builds()-n;
        }
        ASSERT_EQ(d.revision(),revision);
        clock.restart();
        if (!mode) QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(96,32));
        else QTest::mouseClick(top,Qt::LeftButton,{},center+QPoint(96,32));
        const auto dispatched = clock.nsecsElapsed();
        QApplication::processEvents();
        qInfo() << "finish" << mode << dispatched << clock.nsecsElapsed() << scene.points.size();
        ASSERT_EQ(d.revision(),revision+1);
        if (!mode) {
            EXPECT_NE(d.firstValue(id,"origin"),where);
            EXPECT_TRUE(brushes.isSharedWith(scene.brushes));
            const auto reference = BrushScene::build(d);
            ASSERT_EQ(scene.points.size(),reference.points.size());
            for (int i=0;i<scene.points.size();++i)
                EXPECT_EQ(scene.points.at(i).position,reference.points.at(i).position);
        }
        else {
            EXPECT_EQ(scene.points.size(),176+copies);
            EXPECT_EQ(d.firstValue(editor->selectedEntity(),"model"),model);
        }
        editor->undo(false);
        ASSERT_TRUE(d.document().originalBytes()==prior);
        editor->locateEntity(id,false);
        QTest::qWait(180);
    };
    if (clipboardOnly || qEnvironmentVariableIsSet("GAMS_MDL_PLACEMENT")) {
        ASSERT_NO_FATAL_FAILURE(drag(1));
        return;
    }
    ASSERT_NO_FATAL_FAILURE(drag(0));
    editor->locateEntity(-1,false);
    editor->frame();
    // The large model's edges extend well past the map's brush extents.
    // Start the marquee outside its projected mesh, as in the recording.
    QWheelEvent zoom(center,top->mapToGlobal(center),{},QPoint(0,-120*(copies ? 5 : 11)),
                     Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&zoom);
    QTest::qWait(400);
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(3,top->height()-4));
    QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(top->width()-4,4));
    QTest::qWait(350);
    bool all = false;
    for (auto* label : editor->findChildren<QLabel*>())
        if (label->text().contains("已选 4363") && label->text().contains(QString::number(175+copies))) all = true;
    ASSERT_TRUE(all);
    const auto revision = d.revision();
    const auto beforeAll = d.document().originalBytes();
    const auto firstPoint = scene.points.first().position;
    QTest::mousePress(top,Qt::LeftButton,{},center);
    for (int i=1;i<=16;++i) {
        const auto at = center+QPoint(16+i*4,0);
        QMouseEvent move(QEvent::MouseMove,at,top->mapToGlobal(at),Qt::NoButton,Qt::LeftButton,{});
        QElapsedTimer clock;
        clock.start();
        QApplication::sendEvent(top,&move);
        const auto sent = clock.nsecsElapsed();
        QApplication::processEvents();
        qInfo() << "mdlstep" << 2 << i << sent << clock.nsecsElapsed();
    }
    QElapsedTimer clock;
    clock.start();
    QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(80,0));
    ASSERT_TRUE(editor->hasPendingEdit());
    ASSERT_TRUE(QTest::qWaitFor([&]{return !editor->hasPendingEdit();},10000));
    QApplication::processEvents();
    qInfo() << "finish" << 2 << 0 << clock.nsecsElapsed() << scene.points.size();
    ASSERT_EQ(d.revision(),revision+1);
    qInfo() << "prepared model images" << top->property("preparedModelImages");
    const auto moved = d.document().originalBytes();
    EXPECT_NE(scene.points.first().position,firstPoint);
    const auto parsed = MapDocument::parse(moved);
    ASSERT_TRUE(parsed);
    MapDraft reopened(parsed.value(),path);
    const auto rebuilt = BrushScene::build(reopened);
    ASSERT_EQ(rebuilt.points.size(),scene.points.size());
    ASSERT_EQ(rebuilt.brushes.size(),scene.brushes.size());
    for (int i=0;i<scene.points.size();++i)
        ASSERT_EQ(rebuilt.points.at(i).position,scene.points.at(i).position);
    for (int i=0;i<scene.brushes.size();++i) {
        ASSERT_EQ(rebuilt.brushes.at(i).low,scene.brushes.at(i).low);
        ASSERT_EQ(rebuilt.brushes.at(i).high,scene.brushes.at(i).high);
    }
    editor->undo(false);
    ASSERT_TRUE(d.document().originalBytes()==beforeAll);
    editor->undo(true);
    EXPECT_TRUE(d.document().originalBytes()==moved);
}
TEST_F(EditorLayoutTest, GridWirePoseFollowsTheModelWhenTheDraftIsRefreshed) {
    QTemporaryDir root;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            root.filePath("fan.mdl")));
    const auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"model\" \"fan.mdl\"\n\"origin\" \"80 0 0\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value(), root.filePath("test.map"));
    const int id = draft.entityIdAt(1);
    auto points = BrushScene::build(draft).points;
    MapModels models;
    models.refresh(draft, points);
    ASSERT_TRUE(models.get(id));
    const auto first = models.get(id)->gridMesh();
    ASSERT_FALSE(first.triangles.isEmpty());
    models.refresh(draft, points);
    ASSERT_TRUE(models.get(id));
    EXPECT_TRUE(first.triangles.isSharedWith(models.get(id)->gridMesh().triangles));
    EXPECT_EQ(first.cacheKey,models.get(id)->gridMesh().cacheKey);
    const QVector3D offset(128, 64, -16);
    points[0].position += offset;
    models.refresh(draft, points);
    ASSERT_TRUE(models.get(id));
    const auto& moved = models.get(id)->gridMesh();
    EXPECT_NE(first.cacheKey,moved.cacheKey);
    ASSERT_EQ(first.triangles.size(), moved.triangles.size());
    EXPECT_LT((moved.low - first.low - offset).length(), .001f);
    EXPECT_LT((moved.high - first.high - offset).length(), .001f);
    EXPECT_LT((moved.triangles.first()[0] - first.triangles.first()[0] - offset).length(), .001f);
}
TEST_F(EditorLayoutTest, PreloadWarnsOnMapOpenAndClearsOnSwitch) {
    Window window;
    openRoom(window);
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), dir.filePath("fan.mdl")));
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n}\n";
    const QByteArray fan = "{\n\"classname\" \"cycler_sprite\"\n\"model\" \"fan.mdl\"\n\"origin\" \"32 32 32\"\n}\n";
    const auto high = dir.filePath("dense.map"), low = dir.filePath("sparse.map");
    ASSERT_TRUE(writeFile(high, header + fan.repeated(170)));
    ASSERT_TRUE(writeFile(low, header + fan));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* warning = window.findChild<QAction*>("modelPreloadWarning");
    ASSERT_TRUE(warning);
    ASSERT_TRUE(studio->openMap(high));
    EXPECT_TRUE(warning->isVisible());
    EXPECT_EQ(warning->text(), "⚠ 模型面数较高");
    inspectDialog(window, "modelLoadReport", [](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>();
        ASSERT_TRUE(table);
        ASSERT_EQ(table->rowCount(), 1);
        EXPECT_EQ(table->item(0, 1)->text(), "170");
        EXPECT_GE(table->item(0, 2)->text().toLongLong(), ModelLoadReport::reviewTriangles);
    });
    ASSERT_TRUE(studio->openMap(low));
    EXPECT_FALSE(warning->isVisible());
}
TEST_F(EditorLayoutTest, ModelSettingsDrawInGridAndAltDragChangesOneUndoStep) {
    Window window;
    openRoom(window);
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),temp.filePath("fan.mdl")));
    const QString path=temp.filePath("model.map");
    ASSERT_TRUE(writeFile(path,"{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"cycler\"\n\"origin\" \"0 0 0\"\n\"model\" \"fan.mdl\"\n}\n"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(path));
    auto* editor=static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* top=window.findChild<QWidget*>("topView");
    ASSERT_TRUE(top && editor);
    editor->frame();
    QSettings local(temp.filePath("prefs.ini"),QSettings::IniFormat);
    editor->restoreConfiguration(local);
    const auto markers=top->grab().toImage();
    local.setValue("editor/grid/models",true);
    local.setValue("editor/models/dragScale",true);
    editor->restoreConfiguration(local);
    EXPECT_NE(markers,top->grab().toImage());
    auto* draft=studio->activeDraft();
    const auto id=draft->entityIdAt(1);
    const auto pos=top->rect().center();
    QTest::mousePress(top,Qt::LeftButton,Qt::AltModifier,pos);
    QTest::mouseRelease(top,Qt::LeftButton,Qt::AltModifier,pos-QPoint(0,80));
    EXPECT_EQ(draft->firstValue(id,"scale"),"2");
    ASSERT_TRUE(draft->undo());
    EXPECT_TRUE(draft->firstValue(id,"scale").isEmpty());
}
TEST_F(EditorLayoutTest, IndependentWindowsAndPanelPositionsSurviveRestart) {
    QRect placement(32, 39, 300, 220);
    {
        Window window;
        openRoom(window);
        auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
        auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto bytes = draft->document().originalBytes();
        const auto revision = draft->revision();
        trigger(window, "independentLayout");
        auto* mdi = window.findChild<QMdiArea*>("independentViews");
        ASSERT_EQ(mdi->subWindowList().size(), 4);
        trigger(window, "newLayoutView4");
        ASSERT_EQ(mdi->subWindowList().size(), 5);
        EXPECT_EQ(mdi->activeSubWindow()->widget()->property("viewMode").toInt(), 4);
        trigger(window, "cascadeViews");
        for (bool across : {true, false}) {
            trigger(window, across ? "tileAcross" : "tileDown");
            const auto children = mdi->subWindowList();
            for (int i = 1; i < children.size(); ++i) {
                const auto a = children[i - 1]->geometry(), b = children[i]->geometry();
                if (across) { EXPECT_EQ(a.y(), b.y()); EXPECT_LT(a.right(), b.left()); }
                else { EXPECT_EQ(a.x(), b.x()); EXPECT_LT(a.bottom(), b.top()); }
            }
        }
        trigger(window, "tileViews");
        trigger(window, "closeLayoutView");
        ASSERT_TRUE(QTest::qWaitFor([&] { return mdi->subWindowList().size() == 4; }));
        trigger(window, "newLayoutView6");
        auto* current = mdi->activeSubWindow();
        current->setGeometry(placement);
        trigger(window, "maximizeView");
        EXPECT_TRUE(current->isMaximized());
        trigger(window, "maximizeView");
        EXPECT_EQ(current->geometry(), placement);
        auto* dock = window.findChild<QDockWidget*>("mapPropertiesDock");
        auto* workbench = editor->findChild<QMainWindow*>("editorWorkbench");
        workbench->addDockWidget(Qt::LeftDockWidgetArea, dock);
        workbench->splitDockWidget(dock, window.findChild<QDockWidget*>("mapTextureDock"), Qt::Vertical);
        window.findChild<QToolBar*>("mapToolsBar")->hide();
        trigger(window, "tileViews");
        capture(window, "independent-views.png");
        mdi->setActiveSubWindow(current);
        current->setGeometry(placement);
        trigger(window, "maximizeView");
        trigger(window, "saveViewLayout");
        editor->preview();
        EXPECT_FALSE(mdi->isVisible());
        editor->stopPreview();
        EXPECT_TRUE(mdi->isVisible());
        EXPECT_EQ(mdi->subWindowList().size(), 5);
        trigger(window, "resetViewLayout");
        EXPECT_TRUE(editor->findChild<QWidget*>("sideView")->isVisible());
        EXPECT_TRUE(window.findChild<QToolBar*>("mapToolsBar")->isVisible());
        EXPECT_EQ(workbench->dockWidgetArea(dock), Qt::RightDockWidgetArea);
        EXPECT_EQ(draft->revision(), revision);
        EXPECT_EQ(draft->document().originalBytes(), bytes);
    }
    Window second;
    openRoom(second);
    auto* mdi = second.findChild<QMdiArea*>("independentViews");
    ASSERT_TRUE(QTest::qWaitFor([&] { return mdi->isVisible() && mdi->subWindowList().size() == 5; }));
    ASSERT_TRUE(mdi->currentSubWindow());
    EXPECT_TRUE(mdi->currentSubWindow()->isMaximized());
    trigger(second, "maximizeView");
    EXPECT_EQ(mdi->currentSubWindow()->geometry(), placement);
    EXPECT_EQ(mdi->currentSubWindow()->widget()->property("viewMode").toInt(), 6);
    EXPECT_TRUE(second.findChild<QToolBar*>("mapToolsBar")->isHidden());
    auto* dock = second.findChild<QDockWidget*>("mapPropertiesDock");
    EXPECT_EQ(second.findChild<QMainWindow*>("editorWorkbench")->dockWidgetArea(dock), Qt::LeftDockWidgetArea);
    trigger(second, "autoViewLayout");
    trigger(second, "resetViewLayout");
    openRoom(second);
    EXPECT_FALSE(mdi->isVisible());
    trigger(second, "loadViewLayout");
    EXPECT_TRUE(mdi->isVisible());
}
TEST_F(EditorLayoutTest, GridCameraGuideTracksEyeAndLookPoint) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* tool = window.findChild<QComboBox*>("editorTool");
    ASSERT_TRUE(editor && studio && tool);
    auto* top = editor->findChild<QWidget*>("topView");
    auto* perspective = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(top && perspective);
    const auto revision = studio->activeDraft()->revision();
    const auto eyeColor = QColor("#68c9fd").rgb(), targetColor = QColor("#ffc761").rgb();
    auto hasMark = [](QWidget* pane, QRgb color, QRect region = {}) {
        const auto pixmap = pane->grab();
        const auto image = pixmap.toImage().convertToFormat(QImage::Format_RGB32);
        if (region.isNull()) region = image.rect();
        else region = QRectF(region.x()*pixmap.devicePixelRatio(), region.y()*pixmap.devicePixelRatio(),
                             region.width()*pixmap.devicePixelRatio(), region.height()*pixmap.devicePixelRatio()).toAlignedRect();
        region = region.intersected(image.rect());
        for (int y = region.top(); y <= region.bottom(); ++y)
            for (int x = region.left(); x <= region.right(); ++x)
                if (image.pixel(x,y) == color) return true;
        return false;
    };
    auto nearby = [](QPoint pos) { return QRect(pos-QPoint(5,5), QSize(11,11)); };
    auto drag = [](QWidget* pane, QPoint from, QPoint to) {
        QTest::mousePress(pane, Qt::LeftButton, {}, from);
        QMouseEvent move(QEvent::MouseMove, QPointF(to), QPointF(pane->mapToGlobal(to)),
                         Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(pane, &move);
        QTest::mouseRelease(pane, Qt::LeftButton, {}, to);
    };
    for (const auto* name : {"topView", "frontView", "sideView"}) {
        auto* pane = editor->findChild<QWidget*>(name);
        ASSERT_TRUE(pane);
        EXPECT_TRUE(hasMark(pane, eyeColor)) << name;
        EXPECT_TRUE(hasMark(pane, targetColor)) << name;
    }
    QTemporaryDir dir;
    QSettings settings(dir.filePath("display.ini"), QSettings::IniFormat);
    settings.setValue("editor/grid/camera", false);
    editor->restoreConfiguration(settings);
    EXPECT_FALSE(hasMark(top, targetColor));
    tool->setCurrentText("相机");
    const auto eye = top->rect().center() - QPoint(65,18);
    const auto target = eye + QPoint(130,42);
    drag(top, eye, target);
    EXPECT_TRUE(hasMark(top, eyeColor, nearby(eye)));
    EXPECT_TRUE(hasMark(top, targetColor, nearby(target)));
    capture(window, "camera-and-look-point.png");
    const auto center = perspective->rect().center();
    drag(perspective, center, center + QPoint(100, 0));
    EXPECT_TRUE(hasMark(top, eyeColor, nearby(eye)));
    EXPECT_FALSE(hasMark(top, targetColor, nearby(target)));
    EXPECT_TRUE(hasMark(top, targetColor));
    drag(perspective, center, center + QPoint(30, 0));
    const auto firstTurn = top->grab().toImage();
    drag(perspective, center, center + QPoint(30, 0));
    const auto secondTurn = top->grab().toImage();
    EXPECT_NE(firstTurn, secondTurn);
    EXPECT_EQ(secondTurn, top->grab().toImage());
    for (const auto* name : {"frontView", "sideView"}) {
        auto* pane = editor->findChild<QWidget*>(name);
        ASSERT_TRUE(pane);
        const auto from = pane->rect().center() - QPoint(40, 15);
        const auto to = from + QPoint(68, -32);
        drag(pane, from, to);
        EXPECT_TRUE(hasMark(pane, eyeColor, nearby(from))) << name;
        EXPECT_TRUE(hasMark(pane, targetColor, nearby(to))) << name;
    }
    tool->setCurrentIndex(0);
    EXPECT_FALSE(hasMark(top, targetColor));
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
}

TEST_F(EditorLayoutTest, RestoreModeAndDrawTheMovingIndependentCamera) {
    Window first;
    openRoom(first);
    trigger(first, "saveViewLayout");
    prefs.setValue("editor/layout/independentPreference", true);
    Window second;
    openRoom(second);
    auto* mdi = second.findChild<QMdiArea*>("independentViews");
    ASSERT_TRUE(mdi->isVisible());
    ASSERT_EQ(mdi->subWindowList().size(), 4);
    auto* editor = static_cast<MapEditor*>(second.findChild<QWidget*>("mapEditor"));
    QSettings cameraPrefs(QSettings::IniFormat, QSettings::UserScope, "GAMS", "camera-marker-test");
    cameraPrefs.setValue("editor/grid/camera", true);
    cameraPrefs.setValue("editor/grid/followCamera", true);
    editor->restoreConfiguration(cameraPrefs);
    QWidget *camera = nullptr, *top = nullptr;
    for (auto* sub : mdi->subWindowList()) {
        auto* pane = sub->widget();
        if (pane->property("viewMode").toInt() == 0) camera = pane;
        if (pane->property("viewMode").toInt() == 1) top = pane;
    }
    ASSERT_TRUE(camera && top);
    const auto at = camera->rect().center();
    QWheelEvent wheel(at, camera->mapToGlobal(at), {}, {0,480}, {}, {}, Qt::NoScrollPhase, false);
    QApplication::sendEvent(camera, &wheel);
    const auto image = top->grab().toImage();
    bool marker = false;
    const auto center = image.rect().center();
    for (int y=center.y()-5; y<=center.y()+5; ++y)
        for (int x=center.x()-5; x<=center.x()+5; ++x)
            marker |= image.pixelColor(x,y) == QColor("#68c9fd");
    EXPECT_TRUE(marker);
    trigger(second, "loadViewLayout");
    EXPECT_FALSE(mdi->isVisible());
}
TEST_F(EditorLayoutTest, DockShortcutsAndMessages) {
    Window window;
    openRoom(window);
    auto* camera = window.findChild<QWidget*>("cameraView");
    for (const auto& [name, key] : {std::pair{"mapPropertiesDock", Qt::Key_F6},
                                    {"mapTextureDock", Qt::Key_F7}, {"mapFilterDock", Qt::Key_F8}}) {
        auto* dock = window.findChild<QDockWidget*>(name);
        ASSERT_TRUE(dock);
        const bool hidden = dock->isHidden();
        QTest::keyClick(camera, key);
        EXPECT_NE(dock->isHidden(), hidden);
        QTest::keyClick(camera, key);
        EXPECT_EQ(dock->isHidden(), hidden);
    }
    auto* dock = window.findChild<QDockWidget*>("editorMessages");
    ASSERT_TRUE(dock && dock->isVisible());
    EXPECT_EQ(window.dockWidgetArea(dock), Qt::BottomDockWidgetArea);
    EXPECT_LT(window.centralWidget()->geometry().bottom(), dock->geometry().top());
    EXPECT_EQ(dock->toggleViewAction()->text(), QStringLiteral("消息窗口"));
    QTest::keyClick(camera, Qt::Key_F3, Qt::AltModifier);
    ASSERT_FALSE(dock->isVisible());
    QTest::keyClick(camera, Qt::Key_F3, Qt::AltModifier);
    ASSERT_TRUE(dock->isVisible());
    auto* log = window.findChild<QPlainTextEdit*>("console");
    log->appendPlainText("synthetic message");
    EXPECT_EQ(dock->findChild<QPlainTextEdit*>()->toPlainText(), log->toPlainText());
}
TEST_F(EditorLayoutTest, PerspectiveFlightResumesAfterOpposingKeysAndStopsOnFocusLoss) {
    prefs.setValue("editor/navigation/acceleration",0);
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* pane = window.findChild<QWidget*>("cameraView");
    auto* status = window.findChild<QLabel*>("viewCoordinates");
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(editor && pane && status && top);
    window.activateWindow();
    pane->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return pane->hasFocus(); }));
    editor->setPerspectivePose({0,0,48},0,0,85);
    auto eye = [&] {
        const auto at = pane->rect().center();
        QMouseEvent move(QEvent::MouseMove,at,pane->mapToGlobal(at),Qt::NoButton,{},{});
        QApplication::sendEvent(pane,&move);
        return status->text().simplified().section(' ',-3);
    };
    for (auto [held, opposite] : {std::pair{Qt::Key_W,Qt::Key_S}, std::pair{Qt::Key_A,Qt::Key_D}}) {
        QTest::keyPress(pane,held);
        QTest::keyPress(pane,opposite);
        const auto stationary = eye();
        QTest::qWait(70);
        EXPECT_EQ(eye(),stationary);
        QTest::keyRelease(pane,opposite);
        const auto resumed = eye();
        EXPECT_TRUE(QTest::qWaitFor([&] { return eye()!=resumed; },500));
        QTest::keyRelease(pane,held);
        const auto stopped = eye();
        QTest::qWait(50);
        EXPECT_EQ(eye(),stopped);
    }
    QTest::keyPress(pane,Qt::Key_D);
    top->setFocus();
    ASSERT_FALSE(pane->hasFocus());
    pane->setFocus();
    const auto stopped = eye();
    QTest::qWait(70);
    EXPECT_EQ(eye(),stopped);
    QTest::keyRelease(pane,Qt::Key_D);
}

TEST_F(EditorLayoutTest, NavigationAndToolsWorkInMapViewsAndLeaveTextInputAlone) {
    Window window;
    openRoom(window);
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    const auto bytes = draft->document().originalBytes();
    auto* top = window.findChild<QWidget*>("topView");
    auto* tools = window.findChild<QComboBox*>("editorTool");
    auto* grid = window.findChild<QComboBox*>("editorGrid");
    auto* lines = window.findChild<QToolButton*>("showGridLines");
    auto* status = window.findChild<QLabel*>("viewCoordinates");
    ASSERT_TRUE(top && tools && grid && lines && status);
    top->setFocus();
    QTest::keyClick(top, Qt::Key_BracketLeft);
    EXPECT_EQ(grid->currentText(), "8");
    QTest::keyClick(top, Qt::Key_BracketRight);
    EXPECT_EQ(grid->currentText(), "16");
    QTest::keyClick(top, Qt::Key_R, Qt::ShiftModifier);
    EXPECT_FALSE(lines->isChecked());
    QTest::keyClick(top, Qt::Key_R, Qt::ShiftModifier);
    EXPECT_TRUE(lines->isChecked());
    const QPoint at = top->rect().center() + QPoint(48, 30);
    QTest::keyClick(top, Qt::Key_G, Qt::ShiftModifier);
    ASSERT_EQ(tools->currentText(), "放大镜");
    // Deliver the move before sampling the label. Native Windows can queue QTest's cursor warp.
    auto moveToAnchor = [&] {
        const auto global = top->mapToGlobal(at);
        QCursor::setPos(global);
        QMouseEvent move(QEvent::MouseMove, QPointF(at), QPointF(global), Qt::NoButton, {}, {});
        QApplication::sendEvent(top, &move);
    };
    moveToAnchor();
    const auto before = status->text();
    QTest::mouseClick(top, Qt::LeftButton, {}, at);
    EXPECT_NE(before, status->text());
    EXPECT_EQ(before.section("缩放", 0, 0), status->text().section("缩放", 0, 0));
    QTest::mouseClick(top, Qt::RightButton, {}, at);
    EXPECT_EQ(before, status->text());
    EXPECT_FALSE(QApplication::activePopupWidget());
    QTest::keyClick(top, Qt::Key_Plus);
    EXPECT_NE(before, status->text());
    QTest::keyClick(top, Qt::Key_Minus);
    moveToAnchor();
    EXPECT_EQ(before, status->text());
    QTest::keyClick(top, Qt::Key_B, Qt::ShiftModifier);
    ASSERT_EQ(tools->currentText(), "绘制方块");
    const auto beforePan = top->grab().toImage();
    QTest::keyPress(top, Qt::Key_Space);
    QTest::mousePress(top, Qt::LeftButton, {}, at);
    QTest::mouseMove(top, at + QPoint(90, 0));
    QTest::keyRelease(top, Qt::Key_Space);
    QTest::mouseRelease(top, Qt::LeftButton, {}, at + QPoint(90, 0));
    QTest::mouseMove(top, at);
    EXPECT_NE(beforePan, top->grab().toImage());
    QTest::keyClick(top, Qt::Key_Tab);
    EXPECT_EQ(top->property("viewMode").toInt(), 2);
    QTest::keyClick(top, Qt::Key_Backtab, Qt::ShiftModifier);
    EXPECT_EQ(top->property("viewMode").toInt(), 1);
    trigger(window, "newLayoutView4");
    auto* sub = window.findChild<QMdiArea*>("independentViews")->activeSubWindow();
    ASSERT_TRUE(sub);
    auto* pane = sub->widget();
    pane->setFocus();
    QTest::keyClick(pane, Qt::Key_Tab);
    EXPECT_EQ(pane->property("viewMode").toInt(), 5);
    EXPECT_EQ(sub->windowTitle(), pane->accessibleName());
    QTest::keyClick(pane, Qt::Key_S, Qt::ShiftModifier);
    EXPECT_EQ(tools->currentIndex(), 0);
    auto* input = window.findChild<QLineEdit*>("activeMaterial");
    ASSERT_TRUE(input);
    input->setFocus();
    input->clear();
    QTest::keyClick(input, Qt::Key_G, Qt::ShiftModifier);
    QTest::keyClick(input, Qt::Key_BracketLeft);
    EXPECT_EQ(input->text().toUpper(), "G[");
    EXPECT_EQ(grid->currentText(), "16");
    EXPECT_EQ(tools->currentIndex(), 0);
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), bytes);
}
TEST(ProblemLocation, DistinguishesBrushNumbersCoordinatesAndUnrelatedText) {
    const auto line = parseProblemLocation("[CSG] Error: Entity 2, Brush 17, Side 3: at (-2.5, 0, 16)");
    ASSERT_TRUE(line.sourceNumbers && line.point);
    EXPECT_EQ(line.sourceNumbers->first, 2);
    EXPECT_EQ(line.sourceNumbers->second, 17);
    EXPECT_EQ(line.sides, QList<int>{3});
    EXPECT_EQ(*line.point, QVector3D(-2.5,0,16));
    for (const auto& text : {"-2.5 0 16", "[-2.5, 0, 16]", "X=-2.5 Y=0 Z=16"})
        EXPECT_EQ(parseProblemLocation(text).point, line.point);
    for (const auto& text : {"", "12:34:56", "CSG processed 2 3 4 brushes", "1 2 3 4", "1 2 1e90"})
        EXPECT_FALSE(parseProblemLocation(text));
}
TEST_F(EditorLayoutTest, PastedCoordinateSuggestsBrushesWithoutSelectingOrChangingCompileInput) {
    Window w;
    openRoom(w);
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* d = studio->activeDraft();
    auto before = editor->visibleCompileMap().value().sha256();
    inspectDialog(w, "goToBrush", [](QDialog& dialog) {
        dialog.findChild<QLineEdit*>("problemLocationInput")->setText("(16, -32, 48)");
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(editor->selectedEntity(), -1);
    auto* choices = w.findChild<QComboBox*>("problemCandidates");
    ASSERT_TRUE(choices && choices->count() > 0);
    EXPECT_EQ(choices->currentIndex(), -1);
    auto* dock = w.findChild<QDockWidget*>("problemLocator");
    ASSERT_TRUE(dock && dock->isVisible());
    EXPECT_FALSE(dock->findChild<QPushButton*>("deleteLocatedBrush")->isEnabled());
    capture(w, "compiler-error-coordinate.png");
    const auto first = choices->itemData(0).toPoint();
    choices->activated(0);
    EXPECT_EQ(editor->selectedEntity(), d->entityIdAt(first.x()));
    EXPECT_EQ(editor->visibleCompileMap().value().sha256(), before);
    dock->close();
    EXPECT_TRUE(dock->isHidden());
    EXPECT_EQ(editor->visibleCompileMap().value().sha256(), before);
    QApplication::clipboard()->setText("-8 32 64");
    auto* top = w.findChild<QWidget*>("topView");
    w.activateWindow();
    top->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return top->hasFocus() && w.findChild<QAction*>("pasteBrush")->isEnabled(); }));
    QTest::keyClick(top, Qt::Key_V, Qt::ControlModifier);
    EXPECT_TRUE(dock->isVisible());
    EXPECT_EQ(editor->selectedEntity(), -1);
}
TEST_F(EditorLayoutTest, DoubleClickBuildErrorLocatesUnrenderableSourceAndUndoRestoresExactBytes) {
    Window w;
    w.show();
    QTemporaryDir root;
    const QByteArray map = "{\n\"classname\" \"worldspawn\"\n{\n( bad face\n}\n}\n";
    const auto path = root.filePath("bad.map");
    ASSERT_TRUE(writeFile(path, map));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(path));
    auto* draft = studio->activeDraft();
    ASSERT_EQ(draft->document().entities().first().brushes.size(), 1);
    const auto hash = draft->document().sha256();
    QJsonObject manifest{{"map_revision", QJsonObject{{"map_sha256", hash}}}};
    ASSERT_TRUE(writeFile(root.filePath("manifest.json"), QJsonDocument(manifest).toJson()));
    ASSERT_TRUE(writeFile(root.filePath("build.log"), "Error: Entity 0, Brush 0: plane with no normal\n"));
    auto* history = w.findChild<QListWidget*>("history");
    auto* item = new QListWidgetItem("Synthetic", history);
    item->setData(Qt::UserRole, root.path());
    history->setCurrentItem(item);
    history->itemActivated(item);
    auto* output = w.findChild<QDockWidget*>("editorMessages")->findChild<QPlainTextEdit*>();
    ASSERT_TRUE(output && output->toPlainText().contains("Brush 0"));
    QTest::mouseDClick(output->viewport(), Qt::LeftButton, {}, output->cursorRect(QTextCursor(output->document())).center());
    auto* dock = w.findChild<QDockWidget*>("problemLocator");
    ASSERT_TRUE(dock && dock->isVisible());
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    EXPECT_EQ(editor->selectedEntity(), draft->entityIdAt(0));
    capture(w, "compiler-error-broken-brush.png");
    dock->findChild<QPushButton*>("deleteLocatedBrush")->click();
    ASSERT_TRUE(draft->document().entities().first().brushes.isEmpty());
    EXPECT_TRUE(dock->isHidden());
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(), map);
    editor->listUnrenderableBrushes();
    EXPECT_EQ(dock->findChild<QComboBox*>("problemCandidates")->count(), 1);
    auto& choices = *dock->findChild<QComboBox*>("problemCandidates");
    choices.activated(0);
    const auto room = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(room);
    const auto source = room.value().view(room.value().entities().first().brushes.first().span).toByteArray();
    QTimer::singleShot(0, &w, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* field = dialog->findChild<QPlainTextEdit*>("problemBrushSource");
        ASSERT_TRUE(field);
        EXPECT_TRUE(field->toPlainText().contains("bad face"));
        field->selectAll();
        field->insertPlainText(QString::fromUtf8(source));
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    });
    auto* editSource = dock->findChild<QPushButton*>("editLocatedBrush");
    ASSERT_TRUE(editSource);
    editSource->click();
    ASSERT_EQ(draft->document().region(), MapRegion::Known);
    SceneBrush repaired{};
    EXPECT_TRUE(SceneBrush::mesh(draft->document(), draft->document().entities().first().brushes.first(), repaired));
    dock->close();
    // The same log must not select a different revision.
    QTest::mouseDClick(output->viewport(), Qt::LeftButton, {}, output->cursorRect(QTextCursor(output->document())).center());
    EXPECT_TRUE(dock->isHidden());
    EXPECT_EQ(editor->selectedEntity(), -1);
}
TEST(ProblemLocation, RejectsAmbiguousBoundariesAndMultiBrushReplacement) {
    auto broken = MapDocument::parse("{\n{\n( bad\n}");
    ASSERT_TRUE(broken);
    MapDraft draft(broken.value());
    EXPECT_FALSE(draft.repairBrushSource(draft.entityIdAt(0), 0, {}));
    auto clean = MapDocument::parse("{\n{\n}\n}\n");
    ASSERT_TRUE(clean);
    MapDraft another(clean.value());
    EXPECT_FALSE(another.repairBrushSource(another.entityIdAt(0), 0, "{}\n{}"));
    EXPECT_EQ(another.document().sha256(), clean.value().sha256());
}
TEST_F(EditorLayoutTest, GoToSourceBrushByNumberAndClearSelection) {
    Window window;
    openRoom(window);
    auto* top = window.findChild<QWidget*>("topView");
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    top->setFocus();
    bool opened = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        opened = true;
        auto* row = dialog->findChild<QSpinBox*>("sourceEntityNumber");
        auto* brush = dialog->findChild<QSpinBox*>("sourceBrushNumber");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!row || !brush || !buttons) { dialog->reject(); return; }
        row->setValue(1); // Player start is a point with no brushes.
        auto* ok = buttons->button(QDialogButtonBox::Ok);
        ok->click();
        EXPECT_TRUE(dialog->isVisible());
        EXPECT_EQ(editor->selectedEntity(), -1);
        row->setValue(0);
        brush->setValue(2);
        ok->click();
        if (dialog->isVisible()) dialog->reject();
    });
    QTest::keyClick(top, Qt::Key_G, Qt::ControlModifier | Qt::ShiftModifier);
    QApplication::processEvents();
    EXPECT_TRUE(opened);
    EXPECT_EQ(editor->selectedEntity(), draft->entityIdAt(0));
    const auto labels = editor->findChildren<QLabel*>();
    EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](auto* l) { return l->text().contains("Entity 0, Brush 2"); }));
    window.activateWindow();
    top->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return top->hasFocus(); }));
    QTest::keyClick(top, Qt::Key_Q, Qt::ControlModifier);
    EXPECT_EQ(editor->selectedEntity(), -1);
    EXPECT_EQ(draft->revision(), revision);
}
TEST_F(EditorLayoutTest, ChangingToolsOrLeavingTheViewCancelsHeldMouseInput) {
    Window window;
    openRoom(window);
    auto* top = window.findChild<QWidget*>("topView");
    auto* tools = window.findChild<QComboBox*>("editorTool");
    auto* input = window.findChild<QLineEdit*>("activeMaterial");
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    const auto count = draft->document().entities().size();
    const auto from = top->rect().center(), to = from + QPoint(45, 35);
    top->setFocus();
    QTest::keyClick(top, Qt::Key_B, Qt::ShiftModifier);
    QTest::mousePress(top, Qt::LeftButton, {}, from);
    QTest::mouseMove(top, to);
    QTest::keyClick(top, Qt::Key_E, Qt::ShiftModifier);
    ASSERT_EQ(tools->currentText(), "放置实体");
    QTest::mouseRelease(top, Qt::LeftButton, {}, to);
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().entities().size(), count);

    QTest::mousePress(top, Qt::LeftButton, {}, from);
    input->setFocus();
    ASSERT_TRUE(input->hasFocus());
    QTest::mouseRelease(top, Qt::LeftButton, {}, from);
    EXPECT_EQ(draft->document().entities().size(), count);
    top->setFocus();
    QTest::mousePress(top, Qt::LeftButton, {}, from);
    QTest::keyClick(top, Qt::Key_Escape);
    QTest::mouseRelease(top, Qt::LeftButton, {}, from);
    EXPECT_EQ(draft->document().entities().size(), count);
    QTest::mouseClick(top, Qt::LeftButton, {}, to);
    EXPECT_EQ(draft->document().entities().size(), count + 1);
}
TEST_F(EditorLayoutTest, MagnifierLeavesPerspectiveRightDragAvailable) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = window.findChild<QWidget*>("cameraView");
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    camera->setFocus();
    for (auto toolKey : {Qt::Key_S, Qt::Key_G}) {
        QTest::keyClick(camera, toolKey, Qt::ShiftModifier);
        editor->frame();
        const auto from = camera->rect().center(), to = from + QPoint(60, 20);
        const auto before = camera->grab().toImage();
        QTest::mousePress(camera, Qt::RightButton, {}, from);
        QTest::mouseMove(camera, to);
        QTest::mouseRelease(camera, Qt::RightButton, {}, to);
        EXPECT_NE(camera->grab().toImage(), before) << int(toolKey);
        EXPECT_FALSE(QApplication::activePopupWidget());
    }
    EXPECT_EQ(draft->revision(), revision);
}
TEST_F(EditorLayoutTest, WalkingDoesNotSwitchEditingToolsOrCaptureMovementKeys) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* top = window.findChild<QWidget*>("topView");
    auto* camera = window.findChild<QWidget*>("cameraView");
    auto* tools = window.findChild<QComboBox*>("editorTool");
    top->setFocus();
    QTest::keyClick(top, Qt::Key_B, Qt::ShiftModifier);
    QTest::keyClick(top, Qt::Key_F5);
    const auto start = editor->walkingPosition();
    ASSERT_TRUE(start);
    QTest::keyPress(camera, Qt::Key_S, Qt::ShiftModifier);
    const bool moved = QTest::qWaitFor([&] {
        const auto now = editor->walkingPosition();
        return now && QVector2D(*now - *start).length() > 1.f;
    }, 600);
    QTest::keyRelease(camera, Qt::Key_S, Qt::ShiftModifier);
    EXPECT_TRUE(moved);
    QTest::keyPress(camera, Qt::Key_W, Qt::ControlModifier);
    EXPECT_TRUE(QTest::qWaitFor([&] {
        const auto eye = editor->walkingPosition();
        return eye && eye->z() < 21;
    }, 1000));
    QTest::keyRelease(camera, Qt::Key_W, Qt::ControlModifier);
    EXPECT_TRUE(QTest::qWaitFor([&] {
        const auto eye = editor->walkingPosition();
        return eye && eye->z() > 35;
    }, 1000));
    QTest::keyClick(camera, Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_EQ(tools->currentText(), "绘制方块");
    top->setFocus();
    QTest::keyClick(top, Qt::Key_S, Qt::ShiftModifier);
    EXPECT_EQ(tools->currentText(), "选择 / 移动");
}
TEST_F(EditorLayoutTest, WalkPointsRestorePositionAndFlightWithoutEditingOrPassingThroughSolidOnReturn) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    const auto revision = studio->activeDraft()->revision();
    const auto bytes = studio->activeDraft()->document().originalBytes();
    camera->setFocus();
    auto key = [&](Qt::Key k) { QTest::keyClick(camera, k); };
    key(Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    const auto start = *editor->walkingPosition();
    auto* hud = camera->findChild<QLabel*>("walkNavigation");
    ASSERT_TRUE(hud && hud->isVisible());
    key(Qt::Key_K);
    key(Qt::Key_V);
    EXPECT_TRUE(hud->text().contains("自由观看"));
    QTest::keyPress(camera, Qt::Key_Space);
    ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() > 105; }, 1500));
    QTest::keyRelease(camera, Qt::Key_Space);
    const auto above = *editor->walkingPosition();
    QTest::qWait(80);
    EXPECT_EQ(*editor->walkingPosition(), above);
    key(Qt::Key_2);
    key(Qt::Key_K);
    key(Qt::Key_L);
    EXPECT_EQ(*editor->walkingPosition(), above);
    ASSERT_LT(above.z(), 179);
    key(Qt::Key_V);
    EXPECT_TRUE(hud->text().contains("自由观看"));
    EXPECT_EQ(*editor->walkingPosition(), above);
    key(Qt::Key_1);
    key(Qt::Key_L);
    EXPECT_EQ(*editor->walkingPosition(), start);
    EXPECT_FALSE(hud->text().contains("自由观看"));
    key(Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_FALSE(hud->isVisible());
    key(Qt::Key_F5);
    key(Qt::Key_2);
    key(Qt::Key_L);
    EXPECT_EQ(*editor->walkingPosition(), above);
    EXPECT_TRUE(hud->text().contains("自由观看"));
    key(Qt::Key_R);
    EXPECT_EQ(*editor->walkingPosition(), start);
    key(Qt::Key_Escape);
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
    EXPECT_EQ(studio->activeDraft()->document().originalBytes(), bytes);
}

TEST_F(EditorLayoutTest, WalkPanelSetsChecksAndClearsAPreviewOnlySpawn) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    const auto initial = *editor->walkingPosition();
    auto panel = [&](auto inspect) {
        bool visited = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            visited = true;
            inspect(dialog);
        });
        QTest::keyClick(camera, Qt::Key_Tab);
        QApplication::processEvents();
        EXPECT_TRUE(visited);
    };
    panel([&](QDialog* d) {
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(d->grab().save(QDir(dir).filePath("walk-menu.png")));
        auto* x = d->findChild<QDoubleSpinBox*>("walkX");
        auto* yaw = d->findChild<QDoubleSpinBox*>("walkYaw");
        auto* spawn = d->findChild<QPushButton*>("walkSetSpawn");
        auto* sources = d->findChild<QComboBox*>("walkSpawnSource");
        ASSERT_TRUE(x && yaw && spawn && sources);
        ASSERT_GE(sources->count(), 2);
        sources->setCurrentIndex(1);
        EXPECT_TRUE(sources->currentText().contains("info_player_start"));
        QTest::qWait(100);
        EXPECT_EQ(*editor->walkingPosition(), initial);
        x->setValue(130);
        spawn->click();
        EXPECT_TRUE(d->isVisible());
        EXPECT_EQ(*editor->walkingPosition(), initial);
        x->setValue(53.25);
        yaw->setValue(90);
        spawn->click();
    });
    ASSERT_TRUE(editor->walkingPosition());
    EXPECT_FLOAT_EQ(editor->walkingPosition()->x(), 53.25f);
    QTest::keyClick(camera, Qt::Key_F5);
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    EXPECT_FLOAT_EQ(editor->walkingPosition()->x(), 53.25f);
    panel([&](QDialog* d) {
        auto* yaw = d->findChild<QDoubleSpinBox*>("walkYaw");
        auto* reset = d->findChild<QPushButton*>("walkDefaultSpawn");
        ASSERT_TRUE(yaw && reset);
        EXPECT_DOUBLE_EQ(yaw->value(), 90);
        reset->click();
    });
    EXPECT_FLOAT_EQ(editor->walkingPosition()->x(), initial.x());
    QTest::keyClick(camera, Qt::Key_Escape);
}
TEST_F(EditorLayoutTest, WalkPanelRemainsUsableWithFlightKeyBoundToJump) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("navigation.ini"), QSettings::IniFormat);
    settings.setValue("editor/navigation/walkKeys", QVariantMap{{"jump", QVariantList{int(Qt::Key_V)}}});
    editor->restoreConfiguration(settings);
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    auto* hud = camera->findChild<QLabel*>("walkNavigation");
    ASSERT_TRUE(hud);
    ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() < 37; }, 1500));
    QTest::keyClick(camera, Qt::Key_V);
    ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() > 40; }, 1000));
    EXPECT_FALSE(hud->text().contains("自由观看"));
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* speed = dialog->findChild<QComboBox*>("walkFlightSpeed");
        auto* toggle = dialog->findChild<QPushButton*>("walkToggleFlight");
        ASSERT_TRUE(speed && toggle);
        speed->setCurrentIndex(speed->findData(100));
        toggle->click();
    });
    QTest::keyClick(camera, Qt::Key_Tab);
    ASSERT_TRUE(hud->text().contains("自由观看"));
    auto* readout = camera->findChild<QLabel*>("walkSpeedReadout");
    QTest::keyPress(camera, Qt::Key_V);
    EXPECT_TRUE(QTest::qWaitFor([&] { return readout->text().endsWith("100 u/s"); }, 1000));
    QTest::keyRelease(camera, Qt::Key_V);
    QTest::keyClick(camera, Qt::Key_R);
    EXPECT_FALSE(hud->text().contains("自由观看"));
    QTest::keyClick(camera, Qt::Key_Escape);
}
TEST_F(EditorLayoutTest, WalkCheckpointsStayWithTheirDocument) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    QTest::keyClick(camera, Qt::Key_V);
    QTest::keyClick(camera, Qt::Key_K);
    QTest::keyClick(camera, Qt::Key_Escape);
    ASSERT_TRUE(studio->openMap(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/entity-fields.map")));
    QApplication::processEvents();
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    const auto original = *editor->walkingPosition();
    QTest::keyClick(camera, Qt::Key_L);
    EXPECT_EQ(*editor->walkingPosition(), original);
    auto* hud = camera->findChild<QLabel*>("walkNavigation");
    ASSERT_TRUE(hud);
    EXPECT_TRUE(hud->text().contains("空存点")) << camera->width() << " " << hud->text().toStdString();
    camera->setFixedWidth(260);
    QTest::keyClick(camera, Qt::Key_2);
    EXPECT_TRUE(hud->text().contains("空存点")) << hud->text().toStdString();
    auto* fps = camera->findChild<QLabel*>("walkFpsReadout");
    ASSERT_TRUE(fps);
    EXPECT_LT(hud->geometry().right(), fps->geometry().left());
    QTest::keyClick(camera, Qt::Key_Escape);
}
TEST_F(EditorLayoutTest, WalkKeepsRenderingAtRestWithoutAnimatedSurfaces) {
    const bool measure = qEnvironmentVariableIsSet("GAMS_WALK_CADENCE");
    const int cap = measure ? qEnvironmentVariableIntValue("GAMS_WALK_CAP") : 0;
    const bool animated = measure && qEnvironmentVariableIsSet("GAMS_WALK_ANIMATED");
    prefs.setValue("editor/navigation/walkMouseLook",false);
    prefs.setValue("editor/render/limitFps",cap>0);
    prefs.setValue("editor/render/fps",cap>0 ? cap : 60);
    prefs.setValue("editor/render/powerSaving",false);
    prefs.setValue("editor/render/animateTextures",animated);
    prefs.setValue("editor/render/animateModels",animated);
    prefs.setValue("editor/bar/sky",animated);
    const bool direct = measure && qEnvironmentVariableIsSet("GAMS_WALK_DIRECT");
    prefs.setValue("editor/render/nativePixels",direct);
    prefs.setValue("editor/render/directPresent",direct);
    QString renderer;
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* fps = camera->findChild<QLabel*>("walkFpsReadout");
    ASSERT_TRUE(fps);
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    camera->setFocus();
    QTest::keyClick(camera,Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    struct Probe final : QObject {
        QElapsedTimer clock;
        QList<qint64> paints;
        bool eventFilter(QObject*,QEvent* e) override {
            if (e->type()==QEvent::Paint) paints.append(clock.nsecsElapsed()/1000);
            return false;
        }
    } probe;
    auto run = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms,Qt::PreciseTimer,&loop,&QEventLoop::quit);
        loop.exec();
    };
    run(1150); // Allow the spawn to settle and discard the entry frame.
    if (QApplication::platformName()=="windows") ASSERT_TRUE(renderer.contains("Vulkan"));
    qInfo() << "cadence" << renderer << camera->size() << cap << animated
            << "direct" << camera->property("vulkanPresented").toBool();
    auto sample = [&](const char* action) {
        QList<int> readings;
        QTimer poll;
        QObject::connect(&poll,&QTimer::timeout,[&] {
            readings.append(fps->text().section(' ',0,0).toInt());
        });
        if (measure) poll.start(500);
        probe.paints.clear();
        probe.clock.start();
        camera->installEventFilter(&probe);
        run(measure ? 2200 : 650);
        camera->removeEventFilter(&probe);
        const auto us = probe.clock.nsecsElapsed()/1000;
        qInfo() << "walk-frames" << action << probe.paints.size() << us << fps->text();
        if (measure) qInfo() << "walk-hud" << action << readings;
        if (measure)
            for (auto time : std::as_const(probe.paints)) qInfo() << "walk-paint" << action << time;
        // Check for a continuing stream without imposing a GPU speed on CI.
        EXPECT_GT(probe.paints.size(),2);
        EXPECT_GT(fps->text().section(' ',0,0).toInt(),0);
    };
    const auto resting = editor->walkingPosition();
    sample("idle");
    EXPECT_EQ(resting,editor->walkingPosition());
    if (measure) {
        QTest::keyPress(camera,Qt::Key_W);
        sample("walk");
        QTest::keyRelease(camera,Qt::Key_W);
        QTest::keyClick(camera,Qt::Key_V);
        QTest::keyPress(camera,Qt::Key_W);
        sample("fly");
        QTest::keyRelease(camera,Qt::Key_W);
    }
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_FALSE(fps->isVisible());
}
TEST_F(EditorLayoutTest, WalkFpsCountsFreshFramesAndResetsBetweenSessions) {
    // An actual cursor move or wheel jump on a shared Windows desktop
    // invalidates the idle condition. Free look has its own input test.
    const QString lookKey="editor/navigation/walkMouseLook";
    const auto previousLook=prefs.value(lookKey);
    const auto restoreLook=qScopeGuard([&] {
        if (previousLook.isValid()) prefs.setValue(lookKey,previousLook);
        else prefs.remove(lookKey);
    });
    prefs.setValue(lookKey,false);
    prefs.setValue("editor/render/limitFps", true);
    prefs.setValue("editor/render/fps", 10);
    prefs.setValue("editor/render/animateTextures", false);
    prefs.setValue("editor/render/animateModels", false);
    prefs.setValue("editor/bar/sky", false);
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* fps = camera->findChild<QLabel*>("walkFpsReadout");
    ASSERT_TRUE(fps);
    EXPECT_FALSE(fps->isVisible());
    struct IdleMouse final : QObject {
        bool eventFilter(QObject*,QEvent* event) override {
            return event->spontaneous() && (event->type()==QEvent::Wheel ||
                event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseMove);
        }
    } idle;
    camera->installEventFilter(&idle);
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(fps->isVisible());
    EXPECT_EQ(fps->text(), QStringLiteral("— FPS"));
    auto rate = [&] { return fps->text().section(' ', 0, 0).toInt(); };
    // Request paints faster than the configured cap, including cached paints.
    QTimer repaint;
    QObject::connect(&repaint, &QTimer::timeout, camera, [camera] { camera->update(); });
    repaint.start(10);
    ASSERT_TRUE(QTest::qWaitFor([&] { return rate() >= 3; }, 3000));
    EXPECT_LE(rate(), 12); // Allow one boundary frame in a half-second sample.
    RecordProperty("capped_fps", rate());
    repaint.stop();
    ASSERT_TRUE(QTest::qWaitFor([&] { return fps->text() == "0 FPS"; }, 3000));
    QTest::keyClick(camera, Qt::Key_Escape);
    EXPECT_FALSE(fps->isVisible());
    QTest::keyClick(camera, Qt::Key_F5);
    EXPECT_EQ(fps->text(), QStringLiteral("— FPS"));
    QTest::keyClick(camera, Qt::Key_Escape);
}
TEST_F(EditorLayoutTest, WalkSpeedReadoutTracksHorizontalMotionAndResetsOnEntry) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* readout = camera->findChild<QLabel*>("walkSpeedReadout");
    ASSERT_TRUE(readout);
    EXPECT_FALSE(readout->isVisible());
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("speed.ini"), QSettings::IniFormat);
    settings.setValue(WalkControls::speedSetting, 240);
    editor->restoreConfiguration(settings);
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(readout->isVisible());
    auto shows = [&](int speed) {
        return QTest::qWaitFor([&] { return readout->text().section('\n', 0, 0) == QString("水平速度  %1 u/s").arg(speed); }, 1000);
    };
    const auto emptyJump = QStringLiteral("起跳速度  —\n跳跃距离  —");
    EXPECT_TRUE(readout->text().endsWith(emptyJump));
    EXPECT_TRUE(shows(0));
    // The synthetic room spawns the walker just above its floor.
    ASSERT_TRUE(QTest::qWaitFor([&] {
        const auto eye = editor->walkingPosition();
        return eye && eye->z() < 36.1f;
    }, 1000));
    QTest::keyPress(camera, Qt::Key_Space);
    ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() > 39; }, 1000));
    EXPECT_TRUE(shows(0));
    EXPECT_TRUE(readout->text().endsWith("起跳速度  0 u/s\n跳跃距离  0.0 u"));
    QTest::keyRelease(camera, Qt::Key_Space);
    auto restart = [&] {
        QTest::keyClick(camera, Qt::Key_Escape);
        QTest::keyClick(camera, Qt::Key_F5);
    };
    // Give each run the same clear stretch of floor in the small fixture.
    for (auto [modifier, speed] : {std::pair{Qt::Key_Shift, 125}, std::pair{Qt::Key_Control, 80}}) {
        restart();
        QTest::keyPress(camera, modifier);
        QTest::keyPress(camera, Qt::Key_W);
        EXPECT_TRUE(shows(speed));
        QTest::keyRelease(camera, Qt::Key_W);
        QTest::keyRelease(camera, modifier);
        EXPECT_TRUE(shows(0));
    }
    restart();
    QTest::keyPress(camera, Qt::Key_W);
    ASSERT_TRUE(shows(240));
    QTest::keyPress(camera, Qt::Key_Space);
    EXPECT_TRUE(QTest::qWaitFor([&] {
        return readout->text().contains("起跳速度  240 u/s\n") && !readout->text().endsWith("  0.0 u");
    }, 1000));
    QTest::keyRelease(camera, Qt::Key_Space);
    QTest::keyClick(camera, Qt::Key_Escape);
    QTest::keyRelease(camera, Qt::Key_W);
    EXPECT_FALSE(readout->isVisible());
    QTest::keyClick(camera, Qt::Key_F5);
    EXPECT_TRUE(readout->isVisible());
    EXPECT_TRUE(shows(0));
    EXPECT_TRUE(readout->text().endsWith(emptyJump));
    QTest::keyClick(camera, Qt::Key_Escape);
}
void selectWalkKeys(QToolButton* button, const QList<int>& inputs) {
    auto* action = qobject_cast<QWidgetAction*>(button->menu()->actions().first());
    ASSERT_TRUE(action);
    const auto checks = action->defaultWidget()->findChildren<QCheckBox*>();
    ASSERT_EQ(checks.size(), WalkControls::choices().size());
    QStringList labels;
    for (int input : inputs) labels << WalkControls::keyName(input);
    for (auto* check : checks) check->setChecked(labels.contains(check->text()));
}

TEST_F(EditorLayoutTest, WalkSpeedFollowsGameSelectionAndKeepsBothSettings) {
    Window window;
    openRoom(window);
    auto* walk = window.findChild<QPushButton*>("walkPreviewButton");
    ASSERT_TRUE(walk);
    EXPECT_EQ(walk->text(), "行走预览  F5 · CS");
    inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
        auto* profile = dialog.findChild<QComboBox*>("gameProfiles");
        auto* speed = dialog.findChild<QComboBox*>("walkMaxSpeed");
        ASSERT_TRUE(profile && speed);
        speed->setCurrentIndex(speed->findData(230));
        profile->setCurrentText("Half-Life");
        ASSERT_EQ(speed->currentData().toInt(), 320);
        speed->setCurrentIndex(speed->findData(270));
        profile->setCurrentText("Counter-Strike");
        EXPECT_EQ(speed->currentData().toInt(), 230);
        profile->setCurrentText("Half-Life");
        EXPECT_EQ(speed->currentData().toInt(), 270);
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(prefs.value(WalkControls::speedSetting).toInt(), 230);
    EXPECT_EQ(WalkControls::load(prefs).maxSpeed, 270);
    EXPECT_EQ(walk->text(), "行走预览  F5 · Half-Life");
    EXPECT_TRUE(walk->isVisible());
    EXPECT_GE(walk->width(), walk->fontMetrics().horizontalAdvance(walk->text()));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = window.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(editor && camera);
    auto* hud = camera->findChild<QLabel*>("walkSpeedReadout");
    ASSERT_TRUE(hud);
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    EXPECT_EQ(walk->text(), "结束行走  F5 · Half-Life");
    const auto start = *editor->walkingPosition();
    QTest::keyClick(camera, Qt::Key_K);
    QTest::keyClick(camera, Qt::Key_V);
    EXPECT_NEAR(editor->walkingPosition()->z(), start.z(), .01f);
    QTest::keyClick(camera, Qt::Key_L);
    EXPECT_NEAR(editor->walkingPosition()->z(), start.z(), .01f);
    QTest::keyPress(camera, Qt::Key_Shift);
    QTest::keyPress(camera, Qt::Key_W);
    EXPECT_TRUE(QTest::qWaitFor([&] { return hud->text().startsWith("水平速度  120 u/s"); }, 1500));
    QTest::keyRelease(camera, Qt::Key_W);
    QTest::keyRelease(camera, Qt::Key_Shift);
    QTest::keyClick(camera, Qt::Key_Escape);
    EXPECT_EQ(walk->text(), "行走预览  F5 · Half-Life");
    inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
        dialog.findChild<QComboBox*>("gameProfiles")->setCurrentText("Counter-Strike");
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(walk->text(), "行走预览  F5 · CS");
}
TEST_F(EditorLayoutTest, WalkKeysPersistAndMouseTurnsWithoutHoldingAButton) {
    QVariantMap previous;
    for (const auto& name : prefs.allKeys()) previous.insert(name, prefs.value(name));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = window.findChild<QWidget*>("cameraView");
    inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
        auto* box = dialog.findChild<QToolButton*>("walkKey_forward");
        ASSERT_TRUE(box);
        auto* jump = dialog.findChild<QToolButton*>("walkKey_jump");
        ASSERT_TRUE(jump);
        EXPECT_EQ(jump->toolTip(), "空格 / 滚轮向上");
        jump->menu()->popup(jump->mapToGlobal(QPoint(0, jump->height())));
        auto* panel = static_cast<QWidgetAction*>(jump->menu()->actions().first())->defaultWidget();
        auto checks = panel->findChildren<QCheckBox*>();
        auto up = std::find_if(checks.begin(), checks.end(), [](auto* check) { return check->text() == "滚轮向上"; });
        ASSERT_NE(up, checks.end());
        QTest::mouseClick(*up, Qt::LeftButton, {}, QPoint(8, (*up)->height() / 2));
        EXPECT_TRUE(jump->menu()->isVisible());
        EXPECT_FALSE((*up)->isChecked());
        jump->menu()->close();
        auto* speed = dialog.findChild<QComboBox*>("walkMaxSpeed");
        ASSERT_TRUE(speed);
        EXPECT_EQ(speed->currentData().toInt(), 250);
        auto* air = dialog.findChild<QComboBox*>("walkAirAcceleration");
        ASSERT_TRUE(air);
        ASSERT_EQ(air->count(), 2);
        EXPECT_EQ(air->currentText(), "10AA");
        auto* crouch = dialog.findChild<QToolButton*>("walkKey_crouch");
        ASSERT_TRUE(crouch);
        EXPECT_EQ(crouch->toolTip(), "Ctrl / 滚轮向下");
        selectWalkKeys(crouch, {Qt::Key_C});
        EXPECT_EQ(air->itemText(1), "100AA");
        air->setCurrentIndex(air->findData(100));
        ASSERT_EQ(speed->count(), 6);
        for (int i = 0; i < 6; ++i) EXPECT_EQ(speed->itemData(i).toInt(), 210 + 10 * i);
        speed->setCurrentIndex(speed->findData(260));
        selectWalkKeys(box, {Qt::Key_S});
        bool warned = false;
        QTimer::singleShot(0, &dialog, [&] {
            if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warned = true;
                warning->accept();
            }
        });
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        EXPECT_TRUE(warned);
        EXPECT_FALSE(prefs.contains("editor/navigation/walkKeys"));
        EXPECT_FALSE(prefs.contains(WalkControls::speedSetting));
        EXPECT_FALSE(prefs.contains(WalkControls::airAccelerationSetting));
        selectWalkKeys(box, {Qt::Key_Up});
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(WalkControls::load(prefs).keys[WalkControls::Forward], QList<int>{Qt::Key_Up});
    EXPECT_EQ(WalkControls::load(prefs).keys[WalkControls::Jump], QList<int>{Qt::Key_Space});
    inspectDialog(window, "configureStudio", [&](QDialog& dialog) {
        auto* jump = dialog.findChild<QToolButton*>("walkKey_jump");
        ASSERT_TRUE(jump);
        EXPECT_EQ(jump->toolTip(), "空格");
        auto* box = dialog.findChild<QToolButton*>("walkKey_forward");
        ASSERT_TRUE(box);
        EXPECT_EQ(box->text(), WalkControls::keyName(Qt::Key_Up));
        auto* speed = dialog.findChild<QComboBox*>("walkMaxSpeed");
        ASSERT_TRUE(speed);
        EXPECT_EQ(speed->currentData().toInt(), 260);
        auto* air = dialog.findChild<QComboBox*>("walkAirAcceleration");
        ASSERT_TRUE(air);
        EXPECT_EQ(air->currentData().toInt(), 100);
        air->setCurrentIndex(air->findData(10));
        speed->setCurrentIndex(speed->findData(210));
        selectWalkKeys(box, {Qt::Key_W});
        dialog.reject();
    });
    EXPECT_EQ(WalkControls::load(prefs).maxSpeed, 260);
    EXPECT_EQ(WalkControls::load(prefs).airAcceleration, 100);
    EXPECT_EQ(WalkControls::load(prefs).keys[WalkControls::Crouch], QList<int>{Qt::Key_C});
    window.activateWindow();
    camera->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return camera->hasFocus() && window.isActiveWindow(); }, 1000));
    QTest::keyClick(camera, Qt::Key_F5);
    const auto start = editor->walkingPosition();
    ASSERT_TRUE(start);
    ASSERT_EQ(camera->cursor().shape(), Qt::BlankCursor);
    QTest::keyPress(camera, Qt::Key_W);
    QTest::qWait(100);
    QTest::keyRelease(camera, Qt::Key_W);
    EXPECT_LT(QVector2D(*editor->walkingPosition() - *start).length(), .01f);
    QTest::keyPress(camera, Qt::Key_C);
    EXPECT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() < 21; }, 1000));
    QTest::keyRelease(camera, Qt::Key_C);
    EXPECT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() > 35; }, 1000));
    auto stepForward = [&] {
        const auto from = *editor->walkingPosition();
        QTest::keyPress(camera, Qt::Key_Up);
        EXPECT_TRUE(QTest::qWaitFor([&] {
            return QVector2D(*editor->walkingPosition() - from).length() > 2;
        }, 700));
        QTest::keyRelease(camera, Qt::Key_Up);
        return QVector2D(*editor->walkingPosition() - from).normalized();
    };
    const auto initialHeading = stepForward();
    QTest::qWait(400); // Let friction stop the first run before measuring the next heading.
    QCursor::setPos(QCursor::pos() + QPoint(200, 0));
    EXPECT_LT(QVector2D::dotProduct(initialHeading, stepForward()), .8f);
    QTest::keyClick(camera, Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_NE(camera->cursor().shape(), Qt::BlankCursor);
    EXPECT_NE(QWidget::mouseGrabber(), camera);
}
TEST_F(EditorLayoutTest, WheelJumpUsesBothDirectionsAndRearmsAfterLanding) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = window.findChild<QWidget*>("cameraView");
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("navigation.ini"), QSettings::IniFormat);
    const auto at = camera->rect().center();
    auto scroll = [&](int x, int y) {
        QWheelEvent event(at, camera->mapToGlobal(at), {}, {x,y}, {}, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(camera, &event);
    };
    for (int sign : {1,-1}) {
        settings.setValue("editor/navigation/walkKeys", QVariantMap{
            {"jump", QVariantList{sign > 0 ? WalkControls::wheelUp : WalkControls::wheelDown}},
            {"crouch", QVariantList{int(Qt::Key_Control)}}});
        editor->restoreConfiguration(settings);
        QTest::keyClick(camera, Qt::Key_F5);
        ASSERT_TRUE(editor->walkingPosition());
        auto z = [&] { return editor->walkingPosition()->z(); };
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1000));
        scroll(120, 0);
        scroll(0, -120 * sign);
        scroll(0, 60 * sign);
        QTest::qWait(60);
        EXPECT_LT(z(), 36.1f);
        scroll(0, 60 * sign);
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() > 42; }, 500));
        scroll(0, 120 * sign); // A tap in midair cannot become a jump on landing.
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1200));
        QTest::qWait(100);
        EXPECT_LT(z(), 36.1f);
        scroll(0, 120 * sign);
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() > 42; }, 500));
        QTest::keyClick(camera, Qt::Key_Escape);
    }
}
TEST_F(EditorLayoutTest, AllFiveMouseButtonsSupportHeldActionsAndRelease) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = window.findChild<QWidget*>("cameraView");
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("navigation.ini"), QSettings::IniFormat);
    for (auto button : {Qt::LeftButton, Qt::RightButton, Qt::MiddleButton, Qt::BackButton, Qt::ForwardButton}) {
        SCOPED_TRACE(int(button));
        settings.setValue("editor/navigation/walkKeys", QVariantMap{{"crouch", WalkControls::mouseKey(button)}});
        settings.setValue("editor/navigation/walkMouseLook", button != Qt::RightButton);
        editor->restoreConfiguration(settings);
        QTest::keyClick(camera, Qt::Key_F5);
        ASSERT_TRUE(editor->walkingPosition());
        QTest::mousePress(camera, button);
        ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() < 19; }, 1000));
        QTest::mouseRelease(camera, button);
        ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->z() > 35; }, 500));
        QTest::keyClick(camera, Qt::Key_Escape);
    }
}
TEST_F(EditorLayoutTest, SpaceAndBothWheelDirectionsJumpInOneSession) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = window.findChild<QWidget*>("cameraView");
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings prefs(dir.filePath("walk.ini"), QSettings::IniFormat);
    prefs.setValue("editor/navigation/walkKeys",
        QVariantMap{{"jump", QVariantList{int(Qt::Key_Space), WalkControls::wheelUp, WalkControls::wheelDown}},
                    {"crouch", QVariantList{int(Qt::Key_Control), WalkControls::mouseKey(Qt::BackButton)}}});
    editor->restoreConfiguration(prefs);
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    auto z = [&] { return editor->walkingPosition()->z(); };
    for (int delta : {0, 120, -120}) {
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1200));
        if (delta == 0) QTest::keyClick(camera, Qt::Key_Space);
        else {
            const auto at = camera->rect().center();
            QWheelEvent event(at, camera->mapToGlobal(at), {}, {0, delta}, {}, {}, Qt::NoScrollPhase, false);
            QApplication::sendEvent(camera, &event);
        }
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() > 42; }, 500));
    }
    ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1200));
    QTest::keyPress(camera, Qt::Key_Control);
    ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 19; }, 1000));
    QTest::mousePress(camera, Qt::BackButton);
    QTest::keyRelease(camera, Qt::Key_Control);
    QTest::qWait(100);
    EXPECT_LT(z(), 19);
    QTest::mouseRelease(camera, Qt::BackButton);
    EXPECT_TRUE(QTest::qWaitFor([&] { return z() > 35; }, 500));
    QTest::keyClick(camera, Qt::Key_Escape);
}
TEST(EditorWalkControls, MigratingJumpKeepsWheelAssignmentsAndHonorsLaterRemovals) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("bindings.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue("editor/navigation/walkKeys", QVariantMap{
            {"jump", WalkControls::wheelDown}, {"use", WalkControls::wheelUp}});
        const auto migrated = WalkControls::load(settings);
        EXPECT_EQ(migrated.keys[WalkControls::Jump], (QList<int>{WalkControls::wheelDown, Qt::Key_Space}));
        EXPECT_EQ(migrated.keys[WalkControls::Use], QList<int>{WalkControls::wheelUp});
        settings.setValue("editor/navigation/walkKeys", QVariantMap{
            {"jump", QVariantList{int(Qt::Key_Space)}}, {"use", QVariantList{}}});
    }
    const auto saved = WalkControls::load(QSettings(path, QSettings::IniFormat));
    EXPECT_EQ(saved.keys[WalkControls::Jump], QList<int>{Qt::Key_Space});
    EXPECT_TRUE(saved.keys[WalkControls::Use].empty());
}
TEST(EditorWalkControls, PreviousFactoryPairUpgradesWhileExplicitRebindPersists) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("binding.ini"), QSettings::IniFormat);
    QVariantMap oldPair{{"jump", QVariantList{int(Qt::Key_Space), WalkControls::wheelUp, WalkControls::wheelDown}},
                        {"crouch", QVariantList{int(Qt::Key_Control)}}, {"forward", QVariantList{int(Qt::Key_Up)}}};
    settings.setValue("editor/navigation/walkKeys", oldPair);
    const auto migrated = WalkControls::load(settings);
    EXPECT_EQ(migrated.keys[WalkControls::Jump], WalkControls::defaults[WalkControls::Jump]);
    EXPECT_EQ(migrated.keys[WalkControls::Crouch], WalkControls::defaults[WalkControls::Crouch]);
    EXPECT_EQ(migrated.keys[WalkControls::Forward], QList<int>{Qt::Key_Up});
    oldPair.insert("_version", WalkControls::bindingVersion);
    settings.setValue("editor/navigation/walkKeys", oldPair);
    EXPECT_TRUE(WalkControls::load(settings).keys[WalkControls::Jump].contains(WalkControls::wheelDown));
    EXPECT_EQ(WalkControls::load(settings).keys[WalkControls::Crouch], QList<int>{Qt::Key_Control});
}
TEST_F(EditorLayoutTest, DefaultWheelDownDuckTapsAndControlHoldsWhileSpaceAndWheelUpJump) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* hud = camera->findChild<QLabel*>("walkSpeedReadout");
    ASSERT_TRUE(hud);
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("defaults.ini"), QSettings::IniFormat);
    editor->restoreConfiguration(settings);
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    auto z = [&] { return editor->walkingPosition()->z(); };
    auto scroll = [&](int delta) {
        auto at = camera->rect().center();
        QWheelEvent event(at, camera->mapToGlobal(at), {}, {0, delta}, {}, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(camera, &event);
    };
    ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1000));
    const float standing = z();
    for (int repeat = 0; repeat < 2; ++repeat) {
        scroll(-120);
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() > standing + 10; }, 500));
        EXPECT_LE(z(), standing + 18.01f);
        EXPECT_TRUE(hud->text().endsWith("起跳速度  —\n跳跃距离  —"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1000));
    }
    QTimer rapidScroll;
    QObject::connect(&rapidScroll, &QTimer::timeout, camera, [&] { scroll(-120); });
    rapidScroll.start(3);
    EXPECT_TRUE(QTest::qWaitFor([&] { return z() > standing + 10; }, 400));
    rapidScroll.stop();
    ASSERT_TRUE(QTest::qWaitFor([&] { return std::abs(z() - standing) < .1f; }, 1000));
    QTest::keyPress(camera, Qt::Key_Control);
    ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 19; }, 1000));
    scroll(-120);
    QTest::qWait(100);
    EXPECT_LT(z(), 19);
    QTest::keyRelease(camera, Qt::Key_Control);
    ASSERT_TRUE(QTest::qWaitFor([&] { return z() > 35; }, 500));
    for (bool useWheel : {false, true}) {
        if (useWheel) scroll(120);
        else QTest::keyClick(camera, Qt::Key_Space);
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() > standing + 19; }, 500));
        EXPECT_TRUE(hud->text().contains("起跳速度  0 u/s"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return z() < 36.1f; }, 1000));
    }
    QTest::keyClick(camera, Qt::Key_Escape);
}
TEST(EditorWalkControls, RunningAndSlowWalkingReachTheirConfiguredSpeeds) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-512, -512, -16}, {512, 512, 0}, "FLOOR"));
    const auto floor = BrushScene::build(draft);
    for (int speed : WalkControls::speeds) {
        QVector3D regular{0, 0, 36.015f}, slow = regular;
        QVector3D normalVelocity, slowVelocity;
        WalkerState normalState, slowState;
        for (int i = 0; i < 100; ++i) {
            movePlayer({floor}, normalState, regular, normalVelocity, {1, 1, 0}, false, .01f, false, speed);
            movePlayer({floor}, slowState, slow, slowVelocity, {1, 1, 0}, false, .01f, true, speed);
        }
        EXPECT_NEAR(normalVelocity.length(), speed, .005f);
        EXPECT_LT(QVector2D(regular).length(), speed);
        EXPECT_NEAR(slowVelocity.length(), speed * .52f, .005f);
        EXPECT_LT(QVector2D(slow).length(), speed * .52f);
        EXPECT_NEAR(regular.z(), slow.z(), .001f);
    }
}
TEST(EditorWalkControls, OtherGamesUseHalfLifeEvenWithALegacyCsSpeed) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("walk.ini"), QSettings::IniFormat);
    settings.setValue(WalkControls::speedSetting, 230);
    EXPECT_EQ(WalkControls::load(settings).maxSpeed, 230);
    for (const auto* name : {"Half-Life", "Sven Co-op 4.8", "My Mod"}) {
        settings.setValue("editor/game/profile", name);
        EXPECT_EQ(WalkControls::load(settings).maxSpeed, 320) << name;
    }
    settings.setValue("editor/game/profile", "Counter-Strike");
    EXPECT_EQ(WalkControls::load(settings).maxSpeed, 230);
    settings.setValue("editor/game/profile", "My Mod");
    settings.setValue(WalkControls::halfLifeSpeedSetting, 230);
    EXPECT_EQ(WalkControls::load(settings).maxSpeed, 320);
    settings.setValue("editor/game/resources", QVariantMap{{"modDir", "games/CSTRIKE/"}});
    EXPECT_EQ(WalkControls::load(settings).maxSpeed, 230);
}
TEST(EditorWalkControls, OlderOrInvalidSpeedKeepsDefaultAndExistingBindings) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("walk.ini"), QSettings::IniFormat);
    settings.setValue("editor/navigation/walkKeys", QVariantMap{{"forward", int(Qt::Key_Up)}});
    for (const QVariant& value : {QVariant{}, QVariant{180}, QVariant{255}, QVariant{"invalid"}}) {
        if (value.isValid()) settings.setValue(WalkControls::speedSetting, value);
        const auto controls = WalkControls::load(settings);
        EXPECT_EQ(controls.maxSpeed, 250);
        EXPECT_EQ(controls.keys[WalkControls::Forward], QList<int>{Qt::Key_Up});
    }
    settings.setValue(WalkControls::speedSetting, 220);
    settings.setValue(WalkControls::airAccelerationSetting, 50);
    const auto controls = WalkControls::load(settings);
    EXPECT_EQ(controls.airAcceleration, 10);
    EXPECT_EQ(controls.maxSpeed, 220);
    EXPECT_EQ(controls.keys[WalkControls::Forward], QList<int>{Qt::Key_Up});
}
TEST(EditorWalkControls, AddingCrouchPreservesExistingCtrlAndCBindings) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QSettings settings(dir.filePath("walk.ini"), QSettings::IniFormat);
    settings.setValue("editor/navigation/walkKeys", QVariantMap{{"jump", int(Qt::Key_Control)}, {"use", int(Qt::Key_C)}});
    const auto keys = WalkControls::load(settings).keys;
    EXPECT_EQ(keys[WalkControls::Jump], (QList<int>{Qt::Key_Control, Qt::Key_Space, WalkControls::wheelUp}));
    EXPECT_EQ(keys[WalkControls::Use], QList<int>{Qt::Key_C});
    ASSERT_EQ(keys[WalkControls::Crouch].size(), 2);
    EXPECT_TRUE(keys[WalkControls::Crouch].contains(WalkControls::wheelDown));
    QSet<int> assigned;
    for (const auto& inputs : keys)
        for (int key : inputs) {
            EXPECT_FALSE(assigned.contains(key));
            assigned.insert(key);
        }
}
TEST_F(EditorLayoutTest, ClosingLastMapFromMenuBarLeavesWorkspaceEmptyUntilNewOrOpen) {
    MapWorkspace host;
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* area = host.findChild<QMdiArea*>("mapWindowArea");
    ASSERT_TRUE(area);
    for (int cycle = 0; cycle < 3; ++cycle) {
        ASSERT_EQ(area->subWindowList().size(), 1);
        auto* buttons = host.menuBar()->cornerWidget(Qt::TopRightCorner);
        ASSERT_TRUE(buttons && buttons->isVisible());
        QStyleOptionComplex option;
        option.initFrom(buttons);
        option.subControls = QStyle::SC_MdiMinButton | QStyle::SC_MdiNormalButton | QStyle::SC_MdiCloseButton;
        const QRect close = buttons->style()->subControlRect(QStyle::CC_MdiControls, &option,
                                                              QStyle::SC_MdiCloseButton, buttons);
        ASSERT_TRUE(close.isValid());
        QPointer<Window> old = host.activeDocument();
        QTest::mouseClick(buttons, Qt::LeftButton, {}, close.center());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QApplication::processEvents();
        ASSERT_TRUE(old.isNull());
        ASSERT_TRUE(host.documents().isEmpty());
        ASSERT_TRUE(area->subWindowList().isEmpty());
        auto* remainingButtons = host.menuBar()->cornerWidget(Qt::TopRightCorner);
        EXPECT_FALSE(remainingButtons && remainingButtons->isVisible());
        EXPECT_TRUE(host.isVisible());
        EXPECT_EQ(host.activeDocument(), nullptr);
        EXPECT_FALSE(host.windowTitle().contains(".map"));
        auto* welcome = host.findChild<QWidget*>("mapStartPage");
        ASSERT_TRUE(welcome && welcome->isVisible());
        EXPECT_EQ(host.findChildren<QWidget*>("mapStartPage").size(), 1);
        if (cycle == 0) {
            QTest::keyClick(&host, Qt::Key_N, Qt::ControlModifier);
        } else if (cycle == 1) {
            const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
            const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
            for (bool accept : {false, true}) {
                // The offscreen platform can leave focus on the dismissed file picker.
                if (QGuiApplication::platformName() == "offscreen") {
                    host.activateWindow();
                    ASSERT_TRUE(QTest::qWaitForWindowActive(&host));
                }
                QTimer::singleShot(0, &host, [accept] {
                    auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(dialog);
                    if (accept) {
                        dialog->selectFile(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
                        static_cast<QDialog*>(dialog)->accept();
                    }
                    if (dialog->isVisible()) dialog->reject();
                });
                QTest::keyClick(&host, Qt::Key_O, Qt::ControlModifier);
                ASSERT_EQ(host.documents().size(), accept ? 1 : 0);
            }
            EXPECT_TRUE(host.windowTitle().contains("room.map"));
        }
        QApplication::processEvents();
    }
    EXPECT_TRUE(host.close());
}

TEST_F(EditorLayoutTest, ClosingTheWorkspaceChecksEveryDirtyMapBeforeExiting) {
    MapWorkspace host;
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* area = host.findChild<QMdiArea*>("mapWindowArea");
    ASSERT_TRUE(area && area->subWindowList().size() == 1);
    EXPECT_TRUE(area->subWindowList().first()->isMaximized());
    auto* first = host.activeDocument();
    auto* original = static_cast<EntityStudio*>(first->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(original->activeDraft()->addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    original->refreshDraft();
    trigger(*first, "newEditorMap");
    auto* next = host.activeDocument();
    ASSERT_NE(next, first);
    auto* second = static_cast<EntityStudio*>(next->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(second->activeDraft()->addBox({0, 0, 0}, {32, 32, 32}, "GRID"));
    second->refreshDraft();
    QTimer::singleShot(0, &host, [&host] {
        auto* firstPrompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        ASSERT_TRUE(firstPrompt);
        firstPrompt->button(QMessageBox::Discard)->click();
        QTimer::singleShot(0, &host, [] {
            auto* secondPrompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(secondPrompt);
            secondPrompt->button(QMessageBox::Cancel)->click();
        });
    });
    EXPECT_FALSE(host.close());
    EXPECT_TRUE(host.isVisible());
    EXPECT_EQ(host.documents().size(), 2);
    EXPECT_TRUE(original->draft()->dirty() && second->draft()->dirty());
}

TEST_F(EditorLayoutTest, AppDownloadShowsBytesSpeedAndTimeThroughStallAndRetry) {
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost));
    const QByteArray payload(4000000, 'a');
    QPointer<QTcpSocket> peer;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto* client = server.nextPendingConnection();
        QObject::connect(client, &QTcpSocket::readyRead, client, [&, client] {
            client->readAll();
            if (peer == client) return;
            peer = client;
            client->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 4000000\r\n\r\n");
            client->write(payload.constData(), 1000000);
        });
    });
    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    QDialog panel;
    QVBoxLayout layout(&panel);
    updates::Release release{"GAMS", "fixture", 99,
        QUrl(QString("http://127.0.0.1:%1/app.zip").arg(server.serverPort())),
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex(), payload.size()};
    addAppUpdateControls(panel, layout, network, release);
    panel.show();
    auto* download = panel.findChild<QPushButton*>("downloadAppUpdate");
    auto* restart = panel.findChild<QPushButton*>("restartAppUpdate");
    auto* progress = panel.findChild<QProgressBar*>();
    auto* status = panel.findChild<QLabel*>("appDownloadStatus");
    ASSERT_TRUE(download && restart && progress && status);
    download->click();
    EXPECT_TRUE(status->text().contains("0 B / 4.00 MB"));
    EXPECT_TRUE(status->text().endsWith("预计剩余 —"));
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return progress->value() == 25 && status->text().contains("1.00 MB / 4.00 MB") &&
               status->text().contains("/s") && status->text().contains("预计剩余 00:");
    }, 3500)) << status->text().toStdString();
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(panel.grab().save(QDir(shots).filePath("download.png")));
    EXPECT_GE(status->height(), status->heightForWidth(status->width()));
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("0 B/s") &&
                                           status->text().endsWith("预计剩余 —"); }, 4000));
    ASSERT_TRUE(peer);
    peer->write(payload.constData(), 1000000);
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("2.00 MB / 4.00 MB") &&
                                           status->text().contains("预计剩余 00:"); }));
    peer->disconnectFromHost();
    ASSERT_TRUE(QTest::qWaitFor([&] { return download->isEnabled(); }));
    EXPECT_FALSE(progress->isVisible());
    EXPECT_FALSE(restart->isVisible());
    EXPECT_TRUE(status->text().contains("失败"));
    auto* previous = peer.data();
    download->click();
    EXPECT_EQ(progress->value(), 0);
    EXPECT_TRUE(status->text().contains("0 B / 4.00 MB"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return peer && peer != previous && progress->value() == 25; }));
    peer->write(payload.constData() + 1000000, 3000000);
    peer->disconnectFromHost();
    ASSERT_TRUE(QTest::qWaitFor([&] { return restart->isVisible(); }));
    QTest::qWait(350);
    EXPECT_TRUE(status->text().contains("更新已校验"));
    EXPECT_FALSE(status->text().contains("预计剩余"));
    EXPECT_FALSE(progress->isVisible());
}
TEST_F(EditorLayoutTest, VerifiedAppUpdateCanRetryDownloadAndCancelRestartOnDirtyMap) {
    MapWorkspace host;
    host.show();
    auto* doc = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(doc->findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft->addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    const auto bytes = draft->document().originalBytes();
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost));
    const QByteArray package("synthetic payload");
    QByteArray response(package.size(), 'x');
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto* peer = server.nextPendingConnection();
        QObject::connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
            (void)peer->readAll();
            peer->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                        QByteArray::number(response.size()) + "\r\n\r\n" + response);
            peer->disconnectFromHost();
        });
    });
    QNetworkAccessManager network;
    network.setProxy(QNetworkProxy::NoProxy);
    QDialog panel(doc);
    QVBoxLayout layout(&panel);
    updates::Release release{"GAMS", "fixture", 99, QUrl(QString("http://127.0.0.1:%1/update.zip").arg(server.serverPort())),
                             QCryptographicHash::hash(package, QCryptographicHash::Sha256).toHex(), package.size()};
    addAppUpdateControls(panel, layout, network, release);
    panel.show();
    auto* download = panel.findChild<QPushButton*>("downloadAppUpdate");
    auto* restart = panel.findChild<QPushButton*>("restartAppUpdate");
    ASSERT_TRUE(download && restart);
    download->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return download->isEnabled(); }));
    EXPECT_FALSE(restart->isVisible());
    response = package;
    download->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return restart->isVisible(); }));
    bool cancelled = false;
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout, &panel, [&] {
        if (auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            if (auto* cancel = prompt->button(QMessageBox::Cancel)) {
                cancelled = true;
                cancel->click();
            } else { prompt->reject(); }
        }
    });
    answer.start(30);
    restart->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return cancelled && restart->isEnabled(); }, 18000));
    EXPECT_TRUE(host.isVisible());
    EXPECT_EQ(draft->document().originalBytes(), bytes);
}
TEST_F(EditorLayoutTest, ExternalClosePromptsAbovePropertiesAndRestoresStagedValueOnCancel) {
    MapWorkspace host;
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* doc = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(doc->findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(doc->centralWidget());
    auto* draft = studio->activeDraft();
    auto entity = draft->createPoint(draft->revision(), {{"classname", "cycler"}, {"origin", "0 0 0"}});
    ASSERT_TRUE(entity);
    studio->refreshDraft();
    editor->locateEntity(entity.value(), true);
    const auto revision = draft->revision();
    for (const auto choice : {QMessageBox::Cancel, QMessageBox::Discard}) {
        bool answered = false;
        QObject lifetime;
        QTimer::singleShot(0, &host, [&] {
            auto* properties = editor->findChild<QDialog*>("objectProperties");
            ASSERT_TRUE(properties);
            EXPECT_EQ(properties->objectName(), "objectProperties");
            auto* table = properties->findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            auto rows = table->findItems("origin", Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            auto* value = table->item(rows.first()->row(), 1);
            value->setText("12 24 36");

            auto* reply = new QTimer(properties);
            QObject::connect(reply, &QTimer::timeout, properties, [&, properties, value, reply] {
                auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!prompt) return;
                reply->stop();
                EXPECT_EQ(prompt->parentWidget(), properties);
                EXPECT_TRUE(properties->isVisible());
                EXPECT_EQ(value->text(), "12 24 36");
                EXPECT_EQ(prompt->defaultButton(), prompt->button(QMessageBox::Cancel));
#ifdef Q_OS_WIN
                if (QGuiApplication::platformName() == "windows") {
                    const auto hwnd = reinterpret_cast<HWND>(prompt->winId());
                    EXPECT_EQ(GetWindow(hwnd, GW_OWNER), reinterpret_cast<HWND>(properties->winId()));
                    EXPECT_TRUE(IsWindowEnabled(hwnd));
                }
#endif
                answered = true;
                prompt->button(choice)->click();
                if (choice == QMessageBox::Cancel) {
                    QTimer::singleShot(0, properties, [&, properties, value] {
                        EXPECT_TRUE(properties->isVisible() && !properties->isModal());
                        EXPECT_TRUE(host.isVisible());
                        EXPECT_EQ(value->text(), "12 24 36");
                        EXPECT_EQ(draft->revision(), revision);
                        properties->reject();
                    });
                }
            });
            reply->start(15);
            QTimer::singleShot(3000, &lifetime, [properties] {
                ADD_FAILURE() << "The external close did not complete";
                if (auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) prompt->reject();
                properties->reject();
            });
#ifdef Q_OS_WIN
            if (QGuiApplication::platformName() == "windows") {
                const auto hwnd = reinterpret_cast<HWND>(host.winId());
                if (choice == QMessageBox::Cancel) PostMessageW(hwnd, WM_CLOSE, 0, 0);
                else PostMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0);
                return;
            }
#endif
            host.close();
        });
        trigger(*doc, "selectionProperties");
        ASSERT_TRUE(QTest::qWaitFor([&] { return answered; }, 3200));
        QApplication::processEvents();
        EXPECT_TRUE(answered);
    }
    EXPECT_TRUE(QTest::qWaitFor([&] { return !host.isVisible(); }, 2000));
}
TEST_F(EditorLayoutTest, ExternalCloseKeepsNestedDialogOpenOnCleanDraftUntilConfirmed) {
    MapWorkspace host;
    host.show();
    auto* page = host.activeDocument();
    ASSERT_FALSE(static_cast<EntityStudio*>(page->findChild<QWidget*>("mapStudio"))->draft()->dirty());
    QDialog outer(page), inner(&outer);
    outer.setModal(true);
    outer.show();
    inner.setModal(true);
    inner.show();
    ASSERT_EQ(QApplication::activeModalWidget(), &inner);
    for (auto choice : {QMessageBox::Cancel, QMessageBox::Close}) {
        QTimer::singleShot(0, &host, [&, choice] {
            auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(prompt);
            EXPECT_EQ(prompt->parentWidget(), &inner);
            EXPECT_TRUE(outer.isVisible() && inner.isVisible());
            prompt->button(choice)->click();
        });
        host.close();
        if (choice == QMessageBox::Cancel) {
            EXPECT_EQ(QApplication::activeModalWidget(), &inner);
            EXPECT_TRUE(host.isVisible());
        }
    }
    EXPECT_TRUE(QTest::qWaitFor([&] { return !host.isVisible(); }, 2000));
    EXPECT_FALSE(outer.isVisible() || inner.isVisible());
}

TEST_F(EditorLayoutTest, PendingPlacementDoesNotFollowNewMapOrUndo) {
    MapWorkspace host;
    host.resize(1400, 920);
    host.show();
    Window& window = *host.activeDocument();
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = window.findChild<QWidget*>("topView");
    const auto at = top->rect().center();
    top->setFocus();
    QTest::keyClick(top, Qt::Key_E, Qt::ShiftModifier);
    const auto oldId = studio->activeDraft()->documentId();
    QTest::mousePress(top, Qt::LeftButton, {}, at);
    QTest::keySequence(top, QKeySequence::New);
    QApplication::processEvents();
    auto* other = host.activeDocument();
    ASSERT_NE(other, &window);
    ASSERT_TRUE(other);
    auto* draft = studio->activeDraft();
    ASSERT_EQ(draft->documentId(), oldId);
    const auto freshBytes = draft->document().originalBytes();
    const auto freshRevision = draft->revision();
    QTest::mouseRelease(top, Qt::LeftButton, {}, at);
    EXPECT_EQ(draft->revision(), freshRevision);
    EXPECT_EQ(draft->document().originalBytes(), freshBytes);

    host.activate(&window);
    top->setFocus();
    QApplication::processEvents();
    QTest::mouseClick(top, Qt::LeftButton, {}, at);
    QTest::mousePress(top, Qt::LeftButton, {}, at + QPoint(20, 20));
    QTest::keySequence(top, QKeySequence::Undo);
    ASSERT_TRUE(draft->canRedo());
    const auto undone = draft->revision();
    QTest::mouseRelease(top, Qt::LeftButton, {}, at + QPoint(20, 20));
    EXPECT_EQ(draft->revision(), undone);
    EXPECT_TRUE(draft->canRedo());
}
TEST_F(EditorLayoutTest, MapTabsBindLooseDraftAndRespectCancelOnClose) {
    QTemporaryDir temp;
    Project project;
    project.root = temp.filePath("maps");
    ASSERT_TRUE(QDir().mkpath(project.root));
    project.map = QDir(project.root).filePath("station.map");
    ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
    ASSERT_TRUE(project.create());
    MapWorkspace host;
    host.show();
    auto* first = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(first->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(project.map));
    const auto id = studio->draft()->documentId();
    ASSERT_TRUE(studio->activeDraft()->addBox({0,0,0},{64,64,64},"GRID"));
    studio->refreshDraft();
    const auto bytes = studio->draft()->document().originalBytes();
    trigger(*first, "newEditorMap");
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(tabs);
    ASSERT_EQ(tabs->count(), 2);
    const auto opened = host.open([&](Window& page) {
        return page.openProject(QDir(project.root).filePath("project.gams"));
    });
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened.value(), first);
    EXPECT_EQ(host.activeDocument(), first);
    EXPECT_EQ(tabs->currentIndex(), 0);
    EXPECT_EQ(tabs->count(), 2);
    EXPECT_TRUE(first->windowTitle().contains(" · maps"));
    EXPECT_EQ(studio->draft()->documentId(), id);
    EXPECT_EQ(studio->draft()->document().originalBytes(), bytes);
    EXPECT_TRUE(studio->draft()->canUndo());
    bool prompted = false;
    QTimer::singleShot(0, &host, [&] {
        auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        ASSERT_TRUE(prompt);
        prompted = true;
        prompt->button(QMessageBox::Cancel)->click();
    });
    auto* close = tabs->tabButton(0, QTabBar::RightSide);
    if (!close) close = tabs->tabButton(0, QTabBar::LeftSide);
    ASSERT_TRUE(close && close->isVisible());
    QTest::mouseClick(close, Qt::LeftButton);
    EXPECT_TRUE(prompted);
    EXPECT_EQ(tabs->count(), 2);
    EXPECT_EQ(studio->draft()->documentId(), id);
    EXPECT_TRUE(tabs->tabText(0).contains('*'));
}
TEST_F(EditorLayoutTest, MapTabsTrackSameNamesDirtyStateAndProjectReopen) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    for (const auto* directory : {"North/maps", "South/maps"}) {
        Project project;
        project.root = temp.filePath(directory);
        ASSERT_TRUE(QDir().mkpath(project.root));
        project.map = QDir(project.root).filePath("station.map");
        ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
        ASSERT_TRUE(project.create());
    }
    MapWorkspace host;
    host.resize(1280, 800);
    host.show();
    auto* first = host.activeDocument();
    ASSERT_TRUE(first->openProject(temp.filePath("North/maps/project.gams")));
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    auto* list = host.findChild<QToolButton*>("mapDocumentList");
    ASSERT_TRUE(tabs && list && tabs->isVisible() && list->isVisible());
    EXPECT_EQ(tabs->count(), 1);
    EXPECT_TRUE(list->text().contains("1"));
    auto* studio = static_cast<EntityStudio*>(first->findChild<QWidget*>("mapStudio"));
    const auto id = studio->draft()->documentId();
    ASSERT_TRUE(studio->activeDraft()->addBox({0,0,0},{64,64,64},"GRID"));
    studio->refreshDraft();
    EXPECT_TRUE(tabs->tabText(0).contains('*'));
    auto second = host.open([&](Window& target) { return target.openProject(temp.filePath("South/maps/project.gams")); });
    ASSERT_TRUE(second);
    ASSERT_EQ(tabs->count(), 2);
    EXPECT_EQ(tabs->currentIndex(), 1);
    EXPECT_TRUE(list->text().contains("2"));
    EXPECT_TRUE(tabs->tabText(0).contains("North"));
    EXPECT_TRUE(tabs->tabText(1).contains("South"));
    EXPECT_TRUE(tabs->tabToolTip(1).contains("station.map"));
    const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([&]{ QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
    QTimer::singleShot(0, &host, [&] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->selectFile(temp.filePath("North/maps/project.gams"));
        static_cast<QDialog*>(dialog)->accept();
        if (dialog->isVisible()) dialog->reject();
    });
    trigger(*second.value(), "openProjectFile");
    EXPECT_EQ(host.activeDocument(), first);
    ASSERT_EQ(host.documents().size(), 2);
    EXPECT_EQ(tabs->currentIndex(), 0);
    EXPECT_EQ(studio->draft()->documentId(), id);
    EXPECT_TRUE(studio->draft()->dirty());
    ASSERT_TRUE(list->menu());
    list->menu()->aboutToShow();
    ASSERT_EQ(list->menu()->actions().size(), 2);
    EXPECT_TRUE(list->menu()->actions().first()->isChecked());
    list->menu()->actions().last()->trigger();
    EXPECT_EQ(host.activeDocument(), second.value());
    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(0).center());
    EXPECT_EQ(host.activeDocument(), first);
    if (const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty()) {
        // Let Qt finish reparenting and resizing the shared MDI area before
        // forcing all child views to paint into a high-DPI pixmap.
        QApplication::processEvents();
        ASSERT_EQ(host.activeDocument(),first);
        EXPECT_TRUE(host.grab().save(QDir(dir).filePath("map-tabs.png")));
    }
    ASSERT_TRUE(studio->activeDraft()->undo());
    studio->refreshDraft();
    EXPECT_FALSE(tabs->tabText(0).contains('*'));
    tabs->tabCloseRequested(1);
    EXPECT_EQ(tabs->count(), 1);
    EXPECT_EQ(host.activeDocument(), first);
    EXPECT_FALSE(tabs->tabText(0).contains("North"));
    auto* sub = host.findChild<QMdiArea*>("mapWindowArea")->currentSubWindow();
    ASSERT_TRUE(sub);
    sub->showMinimized();
    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(0).center());
    EXPECT_FALSE(sub->isMinimized());
    tabs->tabCloseRequested(0);
    EXPECT_EQ(tabs->count(), 0);
    EXPECT_TRUE(list->text().contains("0"));
    EXPECT_FALSE(list->isEnabled());
}
TEST_F(EditorLayoutTest, NewMapKeepsDirtyDraftAndClosePromptsOnlyForItsOwnMap) {
    MapWorkspace host;
    host.resize(1400, 920);
    host.show();
    Window& window = *host.activeDocument();
    openRoom(window);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    const auto original = draft->documentId();
    ASSERT_TRUE(draft->addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    studio->refreshDraft();
    const auto revision = draft->revision();
    trigger(window, "toggleMapWindow");
    EXPECT_EQ(studio->activeDraft()->documentId(), original);
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
    trigger(window, "newEditorMap");
    auto* other = host.activeDocument();
    ASSERT_NE(other, &window);
    ASSERT_TRUE(other);
    ASSERT_EQ(other->window(), &host);
    ASSERT_EQ(window.window(), &host);
    auto* area = host.findChild<QMdiArea*>("mapWindowArea");
    ASSERT_TRUE(area);
    ASSERT_EQ(area->subWindowList().size(), 2);
    auto* secondSub = area->activeSubWindow();
    ASSERT_TRUE(secondSub);
    ASSERT_FALSE(secondSub->isMaximized());
    auto* firstSub = area->subWindowList().first();
    ASSERT_NE(firstSub, secondSub);
    EXPECT_TRUE(firstSub->isVisible() && secondSub->isVisible());
    EXPECT_NE(firstSub->pos(), secondSub->pos());
    secondSub->move(area->viewport()->width() / 3, area->viewport()->height() / 4);
    QTest::mouseClick(firstSub, Qt::LeftButton, {}, QPoint(64, 10));
    QApplication::processEvents();
    EXPECT_EQ(host.activeDocument(), &window);
    QTest::mouseClick(secondSub, Qt::LeftButton, {}, QPoint(64, 10));
    QApplication::processEvents();
    EXPECT_EQ(host.activeDocument(), other);
    if (const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty())
        EXPECT_TRUE(host.grab().save(QDir(dir).filePath("two-map-windows.png")));
    auto* second = static_cast<EntityStudio*>(other->findChild<QWidget*>("mapStudio"));
    ASSERT_NE(second->draft()->documentId(), original);
    EXPECT_FALSE(second->draft()->dirty());
    EXPECT_TRUE(window.isWindowModified());
    auto* maps = other->findChild<QMenu*>("openMapWindows");
    ASSERT_TRUE(maps);
    maps->aboutToShow();
    ASSERT_EQ(maps->actions().size(), 2);
    for (auto* entry : maps->actions()) {
        if (entry->isChecked()) continue;
        EXPECT_TRUE(entry->text().contains("room.map"));
        entry->trigger();
    }
    for (auto choice : {QMessageBox::Cancel, QMessageBox::Discard}) {
        bool prompted = false;
        QTimer::singleShot(0, &window, [&] {
            auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(prompt);
            prompted = true;
            EXPECT_EQ(prompt->defaultButton(), prompt->button(QMessageBox::Cancel));
            auto* button = prompt->button(choice);
            if (button) button->click();
            else prompt->reject();
            EXPECT_NE(button, nullptr);
        });
        auto* current = area->activeSubWindow();
        ASSERT_TRUE(current);
        current->close();
        QApplication::processEvents();
        EXPECT_EQ(host.documents().size(), choice == QMessageBox::Discard ? 1 : 2);
        ASSERT_TRUE(prompted);
        if (choice == QMessageBox::Cancel) {
            EXPECT_EQ(studio->activeDraft()->documentId(), original);
            EXPECT_EQ(studio->activeDraft()->revision(), revision);
            EXPECT_TRUE(studio->activeDraft()->dirty());
        }
    }
    EXPECT_EQ(host.activeDocument(), other);
    EXPECT_TRUE(other->isVisible());
    EXPECT_FALSE(second->draft()->dirty());
    maps->aboutToShow();
    EXPECT_EQ(maps->actions().size(), 1);
}
TEST_F(EditorLayoutTest, MultiSelectOpensTwoSourcesAndF9SnapshotsTheChosenWindow) {
    QTemporaryDir dir(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/multimap-XXXXXX"));
    ASSERT_TRUE(dir.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto* name : {"first.map", "second.map"})
        ASSERT_TRUE(QFile::copy(fixture + "room.map", dir.filePath(name)));
    ASSERT_TRUE(QFile::copy(fixture + "grid.wad", dir.filePath("grid.wad")));
    MapWorkspace host;
    host.resize(1400, 920);
    host.show();
    Window& window = *host.activeDocument();
    window.show();
    const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
    auto pick = [&](const QString& names) {
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            EXPECT_EQ(dialog->fileMode(), QFileDialog::ExistingFiles);
            dialog->setDirectory(dir.path());
            dialog->findChild<QLineEdit*>("fileNameEdit")->setText(names);
            static_cast<QDialog*>(dialog)->accept();
            if (dialog->isVisible()) dialog->reject();
        });
        trigger(*host.activeDocument(), "openEditorMap");
    };
    pick("\"first.map\" \"second.map\"");
    auto* other = host.activeDocument();
    ASSERT_NE(other, &window);
    ASSERT_TRUE(other);
    ASSERT_EQ(host.documents().size(), 3);
    auto* firstWindow = host.documents().at(1);
    auto* first = static_cast<EntityStudio*>(firstWindow->findChild<QWidget*>("mapStudio"));
    auto* second = static_cast<EntityStudio*>(other->findChild<QWidget*>("mapStudio"));
    EXPECT_NE(first->openedPath(), second->openedPath());
    EXPECT_TRUE(other->windowTitle().contains(QFileInfo(second->openedPath()).fileName()));
    auto* draft = second->activeDraft();
    const auto firstHash = first->draft()->document().sha256();
    ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname","info_target"}, {"targetname","second_window"}}));
    second->refreshDraft();
    const auto id = draft->documentId();
    pick(QFileInfo(second->openedPath()).fileName());
    EXPECT_EQ(second->draft()->documentId(), id);
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(tabs);
    EXPECT_EQ(tabs->count(), 3);
    EXPECT_TRUE(tabs->tabText(tabs->currentIndex()).contains('*'));
    auto* list = window.findChild<QMenu*>("openMapWindows");
    list->aboutToShow();
    EXPECT_EQ(list->actions().size(), 3);
    host.activateWindow();
    QApplication::processEvents();
    auto* currentSub = host.findChild<QMdiArea*>("mapWindowArea")->currentSubWindow();
    ASSERT_TRUE(currentSub);
    auto* viewport = currentSub->findChild<QWidget*>("topView");
    ASSERT_TRUE(viewport);
    host.activateWindow();
    viewport->setFocus();
    QApplication::processEvents();
    QTest::keySequence(viewport, QKeySequence::Undo);
    EXPECT_TRUE(draft->canRedo());
    QTest::keySequence(viewport, QKeySequence::Redo);
    EXPECT_EQ(first->draft()->document().sha256(), firstHash);
    const auto original = second->openedPath();
    QTest::keySequence(viewport, QKeySequence::Save);
    QApplication::processEvents();
    ASSERT_TRUE(QFileInfo::exists(original+".bak"));
    EXPECT_EQ(MapDocument::read(original+".bak").value().sha256(),firstHash);
    EXPECT_EQ(MapDocument::read(original).value().sha256(),draft->document().sha256());
    EXPECT_FALSE(draft->dirty());
    EXPECT_FALSE(tabs->tabText(tabs->currentIndex()).contains('*'));
    EXPECT_FALSE(QFileInfo::exists(first->openedPath()+".bak"));
    const auto copyPath = dir.filePath("active-export.map");
    QTimer::singleShot(0, &host, [copyPath] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->selectFile(copyPath);
        static_cast<QDialog*>(dialog)->accept();
    });
    QTest::keyClick(viewport,Qt::Key_S,Qt::ControlModifier|Qt::ShiftModifier);
    QApplication::processEvents();
    auto saved = MapDocument::read(copyPath);
    EXPECT_EQ(second->openedPath(),copyPath);
    ASSERT_TRUE(saved);
    EXPECT_FALSE(tabs->tabText(tabs->currentIndex()).contains('*'));
    EXPECT_EQ(saved.value().sha256(), draft->document().sha256());
    EXPECT_NE(saved.value().sha256(), firstHash);
    EXPECT_FALSE(prefs.contains("editor/statistics/export"));
    other->findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    other->findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    QTimer::singleShot(0, other, [] {
        auto* dialog = QApplication::activeModalWidget();
        ASSERT_TRUE(dialog);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    trigger(*other, "compileEditorDraft");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !other->busy(); }, 30000));
    auto* history = other->findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    const QDir output(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(output.filePath("manifest.json"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
    EXPECT_EQ(QJsonDocument::fromJson(manifest.readAll()).object()["status"].toString(), "succeeded");
    auto snapshot = MapDocument::read(output.filePath("snapshot/level.map"));
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(snapshot.value().sha256(), draft->document().sha256());
    EXPECT_NE(snapshot.value().sha256(), first->draft()->document().sha256());
    const auto* activeEditor = static_cast<MapEditor*>(other->findChild<QWidget*>("mapEditor"));
    const auto* firstEditor = static_cast<MapEditor*>(firstWindow->findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(activeEditor && firstEditor && activeEditor->compilerIssues && firstEditor->compilerIssues);
    const auto evidence = activeEditor->compilerIssues().join(" ");
    EXPECT_TRUE(evidence.contains(output.dirName()) && evidence.contains(uiText("编译成功")));
    EXPECT_TRUE(evidence.contains(snapshot.value().sha256().left(12)));
    EXPECT_TRUE(firstEditor->compilerIssues().isEmpty());
    EXPECT_EQ(window.findChild<QListWidget*>("history")->count(), 0);
    EXPECT_FALSE(first->draft()->dirty());
}
TEST_F(EditorLayoutTest, HeldPointPlacementCannotCrossProjectionOrWalkBoundary) {
    Window window;
    openRoom(window);
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* pane = window.findChild<QWidget*>("cameraView");
    pane->setFocus();
    trigger(window, "layoutMode1");
    QTest::keyClick(pane, Qt::Key_E, Qt::ShiftModifier);
    const auto at = pane->rect().center();
    const auto initial = draft->revision();
    QTest::mousePress(pane, Qt::LeftButton, {}, at);
    trigger(window, "layoutMode2");
    ASSERT_EQ(pane->property("viewMode").toInt(), 2);
    QTest::mouseRelease(pane, Qt::LeftButton, {}, at);
    EXPECT_EQ(draft->revision(), initial);

    QTest::mousePress(pane, Qt::LeftButton, {}, at);
    QTest::keyClick(pane, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    QTest::mouseRelease(pane, Qt::LeftButton, {}, at);
    EXPECT_EQ(draft->revision(), initial);
    const auto beforeExit = draft->revision();
    QTest::mousePress(pane, Qt::LeftButton, {}, at);
    QTest::keyClick(pane, Qt::Key_Escape);
    ASSERT_FALSE(editor->walkingPosition());
    QTest::mouseRelease(pane, Qt::LeftButton, {}, at);
    EXPECT_EQ(draft->revision(), beforeExit);
    QTest::mouseClick(pane, Qt::LeftButton, {}, at);
    EXPECT_EQ(draft->revision(), beforeExit + 1);
}
TEST_F(EditorLayoutTest, PreviewProtectsSelectionAndUndoRedoHistory) {
    for (const auto key : {QKeySequence::Delete, QKeySequence::Undo, QKeySequence::Redo}) {
        SCOPED_TRACE(QKeySequence(key).toString().toStdString());
        Window window;
        openRoom(window);
        auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
        auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        auto* top = window.findChild<QWidget*>("topView");
        auto* camera = window.findChild<QWidget*>("cameraView");
        top->setFocus();
        QTest::keyClick(top, Qt::Key_E, Qt::ShiftModifier);
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
        ASSERT_GE(editor->selectedEntity(), 0);
        if (key == QKeySequence::Redo) {
            QTest::keySequence(top, QKeySequence::Undo);
            ASSERT_TRUE(draft->canRedo());
        }
        const auto bytes = draft->document().originalBytes();
        const auto revision = draft->revision();
        QTest::keyClick(top, Qt::Key_F5);
        ASSERT_TRUE(editor->walkingPosition());
        QTest::keySequence(camera, QKeySequence(key));
        EXPECT_TRUE(editor->walkingPosition());
        EXPECT_EQ(draft->revision(), revision);
        EXPECT_EQ(draft->document().originalBytes(), bytes);
        editor->stopPreview();
        top->setFocus();
        QTest::keySequence(top, QKeySequence(key));
        EXPECT_EQ(draft->revision(), revision + 1);
    }
}
TEST_F(EditorLayoutTest, FullscreenShortcutFollowsLoadedAndResetLayout) {
    Window window;
    openRoom(window);
    auto* pane = window.findChild<QWidget*>("cameraView");
    auto* full = window.findChild<QAction*>("fullScreenLayout");
    ASSERT_TRUE(pane && full);
    auto pressF11 = [&] {
        pane->setFocus();
        QTest::keyClick(pane, Qt::Key_F11);
        QApplication::processEvents();
    };
    pressF11();
    ASSERT_TRUE(window.isFullScreen());
    trigger(window, "saveViewLayout");
    pressF11();
    ASSERT_FALSE(window.isFullScreen());
    trigger(window, "loadViewLayout");
    ASSERT_TRUE(window.isFullScreen());
    EXPECT_TRUE(full->isChecked());
    pressF11();
    EXPECT_FALSE(window.isFullScreen());
    trigger(window, "loadViewLayout");
    trigger(window, "resetViewLayout");
    ASSERT_FALSE(window.isFullScreen());
    EXPECT_FALSE(full->isChecked());
    pressF11();
    EXPECT_TRUE(window.isFullScreen());
}
TEST_F(EditorLayoutTest, WindowMenuNavigatesAndDuplicatesTheSelectedProjection) {
    Window window;
    openRoom(window);
    auto* camera = window.findChild<QWidget*>("cameraView");
    auto* top = window.findChild<QWidget*>("topView");
    auto* list = window.findChild<QMenu*>("switchLayoutView");
    auto* mdi = window.findChild<QMdiArea*>("independentViews");
    ASSERT_TRUE(camera && top && list && mdi);
    camera->setFocus();
    trigger(window, "maximizeView");
    QTest::keyClick(camera, Qt::Key_Tab, Qt::ControlModifier);
    ASSERT_TRUE(top->hasFocus());
    QTest::keyClick(top, Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
    ASSERT_TRUE(camera->hasFocus());
    EXPECT_FALSE(top->isVisible());
    list->aboutToShow();
    ASSERT_EQ(list->actions().size(), 4);
    EXPECT_TRUE(list->actions().first()->isChecked());
    list->actions()[1]->trigger();
    EXPECT_TRUE(top->hasFocus());
    EXPECT_FALSE(camera->isVisible());
    trigger(window, "newViewWindow");
    ASSERT_EQ(mdi->subWindowList().size(), 5);
    auto* copy = mdi->currentSubWindow();
    ASSERT_TRUE(copy);
    EXPECT_EQ(copy->widget()->property("viewMode"), top->property("viewMode"));
    list->aboutToShow();
    ASSERT_EQ(list->actions().size(), 5);
    EXPECT_TRUE(list->actions().last()->isChecked());
    QTest::keyClick(copy->widget(), Qt::Key_Tab, Qt::ControlModifier);
    ASSERT_EQ(mdi->currentSubWindow(), mdi->subWindowList().first());
    QTest::keyClick(mdi->currentSubWindow()->widget(), Qt::Key_Tab, Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_EQ(mdi->currentSubWindow(), copy);
}
TEST_F(EditorLayoutTest, UnifiedToolsKeepDraftAndUseExistingPages) {
    Window w;
    openRoom(w);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    const auto revision = studio->activeDraft()->revision();
    trigger(w, "open_entityManager");
    auto* tabs = w.findChild<QTabWidget*>("entityManager");
    auto* table = w.findChild<QTableWidget*>("reportEntities");
    ASSERT_TRUE(tabs && table && table->isVisible() && table->rowCount() >= 2);
    table->selectRow(1);
    w.findChild<QPushButton*>("editEntityFields")->click();
    EXPECT_TRUE(tabs->currentWidget()->isAncestorOf(studio));
    EXPECT_TRUE(studio->isVisible());
    tabs->setCurrentIndex(0);
    EXPECT_TRUE(table->isVisible());
    tabs->window()->close();
    inspectDialog(w, "chooseEditorMaterial", [&](QDialog& d) {
        auto* tools = d.findChild<QTabWidget*>("textureBrowserTabs");
        ASSERT_TRUE(tools);
        EXPECT_FALSE(d.findChild<QWidget*>("materialWadBrowser"));
        tools->setCurrentIndex(1);
        auto* details = d.findChild<QWidget*>("materialWadBrowser");
        ASSERT_TRUE(details && details->isVisible());
        auto* entries = details->findChild<QTableView*>("wadEntries");
        ASSERT_TRUE(entries && entries->model()->rowCount() > 0);
        tools->setCurrentIndex(0);
    });
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
}

TEST_F(EditorLayoutTest, ExpertBuildLimitsAreSharedOnlyAfterSaving) {
    Window window;
    openRoom(window);
    auto* threads = window.findChild<QSpinBox*>("buildThreads");
    auto* timeout = window.findChild<QSpinBox*>("stageTimeout");
    auto* output = window.findChild<QComboBox*>("buildOutputMode");
    ASSERT_TRUE(threads && timeout && output);
    threads->setValue(3);
    timeout->setValue(600);
    output->setCurrentIndex(0);
    for (bool save : {false, true}) {
        inspectDialog(window, "editorBuildOptions", [&](QDialog& d) {
            auto* count = d.findChild<QSpinBox*>("f9Threads");
            auto* limit = d.findChild<QSpinBox*>("f9Timeout");
            auto* type = d.findChild<QComboBox*>("f9OutputMode");
            ASSERT_TRUE(count && limit && type);
            if (!count->isVisible()) d.findChild<QPushButton*>("compileModeSwitch")->click();
            EXPECT_TRUE(count->isVisible());
            EXPECT_EQ(count->value(), 3);
            EXPECT_EQ(limit->value(), 600);
            EXPECT_EQ(type->currentIndex(), 0);
            count->setValue(7);
            limit->setValue(120);
            type->setCurrentIndex(1);
            auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
            if (save && !dir.isEmpty()) EXPECT_TRUE(d.grab().save(QDir(dir).filePath("expert.png")));
            d.findChild<QDialogButtonBox*>()->button(save ? QDialogButtonBox::Save : QDialogButtonBox::Cancel)->click();
        });
        EXPECT_EQ(threads->value(), save ? 7 : 3);
        EXPECT_EQ(timeout->value(), save ? 120 : 600);
        EXPECT_EQ(output->currentIndex(), save ? 1 : 0);
    }
}
TEST_F(EditorLayoutTest, WindowMessagesStayAvailableWithHistoryInputsOpen) {
    Window window;
    openRoom(window);
    auto* create = window.findChild<QAction*>("newViewWindow");
    ASSERT_TRUE(create);
    auto* menu = qobject_cast<QMenu*>(create->parent());
    auto* dock = window.findChild<QDockWidget*>("editorMessages");
    auto* console = window.findChild<QPlainTextEdit*>("console");
    auto* exportLog = window.findChild<QAction*>("exportCompileMessages");
    ASSERT_TRUE(menu && dock && console && exportLog);
    auto* stage = window.findChild<QComboBox*>("stage");
    ASSERT_TRUE(stage);
    trigger(window, "open_buildHistory");
    EXPECT_FALSE(stage->isVisible());
    auto* inputs = window.findChild<QPushButton*>("toggleBuildInputs");
    ASSERT_TRUE(inputs && inputs->isVisible());
    inputs->click();
    EXPECT_EQ(inputs->window(), stage->window());
    auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) EXPECT_TRUE(inputs->window()->grab().save(QDir(dir).filePath("history.png")));
    ASSERT_TRUE(stage->isVisible());
    EXPECT_TRUE(menu->menuAction()->isEnabled());
    EXPECT_TRUE(create->isEnabled());
    EXPECT_TRUE(menu->actions().contains(dock->toggleViewAction()));
    EXPECT_TRUE(menu->actions().contains(exportLog));
    console->clear();
    EXPECT_FALSE(exportLog->isEnabled());
    console->appendPlainText("synthetic window message");
    EXPECT_TRUE(exportLog->isEnabled());
    dock->close();
    EXPECT_FALSE(dock->toggleViewAction()->isChecked());
    dock->toggleViewAction()->trigger();
    EXPECT_TRUE(dock->isVisible());
    EXPECT_EQ(dock->findChild<QPlainTextEdit*>()->toPlainText(), console->toPlainText());
    QTemporaryDir output;
    ASSERT_TRUE(output.isValid());
    const auto path = output.filePath("window.log");
    const auto previousDialogSetting = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previousDialogSetting); });
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->selectFile(path);
        QMetaObject::invokeMethod(dialog, "accept");
    });
    exportLog->trigger();
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), console->toPlainText().toUtf8());
    stage->window()->close();
    EXPECT_TRUE(create->isEnabled());
}
TEST_F(EditorLayoutTest, FirstViewAfterClosingAllCanMaximizeByKeyboard) {
    Window window;
    openRoom(window);
    trigger(window, "independentLayout");
    auto* mdi = window.findChild<QMdiArea*>("independentViews");
    auto* maximize = window.findChild<QAction*>("maximizeView");
    auto* menu = qobject_cast<QMenu*>(maximize->parent());
    ASSERT_TRUE(mdi && menu);
    for (int i = 0; i < 4; ++i) trigger(window, "closeLayoutView");
    ASSERT_TRUE(QTest::qWaitFor([&] { return mdi->subWindowList().isEmpty(); }));
    menu->popup(window.mapToGlobal(QPoint(20, 20)));
    QApplication::processEvents();
    EXPECT_FALSE(maximize->isEnabled());
    menu->close();
    trigger(window, "saveViewLayout");
    trigger(window, "loadViewLayout");
    ASSERT_TRUE(mdi->subWindowList().isEmpty());
    trigger(window, "newLayoutView2");
    auto* sub = mdi->currentSubWindow();
    ASSERT_TRUE(sub);
    sub->widget()->setFocus();
    EXPECT_TRUE(maximize->isEnabled());
    QTest::keyClick(sub->widget(), Qt::Key_Z, Qt::ShiftModifier);
    EXPECT_TRUE(sub->isMaximized());
}
TEST_F(EditorLayoutTest, ClassicAndIndependentViewsKeepTheirOwnActivePane) {
    Window window;
    openRoom(window);
    auto* front = window.findChild<QWidget*>("frontView");
    auto* mdi = window.findChild<QMdiArea*>("independentViews");
    front->setFocus();
    trigger(window, "independentLayout");
    const bool rayEnabled = window.findChild<QAction*>("newLayoutView10")->isEnabled();
    trigger(window, rayEnabled ? "newLayoutView10" : "newLayoutView9");
    auto* active = mdi->currentSubWindow();
    ASSERT_TRUE(active);
    const QRect position(110, 65, 300, 180);
    active->setGeometry(position);
    trigger(window, "independentLayout");
    EXPECT_TRUE(front->hasFocus());
    trigger(window, "saveViewLayout");
    trigger(window, "resetViewLayout");
    trigger(window, "loadViewLayout");
    EXPECT_TRUE(front->hasFocus());
    trigger(window, "independentLayout");
    ASSERT_EQ(mdi->subWindowList().size(), 5);
    ASSERT_TRUE(mdi->currentSubWindow());
    EXPECT_EQ(mdi->currentSubWindow()->widget()->property("viewMode").toInt(), rayEnabled ? 10 : 9);
    EXPECT_EQ(mdi->currentSubWindow()->geometry(), position);
    window.hide();
    Window reopened;
    openRoom(reopened);
    auto* restoredMdi = reopened.findChild<QMdiArea*>("independentViews");
    ASSERT_FALSE(restoredMdi->isVisible());
    trigger(reopened, "independentLayout");
    ASSERT_EQ(restoredMdi->subWindowList().size(), 5);
    ASSERT_TRUE(restoredMdi->currentSubWindow());
    EXPECT_EQ(restoredMdi->currentSubWindow()->widget()->property("viewMode").toInt(), rayEnabled ? 10 : 9);
    EXPECT_EQ(restoredMdi->currentSubWindow()->geometry(), position);
}
TEST_F(EditorLayoutTest, KeyboardCyclesVisibleViewsAfterClosingAnIndependentWindow) {
    Window window;
    openRoom(window);
    auto* camera = window.findChild<QWidget*>("cameraView");
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_Z, Qt::ShiftModifier);
    for (const char* name : {"topView", "frontView", "sideView", "cameraView"}) {
        auto* pane = QApplication::focusWidget();
        ASSERT_TRUE(pane);
        QTest::keyClick(pane, Qt::Key_F6, Qt::ControlModifier);
        auto* expected = window.findChild<QWidget*>(name);
        EXPECT_TRUE(expected->isVisible()) << name;
        EXPECT_TRUE(expected->hasFocus()) << name;
    }
    trigger(window, "independentLayout");
    trigger(window, "closeLayoutView");
    auto* mdi = window.findChild<QMdiArea*>("independentViews");
    ASSERT_TRUE(QTest::qWaitFor([&] { return mdi->subWindowList().size() == 3; }));
    auto* first = mdi->currentSubWindow();
    ASSERT_TRUE(first);
    QSet<QMdiSubWindow*> visited;
    for (int i = 0; i < 3; ++i) {
        auto* sub = mdi->currentSubWindow();
        ASSERT_TRUE(sub);
        visited.insert(sub);
        QTest::keyClick(sub->widget(), Qt::Key_F6, Qt::ControlModifier);
    }
    EXPECT_EQ(visited.size(), 3);
    EXPECT_EQ(mdi->currentSubWindow(), first);
}
} // namespace
} // namespace gams
