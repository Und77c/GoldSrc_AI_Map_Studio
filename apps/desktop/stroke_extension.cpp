#include "selection_curve.h"
#include "brush_reshape.h"
#include "core/map_core/source.h"
#include "ui_language.h"
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
constexpr float epsilon = .02f;
Error invalid(const char* why) { return {"stroke.extension",uiText(why),"MAP"}; }
float dot(QVector3D a, QVector3D b) { return QVector3D::dotProduct(a,b); }
QVector3D left(QVector3D direction) { return {-direction.y(),direction.x(),0}; }
QVector3D horizontal(QVector3D p) { return {p.x(),p.y(),0}; }
struct CapFace { const SceneBrush* brush; const BrushSurface* face; };

// Intersect a vertical line with the selected terrain. Older terrain can have a varying underside.
float terrainHeightAt(const QList<const SceneBrush*>& brushes, QVector3D xy, bool top, float fallback) {
    float surface = top ? -std::numeric_limits<float>::infinity() : std::numeric_limits<float>::infinity();
    for (const auto* brush : brushes) {
        if (xy.x()<brush->low.x()-epsilon || xy.x()>brush->high.x()+epsilon ||
            xy.y()<brush->low.y()-epsilon || xy.y()>brush->high.y()+epsilon) continue;
        float low=brush->low.z(), high=brush->high.z();
        for (const auto& plane : brush->faces) {
            const float height = plane.distance-dot(plane.inward,xy);
            const float nz=plane.inward.z();
            if (nz < -.0001f) high=std::min(high,height/nz);
            else if (nz > .0001f) low=std::max(low,height/nz);
            else if (height>epsilon) { high=low-1; break; }
        }
        if (high>=low-epsilon) surface=top ? std::max(surface,high) : std::min(surface,low);
    }
    return std::isfinite(surface) ? surface : fallback;
}
struct Station { QVector3D center, across; float distance; };

bool coversStrokeJoint(const SceneBrush& piece, const BrushSurface& face, const SceneBrush& adjacent) {
    if (!jointCoversFace(face,adjacent)) return false;
    constexpr float edgeMargin = .125f;
    auto samePlane = [](QVector3D normal, float distance, const BrushSurface& boundary) {
        return (boundary.inward-normal).length() < .0001f && std::abs(boundary.distance-distance) <= .001f;
    };
    // When the neighbor ends at a fold, independent plane rounding in CSG can expose a thin strip.
    // A shared flank stays aligned. Otherwise leave ordinary material near the neighbor's edge.
    for (const auto& boundary : adjacent.faces) {
        if (samePlane(-face.inward,-face.distance,boundary)) continue;
        const bool nearEdge = std::any_of(face.vertices.cbegin(),face.vertices.cend(),[&](auto vertex) {
            return dot(vertex,boundary.inward)-boundary.distance < edgeMargin;
        });
        if (nearEdge && std::none_of(piece.faces.cbegin(),piece.faces.cend(),[&](const auto& flank) {
            return samePlane(boundary.inward,boundary.distance,flank);
        })) return false;
    }
    return true;
}
}

Result<StrokeExtension> extendAlongStroke(const MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                          const QList<QPointF>& path, double pickDistance, bool allowSolidHint,
                                          const QString& activeTexture) {
    if (keys.isEmpty() || path.size()<2) return invalid("请选择固体，再从外侧边缘向外画线。");
    if (path.size()>512) return invalid("路径拐点过多，请分几笔续建。");
    StrokeExtension result;
    result.owner=keys.begin()->first;
    result.document=draft.documentId();
    result.revision=draft.revision();
    if (!draft.editable(result.owner)) return invalid("选中的固体无法编辑。");
    const auto& doc=draft.document();
    const auto& originals=doc.entities()[draft.rowOfEntity(result.owner)].brushes;
    QList<const SceneBrush*> sources;
    bool terrain=true;
    for (const auto& brush : scene.brushes) {
        if (!keys.contains({brush.entity,brush.index})) continue;
        if (brush.entity!=result.owner || brush.sourceDigest!=doc.sha256())
            return invalid("请选择同一实体中的固体，然后重新画线。");
        sources.append(&brush);
        terrain &= isGeneratedTerrainBrush(doc.view(originals[brush.index].span));
    }
    if (sources.size()!=keys.size()) return invalid("选区中有无法读取的固体。");
    const QVector3D pen(path.first()), initial=QVector3D(path[1]-path[0]).normalized();
    QVector3D normal, origin;
    double best=std::numeric_limits<double>::infinity();
    for (const auto* brush : sources) for (const auto& face : brush->faces) {
        if (std::abs(face.inward.z())>.0001f) continue;
        const auto outward=horizontal(-face.inward).normalized(), across=left(outward);
        const float alignment=dot(initial,outward);
        if (alignment<=.05f) continue;
        const auto anchor=horizontal(face.vertices.first());
        float lo=0,hi=0;
        for (auto v : face.vertices) {
            const float x=dot(v-anchor,across);
            lo=std::min(lo,x); hi=std::max(hi,x);
        }
        const float x=std::clamp(dot(pen-anchor,across),lo,hi);
        const double gap=(pen-anchor-x*across).length();
        const double score=gap+.001*(1-alignment);
        if (gap>pickDistance || score>=best) continue;
        // An interior seam must never become the starting face, even in a 128-brush selection.
        bool exposed=true;
        for (const auto* other : sources) {
            for (const auto& side : other->faces) for (auto v : side.vertices)
                if (dot(v-anchor,outward)>epsilon) exposed=false;
            if (!exposed) break;
        }
        if (exposed) { best=score; normal=outward; origin=anchor; }
    }
    if (!std::isfinite(best)) return invalid("请从选区的竖直外侧端面附近起笔，向外拖动。");
    const auto across=left(normal);
    QList<CapFace> caps;
    float minOffset=0,maxOffset=0,depth=0;
    for (const auto* brush : sources) for (const auto& face : brush->faces) {
        for (auto v : face.vertices) depth=std::max(depth,dot(origin-v,normal));
        if (dot(face.inward,normal)>-.99999f || !std::all_of(face.vertices.begin(),face.vertices.end(),
            [&](auto v){return std::abs(dot(v-origin,normal))<=epsilon;})) continue;
        caps.append({brush,&face});
        for (auto v : face.vertices) {
            const float offset=dot(v-origin,across);
            minOffset=std::min(minOffset,offset); maxOffset=std::max(maxOffset,offset);
        }
    }
    if (caps.isEmpty() || depth<=epsilon) return invalid("选区缺少可延伸的端面。");
    origin+=.5f*(minOffset+maxOffset)*across;
    const float halfWidth=.5f*(maxOffset-minOffset);
    QList<Station> stations{{origin,across,0}};
    QVector3D previous=origin;
    for (int i=1;i<path.size();++i) {
        const QVector3D end(path[i]);
        const auto delta=end-previous;
        const float length=delta.length();
        if (!std::isfinite(length) || length<=epsilon) return invalid("路径中有重合的点。");
        const auto forward=delta/length;
        auto endAcross=left(forward);
        if (i+1<path.size()) {
            const auto next=QVector3D(path[i+1]-path[i]).normalized();
            const float divisor=1+dot(forward,next);
            if (divisor<.02f) return invalid("转角太急，请将笔画画得平缓一些。");
            endAcross=(endAcross+left(next))/divisor;
        }
        const auto start=stations.last();
        const int steps=terrain ? std::clamp(qCeil(length/std::max(1.f,depth/16)),1,64) : 1;
        if ((stations.size()-1+steps)*caps.size()>2048) return invalid("这段路径生成的固体过多，请分段绘制。");
        for (int j=1;j<=steps;++j) {
            const float t=float(j)/steps;
            stations.append({previous+t*delta,(1-t)*start.across+t*endAcross,start.distance+t*length});
        }
        previous=end;
    }
    QList<QPainterPath> footprints;
    for (int i=1;i<stations.size();++i) {
        const auto& a=stations[i-1]; const auto& b=stations[i];
        QPolygonF quad;
        for (auto p : {a.center-halfWidth*a.across,b.center-halfWidth*b.across,
                       b.center+halfWidth*b.across,a.center+halfWidth*a.across}) {
            if (dot(p-origin,normal)<-epsilon || std::abs(p.x())>32768 || std::abs(p.y())>32768)
                return invalid("路径折回选区或超出地图范围。");
            quad.append(p.toPointF());
        }
        for (int k=0;k<4;++k) {
            const auto ab=quad[(k+1)%4]-quad[k], bc=quad[(k+2)%4]-quad[(k+1)%4];
            if (ab.x()*bc.y()-ab.y()*bc.x()<=.0001) return invalid("转角内侧重叠，请加大转弯半径。");
        }
        QPainterPath strip; strip.addPolygon(quad); strip.closeSubpath();
        for (int k=0;k+1<footprints.size();++k)
            if (strip.intersects(footprints[k])) return invalid("笔画与前面的山段相交，请拉开路径。");
        footprints.append(strip);
    }
    QString fallbackTexture;
    for (const auto* source : sources) {
        const auto visible = std::find_if(source->faces.cbegin(), source->faces.cend(), [](const auto& face) {
            return isVisibleSolidTexture(face.texture);
        });
        if (visible != source->faces.cend()) {
            fallbackTexture = visible->texture;
            break;
        }
    }
    if (fallbackTexture.isEmpty() && isVisibleSolidTexture(activeTexture)) fallbackTexture = activeTexture;
    QList<QList<qsizetype>> solidHintFaces;
    bool hasSolidHint = false;
    bool splitTerrain = false;
    for (const auto& cap : caps) {
        const auto& original=originals[cap.brush->index];
        const auto& first=cap.face->vertices;
        QList<bool> top;
        for (auto v : first)
            top.append(terrain && std::any_of(first.begin(),first.end(),[&](auto other) {
                return (horizontal(v-other)).length()<epsilon && other.z()<v.z()-epsilon;
            }));
        auto back=first;
        for (int i=1;i<stations.size();++i) {
            const auto& s=stations[i];
            const float sample=depth-std::abs(depth-std::fmod(s.distance,2*depth));
            QList<QVector3D> front;
            for (int j=0;j<first.size();++j) {
                const auto v=first[j];
                auto p=s.center+dot(v-origin,across)*s.across;
                p.setZ(terrain ? terrainHeightAt(sources,horizontal(v)-sample*normal,top[j],v.z()) : v.z());
                front.append(p);
            }
            const auto& prev=stations[i-1];
            const auto tangent=(s.center-prev.center).normalized();
            StrokeSectorMaterials materials{fallbackTexture,terrain};
            auto bytes=curveSector(*cap.brush,doc,original,back+front,origin,.5f*(prev.center+s.center),
                                   dot(normal,tangent),dot(across,tangent),&materials);
            if (!bytes) return bytes.error();
            result.count += int(materials.solidHintFaces.size());
            splitTerrain |= materials.solidHintFaces.size()>1;
            if (result.count>2048) return invalid("这段路径生成的固体过多，请分段绘制。");
            for (const auto& marked : materials.solidHintFaces) hasSolidHint |= !marked.isEmpty();
            solidHintFaces.append(std::move(materials.solidHintFaces));
            result.bytes+=bytes.value();
            back=front;
        }
    }
    if (result.bytes.size()+doc.originalBytes().size()>maxMapBytes) return invalid("生成后超过 MAP 大小限制。");
    const QByteArray prefix = "{\n\"classname\" \"worldspawn\"\n";
    const auto parsed=MapDocument::parse(prefix+result.bytes+"}\n");
    if (!parsed || parsed.value().entities().size()!=1 ||
        parsed.value().entities().first().brushes.size()!=result.count) return invalid("无法读取续建的固体。");
    const bool checkJoints = allowSolidHint && hasSolidHint &&
        draft.firstValue(result.owner,"classname").compare("worldspawn",Qt::CaseInsensitive)==0;
    const auto& brushes = parsed.value().entities().first().brushes;
    QList<SceneBrush> pieces;
    for (qsizetype index = 0; index < brushes.size(); ++index) {
        if (checkJoints) {
            SceneBrush piece{result.owner, int(index)};
            if (!SceneBrush::mesh(parsed.value(),brushes[index],piece))
                return invalid("路径太窄或转角太急，无法生成闭合固体。");
            for (const auto& face : piece.faces) result.faces.append(face.vertices);
            pieces.append(std::move(piece));
        } else {
            QList<BrushPolygon> faces; QVector3D low,high;
            if (!meshBrushPlanes(brushes[index],faces,low,high))
                return invalid("路径太窄或转角太急，无法生成闭合固体。");
            for (const auto& face : faces) result.faces.append(face.vertices);
        }
    }
    if (checkJoints) {
        QList<const SceneBrush*> neighbors;
        for (const auto* source : sources)
            if (isOpaqueJointBrush(*source)) neighbors.append(source);
        for (const auto& piece : std::as_const(pieces))
            if (isOpaqueJointBrush(piece)) neighbors.append(&piece);
        // Only restore a material inherited from the starting brush after checking the actual new face.
        // Replace spans backwards so that all offsets still refer to the parsed draft.
        for (qsizetype index = pieces.size(); index-- > 0;) {
            const auto& piece = std::as_const(pieces)[index];
            if (solidHintFaces[index].isEmpty() || !isOpaqueJointBrush(piece)) continue;
            for (qsizetype candidate = solidHintFaces[index].size(); candidate-- > 0;) {
                const auto side = solidHintFaces[index][candidate];
                const auto& face = piece.faces[side];
                // On split terrain, VHLT can drop an exterior triangle when an oblique seam
                // also carries SOLIDHINT. Keep those seam planes eligible for BSP partitioning.
                const auto n = face.inward;
                if (splitTerrain && std::max({std::abs(n.x()),std::abs(n.y()),std::abs(n.z())}) < .999999f)
                    continue;
                if (std::none_of(neighbors.cbegin(),neighbors.cend(),[&](const auto* adjacent) {
                    return adjacent != &piece && coversStrokeJoint(piece,face,*adjacent);
                })) continue;
                const auto token = brushes[index].faces[side].texture;
                result.bytes.replace(token.begin-prefix.size(),token.end-token.begin,"SOLIDHINT");
            }
        }
        if (result.bytes.size()+doc.originalBytes().size()>maxMapBytes)
            return invalid("生成后超过 MAP 大小限制。");
    }
    return result;
}
} // namespace gams
