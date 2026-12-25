#include "carve_review.h"
#include "assistant_questions.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "services/compiler/map_diagnostics.h"
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
CarveMetrics measureCarve(const SceneBrush& piece, QList<int>* smallFaces) {
    CarveMetrics result;
    for (int index = 0; index < piece.faces.size(); ++index) {
        const auto& wall = piece.faces[index];
        float width = 0;
        for (const auto& face : piece.faces)
            for (auto p : face.vertices) {
                const float distance = QVector3D::dotProduct(wall.inward, p - wall.vertices.front());
                width = std::max(width, distance);
                // Ignore round-off at incident vertices. This measurement
                // only ranks partitions and never changes a source plane.
                if (distance > .001f)
                    result.clearance = std::min(result.clearance, distance);
            }
        result.depth = std::min(result.depth, width);
        QVector3D sum;
        const auto& v = wall.vertices;
        for (int k = 0; k < v.size(); ++k) {
            const auto length = (v[k] - v[(k + 1) % v.size()]).length();
            result.shortest = std::min(result.shortest, length);
            result.shortEdges += length < .5f;
        }
        for (int i = 2; i < v.size(); ++i)
            sum += QVector3D::crossProduct(v[i - 1] - v[0], v[i] - v[0]);
        const float area = sum.length() * .5f;
        if (smallFaces && area < .1f)
            smallFaces->prepend(index);
        result.maxArea = std::max(result.maxArea, area);
        result.minArea = std::min(result.minArea, area);
    }
    return result;
}

QString CarveMetrics::warning() const {
    QStringList flags;
    if (sliver()) flags << QString("极薄碎片，厚度 %1").arg(depth);
    else if (depth < .5f) flags << QString("薄片厚度 %1").arg(depth);
    if (shortest < .5f) flags << QString("短边 %1").arg(shortest);
    if (sliver() || minArea < .25f) flags << QString("最小面面积 %1").arg(minArea);
    return flags.join("，");
}

CarveReview::CarveReview(MapEditor& e) : QObject(&e), editor(e) {
    panel = new QFrame(e.questions->mainPage());
    panel->setObjectName("carveReviewPanel");
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(6,4,6,4);
    message = new QLabel;
    message->setObjectName("carveReviewMessage");
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    layout->addWidget(message);
    auto* buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto button = [&](const char* id,const char* title) {
        auto* b = new QPushButton(title);
        b->setObjectName(id);
        buttons->addWidget(b);
        return b;
    };
    next = button("carveNext","下一处");
    showPreview = button("carvePreview","预览修复");
    confirm = button("carveApply","应用修复");
    dismiss = button("carveDismiss","关闭");
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape),panel);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape,&QShortcut::activated,this,[this] { cancel(); });
    connect(next,&QPushButton::clicked,this,[this] { locate(index+1); });
    connect(showPreview,&QPushButton::clicked,this,[this] { preview(); });
    connect(confirm,&QPushButton::clicked,this,[this] { apply(); });
    connect(dismiss,&QPushButton::clicked,this,[this] {
        if (!cancel()) {
            panel->hide();
            if (!editor.problemTarget) editor.problemMarker.reset();
            editor.updateViews();
        }
    });
    static_cast<QVBoxLayout*>(e.questions->mainPage()->layout())->insertWidget(0,panel);
    reset();
}

bool CarveReview::current() const {
    const auto* d = editor.studio.activeDraft();
    return d && d->documentId()==document && d->revision()==version;
}

void CarveReview::reset() {
    document = {};
    plan.reset();
    issues.clear();
    count = index = 0;
    panel->hide();
}

void CarveReview::inspect(const QList<CarveOutput>& ranges) {
    reset();
    const auto* d = editor.studio.activeDraft();
    if (!d) return;
    document = d->documentId();
    version = d->revision();
    const auto& doc = d->document();
    qsizetype cursor = 0;
    QHash<qsizetype,QPair<int,int>> bounds;
    for (int row=0;row<doc.entities().size() && cursor<ranges.size();++row) {
        const int owner = d->entityIdAt(row);
        const auto& brushes = doc.entities()[row].brushes;
        for (int i=0;i<brushes.size();++i) {
            const auto& b = brushes[i];
            while (cursor<ranges.size() && b.span.begin>=ranges[cursor].end) ++cursor;
            if (cursor==ranges.size()) break;
            const auto& range = ranges[cursor];
            if (b.span.begin<range.begin || b.span.end>range.end) continue;
            if (!bounds.contains(range.begin)) bounds.insert(range.begin,{i,i});
            else bounds[range.begin].second = i;
            ++count;
            SceneBrush mesh{};
            QStringList reasons;
            bool urgent = false;
            if (SceneBrush::mesh(doc,b,mesh)) {
                const auto m = measureCarve(mesh);
                const auto warning = m.warning();
                urgent = m.sliver();
                if (!warning.isEmpty()) reasons << warning;
            } else {
                reasons << "无法生成完整网格";
                urgent = true;
            }
            const auto findings = checkBrushInput(b,row,i);
            if (!findings.isEmpty()) {
                urgent = true;
                reasons << findings.first().description;
            }
            if (reasons.isEmpty()) continue;
            issues.append({{owner,i},QString("%1 · 实体 %2 · 固体 %3\n%4")
                .arg(d->firstValue(owner,"classname").left(48)).arg(row).arg(i).arg(reasons.join("，")),range,urgent});
        }
    }
    if (issues.isEmpty()) return;
    for (auto& issue : issues) {
        const auto indices = bounds.value(issue.source.begin);
        issue.source.first = indices.first;
        issue.source.last = indices.second;
    }
    std::stable_partition(issues.begin(),issues.end(),[](const Issue& i){return i.urgent;});
    editor.showQuestions();
    locate(0);
}

void CarveReview::display(const QString& text) {
    message->setText(QString("雕刻检查 · 已查 %1 块 · 风险 %2/%3\n%4\n\n%5")
                     .arg(count).arg(index+1).arg(issues.size()).arg(issues[index].text,text));
    showPreview->setVisible(!plan);
    confirm->setVisible(plan.has_value());
    next->setVisible(!plan && issues.size()>1);
    dismiss->setText(plan ? "取消预览" : "关闭");
    panel->show();
}

void CarveReview::locate(int number) {
    if (!current() || issues.isEmpty() || editor.walkingPosition()) return;
    if (editor.tool->currentIndex()!=0 || editor.pendingPrimitiveAxis || editor.pendingCut) {
        display("请先结束当前操作，再用选择工具查看。");
        return;
    }
    plan.reset();
    index = number%issues.size();
    const auto key = issues[index].key;
    const auto found = std::find_if(editor.scene.brushes.cbegin(),editor.scene.brushes.cend(),
        [&](const auto& b){return b.entity==key.first && b.index==key.second;});
    if (found==editor.scene.brushes.cend() || (found->displayGroups & editor.viewportHiddenGroups())) {
        display("当前视图无法显示此块，请检查图层和显示选项。");
        editor.updateViews();
        return;
    }
    const auto low = found->low, high = found->high;
    editor.setSelection({key});
    focusPiece(low,high);
    display("已选中这块。请核对切口，也可以撤销后调整刀具。");
}

bool CarveReview::cancel() {
    if (!plan) return false;
    plan.reset();
    if (current()) display("已取消预览，固体保持不变。");
    else reset();
    editor.updateViews();
    return true;
}

static bool repairVisible(const CarveRepair& repair, const BrushScene& scene, int hidden) {
    for (const auto& piece : repair.pieces) {
        if (std::none_of(scene.brushes.cbegin(),scene.brushes.cend(),[&](const auto& b) {
            return b.entity==piece.entity && b.index==piece.index && !(b.displayGroups & hidden);
        })) return false;
    }
    return true;
}

void CarveReview::drawPreview() {
    if (!plan) return;
    if (!current()) { reset(); return; }
    if (editor.solids!=BrushKeys{issues[index].key} || editor.tool->currentIndex()!=0 ||
        editor.walkingPosition() || !editor.regionPoints.isEmpty() ||
        !repairVisible(*plan,editor.scene,editor.viewportHiddenGroups())) {
        plan.reset();
        display("选区或工具已变化，请重新预览。");
        return;
    }
    for (const auto& piece : plan->pieces)
        for (const auto& face : piece.faces)
            for (int i=0;i<face.vertices.size();++i)
                editor.visibleCurveEdges.append({face.vertices[i],face.vertices[(i+1)%face.vertices.size()]});
}

void CarveReview::preview(bool findPair) {
    if (!current() || issues.isEmpty() || plan || editor.walkingPosition()) return;
    const auto& issue = issues[index];
    if (editor.solids!=BrushKeys{issue.key} || !editor.regionPoints.isEmpty() ||
        editor.tool->currentIndex()!=0 || editor.pendingCut || !editor.curves.isEmpty()) {
        display("请重新检查本次雕刻，选中提示的固体后预览。");
        return;
    }
    const auto unsupported = [this,findPair] {
        display(!findPair && issues.size()>1 ? "此处没有可靠方案。输入「自动修复雕刻」可尝试其他碎片的内部接缝。"
                                             : "未找到可靠的自动修复。请撤销雕刻，调整刀具位置或减少分段。");
    };
    const auto& d = *editor.studio.activeDraft();
    const auto all = BrushScene::build(d);
    if (all.omitted) return unsupported();
    // A chat request can find a repairable joint even when the first
    // fragment is irreducible. Only the selected cut may change footprint.
    if (findPair && issues.size()>1) {
        const int limit = std::min(8,int(issues.size()));
        for (int offset=0;offset<limit;++offset) {
            const int target = (index+offset)%int(issues.size());
            const auto& other = issues[target];
            if (other.source.first==other.source.last) continue;
            const auto found = std::find_if(all.brushes.cbegin(),all.brushes.cend(),[&](const auto& b) {
                return other.key==qMakePair(b.entity,b.index);
            });
            if (found==all.brushes.cend()) continue;
            auto joint = other.source;
            joint.caps.clear(); // Do not shift an exterior face while searching other issues.
            auto pair = BrushReshape::repairCarveShape(d,all,*found,joint);
            if (!pair || !repairVisible(*pair,editor.scene,editor.viewportHiddenGroups())) continue;
            if (target!=index) locate(target);
            if (editor.solids!=BrushKeys{other.key}) return;
            plan = std::move(pair);
            display(plan->description);
            editor.updateViews();
            return;
        }
    }
    const auto it = std::find_if(all.brushes.cbegin(),all.brushes.cend(),[&](const auto& b){
        return b.entity==issue.key.first && b.index==issue.key.second;
    });
    if (it==all.brushes.cend() || !it->group.isNull()) return unsupported();
    const auto& b = *it;
    if (!issue.source.box || !b.axisAlignedBox || issue.source.first!=issue.source.last) {
        plan = BrushReshape::repairCarveShape(d,all,b,issue.source);
        if (plan) {
            display(plan->description);
            editor.updateViews();
            return;
        }
        if (!issue.source.box || !b.axisAlignedBox) return unsupported();
    }
    const auto span = b.high-b.low;
    int axis = -1;
    for (int k=0;k<3;++k) if (span[k]<.5f) {
        if (axis>=0) return unsupported();
        axis = k;
    }
    if (axis<0 || span[axis]<=0) return unsupported();
    const bool fixedLow = b.low[axis]==issue.source.low[axis];
    const bool fixedHigh = b.high[axis]==issue.source.high[axis];
    if (fixedLow==fixedHigh) return unsupported();
    auto low=b.low, high=b.high;
    if (fixedLow) high[axis]=low[axis]+1;
    else low[axis]=high[axis]-1;
    for (int k=0;k<3;++k)
        if (low[k]<issue.source.low[k] || high[k]>issue.source.high[k]) return unsupported();
    auto addedLow=low, addedHigh=high;
    if (fixedLow) addedLow[axis]=b.high[axis];
    else addedHigh[axis]=b.low[axis];
    const auto intersects = [&](QVector3D lo,QVector3D hi) {
        for (int k=0;k<3;++k)
            if (lo[k]>addedHigh[k] || hi[k]<addedLow[k]) return false;
        return true;
    };
    for (const auto& other : all.brushes)
        if (&other!=&b && intersects(other.low,other.high))
            return display("加厚范围可能碰到其他固体，已停止。请手动调整切口。");
    for (const auto& point : all.points)
        if (intersects(point.position,point.position))
            return display("加厚范围内有点实体，已停止。");
    const auto plane = fixedLow ? b.high[axis] : b.low[axis];
    QList<QVector3D> handles;
    for (auto v : brushCorners(b)) if (v[axis]==plane) handles.append(v);
    if (handles.size()!=4) return unsupported();
    const auto moved = BrushReshape::drag(d,b,handles,(high-b.high)+(low-b.low),true,false);
    if (!moved || moved.value().pieces().size()!=1) return unsupported();
    const auto& piece = moved.value().pieces().first();
    if (!piece.axisAlignedBox || piece.low!=low || piece.high!=high || !measureCarve(piece).warning().isEmpty())
        return unsupported();
    auto test = d.forkForBrushEdit();
    if (!moved.value().commit(*test)) return unsupported();
    const auto row = d.rowOfEntity(b.entity);
    const auto& result = test->document().entities()[row].brushes[b.index];
    if (!checkBrushInput(result,row,b.index).isEmpty()) return unsupported();
    plan = CarveRepair{std::move(test),moved.value().pieces(),
        QString("青色虚线显示加厚后的轮廓。沿 %1 轴从 %2 加厚到 1，切口缩小 %3 单位。应用后可按 Ctrl+Z 撤销。")
            .arg(QStringLiteral("XYZ").mid(axis,1)).arg(span[axis]).arg(1-span[axis])};
    display(plan->description);
    editor.updateViews();
}

void CarveReview::apply() {
    if (!plan || !current() || editor.walkingPosition() || editor.tool->currentIndex()!=0 ||
        editor.solids!=BrushKeys{issues[index].key} || !editor.regionPoints.isEmpty() || editor.pendingCut ||
        !editor.curves.isEmpty() || !repairVisible(*plan,editor.scene,editor.viewportHiddenGroups())) {
        cancel();
        return;
    }
    auto& d = *editor.studio.activeDraft();
    const auto fixed = issues[index].key;
    const auto result = d.commitBrushEdit(version,*plan->prepared);
    if (!result || !result.value()) {
        cancel();
        return;
    }
    // Each replacement keeps its index. A divider repair fixes both sides.
    auto remaining = issues;
    for (const auto& piece : plan->pieces)
        remaining.removeIf([&](const Issue& i){ return i.key==qMakePair(piece.entity,piece.index); });
    const int total = count;
    editor.studio.refreshDraft();
    count = total;
    document = d.documentId();
    version = d.revision();
    issues = std::move(remaining);
    if (!issues.isEmpty()) locate(0);
    else editor.setSelection({fixed});
    editor.hint->setText("已应用雕刻修复。按 Ctrl+Z 撤销本次修复。");
}

TutorialAnswer CarveReview::answer(const QString& request) {
    TutorialAnswer answer;
    if (!current()) {
        if (request.startsWith("自动") || request.startsWith("预览") || request.startsWith("取消") || request.startsWith("下一个"))
            answer.guidance = "没有可用的本次雕刻记录。请重新选择固体检查。";
        else answer = editor.checkDrawing(false);
        return answer;
    }
    answer.facts = QString("本次雕刻已检查 %1 个固体，%2 个需要复核。").arg(count).arg(issues.size());
    if (issues.isEmpty()) return answer;
    if (request=="取消雕刻修复") cancel();
    else if (request=="自动修复雕刻") preview(true);
    else if (request=="预览雕刻修复") preview();
    else if (!plan) locate(request=="下一个雕刻问题" ? index+1 : index);
    answer.guidance = message->text();
    return answer;
}
} // namespace gams
