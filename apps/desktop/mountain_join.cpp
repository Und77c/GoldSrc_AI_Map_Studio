#include "mountain_join.h"
#include "assistant_questions.h"
#include "brush_reshape.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "core/map_core/brush_group.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFrame>
#include <QComboBox>
#include <QCryptographicHash>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
constexpr float tolerance = .03f;
constexpr auto mountainTag = "// GAMS-PRIMITIVE mountain";
constexpr auto world = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n\"wad\" \"workshop.wad\"\n";
Error invalid(const QString& message) { return {"mountain.join", message, "MAP"}; }

using Pieces = QList<const SceneBrush*>;
struct Ridge {
    Pieces pieces;
    QVector3D lo{65536,65536,65536}, hi{-65536,-65536,-65536};
    bool rectangular() {
        double area = 0;
        for (auto* b : pieces) {
            for (int k = 0; k < 3; ++k) {
                lo[k] = std::min(lo[k], b->low[k]);
                hi[k] = std::max(hi[k], b->high[k]);
            }
            const auto floor = std::find_if(b->faces.cbegin(), b->faces.cend(), [](const auto& f) {
                return f.inward.z() > .99999f && f.vertices.size() == 3;
            });
            if (floor == b->faces.cend()) return false;
            const auto& v = floor->vertices;
            area += .5 * std::abs(QVector3D::crossProduct(v[1]-v[0],v[2]-v[0]).z());
        }
        const auto span = hi - lo;
        const double expected = double(span.x()) * span.y();
        return expected > 0 && std::abs(area-expected) < .0001 * expected &&
               std::all_of(pieces.cbegin(), pieces.cend(), [&](const auto* b) {
                   return std::abs(b->low.z()-lo.z()) < tolerance;
               });
    }
};

// Generated terrain consists of many triangular prisms, sometimes without group IDs.
// The two full rectangular footprints must have a clear gap along X or Y.
bool separate(Pieces pieces, int axis, Ridge& first, Ridge& second) {
    std::sort(pieces.begin(),pieces.end(),[axis](auto* a,auto* b) {
        return a->low[axis] < b->low[axis] ||
               (a->low[axis] == b->low[axis] && a->index < b->index);
    });
    float edge = pieces.first()->high[axis];
    for (qsizetype i=1; i<pieces.size(); ++i) {
        if (pieces[i]->low[axis] > edge + tolerance) {
            first.pieces = pieces.sliced(0,i);
            second.pieces = pieces.sliced(i);
            return true;
        }
        edge = std::max(edge,pieces[i]->high[axis]);
    }
    return false;
}

struct Edge {
    QVector3D a,b;
    const SceneBrush* donor;
};
// Collect the entire height profile, not just the two corners of a bounding box.
QList<Edge> endProfile(const Ridge& ridge, int along, int sign, int acrossSign) {
    const int across = 1-along;
    const float end = sign > 0 ? ridge.hi[along] : ridge.lo[along];
    QList<Edge> edges;
    for (const auto* b : ridge.pieces) for (const auto& f : b->faces) {
        if (f.inward[along]*sign > -.99999f || f.vertices.size()!=4) continue;
        QList<QVector3D> tops;
        for (auto p : f.vertices)
            if (std::abs(p[along]-end)<tolerance && p.z()>ridge.lo.z()+tolerance) tops << p;
        if (tops.size()!=2) continue;
        if (tops[0][across]*acrossSign > tops[1][across]*acrossSign) tops.swapItemsAt(0,1);
        edges.append({tops[0],tops[1],b});
    }
    std::sort(edges.begin(),edges.end(),[=](const Edge& a,const Edge& b) {
        return a.a[across]*acrossSign < b.a[across]*acrossSign;
    });
    if (edges.isEmpty() || std::abs(std::abs(edges.last().b[across]-edges.first().a[across])-
                                    (ridge.hi[across]-ridge.lo[across]))>tolerance) return {};
    for (qsizetype i=1;i<edges.size();++i) {
        if ((edges[i-1].b-edges[i].a).length()>tolerance) return {};
        edges[i].a = edges[i-1].b;
    }
    return edges;
}

Result<QByteArray> textured(const MapDocument& doc, const MapBrush& brush, const QByteArray& texture) {
    MapReplacements changes;
    for (const auto& face : brush.faces) changes.insert(face.texture.begin,{face.texture,texture});
    return rewriteMapSpans(doc.view(brush.span),brush.span.begin,changes);
}
struct RidgePair { Ridge x, y; };
Result<RidgePair> findRidges(const MapDraft& draft, const BrushScene& scene, const BrushKeys& selected) {
    const auto& doc = draft.document();
    Pieces mountains;
    QSet<QUuid> groups;
    for (const auto& b : scene.brushes) {
        if (!selected.isEmpty() && !selected.contains({b.entity,b.index})) continue;
        const int row = draft.rowOfEntity(b.entity);
        if (row<0 || b.sourceDigest!=doc.sha256() || b.index<0 || b.index>=doc.entities()[row].brushes.size())
            return invalid("地图已变化，请重新选择山体。");
        const auto& brush = doc.entities()[row].brushes[b.index];
        if (draft.firstValue(b.entity,"classname")!="worldspawn" ||
            !doc.view(brush.span).contains(mountainTag)) {
            if (!selected.isEmpty()) return invalid("请只选用「山体」生成的两座完整山体。");
            continue;
        }
        mountains.append(&b);
        if (!b.group.isNull()) groups.insert(b.group);
        if (mountains.size()>2048) return invalid("选中的山体过大，请减少分段再演示。");
    }
    if (mountains.isEmpty() || (!selected.isEmpty() && mountains.size()!=selected.size()))
        return invalid("请先选择一座横向山体和一座纵向山体。空白图可直接看内置示例。");
    if (!selected.isEmpty()) {
        for (const auto& b : scene.brushes)
            if (groups.contains(b.group) && !selected.contains({b.entity,b.index}))
                return invalid("有山体只选了一部分。请选中整个组合后再试。");
    }
    Ridge x,y;
    if (!separate(mountains,0,x,y) && !separate(mountains,1,x,y))
        return invalid("没有找到两座分开的山体。请按住 Ctrl 加选第二座山，并确认两座山之间有空隙。");
    if (!x.rectangular() || !y.rectangular() || std::abs(x.lo.z()-y.lo.z())>tolerance)
        return invalid("需要两座底面齐平、完整的矩形山体。请检查选区和底部高度。");
    if (x.hi.x()-x.lo.x() < x.hi.y()-x.lo.y()) std::swap(x,y);
    if (x.hi.x()-x.lo.x() <= x.hi.y()-x.lo.y() || y.hi.y()-y.lo.y() <= y.hi.x()-y.lo.x())
        return invalid("这次需要一座沿 X 轴、另一座沿 Y 轴的山体。");
    return RidgePair{x,y};
}
} // namespace

bool isMountainPair(const MapDraft& draft, const BrushScene& scene, const BrushKeys& selected) {
    if (scene.omitted || selected.size() < 2 || selected.size() > 2048) return false;
    // Reject ordinary selections before scanning the scene for complete groups.
    const auto [owner,index] = *selected.cbegin();
    const auto row = draft.rowOfEntity(owner);
    const auto& doc = draft.document();
    if (row < 0 || index < 0 || index >= doc.entities()[row].brushes.size() ||
        !doc.view(doc.entities()[row].brushes[index].span).contains(mountainTag)) return false;
    return bool(findRidges(draft,scene,selected));
}

Result<MountainJoin> planMountainJoin(const MapDraft& draft, const BrushScene& scene, const BrushKeys& selected) {
    const auto pair = findRidges(draft,scene,selected);
    if (!pair) return pair.error();
    const auto& [x,y] = pair.value();
    const auto& doc = draft.document();
    MountainJoin result;
    result.horizontal = int(x.pieces.size());
    result.vertical = int(y.pieces.size());
    result.practiceMap = world;
    for (const auto* ridge : {&x,&y}) {
        const auto group = QUuid::createUuid();
        for (const auto* b : ridge->pieces) {
            const auto& brush = doc.entities()[draft.rowOfEntity(b->entity)].brushes[b->index];
            const auto bytes = textured(doc,brush,"BRICK_OXIDE");
            if (!bytes) return bytes.error();
            result.practiceMap += withBrushGroup(bytes.value(),group) + '\n';
        }
    }
    result.practiceMap += "}\n";
    // Use a local frame. Axis u crosses the separating gap and v turns towards
    // the second peak. Mirrored corners and the swapped X/Y case share one mesh.
    const int u = (x.hi.x()<y.lo.x() || y.hi.x()<x.lo.x()) ? 0 : 1;
    const int v = 1-u;
    const auto& a = u==0 ? x : y;
    const auto& b = u==0 ? y : x;
    const int su = b.lo[u]>a.hi[u] ? 1 : -1;
    const int sv = b.lo[v]+b.hi[v]>a.lo[v]+a.hi[v] ? 1 : -1;
    const auto left = endProfile(a,u,su,sv);
    const auto right = endProfile(b,v,-sv,su);
    if (left.isEmpty() || right.isEmpty()) return invalid("没有找到连续的竖直端面，请选完整山体。");
    const auto outerA = left.first().a, innerA = left.last().b;
    const auto innerB = right.first().a, outerB = right.last().b;
    if ((innerB[u]-outerA[u])*su<1 || (innerB[v]-outerA[v])*sv<1)
        return invalid("端面朝向不适合补角。请让两段山体呈 L 形并留出转弯空间。");
    const auto peak = [](const auto& edges) {
        float z = edges.first().a.z();
        for (const auto& edge : edges) z = std::max(z,edge.b.z());
        return z;
    };
    auto p = (outerA+innerB)*.5f;
    p.setZ(peak(left));
    auto q = p;
    q[u] = (innerB[u]+outerB[u])*.5f;
    q.setZ(peak(right));
    auto corner = outerA;
    corner[u] = outerB[u];
    corner.setZ((outerA.z()+outerB.z())*.5f);
    struct Triangle { QVector3D a,b,c; const SceneBrush* donor; };
    QList<Triangle> triangles;
    for (const auto& edge : left) triangles.append({edge.b,edge.a,p,edge.donor});
    for (const auto& edge : right) triangles.append({edge.b,edge.a,q,edge.donor});
    triangles.append({outerA,corner,p,left.first().donor});
    triangles.append({corner,q,p,left.first().donor});
    triangles.append({corner,outerB,q,right.last().donor});
    triangles.append({innerB,p,q,right.first().donor});
    triangles.append({innerB,innerA,p,left.last().donor});

    // Each triangle is a convex column. Re-read the emitted MAP planes and
    // require all six vertices to survive, including both original end profiles.
    for (const auto& t : triangles) {
        if (QVector3D::crossProduct(t.b-t.a,t.c-t.a).z() * (u==0 ? su*sv : -su*sv) < .01f)
            return invalid("转角会重叠或过窄，未生成连接。");
        QList<QVector3D> corners{t.a,t.b,t.c};
        for (auto point : {t.a,t.b,t.c}) {
            point.setZ(x.lo.z());
            corners.append(point);
        }
        const auto& source = doc.entities()[draft.rowOfEntity(t.donor->entity)].brushes[t.donor->index];
        StrokeSectorMaterials material{"BRICK_OXIDE",true};
        auto sector = curveSector(*t.donor,doc,source,corners,{},{},1,0,&material);
        if (!sector) return sector.error();
        auto parsed = MapDocument::parse(world+sector.value()+"}\n");
        if (!parsed || parsed.value().entities().size()!=1 || parsed.value().entities().first().brushes.size()!=1)
            return invalid("连接段无法读取。");
        const auto& brush = parsed.value().entities().first().brushes.first();
        SceneBrush piece{};
        if (!SceneBrush::mesh(parsed.value(),brush,piece)) return invalid("连接段存在未闭合的固体。");
        const auto vertices = brushCorners(piece);
        if (vertices.size()!=6 || !std::all_of(corners.cbegin(),corners.cend(),[&](auto point) {
            return std::any_of(vertices.cbegin(),vertices.cend(),[&](auto actual) {
                return (point-actual).length()<=tolerance;
            });
        })) return invalid("连接段顶点与端面不吻合，已停止。");
        for (const auto& face : piece.faces)
            for (qsizetype i=0;i<face.vertices.size();++i)
                result.preview.edges.append({face.vertices[i],face.vertices[(i+1)%face.vertices.size()]});
        const auto bytes = textured(parsed.value(),brush,"CAUTION_STRIP");
        if (!bytes) return bytes.error();
        result.preview.brushes += bytes.value()+'\n';
        ++result.count;
    }
    return result;
}

Result<MountainJoin> MountainDemo::prepare(MapEditor& e) {
    const auto* draft = e.studio.activeDraft();
    if (!draft || e.walkingPosition() || !e.regionPoints.isEmpty() || e.scene.omitted)
        return invalid("请退出漫游并确认山体完整可见，再选择两座山体。");
    if (!e.solids.isEmpty() || draft->document().originalBytes().contains(mountainTag))
        return planMountainJoin(*draft,e.scene,e.solids);

    auto parsed = MapDocument::parse(QByteArray(world)+"}\n");
    if (!parsed) return parsed.error();
    MapDraft sample(parsed.value());
    auto horizontal = sample.addPrimitive(BrushPrimitive::Mountain, {-320,-48,0}, {-64,48,128},
                                          2,8,"BRICK_OXIDE",false,false,1.,37);
    if (!horizontal) return horizontal.error();
    auto vertical = sample.addPrimitive(BrushPrimitive::Mountain, {0,0,0}, {96,256,128},
                                        2,8,"BRICK_OXIDE",false,false,1.,73);
    if (!vertical) return vertical.error();
    auto result = planMountainJoin(sample,BrushScene::build(sample),{});
    if (!result) return result.error();
    auto plan = result.value();
    plan.example = true;
    return plan;
}

void MountainDemo::start(MapEditor& e, const MountainJoin& join) {
    const auto* draft = e.studio.activeDraft();
    const int total = join.horizontal + join.vertical;
    if (!draft || draft->document().originalBytes()!=join.practiceMap || !e.curves.isEmpty() ||
        e.scene.brushes.size()!=total || !e.questions || !e.solids.isEmpty()) return;
    const int owner = draft->entityIdAt(0);
    BrushKeys horizontal, both;
    QMap<QPair<int,int>,QByteArray> sources;
    const auto& doc = draft->document();
    for (int i=0; i<total; ++i) {
        const auto key = qMakePair(owner,i);
        if (i<join.horizontal) horizontal.insert(key);
        both.insert(key);
        const auto& brush = doc.entities().first().brushes[i];
        sources.insert(key,QCryptographicHash::hash(doc.view(brush.span),QCryptographicHash::Sha256));
    }

    e.prepareBeginnerViews();
    e.showQuestions();
    auto* card = new QFrame;
    auto* layout = new QVBoxLayout(card);
    layout->addWidget(new QLabel(join.example ? "横纵山体连接 · 内置练习图" : "横纵山体连接 · 练习副本"));
    auto* status = new QLabel("1 / 3　先选中横向山体，找到靠近转角的一端。");
    status->setObjectName("mountainDemoStatus");
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* pause = new QPushButton("暂停演示");
    pause->setObjectName("pauseMountainDemo");
    pause->setCheckable(true);
    auto* stop = new QPushButton("停止演示");
    stop->setObjectName("stopMountainDemo");
    layout->addWidget(pause);
    layout->addWidget(stop);
    layout->addStretch();
    e.questions->setToolPractice(nullptr,card);
    e.tool->setCurrentIndex(0);
    framePractice(e);
    e.setSelection(horizontal);
    auto* timer = new QTimer(card);
    timer->setSingleShot(true);
    QObject::connect(pause,&QPushButton::toggled,timer,[timer,pause](bool paused) {
        pause->setText(paused ? "继续演示" : "暂停演示");
        if (paused) timer->stop();
        else timer->start();
    });
    const auto ownsPreview = [&e,bytes=join.preview.brushes,sources] {
        return e.curves.size()==1 && e.curves.first().sources==sources &&
               e.curves.first().geometry.brushes==bytes;
    };
    QObject::connect(stop,&QPushButton::clicked,&e,[&e,card,timer,ownsPreview] {
        timer->stop();
        if (ownsPreview()) e.clearCurvesButton->click();
        card->hide();
        card->deleteLater();
        e.questions->setToolPractice(nullptr,nullptr);
    });
    QObject::connect(timer,&QTimer::timeout,&e,
        [=,&e,id=draft->documentId(),revision=draft->revision(),step=1]() mutable {
        const auto finish = [&](const QString& message) {
            status->setText(message);
            pause->hide();
            stop->setText("返回助手");
        };
        const auto* current = e.studio.activeDraft();
        if (!current || current->documentId()!=id || current->revision()!=revision ||
            e.solids!=(step==1 ? horizontal : both) || e.tool->currentIndex()!=0 ||
            (step==3 ? !ownsPreview() : !e.curves.isEmpty())) {
            if (ownsPreview()) e.clearCurvesButton->click();
            finish("地图、选区或预览已变化，演示已停止。");
            return;
        }
        if (!card->isVisible() || !e.isVisible() || e.walkingPosition() || QApplication::activeModalWidget()) {
            pause->setChecked(true);
            return;
        }
        if (step==1) {
            e.setSelection(both);
            status->setText("2 / 3　加选纵向山体。沿两边端面的高低起伏，确定连接位置。");
            ++step;
            timer->start(1100);
        } else if (step==2) {
            e.curves.append({sources,join.preview,1,join.count,false,CurveRoute::Arc,0});
            e.curveStatus->setText("山体连接预览");
            e.updateBrushActions();
            e.updateViews();
            status->setText(QString("3 / 3　预览转角。用 %1 个三角柱填补空隙，稍后自动生成。").arg(join.count));
            ++step;
            timer->start(1900);
        } else {
            e.confirmCurvesButton->click();
            if (!e.curves.isEmpty() || e.scene.omitted || e.scene.brushes.size()!=total+join.count) {
                finish("未能确认连接。请检查预览或重新演示。");
                return;
            }
            e.setSelection({});
            finish(QString("已连接。3D 视图里的黄黑条纹是新补的 %1 个固体。按 Ctrl+Z 可一次撤销。原图保持不变。")
                   .arg(join.count));
        }
    });
    timer->start(1000);
}
} // namespace gams
