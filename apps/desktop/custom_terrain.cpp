#include "custom_terrain.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <map>

namespace gams {
namespace {
using P = PrimitivePoint;
struct KindLabel { const char* id; const char* label; };
constexpr KindLabel kinds[] = {{"auto","自动识别"},{"object","普通对象"},{"mountain","山体"},
    {"cliff","岩壁"},{"road","路面"},{"ramp","斜坡"},{"river","河床"},{"tunnel","隧道"},{"cave","洞穴通道"}};
bool passage(TerrainKind k) { return k == TerrainKind::Tunnel || k == TerrainKind::Cave; }
P point(QVector3D v) {
    // Suppress float intersection noise before comparing shared boundaries.
    P p{v.x(),v.y(),v.z()};
    for (auto& x : p) if (std::abs(x-std::round(x)) < .0001) x = std::round(x);
    return p;
}
P between(const P& a, const P& b, double t) {
    return {std::lerp(a[0],b[0],t),std::lerp(a[1],b[1],t),std::lerp(a[2],b[2],t)};
}
P normal(const P& a, const P& b, const P& c) {
    P n{};
    for (int i = 0; i < 3; ++i) {
        int j = (i+1)%3, k = (i+2)%3;
        n[i] = (b[j]-a[j])*(c[k]-a[k])-(b[k]-a[k])*(c[j]-a[j]);
    }
    return n;
}
double dot(const P& a, const P& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
P minus(const P& a, const P& b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }

// Intersect a polygon with a longitudinal slab. Use the same ordered edge
// calculation on both sides of each seam, even for reverse winding.
QList<P> cut(QList<P> face, int axis, double from, double to) {
    for (double edge : {from,to}) {
        if (face.isEmpty()) break;
        QList<P> clipped;
        auto a = face.last();
        for (auto b : std::as_const(face)) {
            if ((a[axis] < edge && b[axis] > edge) || (a[axis] > edge && b[axis] < edge)) {
                const auto& lo = a[axis] < b[axis] ? a : b;
                const auto& hi = a[axis] < b[axis] ? b : a;
                auto at = between(lo,hi,(edge-lo[axis])/(hi[axis]-lo[axis]));
                at[axis] = edge;
                clipped.append(at);
            }
            if (edge == from ? b[axis] >= edge : b[axis] <= edge) clipped.append(b);
            a = b;
        }
        face = std::move(clipped);
    }
    return face;
}

// A short river can be wider than it is long. Test both horizontal axes.
int riverAxis(const QList<BrushClipboard::TerrainTriangle>& surface) {
    int best = -1, bestRows = 0;
    for (int axis : {0,1}) {
        std::map<int,std::map<int,double>> slices;
        for (const auto& tri : surface)
            for (const auto& p : tri)
                slices[qRound(p[axis]*100)][qRound(p[1-axis]*100)] = p[2];
        int valley = 0, rows = 0;
        for (const auto& [x,line] : slices) {
            if (line.size() < 3) continue;
            ++rows;
            double bed = line.begin()->second;
            for (auto [y,z] : line) bed = std::min(bed,z);
            if (std::min(line.begin()->second,line.rbegin()->second)-bed > 1.) ++valley;
        }
        if (rows >= 2 && valley*2 > rows && valley > bestRows) {
            bestRows = valley;
            best = axis;
        }
    }
    return best;
}

struct Station {
    double center, scale, offset, lift, depth;
};
Station station(const CustomTerrain& t,int k) {
    const auto& s = t.sections[k];
    const auto a = k == 0 || k == 6 ? PassageAdjustment{} : t.points[k-1];
    const auto r = k == 0 || k == 6 ? RiverAdjustment{} : t.river.points[k-1];
    const bool bed = t.kind == TerrainKind::River;
    const double grade = std::tan(t.incline*std::numbers::pi/180.)*t.span*t.length/100.*k/6.;
    return {(s[0]+s[1])*.5, (bed ? r.widthPercent : a.widthPercent)*.01,
            double(bed ? r.offset : a.offset), grade+a.rise, bed ? r.depthPercent*.01 : 1.};
}

struct Sweep {
    const CustomTerrain& t;
    P low, high;
    double floor;
    int axis, across, count;
    // A common projective map in every slab keeps planar faces planar for
    // arbitrary solid brushes, including the roof panels of a tunnel.
    P transform(P p, int k, double from, double to) const {
        const auto a = station(t,k), b = station(t,count == 1 ? 6 : k+1);
        const double u = std::clamp((p[axis]-from)/(to-from),0.,1.);
        const double scale = 1./std::lerp(1./a.scale,1./b.scale,u);
        const double v = u*scale/b.scale;
        const double mid = (low[across]+high[across])*.5;
        double weight = 1.;
        if (t.flatSurface && t.kind == TerrainKind::River) {
            const double half = (high[across]-low[across])*.5;
            weight = std::clamp(1.-std::abs(p[across]-mid)/half,0.,1.);
        }
        const double y0 = a.center*(1-a.scale)*t.width*.01+a.offset;
        const double y1 = b.center*(1-b.scale)*t.width*.01+b.offset;
        p[axis] = low[axis]+(from-low[axis]+(to-from)*v)*t.length*.01;
        p[across] = mid+(p[across]-mid)*scale*t.width*.01 + std::lerp(y0,y1,v);
        const double lift = std::lerp(a.lift,b.lift,v);
        const double depth = std::lerp(a.depth,b.depth,v);
        p[2] = low[2]+t.surfaceHeight(p[2]-low[2],scale,depth,lift,weight);
        return p;
    }
};

QByteArray mapping(const MapDocument& doc, const MapFace& face) {
    auto start = face.texture.begin;
    if (start > 0 && doc.view({start-1,start}) == "\"") --start;
    return doc.view({start,face.span.end}).toByteArray().trimmed();
}
QByteArray plane(const P& a, const P& b, const P& c, const QByteArray& suffix) {
    return "( "+mapVectorBytes(a)+" ) ( "+mapVectorBytes(b)+" ) ( "+mapVectorBytes(c)+" ) "+suffix+"\n";
}
Error invalidShape() { return {"shape.deform",uiText("无法生成有效固体，请减小调整幅度或更换纵向轴。"),{}}; }

// A clipped triangular roof may become a quadrilateral. Triangulate it
// again, keeping the original roof, base and exterior side materials.
QByteArray columns(const Sweep& sweep, const QList<P>& polygon, const SceneBrush& mesh,
                   const QList<QByteArray>& materials, int k, double from, double to) {
    int roof = 0, base = 0;
    for (int i = 0; i < mesh.faces.size(); ++i) {
        if (mesh.faces[i].inward.z() < 0) roof = i;
        if (mesh.faces[i].inward.z() > 0) base = i;
    }
    QByteArray out;
    for (int j = 2; j < polygon.size(); ++j) {
        std::array<P,3> src{polygon[0],polygon[j-1],polygon[j]};
        if (std::abs(normal(src[0],src[1],src[2])[2]) < 1e-7) continue;
        std::array<P,3> top, bottom;
        for (int m = 0; m < 3; ++m) {
            top[m] = sweep.transform(src[m],k,from,to);
            bottom[m] = top[m];
            bottom[m][2] = sweep.floor;
        }
        out += "{\n" + plane(top[0],top[1],top[2],materials[roof]) +
                       plane(bottom[0],bottom[2],bottom[1],materials[base]);
        for (int m = 0; m < 3; ++m) {
            const int next = (m+1)%3;
            int side = roof;
            for (int f = 0; f < mesh.faces.size(); ++f) {
                const auto& face = mesh.faces[f];
                if (face.inward.z() != 0) continue;
                const auto n = point(face.inward);
                const auto origin = point(face.vertices.first());
                if (std::abs(dot(n,minus(src[m],origin))) < .002 &&
                    std::abs(dot(n,minus(src[next],origin))) < .002) {
                    side = f;
                    break;
                }
            }
            out += plane(top[m],bottom[m],bottom[next],materials[side]);
        }
        out += "}\n";
    }
    return out;
}

QByteArray solid(const Sweep& sweep, const SceneBrush& mesh, const QList<QByteArray>& materials,
                 int k, double from, double to) {
    QByteArray out = "{\n";
    const int axis = sweep.axis;
    for (int f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        QList<P> src;
        for (auto p : face.vertices) src.append(point(p));
        src = cut(src,axis,from,to);
        for (int i = 2; i < src.size(); ++i) {
            const auto n = normal(src[0],src[i-1],src[i]);
            if (dot(n,n) < 1e-12) continue;
            auto a = sweep.transform(src[0],k,from,to);
            auto b = sweep.transform(src[i-1],k,from,to);
            auto c = sweep.transform(src[i],k,from,to);
            if (dot(n,point(face.inward)) < 0) std::swap(b,c);
            out += plane(a,b,c,materials[f]);
            break;
        }
    }
    for (double edge : {from,to}) {
        if (edge <= mesh.low[axis]+.0001 || edge >= mesh.high[axis]-.0001) continue;
        P a{};
        a[axis] = edge;
        a = sweep.transform(a,k,from,to);
        auto b = a, c = a;
        b[(axis+1)%3] += 16;
        c[(axis+2)%3] += edge == from ? 16 : -16;
        out += plane(a,b,c,materials.first());
    }
    return out+"}\n";
}
} // namespace

QString terrainKindName(TerrainKind kind) {
    return uiText(kinds[int(kind)].label);
}
QByteArray terrainKindId(TerrainKind kind) { return kinds[int(kind)].id; }
TerrainKind terrainKindFromId(QByteArrayView id) {
    for (int i = 0; i < int(std::size(kinds)); ++i)
        if (id == QByteArrayView(kinds[i].id)) return TerrainKind(i);
    return TerrainKind::Object;
}

TerrainKind detectTerrain(const BrushClipboard& clip) {
    const auto bytes = clip.bytes();
    const auto surface = clip.terrainSurface();
    if (!surface.isEmpty()) {
        const auto size = clip.halfSize();
        const int axis = size.x() >= size.y() ? 0 : 1;
        const auto low = point(clip.center()-size);
        const auto high = point(clip.center()+size);
        double minZ = high[2], maxZ = low[2];
        std::map<int,std::map<int,double>> slices;
        for (const auto& triangle : surface)
            for (const auto& p : triangle) {
                minZ = std::min(minZ,p[2]);
                maxZ = std::max(maxZ,p[2]);
                slices[qRound(p[axis]*100)][qRound(p[1-axis]*100)] = p[2];
            }
        if (maxZ-minZ < .001) return TerrainKind::Road;
        if (bytes.contains("// GAMS-PRIMITIVE cliff") || bytes.contains("// GAMS-PRIMITIVE freehand-cliff"))
            return TerrainKind::Cliff;
        if (bytes.contains("// GAMS-PRIMITIVE mountain") || bytes.contains("// GAMS-PRIMITIVE freehand-mountain"))
            return TerrainKind::Mountain;
        if (riverAxis(surface) >= 0) return TerrainKind::River;
        if (bytes.contains("// GAMS-PRIMITIVE terrain-section")) return TerrainKind::Ramp;
        if (size[axis] >= 2*size[1-axis] && maxZ-minZ >= size[1-axis]*1.5)
            return TerrainKind::Cliff;
        const auto& start = slices.begin()->second;
        const auto& end = slices.rbegin()->second;
        if (std::abs(start.begin()->second-end.begin()->second) > (maxZ-minZ)*.8)
            return TerrainKind::Ramp;
        return TerrainKind::Mountain;
    }
    BrushScene scene;
    clip.appendPreview(scene);
    if (scene.brushes.size() == 1) {
        const auto& brush = scene.brushes.first();
        const auto size = brush.high-brush.low;
        const double breadth = std::min(size.x(),size.y());
        const double length = std::max(size.x(),size.y());
        int vertical = 0;
        bool flatFloor = false, slopedTop = false;
        for (const auto& face : brush.faces) {
            const double z = face.inward.z();
            vertical += std::abs(z) < .0001;
            flatFloor |= z > .99999;
            slopedTop |= z < -.0001 && z > -.99999;
        }
        if (flatFloor && vertical >= 3 && slopedTop && brush.faces.size() == vertical+2)
            return TerrainKind::Ramp;
        // Only infer a road for a long, thin slab. A generic box stays an object.
        if (flatFloor && vertical == 4 && brush.faces.size() == 6 &&
            length >= 3*breadth && breadth >= 3*size.z()) return TerrainKind::Road;
    }
    // Look for a void with a floor below it and a roof above it.
    const auto center = clip.center();
    bool floor = false, roof = false;
    int triangular = 0;
    for (const auto& brush : scene.brushes) {
        if (brush.faces.size() == 5) ++triangular;
        if (brush.low.x() > center.x() || brush.high.x() < center.x() ||
            brush.low.y() > center.y() || brush.high.y() < center.y()) continue;
        if (brush.high.z() < center.z()) floor = true;
        if (brush.low.z() > center.z()) roof = true;
    }
    if (floor && roof && scene.brushes.size() >= 4)
        return triangular > scene.brushes.size()/3 ? TerrainKind::Cave : TerrainKind::Tunnel;
    return TerrainKind::Object;
}

double CustomTerrain::surfaceHeight(double z, double widthFactor, double depthFactor, double lift,
                                    double bankWeight) const {
    if (scaleVertical) z *= widthFactor;
    if (kind == TerrainKind::River) {
        const double depth = !columns ? relief*.75 : flatSurface ? relief*.5*bankWeight : relief-z;
        z += (1.-depthFactor)*depth;
    }
    return z*height*.01+lift;
}

CustomTerrain describeTerrain(const BrushClipboard& clip, TerrainKind kind, int axis) {
    BrushScene scene;
    clip.appendPreview(scene);
    const auto low = point(clip.center()-clip.halfSize()), high = point(clip.center()+clip.halfSize());
    CustomTerrain result;
    result.kind = kind;
    const auto surface = clip.terrainSurface();
    result.columns = !surface.isEmpty() && !passage(kind);
    result.flatSurface = result.columns;
    for (const auto& tri : surface)
        for (const auto& p : tri)
            if (std::abs(p[2]-high[2]) > .001) result.flatSurface = false;
    // For boxes, width can change without changing the floor or ceiling.
    // Sloping facets in a passage need the same projective transform in Y and Z.
    if (!result.columns)
        for (const auto& brush : scene.brushes)
            for (const auto& face : brush.faces)
                if (face.inward.z() != 0 && (face.inward.x() != 0 || face.inward.y() != 0))
                    result.scaleVertical = true;
    if (axis < 0 && kind == TerrainKind::River) axis = riverAxis(surface);
    if (axis < 0 && passage(kind)) {
        // Portal rims usually expose several coplanar end faces at both ends.
        // Caves can be wider than the distance between their openings.
        int rim[2][2]{};
        for (const auto& brush : scene.brushes)
            for (const auto& face : brush.faces)
                for (int d : {0,1}) {
                    if (std::abs(face.inward[d]) < .99999) continue;
                    const double position = face.vertices.first()[d];
                    if (std::abs(position-low[d]) < .001) ++rim[d][0];
                    if (std::abs(position-high[d]) < .001) ++rim[d][1];
                }
        const int x = std::min(rim[0][0],rim[0][1]), y = std::min(rim[1][0],rim[1][1]);
        if (x != y) axis = y > x ? 1 : 0;
    }
    if (axis < 0) axis = high[0]-low[0] >= high[1]-low[1] ? 0 : 1;
    result.axis = axis;
    result.span = high[axis]-low[axis];
    result.relief = high[2]-low[2];
    const int across = 1-axis;
    // Measure cross-sections on the source mesh, including the interior of long brushes.
    for (int k = 0; k <= 6; ++k) {
        const double x = low[axis]+result.span*k/6.;
        double left = high[across], right = low[across], z = low[2];
        for (const auto& brush : scene.brushes) {
            if (x < brush.low[axis]-.001 || x > brush.high[axis]+.001) continue;
            for (const auto& face : brush.faces) {
                auto a = point(face.vertices.last());
                for (auto vertex : face.vertices) {
                    const auto b = point(vertex);
                    if (std::abs(a[axis]-x) < .001 || (a[axis]-x)*(b[axis]-x) < 0) {
                        const auto v = std::abs(a[axis]-x) < .001 ? a : between(a,b,(x-a[axis])/(b[axis]-a[axis]));
                        left = std::min(left,v[across]);
                        right = std::max(right,v[across]);
                        z = std::max(z,v[2]);
                    }
                    a = b;
                }
            }
        }
        if (left >= right) { left = low[across]; right = high[across]; }
        const double mid = (left+right)*.5;
        // The lowest top surface at the section center is the bed or walking floor.
        double floor = high[2];
        for (const auto& brush : scene.brushes) {
            if (x < brush.low[axis]-.001 || x > brush.high[axis]+.001 ||
                mid < brush.low[across]-.001 || mid > brush.high[across]+.001) continue;
            double bottom = low[2], top = high[2];
            bool inside = true;
            for (const auto& face : brush.faces) {
                const auto n = face.inward;
                const double dist = face.distance-n[axis]*x-n[across]*mid;
                if (n.z() > 0) bottom = std::max(bottom,dist/n.z());
                else if (n.z() < 0) top = std::min(top,dist/n.z());
                else if (dist > .002) inside = false;
            }
            if (inside && top >= bottom-.002) floor = std::min(floor,top);
        }
        const double baseline = (high[across]+low[across])*.5;
        result.sections[k] = {left-baseline,right-baseline,std::min(floor,z)-low[2]};
    }
    return result;
}

Result<BrushClipboard> reshapeTerrain(const BrushClipboard& clip,const CustomTerrain& t,std::stop_token stop) {
    if (stop.stop_requested()) return Error{"shape.cancelled",{},{}};
    if (t.kind == TerrainKind::Object || t.kind == TerrainKind::Auto) return clip;
    const auto validScale = [](int v) { return v >= 25 && v <= 400; };
    if (!validScale(t.length) || !validScale(t.width) || !validScale(t.height) ||
        t.axis < 0 || t.axis > 1 || t.incline < -35 || t.incline > 35) return invalidShape();
    for (int i = 0; i < 5; ++i) {
        const auto& p = t.points[i];
        const auto& r = t.river.points[i];
        if (p.widthPercent < 50 || p.widthPercent > 150 || p.offset < -128 || p.offset > 128 ||
            p.rise < -128 || p.rise > 128 || r.widthPercent < 50 || r.widthPercent > 150 ||
            r.depthPercent < 25 || r.depthPercent > 200 || r.offset < -256 || r.offset > 256) return invalidShape();
    }
    const bool local = t.points != PassageProfile{} || t.river.points != RiverProfile{}.points;
    if (!local && t.length == 100 && t.width == 100 && t.height == 100 && !t.incline) return clip;
    const auto doc = MapDocument::parse(clip.bytes());
    if (!doc) return doc.error();
    BrushScene scene;
    clip.appendPreview(scene);
    const auto surface = clip.terrainSurface(stop);
    if (stop.stop_requested()) return Error{"shape.cancelled",{},{}};
    const bool columnsOnly = !surface.isEmpty() && !passage(t.kind);
    const auto low = point(clip.center()-clip.halfSize()), high = point(clip.center()+clip.halfSize());
    const int axis = t.axis;
    const double span = high[axis]-low[axis];
    if (span < .001 || std::abs(span-t.span) > .001) return invalidShape();
    const int count = local ? 6 : 1;
    Sweep sweep{t,low,high,low[2],axis,1-axis,count};
    auto bounds = [&](int i) { return low[axis]+span*i/count; };
    if (columnsOnly) {
        // Lower the common base only when a depression would otherwise cross it.
        for (const auto& tri : surface)
            for (int i = 0; i < count; ++i) {
                const double a = bounds(i), b = bounds(i+1);
                for (const auto& p : cut({tri[0],tri[1],tri[2]},axis,a,b))
                    sweep.floor = std::min(sweep.floor,sweep.transform(p,i,a,b)[2]-.5);
            }
    }
    MapReplacements replacements;
    int index = 0;
    for (const auto& entity : doc.value().entities()) {
        for (const auto& brush : entity.brushes) {
            if (stop.stop_requested()) return Error{"shape.cancelled",{},{}};
            const auto& mesh = scene.brushes.at(index);
            QList<QByteArray> materials;
            for (const auto& face : brush.faces) materials.append(mapping(doc.value(),face));
            QByteArray out;
            for (int i = 0; i < count; ++i) {
                const double a = bounds(i), b = bounds(i+1);
                if (mesh.high[axis] <= a+.0001 || mesh.low[axis] >= b-.0001) continue;
                if (columnsOnly) {
                    const auto& tri = surface.at(index);
                    out += columns(sweep,cut({tri[0],tri[1],tri[2]},axis,a,b),mesh,materials,i,a,b);
                } else {
                    out += solid(sweep,mesh,materials,i,a,b);
                }
            }
            if (out.isEmpty()) return invalidShape();
            replacements.insert(brush.span.begin,{brush.span,out});
            ++index;
        }
    }
    auto bytes = rewriteMapSpans(clip.bytes(),0,replacements);
    if (!bytes) return bytes.error();
    auto rebuilt = BrushClipboard::read(bytes.value(),stop);
    if (!rebuilt) return invalidShape();
    auto result = rebuilt.value();
    auto center = clip.center();
    center[axis] = float(low[axis]+span*t.length*.005);
    center[2] = float(low[2]+(high[2]-low[2])*t.height*.005);
    result.setPlacementCenter(center);
    return result;
}
} // namespace gams
