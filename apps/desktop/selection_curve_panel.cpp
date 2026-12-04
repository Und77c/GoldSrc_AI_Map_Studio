#include "map_editor.h"
#include "entity_studio.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <numeric>
#include <map>

namespace gams {
namespace {
QByteArray sourceHash(const MapDraft& draft, QPair<int,int> key) {
    const int row = draft.rowOfEntity(key.first);
    if (row < 0) return {};
    const auto& entity = draft.document().entities()[row];
    if (key.second < 0 || key.second >= entity.brushes.size()) return {};
    return QCryptographicHash::hash(draft.document().view(entity.brushes[key.second].span), QCryptographicHash::Sha256);
}
// Legacy brushes have no terrain tag. Find the two connected pieces of the selection using
// MAP groups and shared corners. The preview lets the user reverse the suggested roles.
bool separateSeamGroups(const BrushScene& scene, const BrushKeys& selection, BrushKeys& road,
                        BrushKeys& cliff) {
    QList<const SceneBrush*> picked;
    for (const auto& brush : scene.brushes)
        if (selection.contains({brush.entity, brush.index}))
            picked.append(&brush);
    if (picked.size() < 2 || picked.size() != selection.size())
        return false;
    QList<int> parent(picked.size());
    std::iota(parent.begin(), parent.end(), 0);
    auto root = [&](int i) {
        while (i != parent[i]) {
            parent[i] = parent[parent[i]];
            i = parent[i];
        }
        return i;
    };
    QHash<QUuid, int> groups;
    std::map<std::array<int, 3>, int> corners;
    for (int i = 0; i < picked.size(); ++i) {
        const auto& brush = *picked[i];
        if (!brush.group.isNull()) {
            if (groups.contains(brush.group))
                parent[root(i)] = root(groups.value(brush.group));
            else
                groups.insert(brush.group, i);
        }
        for (auto v : brushCorners(brush)) {
            const std::array key{qRound(v.x() * 64), qRound(v.y() * 64), qRound(v.z() * 64)};
            const auto [it, inserted] = corners.emplace(key, i);
            if (!inserted)
                parent[root(i)] = root(it->second);
        }
    }
    QMap<int, BrushKeys> parts;
    QMap<int, double> thickness;
    for (int i = 0; i < picked.size(); ++i) {
        const auto& b = *picked[i];
        int part = root(i);
        parts[part].insert({b.entity, b.index});
        thickness[part] += b.high.z() - b.low.z();
    }
    if (parts.size() != 2)
        return false;
    auto a = parts.cbegin(), b = std::next(a);
    if (thickness[a.key()] / a.value().size() > thickness[b.key()] / b.value().size())
        std::swap(a, b);
    road = a.value();
    cliff = b.value();
    return true;
}
} // namespace
void MapEditor::createCurveControls(QVBoxLayout* props) {
    seamButton = new QPushButton(uiText("自动接缝"));
    seamButton->setObjectName("autoRoadSeam");
    seamButton->setToolTip(uiText("同时选中道路和岩壁。旧地图可先选道路，再选岩壁。"));
    props->addWidget(seamButton);
    seamButton->hide();
    cancelSeamButton = new QPushButton(uiText("取消道路选择"));
    cancelSeamButton->setObjectName("cancelRoadSeam");
    props->addWidget(cancelSeamButton);
    cancelSeamButton->hide();
    connect(seamButton,&QPushButton::clicked,this,&MapEditor::startRoadSeam);
    connect(cancelSeamButton,&QPushButton::clicked,this,[this] {
        seamRoad.clear();
        updateBrushActions();
        setHandleMode(handleMode);
    });
    pointLinkButton = new QPushButton(uiText("点对点连接"));
    pointLinkButton->setObjectName("pointLinkButton");
    pointLinkButton->setCheckable(true);
    pointLinkButton->installEventFilter(this);
    props->addWidget(pointLinkButton);
    pointLinkButton->hide();
    pointLinkHelp = new QLabel;
    pointLinkHelp->setWordWrap(true);
    props->addWidget(pointLinkHelp);
    pointLinkHelp->hide();
    connect(pointLinkButton, &QPushButton::toggled, this, [this](bool picking) {
        pointLinkSource.reset();
        pointLinkHover.reset();
        pointLinkHelp->setText(uiText("点选要移动的顶点（在选区内）。Esc 取消。"));
        pointLinkHelp->setVisible(picking);
        updateViews();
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
    seamButton->setVisible(canLink);
    seamButton->setText(seamRoad.isEmpty() ? uiText("自动接缝") : uiText("预览岩壁接缝"));
    cancelSeamButton->setVisible(editing && !seamRoad.isEmpty());
    if (!canLink) pointLinkButton->setChecked(false);
    pointLinkButton->setVisible(canLink);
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
void MapEditor::startRoadSeam() {
    auto* draft = studio.activeDraft();
    if (!draft || solids.isEmpty())
        return;
    pointLinkButton->setChecked(false);
    BrushKeys roads = seamRoad, cliffs;
    bool inferred = false;
    if (roads.isEmpty()) {
        for (const auto& key : solids) {
            const int row = draft->rowOfEntity(key.first);
            if (row < 0 || key.second < 0 || key.second >= draft->document().entities()[row].brushes.size())
                return;
            const auto raw = draft->document().view(draft->document().entities()[row].brushes[key.second].span);
            const bool terrain =
                raw.contains("// GAMS-SEAM-CLIFF") || raw.contains("// GAMS-EXTENDED-TERRAIN") ||
                raw.contains("// GAMS-PRIMITIVE cliff") || raw.contains("// GAMS-PRIMITIVE mountain") ||
                raw.contains("// GAMS-PRIMITIVE freehand-cliff") ||
                raw.contains("// GAMS-PRIMITIVE freehand-mountain");
            (terrain ? cliffs : roads).insert(key);
        }
        if (cliffs.isEmpty())
            inferred = separateSeamGroups(scene, solids, roads, cliffs);
        if (cliffs.isEmpty() || roads.isEmpty()) {
            seamRoad = solids;
            updateBrushActions();
            hint->setText(
                uiText("若刚才只选了道路，现在选岩壁；若已选了两侧，现在单独选道路。再点「预览岩壁接缝」。"));
            return;
        }
    } else {
        if (solids != roads && (solids - roads).isEmpty()) {
            cliffs = roads - solids;
            roads = solids;
        } else {
            cliffs = solids - roads;
        }
    }
    if (roads.isEmpty() || cliffs.isEmpty()) {
        hint->setText(uiText("请分别选择道路和岩壁。"));
        return;
    }
    QDialog dialog(this);
    dialog.setObjectName("roadSeamPreview");
    dialog.setWindowTitle(uiText("自动接缝"));
    QVBoxLayout layout(&dialog);
    auto* summary = new QLabel;
    summary->setWordWrap(true);
    layout.addWidget(summary);
    auto* swap = new QPushButton(uiText("交换道路与岩壁"));
    swap->setObjectName("swapRoadSeam");
    layout.addWidget(swap);
    swap->setVisible(inferred);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(uiText("确认接缝"));
    layout.addWidget(buttons);
    const auto documentId = draft->documentId();
    const auto sourceRevision = draft->revision();
    auto preview = [&] {
        auto* current = studio.activeDraft();
        if (!current || current->documentId() != documentId || current->revision() != sourceRevision) {
            dialog.reject();
            return false;
        }
        const auto plan = BrushReshape::fitCliffToRoad(*current, scene, roads, cliffs, textureMoveLock);
        showShape(plan);
        summary->setText(plan ? uiText("固定 %1 块道路，贴合 %2 块岩壁。确认后可一次撤销。")
                                    .arg(roads.size())
                                    .arg(cliffs.size())
                              : plan.error().message);
        hint->setText(summary->text());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(bool(plan));
        return bool(plan);
    };
    connect(swap, &QPushButton::clicked, &dialog, [&] {
        roads.swap(cliffs);
        preview();
    });
    if (!preview() && !inferred)
        return;
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted)
        commitShape();
    else {
        clearShape();
        setHandleMode(handleMode);
    }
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
