#include "map_editor.h"
#include "assistant_questions.h"
#include "carve_review.h"
#include "entity_studio.h"
#include "services/compiler/map_diagnostics.h"
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
constexpr int maxSolids = 2048;
QString ownerName(const MapDraft& draft, int owner) {
    return QString("%1（实体 %2）").arg(draft.firstValue(owner,"classname").left(64))
                                  .arg(draft.rowOfEntity(owner));
}

TutorialAnswer inspectSelection(const MapDraft& draft, BrushKeys keys, int owner) {
    TutorialAnswer answer;
    const auto& entities = draft.document().entities();
    if (keys.isEmpty()) {
        const int row = draft.rowOfEntity(owner);
        if (row<0 || draft.firstValue(owner,"classname")=="worldspawn") {
            answer.guidance = "请先用选择工具点中固体或实体。如果是画线时报错，保留出错的笔画再问我。";
            return answer;
        }
        const auto count = entities[row].brushes.size();
        if (!count) {
            QuestionContext context;
            context.draft = &draft;
            context.selected = owner;
            answer = diagnoseFaults(context,false);
            answer.facts.prepend(ownerName(draft,owner)+" 没有绑定固体，无法沿笔画续建。\n");
            answer.guidance += "\n要续建，请选择世界固体或带固体的实体。";
            return answer;
        }
        for (int i=0;i<count && i<=maxSolids;++i) keys.insert({owner,i});
    }
    if (keys.size()>maxSolids) {
        answer.guidance = "请缩小选区，每次最多检查 2048 个固体。";
        return answer;
    }
    auto ordered = keys.values();
    std::sort(ordered.begin(),ordered.end());
    QStringList examples;
    QSet<int> owners;
    int issues=0, checked=0;
    int faceBudget=16384;
    for (const auto key : ordered) {
        const int row = draft.rowOfEntity(key.first);
        if (row<0 || key.second<0 || key.second>=entities[row].brushes.size()) {
            answer.guidance = "选区已变化，请重新选择后检查。";
            return answer;
        }
        owners.insert(key.first);
        const auto& brush = entities[row].brushes[key.second];
        if (brush.faces.size()>128 || brush.faces.size()>faceBudget) continue;
        faceBudget -= int(brush.faces.size());
        ++checked;
        const auto findings = checkBrushInput(brush,row,key.second);
        SceneBrush mesh{};
        if (SceneBrush::mesh(draft.document(),brush,mesh)) {
            const auto warning = measureCarve(mesh).warning();
            if (!warning.isEmpty()) {
                ++issues;
                if (examples.size()<3)
                    examples << QString("%1 · 固体 %2　%3 请核对切口或调整刀具位置。")
                                .arg(ownerName(draft,key.first)).arg(key.second).arg(warning);
            }
        }
        for (const auto& item : findings) {
            ++issues;
            if (examples.size()>=3) continue;
            QString advice = item.suggestion;
            if (item.rule_id=="map.duplicate_plane" || item.rule_id=="map.opposite_plane")
                advice = "核对这两个面，移除多余的面或修正朝向。";
            if (item.rule_id=="map.invalid_texture_axes")
                advice = "打开表面属性，检查 U、V 轴是否在面上有两个独立方向。";
            examples << QString("%1 · 固体 %2　%3 %4").arg(ownerName(draft,key.first)).arg(key.second)
                        .arg(item.description,advice);
        }
    }
    const QString scope = owners.size()==1 ? ownerName(draft,*owners.cbegin()) :
                          QString("跨 %1 个实体").arg(owners.size());
    answer.facts = QString("%1，检查了 %2 个固体。").arg(scope).arg(checked);
    if (issues) answer.facts += QString("发现 %1 个问题或警告。\n").arg(issues)+examples.join("\n");
    else if (checked) answer.facts += "已检查的笔刷未发现面、贴图轴或体积异常。";
    if (checked<keys.size())
        answer.facts += QString("\n有 %1 个固体超出面数限制，未检查。").arg(keys.size()-checked);
    if (owners.size()>1)
        answer.guidance = "续建不能跨实体。按 Ctrl+Q 清空选择，只选同一实体的固体再画。";
    else if (!issues && checked==keys.size())
        answer.guidance = "要沿笔画续建，在顶视图从竖直外侧端面向外拖。出错时保留线条，输入「检查笔画错误」。";
    else answer.guidance = "请按编号核对原固体。本次检查没有改动地图。";
    return answer;
}
} // namespace

TutorialAnswer MapEditor::checkDrawing(bool repair) {
    TutorialAnswer answer;
    const auto* draft = studio.activeDraft();
    if (!draft || draft->documentId()!=document || draft->revision()!=revision || walkingPosition()) {
        answer.guidance = "请退出漫游，等地图刷新完成后重新检查。";
        return answer;
    }
    if (!regionPoints.isEmpty() && (!solids.isEmpty() || regionPoints.size()>1)) {
        answer.guidance = "选区含点实体。请单选实体检查，或只选择需要续建的固体。";
        return answer;
    }
    if (!stroke) {
        answer = inspectSelection(*draft,solids,regionPoints.isEmpty() ? selectedEntity() : *regionPoints.cbegin());
        if (repair) answer.guidance.prepend("没有待修正的笔画预览，地图未改动。\n");
        return answer;
    }
    if (!strokeFinished || strokePreviewTimer.isActive() || strokeValidation || deferStrokeHistory) {
        answer.guidance = "请先松开鼠标，等笔画预览完成后再检查。";
        return answer;
    }
    if (!strokeEdges.isEmpty()) {
        answer.facts = "当前笔画已有可用预览，不需要修正。";
        answer.guidance = "回到绘图视图，按 Enter 生成，或按 Esc 取消。";
        return answer;
    }

    auto candidate = *stroke;
    QString change;
    if (extensionSelected()) {
        const int owner = selectedEntity();
        if (solids.isEmpty() || owner<0) {
            answer.guidance = "沿笔画续建需要同一实体的固体。请按 Esc 取消笔画，重新选择后再画。";
            return answer;
        }
        answer.facts = QString("%1，选中 %2 个固体。").arg(ownerName(*draft,owner)).arg(solids.size());
        if (candidate.closed) {
            answer.guidance = "续建不能画闭环。按 Esc 取消，从端面向外画，收笔时避开起点。";
            return answer;
        }
        if (solids.size()>maxSolids || candidate.points.size()>512) {
            answer.guidance = "选区或笔画过大，请缩小选区或分段续建。";
            return answer;
        }
        const auto validate = [&](const FreehandStroke& attempt) {
            return extendAlongStroke(*draft,scene,solids,attempt.points,extensionPickDistance,
                                     supportsSolidHint && supportsSolidHint(),material->text().trimmed());
        };
        const auto original = validate(candidate);
        if (original) {
            answer.guidance = "当前路径可生成，请拖动控制点刷新预览。";
            return answer;
        }
        answer.facts += original.error().message;
        // Only try the same open path. Never invent an endpoint or cut through a bend.
        auto& path = candidate.points;
        const auto n = path.size();
        path.erase(std::unique(path.begin(),path.end()),path.end());
        if (n!=path.size()) change = "合并相邻重合点";
        if (change.isEmpty() || !validate(candidate)) {
            std::reverse(path.begin(),path.end());
            if (!validate(candidate)) {
                answer.guidance = "未找到可靠的自动修正。拖动控制点调整起笔或弯角，避免折返和相交。";
                return answer;
            }
            if (!change.isEmpty()) change += "，再";
            change += "反向续建，让靠近端面的一头作为起点";
        }
    } else {
        const auto original = freehandGeometry(candidate);
        if (original) {
            answer.guidance = "请拖动控制点刷新预览。";
            return answer;
        }
        answer.facts = original.error().message;
        if (strokeWidth->isEnabled()) {
            for (double factor : {.75,.5,.25}) {
                candidate.width = std::max(strokeWidth->minimum(),std::floor(stroke->width*factor));
                if (candidate.width>=stroke->width || !freehandGeometry(candidate)) continue;
                change = QString("将线宽从 %1 调到 %2，保留原控制点").arg(stroke->width).arg(candidate.width);
                break;
            }
        }
        if (change.isEmpty()) {
            answer.guidance = "未找到可靠的自动修正。请按上面的提示拖动控制点，或按 Esc 取消后重画。";
            return answer;
        }
    }
    if (!repair) {
        answer.guidance = "可尝试"+change+"。输入「修复笔画」只更新预览，地图保持不变。";
        return answer;
    }
    const auto before = *stroke;
    const auto applyPreview = [&](const FreehandStroke& value) {
        stroke = value;
        if (!extensionSelected()) {
            const QSignalBlocker block(strokeWidth);
            strokeWidth->setValue(value.width);
        }
        refreshStroke();
    };
    selectedStrokePoint = -1;
    applyPreview(candidate);
    if (strokeEdges.isEmpty()) {
        applyPreview(before);
        answer.guidance = "重新生成预览失败，已恢复原笔画。";
        return answer;
    }
    answer.guidance = "已修正预览，"+change+"。地图还没有改动。回到绘图视图按 Enter 生成，或按 Esc 取消。";
    return answer;
}
} // namespace gams
