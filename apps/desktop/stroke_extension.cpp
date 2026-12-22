#include "selection_curve.h"
#include "stroke_drag.h"
#include "brush_reshape.h"
#include "core/map_core/source.h"
#include "ui_language.h"
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <tuple>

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

// Retain real sections at the handles and near the active bend. Between them
// the XY edges interpolate linearly. Use highs and lows from the terrain rather
// than a fixed stride, which can sample the same valley on every repeated hill.
void thinTerrainPreview(QList<Station>& stations, const QList<int>& controls, int activePoint,
                        int sections, const QList<const SceneBrush*>& sources, QVector3D normal, float depth) {
    constexpr int targetSections=640;
    constexpr int focusRadius=12;
    const int window=(2*sections+targetSections-1)/targetSections;
    const int focus=controls.value(activePoint,-1);
    // The original end face is also the reference when lining up the extension.
    // Keep its first span detailed even when the selected handle is farther away.
    const int seam=std::min(controls.at(1),int(256*(stations.size()-1)/sections));
    const auto origin=stations.constFirst().center, end=origin-depth*normal;
    QList<const SceneBrush*> centerLine;
    for (const auto* b : sources) {
        if (std::max(origin.x(),end.x())<b->low.x()-epsilon || std::min(origin.x(),end.x())>b->high.x()+epsilon ||
            std::max(origin.y(),end.y())<b->low.y()-epsilon || std::min(origin.y(),end.y())>b->high.y()+epsilon) continue;
        centerLine.append(b);
    }
    QList<Station> display{stations.constFirst()};
    for (qsizetype segment=1;segment<controls.size();++segment) {
        const int last=controls[segment];
        if (last<=seam) {
            for (int i=controls[segment-1]+1;i<=last;++i) display.append(stations.at(i));
            continue;
        }
        for (int first=controls[segment-1]+1;first<last;first+=window) {
            const int stop=std::min(last,first+window);
            int low=first,high=first;
            float minimum=std::numeric_limits<float>::infinity(), maximum=-minimum;
            for (int i=first;i<stop;++i) {
                const auto distance=stations.at(i).distance;
                const float sample=depth-std::abs(depth-std::fmod(distance,2*depth));
                const float z=terrainHeightAt(centerLine,origin-sample*normal,true,0);
                if (z<minimum) { minimum=z; low=i; }
                if (z>maximum) { maximum=z; high=i; }
            }
            if (low==high) high=(first+stop)/2;
            for (int i=first;i<stop;++i)
                if (i<=seam || i==low || i==high || (focus>=0 && std::abs(i-focus)<=focusRadius))
                    display.append(stations.at(i));
        }
        display.append(stations.at(last));
    }
    stations=std::move(display);
}

// Draw the skin directly from curveSector sections, omitting internal caps.
void appendDragSection(StrokeDragMesh& mesh, const QList<QVector3D>& back, const QList<QVector3D>& front,
                       const QList<bool>& drawRail, int station, int last) {
    if (station==1) mesh.faces.append(QList<QVector3D>(back.crbegin(),back.crend()));
    if (station==last) mesh.faces.append(front);
    const bool crossLine = station==last || station%std::max(1,(last+15)/16)==0;
    for (int j=0;j<front.size();++j) {
        const auto k=(j+1)%front.size();
        mesh.faces.append({back[j],back[k],front[k],front[j]});
        if (drawRail[j]) mesh.edges.append({back[j],front[j]});
        if (station==1) mesh.edges.append({back[j],back[k]});
        if (crossLine) mesh.edges.append({front[j],front[k]});
    }
}

constexpr int batchLimit=2048;
Error tooComplex() { return invalid("续建后将超出 MAP 结构上限，请缩短路径或简化选区。"); }

struct Sector {
    qsizetype cap;
    QByteArray bytes;
    QList<QList<qsizetype>> marked;
};

struct StrokeBatches {
    StrokeExtension& result;
    const MapDocument& doc;
    const bool checkJoints;
    const std::function<bool()>& cancelled;
    qsizetype nodesLeft=maxMapNodes;
    bool splitTerrain=false;
    QList<Sector> pending;
    int count=0;
    struct Hint { qsizetype piece, side; MapSpan token; };
    QList<Hint> hints;
    QList<SceneBrush> pieces;

    // Keep the original cap order within a batch. All offsets refer to the complete
    // payload, so the adjacent brush that covers a seam can belong to another batch.
    Result<bool> flush() {
        if (pending.isEmpty()) return true;
        if (cancelled && cancelled()) return invalid("已取消。");
        std::stable_sort(pending.begin(),pending.end(),[](const Sector& a,const Sector& b){return a.cap<b.cap;});
        const QByteArray prefix="{\n\"classname\" \"worldspawn\"\n";
        QByteArray part=prefix;
        QList<QList<qsizetype>> marked;
        for (auto& sector : pending) {
            part+=sector.bytes;
            marked.append(std::move(sector.marked));
        }
        pending.clear();
        if (doc.originalBytes().size()+result.bytes.size()+part.size()-prefix.size()+1>maxMapBytes)
            return invalid("生成后超过 MAP 大小限制。");
        const auto parsed=MapDocument::parse(part+"}\n");
        if (!parsed || parsed.value().entities().size()!=1 ||
            parsed.value().entities().first().brushes.size()!=count) return invalid("无法读取续建的固体。");
        const auto& brushes=parsed.value().entities().first().brushes;
        for (qsizetype j=0;j<brushes.size();++j) {
            const auto& brush=brushes[j];
            nodesLeft-=1+brush.faces.size();
            if (nodesLeft<0) return tooComplex();
            if (checkJoints) {
                SceneBrush piece{result.owner,result.count+int(j)};
                if (!SceneBrush::mesh(parsed.value(),brush,piece))
                    return invalid("路径太窄或转角太急，无法生成闭合固体。");
                for (const auto& face : std::as_const(piece.faces)) result.faces.append(face.vertices);
                const auto base=result.bytes.size()-prefix.size();
                for (const auto side : std::as_const(marked).at(j)) {
                    const auto token=brush.faces[side].texture;
                    hints.append({pieces.size(),side,{base+token.begin,base+token.end}});
                }
                pieces.append(std::move(piece));
            } else {
                QList<BrushPolygon> faces; QVector3D low,high;
                if (!meshBrushPlanes(brush,faces,low,high))
                    return invalid("路径太窄或转角太急，无法生成闭合固体。");
                for (const auto& face : faces) result.faces.append(face.vertices);
            }
        }
        result.bytes.append(part.constData()+prefix.size(),part.size()-prefix.size());
        result.batchCounts.append(count);
        result.count+=count;
        count=0;
        return true;
    }

    // Prefer a boundary across the entire width. If a single row is wider than
    // the batch limit, split between source caps, never through a folded pair.
    Result<bool> appendRow(QList<Sector>& row,int total) {
        if (count+total>batchLimit) {
            if (auto done=flush(); !done) return done.error();
        }
        count+=total;
        pending.append(std::move(row));
        row.clear();
        return true;
    }

    Result<bool> finish(const QList<const SceneBrush*>& sources) {
        if (auto done=flush(); !done) return done.error();
        if (hints.isEmpty()) return true;
        QList<const SceneBrush*> neighbors;
        for (const auto* source : sources)
            if (isOpaqueJointBrush(*source)) neighbors.append(source);
        for (const auto& piece : std::as_const(pieces))
            if (isOpaqueJointBrush(piece)) neighbors.append(&piece);
        MapReplacements changes;
        for (const auto& hint : std::as_const(hints)) {
            if (cancelled && cancelled()) return invalid("已取消。");
            const auto& piece=pieces.at(hint.piece);
            if (!isOpaqueJointBrush(piece)) continue;
            const auto& face=piece.faces[hint.side];
            // VHLT can drop an exterior triangle at an oblique SOLIDHINT seam on split terrain.
            const auto n=face.inward;
            if (splitTerrain && std::max({std::abs(n.x()),std::abs(n.y()),std::abs(n.z())})<.999999f) continue;
            if (std::any_of(neighbors.cbegin(),neighbors.cend(),[&](const auto* adjacent) {
                return adjacent!=&piece && coversStrokeJoint(piece,face,*adjacent);
            })) changes.insert(hint.token.begin,{hint.token,"SOLIDHINT"});
        }
        if (!changes.isEmpty()) {
            const auto bytes=rewriteMapSpans(result.bytes,0,changes);
            if (!bytes || bytes.value().size()+doc.originalBytes().size()+1>maxMapBytes)
                return invalid("生成后超过 MAP 大小限制。");
            result.bytes=bytes.value();
        }
        return true;
    }
};

Result<StrokeExtension> buildExtension(const MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                       const QList<QPointF>& path, double pickDistance, bool allowSolidHint,
                                       const QString& activeTexture, StrokeDragMesh* drag,
                                       StrokeDragCache* cache = nullptr, const std::function<bool()>& cancelled = {},
                                       int activePoint = -1) {
    if (keys.isEmpty()) return invalid("请选择固体，再从外侧边缘向外画线。");
    if (path.size()<2) return invalid("笔画太短，请从边缘向外拖远一点。");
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
    if (path[0]==path[1]) return invalid("路径中有重合的点。");
    const QVector3D pen(path.first()), initial=QVector3D(path[1]-path[0]).normalized();
    QVector3D normal, origin;
    double best=std::numeric_limits<double>::infinity();
    bool wrongDirection=false;
    for (const auto* brush : sources) for (const auto& face : brush->faces) {
        if (std::abs(face.inward.z())>.0001f) continue;
        const auto outward=horizontal(-face.inward).normalized(), across=left(outward);
        const float alignment=dot(initial,outward);
        // A nearby exposed face facing the wrong way can explain a miss, but cannot win.
        if (alignment<=.05f && (wrongDirection || std::isfinite(best))) continue;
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
        if (!exposed) continue;
        if (alignment<=.05f) { wrongDirection=true; continue; }
        best=score;
        normal=outward;
        origin=anchor;
    }
    if (!std::isfinite(best) && wrongDirection)
        return invalid("第一段没有向外。把第二个点拖到选区外，别沿着边画。");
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
    QList<int> controls{0};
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
        // Even the smallest closed brush consumes one brush node and four face nodes.
        if ((stations.size()-1+steps)*caps.size()>maxMapNodes/5) return tooComplex();
        for (int j=1;j<=steps;++j) {
            const float t=float(j)/steps;
            stations.append({previous+t*delta,(1-t)*start.across+t*endAcross,start.distance+t*length});
        }
        if (drag && terrain) controls.append(int(stations.size()-1));
        previous=end;
    }
    const auto sectionCount=int((stations.size()-1)*caps.size());
    const bool compact=drag && terrain && sectionCount>2048;
    int segment=1;
    QList<QPainterPath> footprints;
    QList<QRectF> bounds;
    constexpr int blockSize=64;
    QList<QRectF> blocks;
    for (int i=1;i<stations.size();++i) {
        const auto& a=stations[i-1]; const auto& b=stations[i];
        QPolygonF quad;
        for (auto p : {a.center-halfWidth*a.across,b.center-halfWidth*b.across,
                       b.center+halfWidth*b.across,a.center+halfWidth*a.across}) {
            if (dot(p-origin,normal)<-epsilon || !std::isfinite(p.x()) || !std::isfinite(p.y()))
                return invalid("路径折回选区或超出地图范围。");
            quad.append(p.toPointF());
        }
        for (int k=0;k<4;++k) {
            const auto ab=quad[(k+1)%4]-quad[k], bc=quad[(k+2)%4]-quad[(k+1)%4];
            if (ab.x()*bc.y()-ab.y()*bc.x()<=.0001) return invalid("转角内侧重叠，请加大转弯半径。");
        }
        if (compact) {
            // Within a control span both outer rails are linear interpolations.
            // Check every slice for folds above, then test its complete span for
            // crossings. The final MAP build still tests every pair of strips.
            if (i!=controls.at(segment)) continue;
            const auto& first=stations.at(controls.at(segment-1));
            quad[0]=(first.center-halfWidth*first.across).toPointF();
            quad[3]=(first.center+halfWidth*first.across).toPointF();
            ++segment;
        }
        QPainterPath strip; strip.addPolygon(quad); strip.closeSubpath();
        // Keep intersections across all batches, but skip distant stretches of long strokes.
        const auto box=strip.boundingRect().adjusted(-epsilon,-epsilon,epsilon,epsilon);
        const int end=int(footprints.size())-1;
        for (int start=0;start<end;start+=blockSize) {
            if (!box.intersects(blocks.at(start/blockSize))) continue;
            for (int k=start;k<std::min(end,start+blockSize);++k)
                if (box.intersects(bounds.at(k)) && strip.intersects(footprints.at(k)))
                    return invalid("笔画与前面的山段相交，请拉开路径。");
        }
        if (footprints.size()%blockSize==0) blocks.append(box);
        else blocks.last()|=box;
        bounds.append(box);
        footprints.append(strip);
    }
    if (drag) {
        drag->sections=sectionCount;
        // Validate the full path above. Only the display mesh may skip intermediate samples.
        if (compact)
            thinTerrainPreview(stations,controls,activePoint,drag->sections,sources,normal,depth);
        const auto visibleSections=(stations.size()-1)*caps.size();
        drag->faces.reserve(4*visibleSections);
        drag->edges.reserve(4*visibleSections);
    }
    if (cache) {
        StrokeDragCache next{result.document,result.revision,keys,origin,normal};
        const bool sameSource=cache->document==result.document && cache->revision==result.revision &&
            cache->keys==keys && cache->origin==origin && cache->normal==normal;
        const auto& prior=std::as_const(cache->sections);
        qsizetype old=0;
        next.sections.reserve(stations.size()-1);
        for (qsizetype i=1;i<stations.size();++i) {
            const auto& s=stations.at(i);
            // Moving a bend may change the number of steps and every following height sample.
            // For flat shapes only the actual position and orientation affect the section.
            if (terrain) {
                while (old<prior.size() && prior[old].distance<s.distance) ++old;
            } else old=i-1;
            if (sameSource && old<prior.size() && prior[old].center==s.center && prior[old].across==s.across &&
                (!terrain || prior[old].distance==s.distance) && prior[old].fronts.size()==caps.size()) {
                next.sections.append(prior[old]);
                drag->reusedSections+=int(caps.size());
            } else next.sections.append(StrokeDragCache::Section{s.center,s.across,s.distance});
        }
        *cache=std::move(next);
    }
    std::set<std::tuple<float,float,float,bool>> rails;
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
    const bool checkJoints=allowSolidHint &&
        draft.firstValue(result.owner,"classname").compare("worldspawn",Qt::CaseInsensitive)==0 &&
        std::any_of(caps.cbegin(),caps.cend(),[](const CapFace& cap) {
            return std::any_of(cap.brush->faces.cbegin(),cap.brush->faces.cend(),[](const BrushSurface& face) {
                return face.texture.compare("SOLIDHINT",Qt::CaseInsensitive)==0;
            });
        });
    StrokeBatches batches{result,doc,checkJoints,cancelled};
    if (!drag) {
        batches.nodesLeft-=doc.diagnostics().size();
        for (const auto& entity : doc.entities()) {
            batches.nodesLeft-=1+entity.pairs.size();
            for (const auto& brush : entity.brushes) batches.nodesLeft-=1+brush.faces.size();
        }
        if ((stations.size()-1)*caps.size()>batches.nodesLeft/5) return tooComplex();
    }
    struct CapState {
        QList<QVector3D> back;
        QList<bool> top, drawRail;
        QList<QList<const SceneBrush*>> columns;
    };
    QList<CapState> states;
    states.reserve(caps.size());
    qsizetype cachedCandidates=0;
    for (const auto& cap : std::as_const(caps)) {
        const auto& first=cap.face->vertices;
        auto& state=states.emplaceBack();
        state.back=first;
        for (auto v : first) {
            state.top.append(terrain && std::any_of(first.begin(),first.end(),[&](auto other) {
                return (horizontal(v-other)).length()<epsilon && other.z()<v.z()-epsilon;
            }));
            if (drag) state.drawRail.append(rails.emplace(v.x(),v.y(),v.z(),state.top.last()).second);
            if (terrain) {
                // Avoid retaining a quadratic number of pointers for overlapping caps.
                if (cachedCandidates>=maxMapNodes) {
                    state.columns.append(sources);
                    continue;
                }
                // Samples travel back and forth over this one line in the source.
                // Reject brushes outside its XY bounds once instead of at every step.
                const auto end=v-depth*normal;
                QList<const SceneBrush*> candidates;
                for (const auto* b : std::as_const(sources)) {
                    if (std::max(v.x(),end.x())<b->low.x()-epsilon || std::min(v.x(),end.x())>b->high.x()+epsilon ||
                        std::max(v.y(),end.y())<b->low.y()-epsilon || std::min(v.y(),end.y())>b->high.y()+epsilon) continue;
                    candidates.append(b);
                }
                cachedCandidates+=candidates.size();
                state.columns.append(std::move(candidates));
            }
        }
    }

    // Advance all caps together. Flushing a batch never restarts a height sample or
    // recomputes the miter at a bend: the previous front is the next row's back.
    QList<Sector> row;
    for (int i=1;i<stations.size();++i) {
        if (cancelled && cancelled()) return invalid("已取消。");
        const auto& s=stations.at(i);
        const auto& prev=stations.at(i-1);
        const auto tangent=(s.center-prev.center).normalized();
        const float sample=depth-std::abs(depth-std::fmod(s.distance,2*depth));
        auto* fronts=cache ? &cache->sections[i-1].fronts : nullptr;
        int rowCount=0;
        for (qsizetype c=0;c<caps.size();++c) {
            const auto& cap=caps.at(c);
            auto& state=states[c];
            const auto& first=cap.face->vertices;
            QList<QVector3D> front;
            if (fronts && c<fronts->size()) front=fronts->at(c);
            else {
                front.reserve(first.size());
                for (int j=0;j<first.size();++j) {
                    const auto v=first[j];
                    auto p=s.center+dot(v-origin,across)*s.across;
                    p.setZ(terrain ? terrainHeightAt(state.columns.at(j),horizontal(v)-sample*normal,state.top.at(j),v.z()) : v.z());
                    front.append(p);
                }
                if (fronts) fronts->append(front);
            }
            if (drag) {
                appendDragSection(*drag,state.back,front,state.drawRail,i,int(stations.size()-1));
            } else {
                StrokeSectorMaterials materials{fallbackTexture,terrain};
                const auto bytes=curveSector(*cap.brush,doc,originals[cap.brush->index],state.back+front,
                                             origin,.5f*(prev.center+s.center),dot(normal,tangent),dot(across,tangent),&materials);
                if (!bytes) return bytes.error();
                const int count=int(materials.solidHintFaces.size());
                if (rowCount+count>batchLimit) {
                    if (auto added=batches.appendRow(row,rowCount); !added) return added.error();
                    rowCount=0;
                }
                rowCount+=count;
                batches.splitTerrain |= count>1;
                row.append(Sector{c,bytes.value(),std::move(materials.solidHintFaces)});
            }
            state.back=std::move(front);
        }
        if (!drag) {
            if (auto added=batches.appendRow(row,rowCount); !added) return added.error();
        }
    }
    if (!drag) {
        if (auto done=batches.finish(sources); !done) return done.error();
    }
    return result;
}
} // namespace

Result<StrokeDragMesh> previewStrokeDrag(const MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                         const QList<QPointF>& path, double pickDistance, StrokeDragCache* cache,
                                         int activePoint) {
    StrokeDragMesh mesh;
    const auto result=buildExtension(draft,scene,keys,path,pickDistance,false,{},&mesh,cache,{},activePoint);
    if (!result) return result.error();
    return mesh;
}

Result<StrokeExtension> extendAlongStroke(const MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                          const QList<QPointF>& path, double pickDistance, bool allowSolidHint,
                                          const QString& activeTexture,const std::function<bool()>& cancelled) {
    return buildExtension(draft,scene,keys,path,pickDistance,allowSolidHint,activeTexture,nullptr,nullptr,cancelled);
}
} // namespace gams
