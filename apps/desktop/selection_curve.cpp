#include "selection_curve.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include <QPointF>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <tuple>

namespace gams {
namespace {
QVector3D lateral(QVector3D v) { return {-v.y(), v.x(), 0}; }
float dot(QVector3D a, QVector3D b) { return QVector3D::dotProduct(a,b); }
Error problem(const char* text) { return {"curve.selection", uiText(text), "MAP"}; }

struct Cap {
    QVector3D center, outward;
    QList<QPointF> profile; // Local horizontal offset and height about the face centre.
    float aspect;
};
QList<Cap> caps(const SceneBrush& brush) {
    QList<Cap> result;
    for (const auto& face : brush.faces) {
        if (std::abs(face.inward.z()) > .0001f || face.vertices.size() < 3) continue;
        Cap cap{};
        cap.outward = QVector3D(-face.inward.x(), -face.inward.y(), 0).normalized();
        for (auto v : face.vertices) cap.center += v;
        cap.center /= float(face.vertices.size());
        float width = 0, depth = 0;
        for (auto v : face.vertices) {
            const auto delta = v - cap.center;
            const auto offset = dot(delta, lateral(cap.outward));
            cap.profile.append({offset, delta.z()});
            width = std::max(width, std::abs(offset));
        }
        for (const auto& side : brush.faces)
            for (auto v : side.vertices) depth = std::max(depth, dot(cap.center - v, cap.outward));
        if (width < .001f || depth < .001f) continue;
        cap.aspect = depth / (2 * width);
        result.append(cap);
    }
    return result;
}
void sortSection(QList<QPointF>& profile) {
    std::sort(profile.begin(), profile.end(), [](QPointF a, QPointF b) {
        return std::atan2(a.y(),a.x()) < std::atan2(b.y(),b.x());
    });
}
struct Path {
    QVector3D a, b, start, finish;
    double angle{}, signedRadius{}; // A zero radius selects a cubic between staggered ends.
    float bulge{};
    CurveRoute route{CurveRoute::Arc};
    struct Frame { QVector3D center, tangent; };
    Frame at(double fraction) const {
        if (fraction == 0.) return {a,start};
        if (fraction == 1.) return {b,finish};
        const float t = float(fraction), u = 1-t;
        if (route == CurveRoute::Direct) return {u*a+t*b, (u*start+t*finish).normalized()};
        if (signedRadius != 0.) {
            const float s = float(std::sin(angle*fraction)), c = float(std::cos(angle*fraction));
            return {a + float(signedRadius)*(s*start + (1-c)*lateral(start)), c*start + s*lateral(start)};
        }
        const float handle = QVector3D(b.x()-a.x(), b.y()-a.y(), 0).length() * (route == CurveRoute::SBend ? 1.f/3.f : 2.f/3.f);
        const auto p = a + start*handle, q = b - finish*handle;
        if (route == CurveRoute::SBend) {
            // Two opposite lobes, each tangent to the underlying cubic at the end faces.
            const auto normal = lateral(QVector3D(b.x()-a.x(),b.y()-a.y(),0).normalized());
            const double phase = std::numbers::pi*fraction;
            const double s = std::sin(phase), s2 = std::sin(2*phase);
            const float wave = float(s2*s*s);
            const float slope = float(std::numbers::pi*(2*std::cos(2*phase)*s*s+s2*s2));
            auto tangent = 3*u*u*(p-a) + 6*u*t*(q-p) + 3*t*t*(b-q) + normal*(bulge*slope);
            tangent.setZ(0);
            return {u*u*u*a + 3*u*u*t*p + 3*u*t*t*q + t*t*t*b + normal*(bulge*wave),
                    tangent.normalized()};
        }
        const auto offset = lateral(start)*bulge;
        const auto center = u*u*u*a + 3*u*u*t*p + 3*u*t*t*q + t*t*t*b + 16*u*u*t*t*offset;
        auto tangent = 3*u*u*(p-a) + 6*u*t*(q-p) + 3*t*t*(b-q) + 32*u*t*(u-t)*offset;
        tangent.setZ(0);
        return {center, tangent.normalized()};
    }
};
struct Sweep { Path path; QList<QPointF> first, last; };

Result<Sweep> chooseSweep(const SceneBrush& source, const SceneBrush* target, int radius, bool right,
                          CurveRoute route, int swing) {
    const auto starts = caps(source);
    if (starts.isEmpty()) return problem("请选择带竖直端面的固体。");
    if (!target) {
        // Prefer the long horizontal axis, pointing towards positive X (then Y) on ties.
        const auto cap = std::max_element(starts.cbegin(), starts.cend(), [](const Cap& a, const Cap& b) {
            return std::tuple(a.aspect,a.outward.x(),a.outward.y()) < std::tuple(b.aspect,b.outward.x(),b.outward.y());
        });
        double edge = 0;
        for (auto v : cap->profile) edge = std::max(edge, right ? -v.x() : v.x());
        const int sign = right ? -1 : 1;
        return Sweep{{cap->center,cap->center,cap->outward,cap->outward,sign*2*std::numbers::pi,sign*(radius+edge)},
                     cap->profile,cap->profile};
    }
    const auto ends = caps(*target);
    double best = -std::numeric_limits<double>::infinity();
    float bestGap = std::numeric_limits<float>::infinity();
    Sweep chosen;
    for (const auto& a : starts) for (const auto& b : ends) {
        if (a.profile.size() != b.profile.size()) continue;
        const auto delta = b.center-a.center;
        const QVector3D horizontal(delta.x(),delta.y(),0);
        const float gap = horizontal.length();
        if (gap < .01f) continue;
        const auto start = a.outward, finish = -b.outward;
        const float forward = dot(horizontal,start), arrival = dot(horizontal,finish);
        if (route != CurveRoute::Arc) {
            // The full opposite face must be outside the plane at both ends.
            auto clearance = [](const Cap& end, const Cap& plane) {
                const float center = dot(end.center-plane.center,plane.outward);
                const float along = dot(lateral(end.outward),plane.outward);
                return std::all_of(end.profile.begin(),end.profile.end(),
                    [&](QPointF p){ return center + p.x()*along > .001; });
            };
            if (!clearance(b,a) || !clearance(a,b)) continue;
            const double score = std::min(forward,arrival)/gap;
            if (score < best || (score == best && gap >= bestGap)) continue;
            bestGap = gap;
            best = score;
            Path path{a.center,b.center,start,finish};
            path.route = route;
            int amplitude = swing;
            if (amplitude < 0) {
                double halfWidth = .001;
                for (const auto* cap : {&a,&b})
                    for (auto point : cap->profile) halfWidth = std::max(halfWidth,std::abs(point.x()));
                amplitude = int(std::min(.085*gap, gap*gap/(150.*halfWidth)));
            }
            // The maximum of sin(2x) sin²(x) is 3 sqrt(3) / 8.
            path.bulge = float(amplitude * (right ? -1 : 1) * 8 / (3*std::sqrt(3.)));
            chosen = {path,a.profile,b.profile};
            continue;
        }
        const float across = dot(horizontal,lateral(start));
        const float alignment = dot(start,finish);
        const float turn = dot(lateral(start),finish);
        if (alignment < -.999f) {
            if ((right ? -across : across) <= .01f) continue;
        } else if (forward < -.01f || arrival < -.01f || (right ? turn : -turn) > .001f) continue;
        Path path{a.center,b.center,start,finish};
        const auto radii = lateral(start)-lateral(finish);
        if (radii.lengthSquared() > .00001f) {
            const double r = dot(horizontal,radii)/radii.lengthSquared();
            if ((horizontal-float(r)*radii).length() < .005f && std::abs(delta.z()) < .005f &&
                (right ? r < 0 : r > 0)) {
                path.signedRadius = r;
                path.angle = (right ? -1 : 1)*std::acos(std::clamp(double(alignment),-1.,1.));
            }
        } else if (std::abs(across) < .01f) {
            path.bulge = (right ? -1.f : 1.f)*gap*.12f;
        }
        const double score = std::min(a.aspect,b.aspect) + (path.signedRadius != 0. ? .1 : 0.) - gap*.000001;
        if (score <= best) continue;
        best = score;
        chosen = {path,a.profile,b.profile};
    }
    if (!std::isfinite(best)) return problem("找不到可连接的竖直端面。请选择两个分开的固体，端面的顶点数应相同。");
    // The target face points out of its brush, opposite the arriving tangent.
    for (auto& v : chosen.last) v.setX(-v.x());
    sortSection(chosen.first);
    sortSection(chosen.last);
    // Match cyclic order even if a slanted profile crosses the angle sort's seam.
    const auto n = chosen.first.size();
    auto cost = [&](qsizetype shift) {
        double total = 0;
        for (qsizetype i=0;i<n;++i) {
            const auto d = chosen.first[i]-chosen.last[(i+shift)%n];
            total += QPointF::dotProduct(d,d);
        }
        return total;
    };
    qsizetype shift=0;
    double minCost=cost(0);
    for (qsizetype i=1;i<n;++i) {
        const auto value=cost(i);
        if (value < minCost) { minCost=value; shift=i; }
    }
    std::rotate(chosen.last.begin(), chosen.last.begin()+shift, chosen.last.end());
    return chosen;
}
}
 
Result<SelectionCurve> makeSelectionCurve(const MapDraft& draft, const SceneBrush& source, const SceneBrush* target,
                                          int radius, int segments, bool right, CurveRoute route, int swing) {
    if (segments < 3 || segments > 128 || (!target && (radius < 1 || radius > 32768)))
        return problem("弯道参数超出范围。");
    if (target && route == CurveRoute::SBend && (swing < -1 || swing > 32768))
        return problem("弯道参数超出范围。");
    if (target && route == CurveRoute::Direct) segments = 1;
    const auto sweep = chooseSweep(source,target,radius,right,route,swing);
    if (!sweep) return sweep.error();
    const auto& [path, first, last] = sweep.value();
    const auto& doc = draft.document();
    const auto& brush = doc.entities()[draft.rowOfEntity(source.entity)].brushes[source.index];
    auto section = [&](const Path::Frame& frame, double t) {
        QList<QVector3D> points;
        for (qsizetype i=0;i<first.size();++i) {
            const auto v = (1.-t)*first[i] + t*last[i];
            points.append(frame.center + lateral(frame.tangent)*float(v.x()) + QVector3D(0,0,float(v.y())));
        }
        return points;
    };
    SelectionCurve result;
    if (path.route == CurveRoute::SBend) result.swing = qRound(std::abs(path.bulge)*3*std::sqrt(3.)/8);
    auto prev = path.at(0);
    auto back = section(prev,0);
    for (int i=1;i<=segments;++i) {
        const double t = double(i)/segments;
        const auto next = path.at(t);
        const auto front = section(next,t);
        if (path.route == CurveRoute::SBend && i < segments) {
            for (auto v : front)
                if (dot(v-path.a,path.start) <= .001f || dot(path.b-v,path.finish) <= .001f)
                    return problem("S 弯过紧，请减小弯曲幅度或增大固体间距。");
        }
        for (qsizetype j=0;j<back.size();++j) {
            // Crossing sections would introduce overlaps or leave holes at a tight bend.
            if (dot(front[j]-prev.center,prev.tangent) <= .001f || dot(next.center-back[j],next.tangent) <= .001f)
                return problem(route == CurveRoute::SBend ? "S 弯过紧，请减小弯曲幅度或增大固体间距。" : "弯道过紧或端面相交。请增大间距、调整分段或切换方向。");
        }
        const auto mid = path.at((i-.5)/segments);
        const auto bytes = curveSector(source,doc,brush,back+front,path.a,mid.center,
                                      dot(path.start,mid.tangent),dot(lateral(path.start),mid.tangent));
        if (!bytes) return bytes.error();
        result.brushes += bytes.value();
        back=front;
        prev=next;
    }
    const auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n"+result.brushes+"}\n");
    if (!parsed || parsed.value().region()!=MapRegion::Known ||
        parsed.value().entities().first().brushes.size()!=segments) return problem("无法读取生成的弯道。");
    for (const auto& piece : parsed.value().entities().first().brushes) {
        QList<BrushPolygon> faces;
        QVector3D lo,hi;
        if (!meshBrushPlanes(piece,faces,lo,hi)) return problem("弯道无法形成闭合笔刷。");
        for (const auto& face : faces) for (qsizetype i=0;i<face.vertices.size();++i)
            result.edges.append({face.vertices[i],face.vertices[(i+1)%face.vertices.size()]});
    }
    return result;
}

Result<MapDocument> appendCurveBrushes(const MapDocument& input, const QByteArray& brushes) {
    if (brushes.isEmpty()) return input;
    for (const auto& entity : input.entities()) for (const auto& pair : entity.pairs) {
        if (input.view(pair.key)!="classname" || input.view(pair.value)!="worldspawn") continue;
        if (entity.region!=MapRegion::Known) return problem("无法向编译副本的 worldspawn 加入弯道。");
        auto bytes=input.originalBytes();
        if (bytes.size()+brushes.size()+1>maxMapBytes) return problem("生成后超过 MAP 大小限制。");
        bytes.insert(entity.span.end-1,"\n"+brushes);
        return MapDocument::parse(bytes);
    }
    return problem("无法向编译副本的 worldspawn 加入弯道。");
}
}
