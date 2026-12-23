#include "ui_language.h"
#include "brush_selection.h"
#include "editor_render.h"
#include "entity_studio.h"
#include "map_editor.h"
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolBar>
#include <QToolButton>
#include <algorithm>
#include <limits>

namespace gams {
namespace {
QIcon toolIcon(const QString& id) {
    QPixmap image(48, 48);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    const QColor ink("#344452"), lavender("#cbb1f2"), violet("#9071b9");
    const QColor mint("#94d9b2"), teal("#529b93"), glass("#a8eafa"), amber("#ffcb70");
    auto pen = [&](QColor color, qreal width = 1.5) {
        p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    auto shape = [&](const QColor& fill) { pen(ink); p.setBrush(fill); };
    auto node = [&](QPointF center) {
        shape(amber);
        p.drawEllipse(center, 2.1, 2.1);
    };
    if (id == "hollowBrush") {
        shape(mint);
        p.drawPolygon(QPolygonF{{2,7},{12,2},{22,7},{22,17},{12,22},{2,17}});
        p.drawPolygon(QPolygonF{{2,7},{12,12},{22,7},{12,2}});
        p.setBrush(ink);
        p.drawPolygon(QPolygonF{{7,7},{12,4.7},{17,7},{12,9.4}});
        p.drawLine(12,12,12,21);
    } else if (id == "barFaceAxes") {
        shape(violet);
        p.drawPolygon(QPolygonF{{2,9},{15,5},{22,13},{9,19}});
        pen(amber, 2);
        p.drawPolyline(QPolygonF{{6,4},{7,15},{20,11}});
        p.drawPolyline(QPolygonF{{3,7},{6,3},{9,6}});
        p.drawPolyline(QPolygonF{{17,9},{21,11},{19,15}});
    } else if (id == "barVertexCheck") {
        shape(lavender);
        p.drawPolygon(QPolygonF{{3,8},{11,2},{19,6},{17,15},{7,18}});
        const QPolygonF check{{10,16},{14,20},{22,10}};
        pen(ink, 4.6); p.drawPolyline(check);
        pen(mint, 2.5); p.drawPolyline(check);
    } else if (id == "barCoplanar") {
        shape(lavender);
        p.drawPolygon(QPolygonF{{2,10},{16,4},{22,14},{8,20}});
        pen(violet, 1.5);
        p.drawLine(9,7,11,10);
        p.drawLine(13,14,15,17);
        pen(ink, 2);
        p.drawLine(5,14,10,12);
        p.drawLine(14,10,19,8);
    } else if (id == "barWeld") {
        pen(lavender, 2);
        p.drawPolyline(QPolygonF{{3,4},{12,12},{3,20}});
        p.drawPolyline(QPolygonF{{21,4},{12,12},{21,20}});
        node({12,12});
    } else if (id == "barToolTransparency") {
        shape(teal);
        p.drawRoundedRect(QRectF(2,3,13,14), 1.5, 1.5);
        p.setPen(Qt::NoPen);
        p.setBrush(mint);
        p.drawRect(QRectF(3,4,5,5));
        p.drawRect(QRectF(8,9,6,6));
        pen(ink, 2.8);
        p.setBrush(QColor(123,215,234,125));
        const QRectF front(9,9,12.5,12);
        p.drawRoundedRect(front, 1.5, 1.5);
        pen(glass, 1.4);
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(front, 1.5, 1.5);
        p.drawLine(12,17,17,12);
    } else if (id == "barOpacity") {
        QPainterPath drop;
        drop.moveTo(12,2);
        drop.cubicTo(10,6,4,11,4,15);
        drop.cubicTo(4,24,20,24,20,15);
        drop.cubicTo(20,11,14,6,12,2);
        shape(mint);
        p.drawPath(drop);
        p.setClipPath(drop);
        p.fillRect(QRectF(12,1,10,22), teal);
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.drawPath(drop);
    } else if (id == "barLinks") {
        p.translate(12,12);
        p.rotate(-38);
        p.setBrush(Qt::NoBrush);
        for (auto color : {ink, mint}) {
            pen(color, color == ink ? 4.2 : 2.2);
            p.drawRoundedRect(QRectF(-11,-3.5,9,7), 3, 3);
            p.drawRoundedRect(QRectF(2,-3.5,9,7), 3, 3);
            p.drawLine(-4,0,4,0);
        }
    } else if (id == "barSoundRange") {
        shape(mint);
        p.drawPolygon(QPolygonF{{2,9},{6,9},{11,5},{11,19},{6,15},{2,15}});
        p.setBrush(Qt::NoBrush);
        for (const auto color : {ink, mint}) {
            pen(color, color == ink ? 4 : 2);
            for (int r : {6, 11})
                p.drawArc(QRect(10-r,12-r,2*r,2*r), -44*16, 88*16);
        }
    } else if (id == "barModels") {
        shape(mint);
        p.drawPolygon(QPolygonF{{2,7},{12,2},{22,7},{12,13}});
        p.drawPolygon(QPolygonF{{2,7},{12,13},{12,22},{2,16}});
        p.setBrush(teal);
        p.drawPolygon(QPolygonF{{12,13},{22,7},{22,16},{12,22}});
    } else if (id == "barSky") {
        shape(amber);
        p.drawEllipse(QRectF(12,2,9,9));
        QPainterPath cloud;
        cloud.moveTo(6,20);
        cloud.cubicTo(0,20,0,12,6,12);
        cloud.cubicTo(7,5,16,5,17,12);
        cloud.cubicTo(24,11,24,20,18,20);
        cloud.closeSubpath();
        shape(glass);
        p.drawPath(cloud);
    } else if (id == "barAnimation") {
        shape(teal);
        p.drawRoundedRect(QRectF(2,3,20,18), 2, 2);
        p.setPen(Qt::NoPen);
        p.setBrush(mint);
        for (int x : {4,18})
            for (int y : {5,11,17}) p.drawRect(QRectF(x,y,2,2));
        p.setBrush(Qt::white);
        p.drawPolygon(QPolygonF{{9,7},{16,12},{9,17}});
    }
    return QIcon(image);
}
QIcon symbol(const QString& id, const QString& glyph, QColor color) {
    if (glyph.isEmpty()) return toolIcon(id);
    QPixmap image(44, 44);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (id == "barGrid2d" || id == "barGrid3d" || id == "barSnap" || id == "barUvGrid" || id == "smallerGrid" ||
        id == "largerGrid") {
        p.save();
        if (id == "barGrid3d") {
            p.translate(8, 13);
            p.shear(-.42, 0);
            p.scale(1, .62);
        }
        for (int at : {8, 17, 26, 35}) {
            p.drawLine(at, 6, at, 36);
            p.drawLine(6, at, 36, at);
        }
        p.restore();
        if (id == "barSnap") {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#f0ac38"));
            p.drawEllipse(QPoint(26, 26), 6, 6);
        }
        if (id == "barUvGrid") {
            p.setPen(QPen(QColor("#d65346"), 4));
            p.drawLine(8, 36, 8, 6);
            p.setPen(QPen(QColor("#379a59"), 4));
            p.drawLine(8, 36, 36, 36);
        }
        if (id == "largerGrid" || id == "smallerGrid") {
            p.fillRect(QRect(20, 20, 22, 22), QColor("#f7f7f7"));
            p.setPen(QPen(color, 3));
            p.drawLine(22, 30, 39, 30);
            if (id == "largerGrid")
                p.drawLine(30, 22, 30, 39);
        }
        return QIcon(image);
    }
    if (id == "loadViewLayout" || id == "saveViewLayout") {
        p.drawRoundedRect(QRect(4, 5, 32, 29), 2, 2);
        p.drawLine(19, 6, 19, 32);
        p.drawLine(5, 19, 35, 19);
        const bool save = id == "saveViewLayout";
        const int tail = save ? 22 : 39, head = save ? 39 : 22;
        p.fillRect(QRect(26, 20, 17, 22), Qt::white);
        p.setPen(QPen(save ? QColor("#318454") : color, 3));
        p.drawLine(33, tail, 33, head);
        p.drawLine(33, head, 28, head + (save ? -5 : 5));
        p.drawLine(33, head, 38, head + (save ? -5 : 5));
        return QIcon(image);
    }
    if (id == "barHide" || id == "barReveal" || id == "barIsolate") {
        QPainterPath eye;
        eye.moveTo(3, 22);
        eye.quadTo(21, 2, 40, 22);
        eye.quadTo(21, 41, 3, 22);
        p.drawPath(eye);
        p.setBrush(color);
        p.drawEllipse(QPoint(22, 22), 5, 5);
        if (id == "barHide") {
            p.setPen(QPen(QColor("#b64846"), 4));
            p.drawLine(6, 38, 37, 5);
        } else if (id == "barIsolate") {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(color, 2, Qt::DashLine));
            p.drawRect(2, 7, 38, 30);
        }
        return QIcon(image);
    }
    if (id == "barCordon" || id == "barCordonEdit" || id == "barCenterOnly") {
        p.setPen(QPen(color, 2.6, Qt::DashLine));
        p.drawRect(6, 7, 31, 29);
        p.setPen(QPen(color, 3));
        if (id == "barCenterOnly") {
            p.drawLine(14, 22, 30, 22);
            p.drawLine(22, 14, 22, 30);
        } else if (id == "barCordonEdit") {
            p.setBrush(QColor("#e9ab62"));
            for (auto corner : {QPoint(6, 7), QPoint(37, 7), QPoint(6, 36), QPoint(37, 36)})
                p.drawRect(QRect(corner - QPoint(3, 3), QSize(7, 7)));
        } else {
            for (int i = 0; i < 3; ++i)
                p.drawLine(9 + i * 8, 29, 18 + i * 8, 13);
        }
        return QIcon(image);
    }
    if (id.startsWith("barAlign")) {
        const int direction = id.right(1).toInt();
        p.translate(22, 22);
        p.rotate(direction == 1 ? 180 : direction == 2 ? 90 : direction == 3 ? -90 : 0);
        p.drawLine(-16, -17, -16, 17);
        p.setBrush(QColor("#8db7d7"));
        p.drawRect(-12, -12, 20, 8);
        p.drawRect(-12, 3, 29, 8);
        return QIcon(image);
    }
    if (id.startsWith("barFlip")) {
        p.translate(22, 22);
        if (id.endsWith('1'))
            p.rotate(90);
        p.drawLine(0, -16, 0, 16);
        p.setBrush(QColor("#95bddc"));
        p.drawPolygon(QPolygonF{{-4, -12}, {-4, 12}, {-16, 12}});
        p.setBrush(QColor("#b4d7c4"));
        p.drawPolygon(QPolygonF{{4, -12}, {4, 12}, {16, 12}});
        return QIcon(image);
    }
    if (id == "groupBrushes" || id == "ungroupBrushes" || id == "mergeBrushes" || id == "carveBrush") {
        p.setBrush(QColor("#a4c6dc"));
        p.drawRect(6, 12, 19, 18);
        p.setBrush(QColor("#aed1a1"));
        p.drawRect(20, 7, 16, 16);
        if (id == "groupBrushes" || id == "ungroupBrushes") {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(color, 2, Qt::DashLine));
            p.drawRect(id == "groupBrushes" ? QRect(2, 3, 38, 32) : QRect(3, 9, 25, 25));
        } else if (id == "carveBrush") {
            p.setPen(QPen(QColor("#c35539"), 4));
            p.drawLine(16, 35, 31, 8);
        }
        return QIcon(image);
    }
    if (id == "copyBrush" || id == "pasteBrush") {
        p.setBrush(QColor("#c0d9e9"));
        p.drawRect(7, 7, 21, 24);
        p.setBrush(Qt::white);
        p.drawRect(15, 14, 21, 24);
        if (id == "pasteBrush") {
            p.setBrush(QColor("#cead68"));
            p.drawRoundedRect(18, 9, 15, 8, 2, 2);
        }
        p.drawLine(19, 23, 32, 23);
        p.drawLine(19, 28, 30, 28);
        return QIcon(image);
    }
    p.setPen(color);
    auto font = p.font();
    font.setBold(true);
    font.setPixelSize(glyph.size() > 2 ? 17 : glyph.size() == 2 ? 22 : 31);
    p.setFont(font);
    p.drawText(image.rect(), Qt::AlignCenter, glyph);
    return QIcon(image);
}
} // namespace
void MapEditor::rebuildVisibility() {
    visibilityRefresh = true;
    revision = std::numeric_limits<quint64>::max();
    refresh();
    visibilityRefresh = false;
}
void MapEditor::hideSelection(bool others) {
    if (walkingPosition()) return;
    const auto keep = regionMembers();
    if (keep.isEmpty()) return;
    const auto& draft = *studio.activeDraft();
    for (const auto& b : scene.brushes)
        if (keep.contains({b.entity, b.index}) != others) {
            const auto key = qMakePair(b.entity, b.index);
            hiddenBrushes.insert(key);
            const auto span = draft.document().entities()[draft.rowOfEntity(b.entity)].brushes[b.index].span;
            hiddenBrushIdentity[key] =
                QCryptographicHash::hash(draft.document().view(span), QCryptographicHash::Sha256);
        }
    for (const auto& p : scene.points)
        if (keep.contains({p.entity,-1}) != others)
            hiddenEntities.insert(p.entity);
    rebuildVisibility();
    if (others)
        selectRegion(keep);
}
void MapEditor::editCordon() {
    QDialog d(this);
    d.setWindowTitle(uiText("编辑警戒线边界"));
    d.setMinimumWidth(d.fontMetrics().horizontalAdvance(d.windowTitle()) + 96);
    QFormLayout form(&d);
    std::array<QSpinBox, 6> inputs;
    for (int i = 0; i < 6; ++i) {
        auto& input = inputs[i];
        input.setRange(-32768, 32768);
        input.setValue(qRound((i < 3 ? cordonLow : cordonHigh)[i % 3]));
        form.addRow(QString(i < 3 ? uiText("最小 %1") : uiText("最大 %1")).arg(QString("XYZ").at(i % 3)), &input);
    }
    QLabel error;
    form.addRow(&error);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &d, [&] {
        for (int i = 0; i < 3; ++i)
            if (inputs[i].value() >= inputs[i + 3].value()) {
                error.setText(uiText("各轴最大值须大于最小值。"));
                return;
            }
        for (int i = 0; i < 3; ++i) {
            cordonLow[i] = inputs[i].value();
            cordonHigh[i] = inputs[i + 3].value();
        }
        cordonEnabled = true;
        d.accept();
    });
    if (d.exec() == QDialog::Accepted)
        rebuildVisibility();
}
void MapEditor::mergeBrushes() {
    auto* draft = studio.activeDraft();
    if (!draft)
        return;
    auto result = BrushReshape::merge(*draft, scene, solids);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    if (operationCompleted)
        operationCompleted("merge");
    studio.refreshDraft();
    setSelection({result.value()});
}
void MapEditor::refreshBarFlags() {
    for (auto [name, checked] : {std::pair{"barGrid2d", showGrid},
                                 {"barCordon", cordonEnabled},
                                 {"barCenterOnly", centerOnly},
                                 {"barAuto2d", autoConfirmSelection},
                                 {"barModels", gridModels},
                                 {"barAnimation", textureAnimation},
                                 {"barMasked", maskedTextures}}) {
        if (auto* action = displayCommands.value(name)) {
            QSignalBlocker block(action);
            action->setChecked(checked);
        }
    }
}
void MapEditor::populateCommandBar(QToolBar* bar, QMenu* windows, QAction* build) {
#ifdef GAMS_VIEWPORT_LAB
    auto* lab=windows->addAction(QStringLiteral("3D 对照测试…"),this,&MapEditor::openViewportLab);
    lab->setObjectName("openViewportLab");
    bar->addAction(lab);
#endif
    QColor color("#24608c");
    auto add = [&](QAction* action, QString glyph) {
        if (!action)
            return;
        action->setIcon(symbol(action->objectName(), glyph, color));
        action->setStatusTip(action->text());
        if (action->toolTip().isEmpty())
            action->setToolTip(action->text());
        bar->addAction(action);
    };
    auto command = [&](QString id, QString text, QString glyph, auto callback) {
        auto* action = new QAction(text, this);
        action->setObjectName(id);
        connect(action, &QAction::triggered, this, callback);
        add(action, glyph);
        return action;
    };
    auto toggle = [&](QString id, QString text, QString glyph, bool& value, QString key, auto callback) {
        auto* action = new QAction(text, this);
        action->setObjectName(id);
        displayCommands.insert(id, action);
        if (!key.isEmpty())
            value = barSettings->value(key, value).toBool();
        action->setCheckable(true);
        action->setChecked(value);
        connect(action, &QAction::toggled, this, [this, &value, key, callback](bool on) {
            value = on;
            if (!key.isEmpty())
                barSettings->setValue(key, on);
            callback();
        });
        add(action, glyph);
        return action;
    };
    auto shortcut = [this](QAction* action, QKeySequence key) {
        action->setShortcut(key);
        action->setShortcutContext(Qt::WidgetShortcut);
        for (auto* pane : findChildren<QWidget*>())
            if (pane->property("viewMode").isValid())
                pane->addAction(action);
    };
    auto repaint = [this] { updateViews(); };
    auto refresh = [this] { rebuildVisibility(); };
    auto rendering = [this] {
        configureViewTimers();
        updateViews();
    };
    auto group = [&](QColor next) {
        bar->addSeparator();
        color = next;
    };
    group(QColor("#226487"));
    auto* grid2d = toggle("barGrid2d", uiText("显示二维网格"), "▦", showGrid, {}, [this] {
        auto* button = findChild<QToolButton*>("showGridLines");
        button->setChecked(showGrid);
        updateViews();
    });
    connect(findChild<QToolButton*>("showGridLines"), &QToolButton::toggled, grid2d, &QAction::setChecked);
    auto* three = toggle("barGrid3d", uiText("在三维表面显示世界网格"), "3D", grid3d, "editor/bar/grid3d", repaint);
    shortcut(three, Qt::Key_P);
    add(findChild<QAction*>("smallerGrid"), "−");
    add(findChild<QAction*>("largerGrid"), "+");
    toggle("barSnap", uiText("吸附到当前网格"), "⌗", gridSnap, "editor/bar/snap", repaint);
    toggle("barUvGrid", uiText("在三维表面显示 UV 网格"), "UV", uvGrid, "editor/bar/uvGrid", repaint);
    for (const auto& entry : {std::pair{"loadViewLayout", "▤"}, {"saveViewLayout", "▣"}})
        add(windows->findChild<QAction*>(entry.first), entry.second);
    group(QColor("#355fa7"));
    add(componentAction, "✎");
    for (int i = 0; i < 4; ++i) {
        const QStringList labels{uiText("左对齐"), uiText("右对齐"), uiText("上对齐"), uiText("下对齐")}, icons{"⇤", "⇥", "⤒", "⤓"};
        alignCommands << command(QString("barAlign%1").arg(i), labels[i], icons[i], [this, i] {
            if (auto* d = studio.activeDraft())
                finishSelectionEdit(BrushSelection::align(
                    *d, scene, solids, i < 2 ? activePlaneH : activePlaneV,
                    i == 0 || i == 3 ? BrushAlignment::Minimum : BrushAlignment::Maximum, textureMoveLock));
        });
    }
    for (int i = 0; i < 2; ++i) {
        auto* flip =
            command(QString("barFlip%1").arg(i), i ? uiText("垂直翻转") : uiText("水平翻转"), i ? "↕" : "↔", [this, i] {
                if (auto* d = studio.activeDraft())
                    finishSelectionEdit(BrushSelection::mirror(
                        *d, scene, solids, i ? activePlaneV : activePlaneH, textureMoveLock));
            });
        flipCommands << flip;
        shortcut(flip, QKeySequence(i ? "Ctrl+I" : "Ctrl+L"));
    }
    add(counterClockwiseAction, "↶");
    add(clockwiseAction, "↷");
    group(QColor("#42765a"));
    add(carveAction, uiText("刻"));
    add(hollowAction, {});
    mergeCommand = command("mergeBrushes", uiText("将同一实体内的选中固体合为一个凸包（填满间隙）"), uiText("合"),
                           [this] { mergeBrushes(); });
    shortcut(mergeCommand, QKeySequence("Ctrl+Shift+M"));
    add(groupAction, uiText("组"));
    add(ungroupAction, uiText("拆"));
    auto* ignore =
        toggle("barIgnoreGroups", uiText("忽略组合，单独选择成员"), "iG", ignoreGroups, "editor/bar/ignoreGroups", [this] { choose(-1, -1); });
    shortcut(ignore, QKeySequence("Ctrl+Shift+W"));
    hideCommand = command("barHide", uiText("临时隐藏所选对象"), "◌", [this] { hideSelection(false); });
    isolateCommand = command("barIsolate", uiText("只显示选中对象"), "◎", [this] { hideSelection(true); });
    shortcut(hideCommand, Qt::Key_H);
    shortcut(isolateCommand, QKeySequence("Ctrl+Shift+H"));
    auto* reveal = command("barReveal", uiText("显示临时隐藏的全部对象"), uiText("显"), [this] {
        hiddenBrushes.clear();
        hiddenBrushIdentity.clear();
        hiddenEntities.clear();
        isolatedGroup.clear();
        rebuildVisibility();
    });
    shortcut(reveal, Qt::Key_U);
    group(QColor("#396386"));
    add(cutAction, "✂");
    add(copyAction, "▧");
    add(pasteAction, "▣");
    group(QColor("#8c613b"));
    toggle("barCordon", uiText("启用警戒线视图范围"), "▨", cordonEnabled, {}, refresh);
    command("barCordonEdit", uiText("设置警戒线六个边界"), "▢", [this] { editCordon(); });
    toggle("barCenterOnly", uiText("框选时仅检查中心点"), "⊙", centerOnly, "editor/grid/marqueeCenterOnly", repaint);
    toggle("barAuto2d", uiText("二维拖框后自动确认选区"), "2D", autoConfirmSelection, "editor/grid/autoConfirm",
           repaint);
    toggle("barAuto3d", uiText("三维视图按住左键拖动时自动选择"), "3D", selectOnHover, "editor/bar/auto3d", repaint);
    group(QColor("#76529b"));
    auto* move =
        toggle("barMoveLock", uiText("移动和旋转时锁定纹理"), "TL", textureMoveLock, "editor/bar/moveLock", repaint);
    auto* scale =
        toggle("barScaleLock", uiText("缩放时锁定纹理"), "SL", textureScaleLock, "editor/bar/scaleLock", repaint);
    auto* uv = toggle("barUvLock", uiText("移动顶点时锁定纹理 UV"), "UV", vertexUvLock, "editor/bar/vertexUv", repaint);
    shortcut(move, QKeySequence("Shift+L"));
    shortcut(scale, QKeySequence("Ctrl+Shift+L"));
    shortcut(uv, QKeySequence("Ctrl+Alt+L"));
    toggle("barFaceAxes", uiText("新建固体纹理沿面投影（关闭时沿世界轴）"), {}, faceAxes, "editor/bar/faceAxes",
           repaint);
    toggle("barVertexCheck", uiText("顶点操作时保持凸体边界"), {}, strictVertices, "editor/bar/strictVertices",
           repaint);
    toggle("barCoplanar", uiText("顶点操作时自动合并共面"), {}, mergeCoplanar, "editor/bar/coplanar", repaint);
    toggle("barWeld", uiText("顶点重合时自动焊接"), {}, weldVertices, "editor/bar/weld", repaint);
    group(QColor("#3a7954"));
    add(build, "▶");
    toggle("barMasked", uiText("显示透明纹理的镂空区域"), "α", maskedTextures, "editor/render/alpha", rendering);
    auto* transparency = toggle("barToolTransparency", uiText("特殊纹理透明"), {}, transparentToolTextures,
                                "editor/bar/transparentToolTextures", repaint);
    QStringList toolNames;
    for (auto name : transparentToolTextureNames) toolNames.append(name.toString());
    const auto updateToolTip = [transparency, names=toolNames.join(", ")] {
        const auto tip = transparency->text() + "\n" + names;
        if (transparency->toolTip()!=tip) transparency->setToolTip(tip);
    };
    updateToolTip();
    connect(transparency,&QAction::changed,transparency,updateToolTip);
    toggle("barOpacity", uiText("按实体的 rendermode 和 renderamt 显示透明度"), {}, entityOpacity,
           "editor/bar/opacity", repaint);
    auto* links = toggle("barLinks", uiText("显示实体目标连线"), {}, drawLinks, "editor/bar/links", [this] {
        rebuildTargetLinks();
        if (drawLinks) selectTargetLinks();
        updateViews();
    });
    links->setToolTip(uiText("显示实体目标连线") + "\n" +
        uiText("金色指向目标，蓝色来自上游，绿色双箭头表示互相触发。选中无关联的对象时显示全图绿线。"));
    toggle("barSoundRange", uiText("音域预览（选中声源时显示）"), {}, showSoundRange, "editor/bar/soundRange", repaint);
    toggle("barModels", uiText("二维视图显示模型"), {}, gridModels, "editor/grid/models", repaint);
    toggle("barSky", uiText("在 SKY 表面预览动态天空"), {}, dynamicSky, "editor/bar/sky", rendering);
    toggle("barAnimation", uiText("播放动画纹理和实体透明度特效"), {}, textureAnimation,
           "editor/render/animateTextures", rendering);
    for (auto entry :
         {std::pair{NoDrawGroup, "ND"}, {HintGroup, "HI"}, {ClipGroup, "CL"}, {TriggerGroup, "TR"}})
        add(findChild<QAction*>("displayGroup" + QString::number(entry.first)), entry.second);
    updateBrushActions();
}
} // namespace gams
