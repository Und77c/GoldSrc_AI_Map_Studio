#include "interior_texture.h"
#include "assistant_questions.h"
#include "carve_review.h"
#include "entity_studio.h"
#include "map_editor.h"
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
using Polygon = QList<QVector3D>;
constexpr float tolerance = .001f;

// Remove a convex neighbor's footprint from every remaining patch. Each
// plane peels off a disjoint outside strip. A gap survives even when all
// original corners happen to be covered by different solids.
bool covered(const BrushSurface& face, const QList<const SceneBrush*>& neighbors) {
    QList<const SceneBrush*> touching;
    for (auto* b : neighbors) {
        for (const auto& back : b->faces) {
            if ((back.inward+face.inward).length()>.0001f || std::abs(back.distance+face.distance)>tolerance)
                continue;
            if (!std::all_of(face.vertices.begin(),face.vertices.end(),[&](auto p){
                return std::abs(QVector3D::dotProduct(back.inward,p)-back.distance)<=tolerance;
            })) continue;
            if (jointCoversFace(face,*b)) return true;
            touching.append(b);
            break;
        }
    }
    if (touching.size()<2 || touching.size()>64) return false;
    QList<Polygon> patches{face.vertices};
    for (auto* b : touching) {
        QList<Polygon> next;
        for (auto inside : std::as_const(patches)) {
            for (const auto& plane : b->faces) {
                if (inside.size()<3) break;
                Polygon keep, outside;
                const auto distance = [&](QVector3D p) {
                    const float d=QVector3D::dotProduct(plane.inward,p)-plane.distance;
                    return std::abs(d)<=tolerance ? 0.f : d;
                };
                auto a=inside.last();
                auto da=distance(a);
                for (auto p : std::as_const(inside)) {
                    const auto dp=distance(p);
                    if ((da<0)!=(dp<0)) {
                        const auto cut=a+(p-a)*(da/(da-dp));
                        keep.append(cut);
                        outside.append(cut);
                    }
                    (dp<0 ? outside : keep).append(p);
                    a=p;
                    da=dp;
                }
                if (outside.size()>=3) next.append(std::move(outside));
                if (next.size()>128) return false;
                inside=std::move(keep);
            }
        }
        if (next.isEmpty()) return true;
        patches=std::move(next);
    }
    return false;
}

bool adjacent(const SceneBrush& a,const SceneBrush& b) {
    if (a.entity!=b.entity || a.index==b.index) return false;
    for (int k=0;k<3;++k)
        if (a.high[k]<b.low[k]-tolerance || b.high[k]<a.low[k]-tolerance) return false;
    return true;
}

// Generated mountains have a tag on each prism even when they have no
// group ID. Expand a single hit only through matching full faces. Never
// cross an owner, a group boundary, or an ordinary wall touching the base.
BrushKeys mountainSelection(const MapDraft& draft,const BrushScene& scene,const BrushKeys& picked,int hidden) {
    if (picked.size()!=1 || scene.omitted) return picked;
    const auto [owner,index]=*picked.cbegin();
    const auto& doc=draft.document();
    const int row=draft.rowOfEntity(owner);
    if (row<0) return picked;
    const auto& brushes=doc.entities()[row].brushes;
    const auto tag=[&](int i) {
        if (i>=0 && i<brushes.size()) {
            const auto bytes=doc.view(brushes[i].span);
            if (bytes.contains("// GAMS-PRIMITIVE mountain")) return 1;
            if (bytes.contains("// GAMS-PRIMITIVE freehand-mountain")) return 2;
        }
        return 0;
    };
    const int kind=tag(index);
    if (!kind) return picked;
    QList<const SceneBrush*> pending, candidates;
    for (const auto& b : scene.brushes) {
        if (b.entity!=owner || !b.group.isNull() || (b.displayGroups&hidden) || tag(b.index)!=kind ||
            !isOpaqueJointBrush(b) || b.renderMode || (b.displayGroups&TriggerGroup)) continue;
        if (b.index==index) pending.append(&b);
        else candidates.append(&b);
    }
    BrushKeys result=picked;
    while (!pending.isEmpty()) {
        const auto& piece=*pending.takeLast();
        for (auto* other : std::as_const(candidates)) {
            if (!adjacent(piece,*other) || result.contains({owner,other->index})) continue;
            for (const auto& face : piece.faces) {
                if (!jointCoversFace(face,*other)) continue;
                if (!std::any_of(other->faces.begin(),other->faces.end(),[&](const auto& back) {
                    return (back.inward+face.inward).length()<.0001f && jointCoversFace(back,piece);
                })) continue;
                result.insert({owner,other->index});
                if (result.size()>2048) return result;
                pending.append(other);
                break;
            }
        }
    }
    return result;
}

QString usage(const QString& name) {
    if (name=="HINT" || name=="SKIP")
        return "HINT 用于引导可见性切分，SKIP 通常贴在该工具固体的其余面。混用普通纹理可能影响编译。只隐藏内部面建议选 NULL。";
    if (name=="SOLIDHINT") return "SOLIDHINT 会影响几何切分，请先确认编译工具支持。";
    if (name=="NODRAW") return "NODRAW 用于不绘制的面，请先确认编译工具支持。";
    return "NULL 常用于隐藏内部面。只改纹理名，保留贴图轴。";
}
const QStringList targets{"NULL","NODRAW","SOLIDHINT","HINT","SKIP"};
} // namespace

InteriorTexture::InteriorTexture(MapEditor& e) : QObject(&e),editor(e) {
    panel=new QFrame(e.questions->widget());
    panel->setObjectName("interiorPanel");
    auto* layout=new QVBoxLayout(panel);
    layout->setContentsMargins(6,4,6,4);
    message=new QLabel;
    message->setObjectName("interiorMessage");
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    layout->addWidget(message);
    auto* buttons=new QHBoxLayout;
    layout->addLayout(buttons);
    texture=new QComboBox;
    texture->setObjectName("interiorTexture");
    texture->addItem("选纹理");
    texture->addItems(targets);
    buttons->addWidget(texture);
    confirm=new QPushButton("应用替换");
    confirm->setObjectName("interiorApply");
    buttons->addWidget(confirm);
    dismiss=new QPushButton("取消");
    dismiss->setObjectName("interiorCancel");
    buttons->addWidget(dismiss);
    static_cast<QVBoxLayout*>(e.questions->widget()->layout())->insertWidget(0,panel);
    auto* escape=new QShortcut(QKeySequence(Qt::Key_Escape),panel);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape,&QShortcut::activated,this,[this]{ cancel(); });
    connect(dismiss,&QPushButton::clicked,this,[this]{ cancel(); });
    connect(confirm,&QPushButton::clicked,this,[this]{ apply(); });
    connect(texture,&QComboBox::currentIndexChanged,this,[this]{ preview(); });
    connect(e.questions,&QDockWidget::visibilityChanged,this,[this](bool visible){ if (!visible) cancel(); });
    reset();
}

bool InteriorTexture::matches(const QString& text) {
    static const QRegularExpression interior("内部|内侧|里面|内面|相互贴合|接触面|拼接面|贴合面|隐藏面|接缝面|相贴的面");
    static const QRegularExpression material("纹理|材质|贴图|NULL|HINT|SKIP|NODRAW|换成|改成|设为|替换为");
    return interior.match(text).hasMatch() && material.match(text.toUpper()).hasMatch();
}

void InteriorTexture::reset() {
    ++ticket;
    selection.clear();
    edits.clear();
    edges.clear();
    document={};
    panel->hide();
    confirm->setEnabled(false);
}
bool InteriorTexture::cancel() {
    if (panel->isHidden()) return false;
    reset();
    editor.updateViews();
    return true;
}
bool InteriorTexture::current() const {
    const auto* draft=editor.studio.activeDraft();
    if (!draft || document!=draft->documentId() || revision!=draft->revision() || selection!=editor.solids ||
        document!=editor.document || revision!=editor.revision ||
        editor.tool->currentIndex()!=0 || editor.walkingPosition() || editor.pendingCut || editor.scene.omitted ||
        !editor.regionPoints.isEmpty() || !editor.curves.isEmpty() || !editor.selectionDelta.isNull()) return false;
    qsizetype visible=0;
    for (const auto& b : editor.scene.brushes)
        if (selection.contains({b.entity,b.index}) && !(b.displayGroups & editor.viewportHiddenGroups())) ++visible;
    return visible==selection.size();
}
void InteriorTexture::drawPreview() {
    if (panel->isHidden()) return;
    if (!current()) { reset(); return; }
    editor.visibleCurveEdges.append(edges);
}

void InteriorTexture::preview() {
    ++ticket;
    if (!current()) { cancel(); return; }
    edges.clear();
    edits.clear();
    const auto target=texture->currentIndex()>0 ? texture->currentText() : QString();
    QList<const SceneBrush*> pieces;
    for (const auto& b : editor.scene.brushes)
        if (selection.contains({b.entity,b.index}) && isOpaqueJointBrush(b) && !b.renderMode &&
            !(b.displayGroups & TriggerGroup))
            pieces.append(&b);
    int count=0, total=0;
    for (auto* b : std::as_const(pieces)) {
        QList<const SceneBrush*> neighbors;
        for (auto* other : std::as_const(pieces)) if (adjacent(*b,*other)) neighbors.append(other);
        total+=int(b->faces.size());
        for (int i=0;i<b->faces.size();++i) {
            const auto& face=b->faces[i];
            if (!covered(face,neighbors)) continue;
            ++count;
            if (face.texture.compare(target,Qt::CaseInsensitive)==0) continue;
            if (!target.isEmpty()) edits.append({{b->entity,b->index,i},target,{}});
            const auto& polygon=face.vertices;
            for (int k=0;k<polygon.size();++k) edges.append({polygon[k],polygon[(k+1)%polygon.size()]});
        }
    }
    auto info=QString("已查 %1 个固体，共 %2 面。完全贴合 %3 面。").arg(pieces.size()).arg(total).arg(count);
    if (selection.size()>pieces.size()) info+=QString("已跳过 %1 个特殊固体。").arg(selection.size()-pieces.size());
    if (!count) info+="\n没有可替换的内部面。请一起选中相邻的固体。";
    else if (target.isEmpty()) info+="\n青色虚线标出内部面。请选择目标纹理。";
    else if (edits.isEmpty()) info+="\n内部面已经是 "+target+"。";
    else info+=QString("\n青色虚线标出 %1 面 → %2。保留外露面。\n%3").arg(edits.size()).arg(target,usage(target));
    message->setText(info);
    texture->show();
    confirm->show();
    dismiss->setText("取消");
    confirm->setEnabled(!edits.isEmpty());
    panel->show();
    editor.updateViews();
}
void InteriorTexture::apply() {
    if (!current() || edits.isEmpty() || panel->isHidden()) { cancel(); return; }
    auto& draft=*editor.studio.activeDraft();
    const auto selected=selection;
    const auto done=QString("已将 %1 个内部面换成 %2。按 Ctrl+Z 一次撤销。").arg(edits.size()).arg(texture->currentText());
    auto result=draft.paintFaces(revision,edits);
    if (!result) {
        message->setText(result.error().message);
        return;
    }
    reset();
    editor.studio.refreshDraft();
    editor.setSelection(selected);
    editor.hint->setText(done);
    document=draft.documentId();
    revision=draft.revision();
    selection=selected;
    message->setText(done);
    texture->hide();
    confirm->hide();
    dismiss->setText("关闭");
    panel->show();
}

TutorialAnswer InteriorTexture::answer(const QString& text) {
    cancel();
    TutorialAnswer result;
    const auto q=text.toUpper();
    static const QRegularExpression negative("取消|撤销|不要(?:再)?(?:把|将|改|换|替|动|贴|设|演示)|别(?:把|将|改|换|替|动|贴|设|演示)|不(?:要|用|许|能)?(?:替换|更换|修改|改动|换成|改成|演示)|禁止");
    static const QRegularExpression query("如何|怎么|是否|能不能|可以吗|为什么|区别|什么用|吗[？?。]?$|[？?]");
    static const QRegularExpression names("[A-Z0-9_]+");
    QStringList hits;
    // If a source material is given, only the requested destination counts.
    static const QRegularExpression change("替换成|替换为|换成|改成|改为|设为|设置为|换为");
    const auto verb=change.match(q);
    const auto destination=verb.hasMatch() ? q.mid(verb.capturedEnd()) : q;
    auto words=names.globalMatch(destination);
    while (words.hasNext()) {
        const auto word=words.next().captured();
        if (targets.contains(word) && !hits.contains(word)) hits<<word;
    }
    if (negative.match(q).hasMatch()) {
        result.facts="没有修改纹理。已应用的替换可按 Ctrl+Z 撤销。";
        return result;
    }
    if (query.match(q).hasMatch() && !q.contains("演示")) {
        result.guidance="选择整组固体，输入「把内部纹理替换成 NULL」。只处理同一实体内完全贴合的面，确认青色虚线后点「应用替换」。\n"
            +usage(hits.size()==1 ? hits.first() : QString("NULL"));
        return result;
    }
    const auto name=hits.size()==1 && !destination.contains("或") ? hits.first() : QString();
    if (q.contains("演示") || q.contains("练习图") || q.contains("练习地图")) {
        if (name.isEmpty()) result.guidance="请指定一种纹理，例如「在练习图演示把内部纹理替换成 NULL」。";
        else if (editor.questions->openInteriorDemo) result.facts=editor.questions->openInteriorDemo(name);
        else result.guidance="请在地图工作区打开练习图演示。";
        return result;
    }
    const auto* d=editor.studio.activeDraft();
    const auto keys=d ? mountainSelection(*d,editor.scene,editor.solids,editor.viewportHiddenGroups()) : BrushKeys{};
    if (!d || keys.size()<2) {
        result.guidance="请选中整座山体组合，或按住 Ctrl 选中相邻的多个固体，再说「把内部纹理替换成 NULL」。也可以说「在练习图演示把内部纹理替换成 NULL」。";
        return result;
    }
    if (keys.size()>2048) {
        result.guidance="一次最多检查 2048 个固体，请分组选取。";
        return result;
    }
    document=d->documentId();
    revision=d->revision();
    selection=editor.solids;
    if (!current()) {
        reset();
        result.guidance="请回到选择工具，结束其他编辑，确认选中的固体全部可见。";
        return result;
    }
    if (editor.carveReview) editor.carveReview->cancel();
    const bool expanded=keys!=selection;
    if (expanded) {
        editor.setSelection(keys);
        selection=keys;
    }
    {
        QSignalBlocker block(texture);
        texture->setCurrentIndex(int(targets.indexOf(name))+1);
    }
    preview();
    result.facts=message->text();
    if (expanded) result.facts.prepend(QString("已从单块扩选到 %1 块相连山体，请核对选区。\n").arg(keys.size()));
    if (!edits.isEmpty()) result.guidance="确认范围后点「应用替换」。可按 Esc 取消预览，应用后按 Ctrl+Z 撤销。";
    return result;
}

Result<QByteArray> InteriorTexture::practiceMap(MapEditor& e) {
    const auto* draft=e.studio.activeDraft();
    const auto keys=draft ? mountainSelection(*draft,e.scene,e.solids,e.viewportHiddenGroups()) : BrushKeys{};
    if (!draft || draft->documentId()!=e.document || draft->revision()!=e.revision ||
        e.walkingPosition() || !e.regionPoints.isEmpty() || e.scene.omitted ||
        keys.size()==1 || keys.size()>2048)
        return Error{"interior.selection","请选择完整的一组相邻固体，或取消选择使用内置山体。",{}};
    QByteArray map="{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n\"wad\" \"workshop.wad\"\n";
    if (keys.isEmpty()) {
        auto doc=MapDocument::parse(map+"}\n");
        if (!doc) return doc.error();
        MapDraft sample(doc.value());
        auto ok=sample.addPrimitive(BrushPrimitive::Mountain,{-128,-48,0},{128,48,128},2,8,"BRICK_OXIDE",false,false,1.,37);
        if (!ok) return ok.error();
        return sample.document().originalBytes();
    }
    const int owner=keys.cbegin()->first;
    int count=0;
    for (const auto& b : e.scene.brushes) {
        if (b.entity!=owner || !keys.contains({owner,b.index}) || (b.displayGroups&e.viewportHiddenGroups())) continue;
        const auto& doc=draft->document();
        const auto& brush=doc.entities()[draft->rowOfEntity(owner)].brushes[b.index];
        map+=doc.view(brush.span).toByteArray()+"\n";
        ++count;
    }
    if (count!=keys.size()) return Error{"interior.selection","请只选择同一实体内可见的固体。",{}};
    return map+"}\n";
}

void InteriorTexture::demonstrate(MapEditor& e,const QString& name) {
    auto* assistant=e.interiorTexture;
    if (!assistant || !e.questions) return;
    e.prepareBeginnerViews();
    e.showQuestions();
    BrushKeys keys;
    for (const auto& b : e.scene.brushes) keys.insert({b.entity,b.index});
    e.setSelection(keys);
    e.frame();
    e.questions->ask("把内部纹理替换成 "+name);
    if (assistant->edits.isEmpty()) return;
    assistant->message->setText("练习副本 · 3 秒后自动应用，可取消。\n"+assistant->message->text());
    QTimer::singleShot(3000,assistant,[assistant,id=assistant->ticket] {
        if (id!=assistant->ticket || !assistant->editor.isVisible() || !assistant->panel->isVisible()) return;
        assistant->apply();
    });
}
} // namespace gams
