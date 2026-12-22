#include "map_editor.h"
#include "entity_studio.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include <QComboBox>
#include <QCryptographicHash>
#include <QFormLayout>
#include <QLabel>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
namespace {
QByteArray sourceHash(const MapDraft& draft, QPair<int,int> key) {
    const int row = draft.rowOfEntity(key.first);
    if (row < 0) return {};
    const auto& entity = draft.document().entities()[row];
    if (key.second < 0 || key.second >= entity.brushes.size()) return {};
    return QCryptographicHash::hash(draft.document().view(entity.brushes[key.second].span), QCryptographicHash::Sha256);
}
// Ctrl-click or Ctrl-marquee supplies explicit roles. A single marquee has no pick order.
bool oneDockBatch(const BrushScene& scene, const BrushKeys& keys) {
    std::optional<QUuid> group;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (group && *group != b.group)
            return false;
        group = b.group;
    }
    return group.has_value();
}
QList<BrushKeys> dockObjects(const BrushScene& scene, const BrushKeys& keys) {
    QList<BrushKeys> objects;
    QHash<QUuid, qsizetype> groups;
    for (const auto& b : scene.brushes) {
        const auto key = qMakePair(b.entity, b.index);
        if (!keys.contains(key))
            continue;
        if (!b.group.isNull() && groups.contains(b.group)) {
            objects[groups.value(b.group)].insert(key);
        } else {
            if (!b.group.isNull())
                groups.insert(b.group, objects.size());
            objects.append(BrushKeys{key});
            if (objects.size() > 2)
                break;
        }
    }
    return objects;
}
} // namespace
void MapEditor::createCurveControls(QVBoxLayout* props) {
    vertexDockButton = new QPushButton(uiText("顶点对接"));
    vertexDockButton->setObjectName("vertexDockButton");
    vertexDockButton->setToolTip(uiText("先选要变形的组合，再按住 Ctrl 加选固定的组合。"));
    props->addWidget(vertexDockButton);
    connect(vertexDockButton, &QPushButton::clicked, this, [this] {
        auto* draft = studio.activeDraft();
        if (!draft || solids.isEmpty())
            return;
        pointLinkButton->setChecked(false);
        QList<BrushKeys> pair = selectionBatches;
        if (pair.size() != 2 || !oneDockBatch(scene, pair.first()) || !oneDockBatch(scene, pair.last())) {
            pair = dockObjects(scene, solids);
            if (pair.size() != 2) {
                hint->setText(vertexDockButton->toolTip());
                return;
            }
            const auto selected = solids;
            const auto id = draft->documentId();
            const auto revision = draft->revision();
            QDialog direction(this);
            direction.setObjectName("vertexDockDirection");
            direction.setWindowTitle(uiText("选择要变形的组合（另一组固定）"));
            QVBoxLayout layout(&direction);
            int movingSide = -1;
            for (int side = 0; side < pair.size(); ++side) {
                const auto& group = pair.at(side);
                const auto key = *std::min_element(group.cbegin(), group.cend());
                const auto b = std::find_if(scene.brushes.cbegin(), scene.brushes.cend(), [&](const auto& brush) {
                    return brush.entity == key.first && brush.index == key.second;
                });
                auto* option = new QPushButton(uiText("%1 · %2 个固体 · Entity %3, Brush %4")
                    .arg(b->faces.first().texture).arg(group.size()).arg(key.first).arg(key.second));
                option->setObjectName(QStringLiteral("dockMoveGroup%1").arg(side));
                layout.addWidget(option);
                connect(option, &QPushButton::clicked, &direction, [&, side] {
                    movingSide = side;
                    direction.accept();
                });
            }
            auto* cancel = new QDialogButtonBox(QDialogButtonBox::Cancel);
            layout.addWidget(cancel);
            connect(cancel, &QDialogButtonBox::rejected, &direction, &QDialog::reject);
            if (direction.exec() != QDialog::Accepted || movingSide < 0) return;
            draft = studio.activeDraft();
            if (!draft || draft->documentId() != id || draft->revision() != revision || solids != selected) return;
            if (movingSide == 1)
                pair.swapItemsAt(0, 1);
        }
        const auto profiles = BrushReshape::dockCandidates(*draft, scene, pair.first(), pair.last(),
                                                           viewportHiddenGroups());
        if (!profiles) {
            hint->setText(profiles.error().message);
            return;
        }
        std::optional<qsizetype> candidate;
        if (profiles.value().size() > 1) {
            const auto id = draft->documentId();
            const auto revision = draft->revision();
            const auto selected = solids;
            QDialog dialog(this);
            dialog.setObjectName("vertexDockCandidates");
            dialog.setWindowTitle(uiText("选择对接边"));
            QVBoxLayout layout(&dialog);
            auto* guide = new QLabel(uiText("选择一段查看预览。黄色虚线是要移动的边，青色实线是目标边。"));
            guide->setWordWrap(true);
            layout.addWidget(guide);
            auto* list = new QListWidget;
            list->setObjectName("vertexDockCandidateList");
            layout.addWidget(list);
            auto position = [](QVector3D p) {
                return QStringLiteral("(%1, %2, %3)").arg(p.x(),0,'f',1).arg(p.y(),0,'f',1).arg(p.z(),0,'f',1);
            };
            for (const auto& profile : profiles.value()) {
                const auto& first = profile.stations.first();
                const auto& last = profile.stations.last();
                auto* item = new QListWidgetItem(uiText("目标下沿 %1 → %2")
                    .arg(position(first.targetBottom), position(last.targetBottom)), list);
                item->setData(Qt::UserRole, QVariant::fromValue(first.targetBottom));
            }
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            layout.addWidget(buttons);
            auto* apply = buttons->button(QDialogButtonBox::Ok);
            apply->setText(uiText("应用对接"));
            apply->setEnabled(false);
            apply->setAutoDefault(false);
            buttons->button(QDialogButtonBox::Cancel)->setFocus();
            dockPreviewCandidates = profiles.value();
            dockPreviewIndex = -1;
            connect(list, &QListWidget::currentRowChanged, &dialog, [&](int index) {
                dockPreviewIndex = index;
                apply->setEnabled(index >= 0);
                updateViews();
            });
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
            dialog.resize(365, 240);
            dialog.move(mapToGlobal(QPoint(std::max(0, width() - dialog.width() - 12), 24)));
            updateViews();
            const bool accepted = dialog.exec() == QDialog::Accepted;
            const int row = list->currentRow();
            dockPreviewCandidates.clear();
            dockPreviewIndex = -1;
            updateViews();
            if (!accepted || row < 0) return;
            draft = studio.activeDraft();
            if (!draft || draft->documentId() != id || draft->revision() != revision || solids != selected) return;
            candidate = row;
        }
        const auto plan = BrushReshape::dockVertexRow(*draft, scene, pair.first(), pair.last(),
                                                      viewportHiddenGroups(), vertexUvLock, candidate,
                                                      supportsSolidHint && supportsSolidHint());
        showShape(plan);
        if (plan)
            commitShape();
    });
    pointLinkButton = new QPushButton(uiText("顶点对齐移动"));
    pointLinkButton->setObjectName("pointLinkButton");
    pointLinkButton->setCheckable(true);
    pointLinkButton->installEventFilter(this);
    const int beforeSelection = props->indexOf(selection);
    props->insertWidget(beforeSelection,pointLinkButton);
    pointLinkButton->hide();
    pointLinkDescription = new QLabel(uiText("选两个角点，让整组选中的物体一起移动到对齐的位置。"));
    pointLinkDescription->setWordWrap(true);
    pointLinkButton->setToolTip(pointLinkDescription->text());
    props->insertWidget(beforeSelection+1,pointLinkDescription);
    pointLinkDescription->hide();
    connect(pointLinkButton, &QPushButton::toggled, this, [this](bool picking) {
        pointLinkSource.reset();
        pointLinkHover.reset();
        if (picking) updatePointLinkHelp();
        else pointLinkPractice = false;
        updateViews(true);
    });
    curveButton = new QPushButton;
    curveButton->setObjectName("selectedCurveButton");
    props->addWidget(curveButton);
    curveButton->hide();
    curveControls = new QWidget;
    auto* form = new QFormLayout(curveControls);
    form->setContentsMargins(0,0,0,0);
    curveRoute = new QComboBox;
    curveRoute->setObjectName("selectedCurveRoute");
    curveRoute->addItem(uiText("就近直连"),int(CurveRoute::Direct));
    curveRoute->addItem(uiText("S 弯"),int(CurveRoute::SBend));
    curveRoute->addItem(uiText("圆弧绕接"),int(CurveRoute::Arc));
    form->addRow(uiText("连接走向"),curveRoute);
    curveSwing = new QSpinBox;
    curveSwing->setObjectName("selectedCurveSwing");
    curveSwing->setRange(-1,32768);
    curveSwing->setSpecialValueText(uiText("自动"));
    form->addRow(uiText("S 弯幅度（地图单位）"),curveSwing);
    curveDirection = new QComboBox;
    curveDirection->setObjectName("selectedCurveDirection");
    curveDirection->addItem(uiText("左转"),false);
    curveDirection->addItem(uiText("右转"),true);
    form->addRow(uiText("转弯方向"),curveDirection);
    curveRadius = new QSpinBox;
    curveRadius->setObjectName("selectedCurveRadius");
    curveRadius->setRange(1,32768);
    curveRadiusLabel = new QLabel(uiText("内半径（地图单位）"));
    form->addRow(curveRadiusLabel,curveRadius);
    curveSegments = new QSpinBox;
    curveSegments->setObjectName("selectedCurveSegments");
    curveSegments->setRange(3,128);
    form->addRow(uiText("弯道分段数"),curveSegments);
    props->addWidget(curveControls);
    curveControls->hide();
    curveStatus = new QLabel;
    curveStatus->setWordWrap(true);
    curveStatus->setObjectName("selectedCurveStatus");
    props->addWidget(curveStatus);
    curveStatus->hide();
    confirmCurvesButton = new QPushButton(uiText("确认生成全部预览"));
    confirmCurvesButton->setObjectName("confirmSelectionCurves");
    props->addWidget(confirmCurvesButton);
    confirmCurvesButton->hide();
    connect(confirmCurvesButton,&QPushButton::clicked,this,[this] {
        auto* draft = studio.activeDraft();
        if (!draft || curves.isEmpty()) return;
        const auto bytes = pendingCurveBrushes();
        if (!bytes) { curveStatus->setText(bytes.error().message); return; }
        for (int row = 0; row < draft->document().entities().size(); ++row) {
            const auto owner = draft->entityIdAt(row);
            if (draft->firstValue(owner, "classname") != "worldspawn") continue;
            const int first = int(draft->document().entities()[row].brushes.size());
            int count = 0;
            for (const auto& curve : curves) count += curve.route == CurveRoute::Direct ? 1 : curve.segments;
            const auto result = draft->appendGeneratedBrushes(draft->documentId(), draft->revision(), owner, bytes.value(), count);
            if (!result) { curveStatus->setText(result.error().message); return; }
            curves.clear();
            curveControlsFor.clear();
            studio.refreshDraft();
            BrushKeys generated;
            for (int i = 0; i < count; ++i) generated.insert({owner, first+i});
            setSelection(std::move(generated));
            updateViews();
            return;
        }
        curveStatus->setText(uiText("地图缺少 worldspawn。"));
    });
    clearCurvesButton = new QPushButton(uiText("清除全部弯道预览"));
    clearCurvesButton->setObjectName("clearSelectionCurves");
    props->addWidget(clearCurvesButton);
    clearCurvesButton->hide();
    connect(clearCurvesButton,&QPushButton::clicked,this,[this] {
        curves.clear();
        curveControlsFor.clear();
        curveStatus->clear();
        updateBrushActions();
        updateViews();
    });
    connect(curveButton,&QPushButton::clicked,this,[this] {
        if (curveControlsFor != solids) {
            const QSignalBlocker r(curveRadius), s(curveSegments), d(curveDirection);
            const QSignalBlocker route(curveRoute), swing(curveSwing);
            curveRoute->setCurrentIndex(curveRoute->findData(int(CurveRoute::SBend)));
            curveSwing->setValue(-1);
            curveRadius->setValue(128);
            curveSegments->setValue(8);
            curveDirection->setCurrentIndex(solids.size()==2 ? 1 : 0);
        }
        curveControlsFor = solids;
        previewSelectionCurve();
    });
    connect(curveRoute,&QComboBox::currentIndexChanged,this,&MapEditor::previewSelectionCurve);
    connect(curveSwing,&QSpinBox::valueChanged,this,&MapEditor::previewSelectionCurve);
    connect(curveSegments,&QSpinBox::valueChanged,this,&MapEditor::previewSelectionCurve);
    connect(curveRadius,&QSpinBox::valueChanged,this,&MapEditor::previewSelectionCurve);
    connect(curveDirection,&QComboBox::currentIndexChanged,this,&MapEditor::previewSelectionCurve);
}
void MapEditor::syncCurveControls(bool editing) {
    const bool canLink = editing && !solids.isEmpty();
    if (!canLink) pointLinkButton->setChecked(false);
    pointLinkButton->setVisible(canLink);
    pointLinkDescription->setVisible(canLink);
    const bool eligible = editing && (solids.size()==1 || solids.size()==2);
    if (solids != curveControlsFor) {
        curveControlsFor.clear();
        curveStatus->clear();
        for (const auto& curve : curves) {
            if (curve.sources.size()!=solids.size() || !std::all_of(solids.begin(),solids.end(),
                [&](const auto& key){return curve.sources.contains(key);})) continue;
            const QSignalBlocker r(curveRadius), s(curveSegments), d(curveDirection);
            const QSignalBlocker route(curveRoute), swing(curveSwing);
            curveRoute->setCurrentIndex(curveRoute->findData(int(curve.route)));
            curveSwing->setValue(curve.swing);
            curveRadius->setValue(curve.radius);
            curveSegments->setValue(curve.segments);
            curveDirection->setCurrentIndex(curve.right ? 1 : 0);
            curveControlsFor = solids;
            break;
        }
    }
    curveButton->setVisible(eligible);
    curveButton->setText(solids.size()==2 ? uiText("弯道连接") : uiText("生成 360° 环形"));
    curveControls->setVisible(eligible && !curveControlsFor.isEmpty());
    auto* form = static_cast<QFormLayout*>(curveControls->layout());
    const bool pair = solids.size()==2;
    const auto route = CurveRoute(curveRoute->currentData().toInt());
    form->setRowVisible(curveRoute,pair);
    form->setRowVisible(curveSwing,pair && route==CurveRoute::SBend);
    form->setRowVisible(curveRadius,!pair);
    form->setRowVisible(curveDirection,!pair || route!=CurveRoute::Direct);
    form->setRowVisible(curveSegments,!pair || route!=CurveRoute::Direct);
    clearCurvesButton->setVisible(!curves.isEmpty());
    confirmCurvesButton->setVisible(!curves.isEmpty());
    confirmCurvesButton->setEnabled(editing && !curves.isEmpty());
    if (curveStatus->text().isEmpty() && !curves.isEmpty())
        curveStatus->setText(uiText("待确认的弯道：%1").arg(curves.size()));
    curveStatus->setVisible(!curveStatus->text().isEmpty());
}
void MapEditor::previewSelectionCurve() {
    auto* draft=studio.activeDraft();
    if (!draft || curveControlsFor.isEmpty() || curveControlsFor!=solids) return;
    QList<const SceneBrush*> picked;
    QMap<QPair<int,int>,QByteArray> sources;
    // Scene order is stable when a selection is rebuilt or the document refreshed.
    for (const auto& solid : scene.brushes) {
        const auto key=qMakePair(solid.entity,solid.index);
        if (!solids.contains(key)) continue;
        picked.append(&solid);
        sources.insert(key,sourceHash(*draft,key));
    }
    if (picked.size()!=solids.size() || picked.size()>2) return;
    const int radius=curveRadius->value(), segments=curveSegments->value();
    const bool right=curveDirection->currentData().toBool();
    const auto route = picked.size()==2 ? CurveRoute(curveRoute->currentData().toInt()) : CurveRoute::Arc;
    const int swing = curveSwing->value();
    auto result=makeSelectionCurve(*draft,*picked.first(),picked.value(1,nullptr),radius,segments,right,route,swing);
    curves.removeIf([&](const CurvePreview& old){ return old.sources==sources; });
    if (result) {
        if (route==CurveRoute::SBend && swing<0) {
            const QSignalBlocker block(curveSwing);
            curveSwing->setValue(result.value().swing);
        }
        curves.append({sources,result.value(),radius,segments,right,route,curveSwing->value()});
        curveStatus->setText(uiText("待确认的弯道：%1").arg(curves.size()));
    } else {
        curveStatus->setText(result.error().message);
    }
    updateBrushActions();
    updateViews();
}
void MapEditor::pruneCurves(const MapDraft& draft) {
    curves.removeIf([&](const CurvePreview& curve) {
        for (auto it=curve.sources.cbegin();it!=curve.sources.cend();++it)
            if (sourceHash(draft,it.key())!=it.value()) return true;
        return false;
    });
    curveStatus->clear();
    curveControlsFor.clear();
}
bool MapEditor::curveVisible(const CurvePreview& curve) const {
    for (const auto& key : curve.sources.keys()) {
        if (std::none_of(scene.brushes.cbegin(),scene.brushes.cend(),[&](const auto& b) {
            return b.entity==key.first && b.index==key.second && !(b.displayGroups & hiddenGroups);
        })) return false;
    }
    return true;
}
Result<QByteArray> MapEditor::pendingCurveBrushes() const {
    QByteArray fragment;
    const auto* draft = studio.activeDraft();
    if (!draft) return Error{"curve.stale", uiText("草稿已变化，请重新预览。"), "MAP"};
    for (const auto& curve : curves) {
        for (auto it=curve.sources.cbegin(); it!=curve.sources.cend(); ++it)
            if (sourceHash(*draft,it.key())!=it.value())
                return Error{"curve.stale",uiText("草稿已变化，请重新预览。"),"MAP"};
        if (fragment.size()+curve.geometry.brushes.size()+draft->document().originalBytes().size()+1>maxMapBytes)
            return Error{"curve.size",uiText("生成后超过 MAP 大小限制。"),"MAP"};
        fragment.append(curve.geometry.brushes);
    }
    return fragment;
}
}
