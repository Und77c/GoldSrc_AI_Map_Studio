#include "core/map_core/document.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/freehand.h"
#include "core/map_core/document_edit.h"
#include "core/map_core/draft.h"
#include "core/map_core/source.h"
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <cmath>
#include <numbers>

using namespace gams;
namespace {
QString digest(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
void expectRoundtrip(const MapDocument& doc, const QByteArray& input) {
    EXPECT_EQ(doc.originalBytes(), input);
    EXPECT_EQ(doc.sha256(), digest(input));
}
} // namespace

TEST(MapDocument, BoxCornersMatchClippingInEveryPlaneOrder) {
    auto empty=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(empty);
    MapDraft draft(empty.value());
    ASSERT_TRUE(draft.addBox({-21,8,0},{-1,1024,72},"A"));
    ASSERT_TRUE(draft.addBox({0,-7,-200},{128,0,11},"B"));
    std::array<int,6> order{0,1,2,3,4,5};
    do {
        for (const auto& original : draft.document().entities().first().brushes) {
            MapBrush brush;
            for (int i : order) brush.faces.append(original.faces.at(i));
            QList<BrushPolygon> actual;
            QVector3D low,high,refLow,refHigh;
            ASSERT_TRUE(meshBrushPlanes(brush,actual,low,high));
            // The BSP clipper runs the full plane intersection and snaps
            // integer grid corners. It never uses the MAP box shortcut.
            auto reference=actual;
            ASSERT_TRUE(meshBspCell(reference,refLow,refHigh));
            ASSERT_EQ(actual.size(),reference.size());
            EXPECT_EQ(low,refLow);
            EXPECT_EQ(high,refHigh);
            for (int i=0;i<6;++i)
                EXPECT_EQ(actual.at(i).vertices,reference.at(i).vertices);
        }
    } while (std::next_permutation(order.begin(),order.end()));
    auto broken=draft.document().entities().first().brushes.first();
    broken.faces[0]=broken.faces.at(1);
    QList<BrushPolygon> faces;
    QVector3D low,high;
    EXPECT_FALSE(meshBrushPlanes(broken,faces,low,high));
}

TEST(MapDocument, LargeFileBrushRunsMatchSerialOffsetsAndDamage) {
    QTemporaryDir tmp;
    QFile file(tmp.filePath("run.map"));
    const QByteArray header="\xef\xbb\xbf{\r\n\"classname\" \"worldspawn\"\r\n";
    const QByteArray face="( -0 2 3 ) ( 4 5 6 ) ( 7 8 9 ) \"{GRATE\" [ 1 0 0 2.5 ] [ 0 -1 0 0 ] 0 .5 1\r\n";
    const auto group=QByteArray("{\r\n")+face.repeated(6)+"}\r\n// { comment }\r\n";
    const auto half=group.repeated(10000);
    auto check=[&](const QByteArray& bytes) {
        ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::Truncate));
        ASSERT_EQ(file.write(bytes),bytes.size());
        file.close();
        const auto read=MapDocument::read(file.fileName());
        const auto parsed=MapDocument::parse(bytes);
        ASSERT_EQ(bool(read),bool(parsed));
        if (!read) {
            EXPECT_EQ(read.error().code,parsed.error().code);
            return;
        }
        const auto& a=read.value();
        const auto& b=parsed.value();
        expectRoundtrip(a,bytes);
        EXPECT_EQ(a.region(),b.region());
        ASSERT_EQ(a.diagnostics().size(),b.diagnostics().size());
        for (int i=0;i<a.diagnostics().size();++i) {
            const auto& x=a.diagnostics()[i];
            const auto& y=b.diagnostics()[i];
            EXPECT_EQ(x.code,y.code);
            EXPECT_EQ(x.span.begin,y.span.begin);
            EXPECT_EQ(x.span.end,y.span.end);
        }
        ASSERT_EQ(a.entities().size(),b.entities().size());
        for (int i=0;i<a.entities().size();++i) {
            const auto& x=a.entities()[i];
            const auto& y=b.entities()[i];
            ASSERT_EQ(x.span.end,y.span.end);
            ASSERT_EQ(x.brushes.size(),y.brushes.size());
            ASSERT_EQ(x.pairs.size(),y.pairs.size());
            for (int j=0;j<x.brushes.size();++j) {
                const auto& u=x.brushes[j];
                const auto& v=y.brushes[j];
                ASSERT_EQ(u.span.begin,v.span.begin);
                ASSERT_EQ(u.span.end,v.span.end);
                ASSERT_EQ(u.faces.size(),v.faces.size());
                for (int k=0;k<u.faces.size();++k) {
                    const auto& f=u.faces[k];
                    const auto& g=v.faces[k];
                    ASSERT_EQ(f.span.begin,g.span.begin);
                    ASSERT_EQ(f.span.end,g.span.end);
                    ASSERT_EQ(f.texture.begin,g.texture.begin);
                    ASSERT_EQ(f.texture.end,g.texture.end);
                    ASSERT_EQ(f.points,g.points);
                    ASSERT_EQ(f.axes,g.axes);
                    ASSERT_EQ(f.shift,g.shift);
                }
            }
        }
    };
    check(header+half+half+"}\n{\n\"classname\" \"info_target\"\n}\n");
    check(header+half+"/*\n"+group.repeated(100)+"*/\n"+half+"}\n");
    check(header+half+half+"{\n( 1 2");
    check(header+half+"}\n{\n"+half+"}\n");
    check(header+half+half+QByteArray("{}\n").repeated(maxMapNodes)+"}\n");
}

TEST(MapDocument, CreateLargeAndDistantPrimitivesWithoutClippingOpenPlanes) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}").value());
    ASSERT_TRUE(draft.addBox({-47851,-37196,-9135},{70082,73614,29675},"GRID"));
    ASSERT_TRUE(draft.addBox({-420000,300000,190000},{-419936,300128,190256},"GRID"));
    ASSERT_TRUE(draft.addBox({-300000,-250000,-200000},{300000,250000,200000},"GRID"));
    const auto bytes = draft.document().originalBytes();
    EXPECT_FALSE(draft.addBox({70000,0,0},{70000,1,1},"GRID"));
    EXPECT_FALSE(draft.addBox({0,0,0},{INFINITY,1,1},"GRID"));
    EXPECT_EQ(bytes,draft.document().originalBytes());
    const auto parsed = MapDocument::parse(bytes);
    ASSERT_TRUE(parsed);
    const auto& boxes = parsed.value().entities().first().brushes;
    ASSERT_EQ(boxes.size(),3);
    QVector3D low, high;
    QList<BrushPolygon> faces;
    ASSERT_TRUE(meshBrushPlanes(boxes[0],faces,low,high));
    EXPECT_EQ(low,QVector3D(-47851,-37196,-9135));
    EXPECT_EQ(high,QVector3D(70082,73614,29675));
    ASSERT_TRUE(meshBrushPlanes(boxes[1],faces,low,high));
    EXPECT_EQ(low,QVector3D(-420000,300000,190000));
    EXPECT_EQ(high,QVector3D(-419936,300128,190256));
    ASSERT_TRUE(meshBrushPlanes(boxes[2],faces,low,high));
    EXPECT_EQ(low,QVector3D(-300000,-250000,-200000));
    EXPECT_EQ(high,QVector3D(300000,250000,200000));
    ASSERT_TRUE(convexBrushVolume(boxes[2]));
    EXPECT_DOUBLE_EQ(*convexBrushVolume(boxes[2]),600000.*500000.*400000.);
    auto open = boxes[2];
    open.faces.removeLast();
    EXPECT_FALSE(meshBrushPlanes(open,faces,low,high));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Sphere,{-47851,-37196,-9135},
                                   {70082,73614,29675},2,32,"GRID"));
    const auto& sphere = draft.document().entities().first().brushes.last();
    ASSERT_TRUE(meshBrushPlanes(sphere,faces,low,high));
    EXPECT_GT(high.x(),65535);
    EXPECT_LT(low.y(),-32768);
}

TEST(MapDocument, FreehandCreationBeyondOldBounds) {
    FreehandStroke stroke;
    stroke.points = {{180000,-74000},{180128,-74000},{180128,-73872},{180000,-73872}};
    stroke.closed = true;
    stroke.base = 90000;
    const auto solids = freehandGeometry(stroke);
    ASSERT_TRUE(solids) << solids.error().message.toStdString();
    ASSERT_FALSE(solids.value().isEmpty());
    for (const auto& solid : solids.value())
        for (const auto& face : solid)
            for (const auto& point : face) {
                EXPECT_GE(point[0],180000);
                EXPECT_LE(point[0],180128);
                EXPECT_GE(point[1],-74000);
                EXPECT_LE(point[1],-73872);
                EXPECT_TRUE(point[2]==90000 || point[2]==90064);
            }
}

TEST(MapDocument, TranslatedSlicesPreserveTriviaSpansAndUnselectedFaces) {
    const QByteArray head = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(head+"}").value());
    ASSERT_TRUE(seed.addBox({-64,-32,0},{32,32,80},"GRID"));
    const auto& doc = seed.document();
    auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    box.replace("GRID","\"GRID space\"");
    const auto raw = head+(box+" // keep\n").repeated(4)+"}\n{\"classname\" \"light\"}\n";
    auto src = MapDocument::parse(raw);
    ASSERT_TRUE(src);
    const QByteArray mask = QByteArray::fromHex("01000100");
    for (bool lock : {false,true}) {
        const QVector3D delta(13.812345f,-2.125f,5.125f);
        auto a = translateMapBlock(src.value(),0,2,delta,lock,false,mask,{});
        auto b = translateMapBlock(src.value(),2,4,delta,lock,false,mask,{});
        ASSERT_TRUE(a && b);
        auto result = joinMapBrushes(src.value(),{a.value(),b.value()},false);
        ASSERT_TRUE(result);
        const auto& moved = result.value();
        ASSERT_EQ(moved.originalBytes().count("// keep"),4);
        auto parsed = MapDocument::parse(moved.originalBytes());
        ASSERT_TRUE(parsed);
        ASSERT_EQ(parsed.value().region(),MapRegion::Known);
        ASSERT_EQ(parsed.value().sha256(),moved.sha256());
        for (int i=0;i<4;++i) {
            const auto& l = moved.entities().first().brushes[i];
            const auto& r = parsed.value().entities().first().brushes[i];
            ASSERT_EQ(l.faces.size(),r.faces.size());
            EXPECT_EQ(moved.view(l.span),parsed.value().view(r.span));
            if (!mask[i]) EXPECT_EQ(moved.view(l.span),QByteArrayView(box));
            for (int j=0;j<l.faces.size();++j) {
                const auto& f = l.faces[j];
                const auto& g = r.faces[j];
                EXPECT_EQ(f.points,g.points);
                EXPECT_EQ(f.shift,g.shift);
                EXPECT_EQ(f.axes,g.axes);
                EXPECT_EQ(f.scale,g.scale);
                EXPECT_EQ(f.rotation,g.rotation);
                EXPECT_EQ(moved.view(f.span),parsed.value().view(g.span));
                EXPECT_EQ(moved.view(f.texture),QByteArrayView("GRID space"));
            }
        }
    }
    EXPECT_FALSE(translateMapBlock(src.value(),-1,2,{},false,false,mask,{}));
    EXPECT_FALSE(translateMapBlock(src.value(),0,5,{},false,false,mask,{}));
    EXPECT_FALSE(translateMapBlock(src.value(),0,2,{},false,false,"x",{}));
    EXPECT_FALSE(translateMapBlock(src.value(),0,2,{INFINITY,0,0},true,false,mask,{}));
}

TEST(MapDocument, WorldBlocksAndFollowingOriginsUseOriginalOffsetsTogether) {
    MapDraft seed(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}").value());
    ASSERT_TRUE(seed.addBox({0,0,0},{16,16,16},"GRID"));
    const auto source = MapDocument::parse(seed.document().originalBytes()+
        "\n// tail\n{\"classname\" \"light\" \"origin\" \"1 2 3\"}\n{\"classname\" \"info_target\"}\n");
    ASSERT_TRUE(source);
    const auto& doc = source.value();
    const auto part = translateMapBlock(doc,0,1,{1024,0,0},true,false,{},{});
    ASSERT_TRUE(part);
    const auto origin = doc.entities()[1].pairs.last().value;
    const auto joined = joinMapBrushes(doc,{part.value()},false,{{origin.begin,{origin,"1025 2 3"}}});
    ASSERT_TRUE(joined);
    const auto& moved = joined.value();
    ASSERT_EQ(moved.entities().size(),3);
    EXPECT_EQ(moved.view(moved.entities()[1].pairs.last().value),QByteArrayView("1025 2 3"));
    EXPECT_TRUE(moved.originalBytes().contains("// tail"));
    EXPECT_EQ(moved.view(moved.entities()[2].span),doc.view(doc.entities()[2].span));
    auto parsed = MapDocument::parse(moved.originalBytes());
    ASSERT_TRUE(parsed);
    EXPECT_EQ(moved.sha256(),parsed.value().sha256());
    EXPECT_EQ(moved.entities().first().span.end,parsed.value().entities().first().span.end);
    const auto span = doc.entities().first().brushes.first().span;
    EXPECT_FALSE(joinMapBrushes(doc,{part.value()},false,{{span.begin,{span,""}}}));
    EXPECT_FALSE(joinMapBrushes(doc,{part.value()},false,{{origin.begin,{origin,"\"}"}}}));
}

TEST(MapDocument, FractionalWorldEditsKeepExactDecimalsAfterThousandsOfDistinctValues) {
    const QByteArray head = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(head+"}").value());
    ASSERT_TRUE(seed.addBox({-16,-16,0},{16,16,16},"GRID"));
    const auto& doc = seed.document();
    auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    QByteArray input = head;
    constexpr int count = 4200;
    for (int i=0;i<count;++i) {
        auto copy = box;
        copy.replace("-16",QByteArray::number(-16.-i*.125,'g',17));
        input += copy+'\n';
    }
    auto source = MapDocument::parse(input+"}\n");
    ASSERT_TRUE(source);
    auto part = scaleMapBlock(source.value(),0,count,{1.1f,.9f,1},{},{.125f,-.25f,0},true);
    ASSERT_TRUE(part);
    const auto& result = part.value();
    auto reread = MapDocument::parse(result.originalBytes());
    ASSERT_TRUE(reread);
    ASSERT_EQ(reread.value().entities().first().brushes.size(),count);
    for (int i=0;i<count;++i) {
        const auto& brush = result.entities().first().brushes[i];
        const auto& checked = reread.value().entities().first().brushes[i];
        ASSERT_EQ(checked.faces.size(),6);
        for (int j=0;j<6;++j) {
            ASSERT_EQ(checked.faces[j].points,brush.faces[j].points);
            ASSERT_EQ(checked.faces[j].shift,brush.faces[j].shift);
            ASSERT_EQ(checked.faces[j].scale,brush.faces[j].scale);
        }
    }
}

TEST(MapDocument, ScaledSlicesMatchReparseAndRespectTextureLocks) {
    const QByteArray head = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(head+"}").value());
    ASSERT_TRUE(seed.addBox({-64,-32,0},{32,32,80},"GRID"));
    const auto& doc = seed.document();
    auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    box.replace("GRID","\"GRID space\"");
    const auto src = MapDocument::parse(head+(box+" // keep\n").repeated(2)+"}\n");
    ASSERT_TRUE(src);
    const QVector3D scale{1.25f,.725f,2}, pivot{-8,1,3}, delta{4.25f,0,-9};
    for (bool lock : {false,true}) {
        auto a = scaleMapBlock(src.value(),0,1,scale,pivot,delta,lock);
        auto b = scaleMapBlock(src.value(),1,2,scale,pivot,delta,lock);
        ASSERT_TRUE(a && b);
        auto joined = joinMapBrushes(src.value(),{a.value(),b.value()},false);
        ASSERT_TRUE(joined);
        const auto& scaled = joined.value();
        expectRoundtrip(a.value(),a.value().originalBytes());
        expectRoundtrip(b.value(),b.value().originalBytes());
        const QByteArray mask("\0\1",2);
        auto first = scaleMapBlock(src.value(),0,1,scale,pivot,delta,lock,mask);
        auto last = scaleMapBlock(src.value(),1,2,scale,pivot,delta,lock,mask);
        ASSERT_TRUE(first && last);
        auto partial = joinMapBrushes(src.value(),{first.value(),last.value()},false);
        ASSERT_TRUE(partial);
        const auto& brushes = partial.value().entities().first().brushes;
        ASSERT_EQ(brushes.size(),2);
        EXPECT_EQ(partial.value().view(brushes[0].span),
                  src.value().view(src.value().entities().first().brushes[0].span));
        EXPECT_EQ(partial.value().view(brushes[1].span),
                  scaled.view(scaled.entities().first().brushes[1].span));
        expectRoundtrip(partial.value(),partial.value().originalBytes());
        EXPECT_FALSE(scaleMapBlock(src.value(),0,2,scale,pivot,delta,lock,"x"));
        const auto second = scaleMapBlock(scaled,0,2,{.625f,1.25f,1},pivot,-delta,lock);
        ASSERT_TRUE(second);
        const auto reread = MapDocument::parse(second.value().originalBytes());
        ASSERT_TRUE(reread);
        ASSERT_EQ(reread.value().region(),MapRegion::Known);
        EXPECT_EQ(reread.value().sha256(),second.value().sha256());
        for (int i=0;i<2;++i) for (int j=0;j<6;++j) {
            const auto& written = second.value().entities().first().brushes[i].faces[j];
            const auto& checked = reread.value().entities().first().brushes[i].faces[j];
            EXPECT_EQ(written.points,checked.points);
            EXPECT_EQ(written.axes,checked.axes);
            EXPECT_EQ(written.shift,checked.shift);
            EXPECT_EQ(written.scale,checked.scale);
        }
        EXPECT_EQ(scaled.originalBytes().count("// keep"),2);
        const auto parsed = MapDocument::parse(scaled.originalBytes());
        ASSERT_TRUE(parsed);
        ASSERT_EQ(parsed.value().region(),MapRegion::Known);
        ASSERT_EQ(parsed.value().entities().first().brushes.size(),2);
        for (int i=0;i<2;++i) for (int j=0;j<6;++j) {
            const auto& f = scaled.entities().first().brushes[i].faces[j];
            const auto& g = parsed.value().entities().first().brushes[i].faces[j];
            const auto& old = src.value().entities().first().brushes[i].faces[j];
            EXPECT_EQ(f.points,g.points);
            EXPECT_EQ(f.axes,g.axes);
            EXPECT_EQ(f.scale,g.scale);
            EXPECT_EQ(f.shift,g.shift);
            EXPECT_EQ(scaled.view(f.texture),QByteArrayView("GRID space"));
            EXPECT_EQ(scaled.view(f.span),parsed.value().view(g.span));
            for (int k=0;k<2;++k) {
                const auto uv = textureVectors(f,{})[k];
                const auto initial = textureVectors(old,{})[k];
                double before = old.shift[k], after = f.shift[k];
                for (int axis=0;axis<3;++axis) {
                    before += initial[axis]*old.points[0][axis];
                    after += uv[axis]*(lock ? f : old).points[0][axis];
                }
                EXPECT_NEAR(before,after,1.e-9);
            }
        }
    }
    EXPECT_FALSE(scaleMapBlock(src.value(),0,2,{0,1,1},pivot,delta,true));
    EXPECT_FALSE(scaleMapBlock(src.value(),0,2,{-1,1,1},pivot,delta,true));
    EXPECT_FALSE(scaleMapBlock(src.value(),0,2,scale,{INFINITY,0,0},delta,false));
}

TEST(MapDocument, ValidatedBrushFragmentsMatchFullParseAndIgnoreStaleHints) {
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({0,0,0},{32,32,32},"GRID"));
    const auto raw = seed.document().view(seed.document().entities().first().brushes.first().span).toByteArray();
    const auto part = MapDocument::parse("{\n"+raw+"\n}");
    ASSERT_TRUE(part);
    const auto prefix = header+raw+"\n}\n{\"origin\" \"-1234 5 6\"}\n{\"classname\" \"func_wall\"\n";
    const QHash<qsizetype,MapDocument> hints{{header.size(),part.value()},{prefix.size(),part.value()}};
    for (const auto& second : {raw,QByteArray(raw).replace("GRID","WALL"),raw.chopped(1)}) {
        const auto bytes = prefix+second+"\n}\n";
        const auto full = MapDocument::parse(bytes);
        const auto fast = parseMapWithBrushes(bytes,hints);
        ASSERT_TRUE(full && fast);
        expectRoundtrip(fast.value(),bytes);
        ASSERT_EQ(fast.value().region(),full.value().region());
        ASSERT_EQ(fast.value().diagnostics().size(),full.value().diagnostics().size());
        ASSERT_EQ(fast.value().entities().size(),3);
        for (const auto row : {0,2}) {
            const auto& a = fast.value().entities().at(row).brushes.first();
            const auto& b = full.value().entities().at(row).brushes.first();
            ASSERT_EQ(a.span.begin,b.span.begin);
            ASSERT_EQ(a.span.end,b.span.end);
            ASSERT_EQ(a.faces.size(),b.faces.size());
            for (int i=0;i<a.faces.size();++i) {
                EXPECT_EQ(a.faces.at(i).span.begin,b.faces.at(i).span.begin);
                EXPECT_EQ(a.faces.at(i).span.end,b.faces.at(i).span.end);
                EXPECT_EQ(fast.value().view(a.faces.at(i).texture),full.value().view(b.faces.at(i).texture));
            }
        }
    }
}

TEST(MapDocument, LocalBrushEditChecksBytesEvenWhenReplacementOffsetsAreStale) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}").value());
    ASSERT_TRUE(draft.addBox({0,0,0},{32,32,32},"GRID"));
    ASSERT_TRUE(draft.addBox({40,0,0},{64,32,32},"NEXT"));
    const auto& doc = draft.document();
    const auto span = doc.entities().first().brushes.first().span;
    auto raw = doc.view(span).toByteArray();
    raw.replace("GRID","LONGER");
    const MapReplacements changes{{span.begin,{span,raw}}};
    const auto edited = rewriteMapSpans(doc.originalBytes(),0,changes);
    ASSERT_TRUE(edited);
    for (const auto& bytes : {edited.value(),QByteArray(edited.value()).replace("NEXT","DIFF"),
                              edited.value().chopped(6)}) {
        const auto full = MapDocument::parse(bytes);
        const auto local = reparseMapBrushes(doc,bytes,changes);
        ASSERT_TRUE(full && local);
        EXPECT_EQ(local.value().sha256(),full.value().sha256());
        EXPECT_EQ(local.value().region(),full.value().region());
        EXPECT_EQ(local.value().diagnostics().size(),full.value().diagnostics().size());
        ASSERT_EQ(local.value().entities().first().brushes.size(),2);
        const auto& a = local.value().entities().first().brushes.last();
        const auto& b = full.value().entities().first().brushes.last();
        EXPECT_EQ(a.span.begin,b.span.begin);
        EXPECT_EQ(a.span.end,b.span.end);
        ASSERT_EQ(a.faces.size(),b.faces.size());
        for (int i=0;i<a.faces.size();++i)
            EXPECT_EQ(local.value().view(a.faces[i].texture),full.value().view(b.faces[i].texture));
    }
}

TEST(MapDocument, PointOriginKeepsWorldAndRelocatesFollowingBrushSpans) {
    const QByteArray source = "\xef\xbb\xbf// scene\r\n{\"classname\" \"worldspawn\"}\r\n"
        "{\"classname\" \"cycler_sprite\" \"origin\" /* offset */ \"1 2 3\" \"model\" \"fan.mdl\"}\r\n";
    MapDraft base(MapDocument::parse(source).value());
    ASSERT_TRUE(base.addBox({0,0,0},{32,32,32},"GRID"));
    const auto brush = base.document().entities().first().brushes.first().span;
    const auto bytes = base.document().originalBytes() + "{\"classname\" \"func_wall\"\n" +
                       base.document().view(brush).toByteArray() + "\n}\n";
    MapDraft draft(MapDocument::parse(bytes).value());
    const auto before = draft.document();
    const int id = draft.entityIdAt(1);
    const auto pair = draft.pairId(id,1);
    for (const auto& value : {"-1234.5 6789 1","0 0 0","3 4 5"}) {
        ASSERT_TRUE(draft.apply(draft.revision(),{{PairAction::Set,id,pair,"origin",value}}));
        const auto& edited = draft.document();
        EXPECT_TRUE(edited.entities().first().brushes.isSharedWith(before.entities().first().brushes));
        EXPECT_EQ(draft.firstValue(id,"origin"),value);
        EXPECT_EQ(draft.firstValue(id,"model"),"fan.mdl");
        const auto parsed = MapDocument::parse(edited.originalBytes());
        ASSERT_TRUE(parsed);
        const auto& reference = parsed.value();
        EXPECT_EQ(edited.sha256(),reference.sha256());
        ASSERT_EQ(edited.entities().size(),3);
        auto same = [&](MapSpan a, MapSpan b) {
            EXPECT_EQ(a.begin,b.begin);
            EXPECT_EQ(a.end,b.end);
            EXPECT_EQ(edited.view(a),reference.view(b));
        };
        const auto& a = edited.entities().last();
        const auto& b = reference.entities().last();
        same(a.span,b.span);
        same(a.pairs.first().span,b.pairs.first().span);
        same(a.pairs.first().key,b.pairs.first().key);
        same(a.pairs.first().value,b.pairs.first().value);
        same(a.brushes.first().span,b.brushes.first().span);
        for (int i=0;i<6;++i) {
            same(a.brushes.first().faces.at(i).span,b.brushes.first().faces.at(i).span);
            same(a.brushes.first().faces.at(i).texture,b.brushes.first().faces.at(i).texture);
        }
    }
    for (int i=0;i<3;++i) ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.firstValue(id,"origin"),"-1234.5 6789 1");
}

TEST(MapDocument, PointEditFallsBackWhenTheRestOfTheDocumentChanged) {
    const QByteArray bytes = "{\"classname\" \"worldspawn\"}\n{\"origin\" \"12 3 4\"}\n{\"target\" \"last\"}";
    const auto source = MapDocument::parse(bytes);
    ASSERT_TRUE(source);
    for (auto changed : {QByteArray(bytes).replace("worldspawn","other"),
                         QByteArray(bytes).replace("last","next"),
                         QByteArray(bytes).replace("12 3 4","12\n\"xx"),
                         QByteArray(bytes).replace("12 3 4",QByteArray("1\0",2))}) {
        const auto parsed = MapDocument::parse(changed);
        const auto adjusted = reparseMapPoint(source.value(),1,changed);
        ASSERT_TRUE(parsed && adjusted);
        EXPECT_EQ(adjusted.value().region(),parsed.value().region());
        EXPECT_EQ(adjusted.value().diagnostics().size(),parsed.value().diagnostics().size());
        EXPECT_EQ(adjusted.value().entities().size(),parsed.value().entities().size());
        expectRoundtrip(adjusted.value(),changed);
    }
}

TEST(MapDocument, BrushAppendSharesUnchangedFacesAndMatchesFullReparse) {
    const QByteArray source = "\xef\xbb\xbf// header\r\n{ \"classname\" \"worldspawn\"\r\n"
        "\"mapversion\" \"220\" /* } */ }\r\n{\"classname\" \"info_player_start\" \"origin\" \"20 0 0\"}\r\n";
    MapDraft draft(MapDocument::parse(source).value());
    ASSERT_TRUE(draft.addBox({0,0,0},{32,32,32},"GRID"));
    const auto original = draft.document();
    const auto& oldBrush = original.entities().first().brushes.first();
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-256,-256,0},{256,256,128},2,24,"GRID",false,false,1.,42));
    const auto edited = draft.document();
    EXPECT_TRUE(edited.entities().first().brushes.first().faces.isSharedWith(oldBrush.faces));
    const auto bytes = edited.originalBytes();
    expectRoundtrip(edited,bytes);
    const auto parsed = MapDocument::parse(bytes);
    ASSERT_TRUE(parsed);
    const auto& reference = parsed.value();
    ASSERT_EQ(edited.region(),MapRegion::Known);
    ASSERT_EQ(edited.entities().size(),reference.entities().size());
    auto same = [&](MapSpan a,MapSpan b) {
        EXPECT_EQ(a.begin,b.begin);
        EXPECT_EQ(a.end,b.end);
        EXPECT_EQ(edited.view(a),reference.view(b));
    };
    for (int i=0;i<edited.entities().size();++i) {
        const auto& a = edited.entities().at(i);
        const auto& b = reference.entities().at(i);
        same(a.span,b.span);
        ASSERT_EQ(a.pairs.size(),b.pairs.size());
        for (int j=0;j<a.pairs.size();++j) {
            same(a.pairs[j].key,b.pairs[j].key);
            same(a.pairs[j].value,b.pairs[j].value);
        }
        ASSERT_EQ(a.brushes.size(),b.brushes.size());
        for (int j=0;j<a.brushes.size();++j) {
            same(a.brushes[j].span,b.brushes[j].span);
            const auto& faces = a.brushes[j].faces;
            const auto& other = b.brushes[j].faces;
            ASSERT_EQ(faces.size(),other.size());
            for (int k=0;k<faces.size();++k) {
                same(faces[k].span,other[k].span);
                same(faces[k].texture,other[k].texture);
                EXPECT_EQ(faces[k].points,other[k].points);
                EXPECT_EQ(faces[k].axes,other[k].axes);
            }
        }
    }
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1),"origin"),"20 0 0");
    ASSERT_TRUE(draft.undo());
    expectRoundtrip(draft.document(),original.originalBytes());
    ASSERT_TRUE(draft.redo());
    expectRoundtrip(draft.document(),bytes);
}

TEST(MapDocument, ClippingGrowsBeyondSmallPolygonStorage) {
    QList<BrushPolygon> planes{{{0,0,1},0,{}},{{0,0,-1},-16,{}}};
    for (int i=0; i<32; ++i) {
        const double angle = i*std::numbers::pi/16;
        planes.append({{float(std::cos(angle)),float(std::sin(angle)),0},-64,{}});
    }
    QVector3D low, high;
    ASSERT_TRUE(meshBspCell(planes,low,high));
    ASSERT_EQ(planes.size(),34);
    EXPECT_EQ(planes[0].vertices.size(),32);
    EXPECT_EQ(planes[1].vertices.size(),32);
    EXPECT_EQ(low,QVector3D(-64,-64,0));
    EXPECT_EQ(high,QVector3D(64,64,16));
}

TEST(MapDocument, EmptyBrushAppendPreservesBytesAndValidatesOwner) {
    const auto doc = MapDocument::parse("{\r\n\"classname\" \"worldspawn\"\r\n}\r\n");
    ASSERT_TRUE(doc);
    auto same = appendMapBrushes(doc.value(), 0, {});
    ASSERT_TRUE(same);
    EXPECT_EQ(same.value().originalBytes(), doc.value().originalBytes());
    EXPECT_EQ(same.value().sha256(), doc.value().sha256());
    EXPECT_FALSE(appendMapBrushes(doc.value(), 1, {}));
}

TEST(MapDocument, LargeBrushFacesHaveBoundedHeadroomOnReadAndAppend) {
    const QByteArray face = "( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) GRID 0 0 0 1 1\n";
    const QByteArray box = "{\n" + face.repeated(6) + "}\n";
    // Syntax only. The independent editor workload checks actual closed meshes.
    const auto input = "{\n" + box.repeated(1171456) + "}";
    const auto extra = box.repeated(32000);
    // Release each large result before the next independent allocation on x86.
    {
        auto doc = MapDocument::parse(input);
        ASSERT_TRUE(doc);
        ASSERT_EQ(doc.value().entities().first().brushes.size(),1171456);
        {
            auto append = appendMapBrushes(doc.value(),0,box);
            ASSERT_TRUE(append);
            EXPECT_EQ(append.value().entities().first().brushes.size(),1171457);
        }
        auto block = MapDocument::parse("{"+extra+"}");
        ASSERT_TRUE(block);
        EXPECT_FALSE(joinMapBrushes(doc.value(),{block.value()},true));
        EXPECT_FALSE(appendMapBrushes(doc.value(),0,extra));
    }
    EXPECT_FALSE(MapDocument::parse(input.left(input.size()-1)+extra+"}"));
}

TEST(MapDocument, AppendingHonoursNodeBudgetAndRejectsMalformedInputAtomically) {
    const auto input = QByteArray("{\"classname\" \"worldspawn\"\n")+QByteArray("{}\n").repeated(maxMapNodes-3)+"}";
    const auto doc = MapDocument::parse(input);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    auto add = [&](QByteArray block) {
        return draft.appendGeneratedBrushes(draft.documentId(),draft.revision(),draft.entityIdAt(0),block,1);
    };
    ASSERT_TRUE(add("{}"));
    const auto full = draft.document().originalBytes();
    auto over = add("{}");
    ASSERT_FALSE(over);
    EXPECT_EQ(over.error().code,"map.budget");
    EXPECT_EQ(draft.revision(),1u);
    expectRoundtrip(draft.document(),full);
    MapDraft clean(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (auto text : {"{","{ ( bad ) }","{ /* broken","{} } {","{ } { }","{} \"extra\" \"pair\""}) {
        EXPECT_FALSE(clean.appendGeneratedBrushes(clean.documentId(),0,0,text,1));
        EXPECT_EQ(clean.revision(),0u);
        EXPECT_FALSE(clean.canUndo());
    }
}

TEST(MapDocument, AppendToMiddleOwnerKeepsFollowingBrushOffsetsAndOpaqueDiagnostics) {
    const QByteArray prefix = "{\"classname\" \"worldspawn\"}\n{\"classname\" \"func_wall\"}\n";
    const QByteArray face = "( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) GRID 0 0 0 1 1";
    const auto block = "{\r\n"+face+"\r\n}";
    for (bool opaque : {false,true}) {
        const QByteArray trailer = opaque ? "\nunsupported { x }\n" : "\n";
        const auto input = prefix+"{\"classname\" \"func_illusionary\"\n"+block+"}"+trailer;
        auto parsed = MapDocument::parse(input);
        ASSERT_TRUE(parsed);
        MapDraft draft(parsed.value());
        ASSERT_TRUE(draft.appendGeneratedBrushes(draft.documentId(),0,draft.entityIdAt(1),block,1));
        auto expected = input;
        expected.insert(prefix.lastIndexOf('}'),"\n"+block+"\n");
        const auto& result = draft.document();
        expectRoundtrip(result,expected);
        ASSERT_EQ(result.entities().size(),3);
        for (int i : {1,2}) {
            const auto& brushes = result.entities().at(i).brushes;
            ASSERT_EQ(brushes.size(),1);
            ASSERT_EQ(brushes.first().faces.size(),1);
            EXPECT_EQ(result.view(brushes.first().span),block);
            EXPECT_EQ(result.view(brushes.first().faces.first().span),face);
            EXPECT_EQ(result.view(brushes.first().faces.first().texture),"GRID");
        }
        ASSERT_EQ(result.diagnostics().size(),opaque ? 1 : 0);
        if (opaque) EXPECT_EQ(result.view(result.diagnostics().first().span),"unsupported { x }");
    }
}

TEST(MapDocument, CommonAndExceptionalNumbersMatchQtIncludingNegativeZero) {
    auto parse = [](const QByteArray& number) {
        return MapDocument::parse("{\n{\n( "+number+" 0 0 ) ( 1 0 0 ) ( 0 1 0 ) GRID 0 0 0 1 1\n}\n}\n");
    };
    for (const auto* token : {"0","-0","-0.000","123456789012345","-1048576","12.015625","-.25",
                             "+1.5","1.","00100","0.00000000000001","999999999999999.75","1.023e-6"}) {
        SCOPED_TRACE(token);
        auto result = parse(token);
        ASSERT_TRUE(result);
        ASSERT_EQ(result.value().region(),MapRegion::Known);
        const double expected = QByteArrayView(token).toDouble();
        const double actual = result.value().entities().first().brushes.first().faces.first().points[0][0];
        EXPECT_EQ(actual,expected);
        EXPECT_EQ(std::signbit(actual),std::signbit(expected));
    }
    for (const auto* token : {"-","1.2.3","--3","1e999","42junk","NaN","-inf","+"}) {
        auto result = parse(token);
        ASSERT_TRUE(result);
        EXPECT_NE(result.value().region(),MapRegion::Known) << token;
    }
}

TEST(MapDocument, ReadsEntireSyntheticRoomAndProjectsAxes) {
    const QString path = QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map");
    QFile source(path);
    ASSERT_TRUE(source.open(QIODevice::ReadOnly));
    const auto bytes = source.readAll();
    auto result = MapDocument::read(path);
    ASSERT_TRUE(result);
    const auto& doc = result.value();
    expectRoundtrip(doc, bytes);
    EXPECT_EQ(doc.region(), MapRegion::Known);
    EXPECT_TRUE(doc.diagnostics().isEmpty());
    ASSERT_EQ(doc.entities().size(), 3);
    const auto& world = doc.entities().at(0);
    ASSERT_EQ(world.brushes.size(), 6);
    for (const auto& brush : world.brushes) {
        ASSERT_EQ(brush.faces.size(), 6);
        EXPECT_EQ(doc.view(brush.span).front(), '{');
        EXPECT_EQ(doc.view(brush.span).back(), '}');
        for (const auto& face : brush.faces) {
            EXPECT_EQ(face.projection, MapProjection::Valve220);
            EXPECT_TRUE(doc.view(face.texture) == "GRID");
        }
    }
    const auto& first = world.brushes.front().faces.front();
    EXPECT_EQ(first.points[0], (std::array<double, 3>{-144, -144, -16}));
    EXPECT_EQ(first.axes[1], (std::array<double, 3>{0, 0, -1}));
    EXPECT_EQ(first.scale[1], 1);
}

TEST(MapDocument, ByteOffsetsAndOrderSurviveLossyDisplayCases) {
    QByteArray input = "\xef\xbb\xbf// } \" not a key\r\n{ \"key\" // kept\r \"";
    input.append('\xff');
    input += "\"\n\"key\" \"\" \"path\" \"C:\\old\\\" \"uri\" \"http://x/{y}\" } //no final newline";
    auto result = MapDocument::parse(input);
    ASSERT_TRUE(result);
    const auto& doc = result.value();
    expectRoundtrip(doc, input);
    ASSERT_EQ(doc.region(), MapRegion::Known);
    ASSERT_EQ(doc.entities().size(), 1);
    const auto& pairs = doc.entities().first().pairs;
    ASSERT_EQ(pairs.size(), 4);
    EXPECT_EQ(doc.view(pairs[0].value).toByteArray(), QByteArray(1, '\xff'));
    EXPECT_TRUE(doc.view(pairs[0].span).contains("// kept\r"));
    EXPECT_EQ(doc.view(pairs[0].key), doc.view(pairs[1].key));
    EXPECT_EQ(pairs[1].value.begin, pairs[1].value.end);
    EXPECT_TRUE(doc.view(pairs[2].value) == "C:\\old\\");
    EXPECT_TRUE(doc.view(pairs[3].value) == "http://x/{y}");
}

TEST(MapDocument, ClassicAndValveFacesWithMaskedAndAnimatedTextures) {
    QByteArray input = R"({{
(0 0 0)(1.5 -2 0)(0 1 3) {GLASS +2 -3.25 45 .5 2 // ignore { " }
(0 0 0)(1 0 0)(0 1 0) +0WATER [1 0 0 4][0 -1 0 8] 90 1 0.5}}
)";
    auto r = MapDocument::parse(input);
    ASSERT_TRUE(r);
    const auto& doc = r.value();
    expectRoundtrip(doc, input);
    ASSERT_EQ(doc.region(), MapRegion::Known);
    const auto& faces = doc.entities().first().brushes.first().faces;
    ASSERT_EQ(faces.size(), 2);
    EXPECT_EQ(faces[0].projection, MapProjection::Classic);
    EXPECT_TRUE(doc.view(faces[0].texture) == "{GLASS");
    EXPECT_EQ(faces[0].shift, (std::array<double, 2>{2, -3.25}));
    EXPECT_EQ(faces[0].rotation, 45);
    EXPECT_EQ(faces[0].scale, (std::array<double, 2>{0.5, 2}));
    EXPECT_TRUE(doc.view(faces[1].texture) == "+0WATER");
    EXPECT_EQ(faces[1].shift, (std::array<double, 2>{4, 8}));
}

TEST(MapDocument, UnknownExtensionsAndFaceTailsPreserveSiblings) {
    QByteArray input = R"({
"before" "b"
custom // extended block
{ "braces" "}{" nested { // }
} }
{
(0 0 0)(1 0 0)(0 1 0) GRID 0 0 0 1 1 extension 99
(0 0 0)(1 0 0)(0 1 0) GRID 0 0 0 1 1
}
"after" "a"
}{"classname" "unknown_class"})";
    auto r = MapDocument::parse(input);
    ASSERT_TRUE(r);
    const auto& doc = r.value();
    expectRoundtrip(doc, input);
    ASSERT_EQ(doc.entities().size(), 2);
    ASSERT_EQ(doc.diagnostics().size(), 2);
    EXPECT_EQ(doc.region(), MapRegion::Opaque);
    EXPECT_TRUE(doc.view(doc.diagnostics()[0].span).startsWith("custom"));
    EXPECT_TRUE(doc.view(doc.diagnostics()[1].span).endsWith("extension 99"));
    EXPECT_EQ(doc.entities()[0].pairs.size(), 2);
    ASSERT_EQ(doc.entities()[0].brushes.size(), 1);
    EXPECT_EQ(doc.entities()[0].brushes[0].faces.size(), 1);
    EXPECT_EQ(doc.entities()[1].region, MapRegion::Known);
}

TEST(MapDocument, DamageHasRangesAndAnUnclosedQuoteNeverResynchronizes) {
    QByteArray input = "{\"ok\" \"yes\" \"bad\" \"unterminated\n}{\"fake\" \"value\"}";
    auto r = MapDocument::parse(input);
    ASSERT_TRUE(r);
    const auto& doc = r.value();
    expectRoundtrip(doc, input);
    ASSERT_EQ(doc.region(), MapRegion::Damaged);
    ASSERT_EQ(doc.entities().size(), 1);
    EXPECT_EQ(doc.entities()[0].pairs.size(), 1);
    ASSERT_FALSE(doc.diagnostics().isEmpty());
    EXPECT_EQ(doc.diagnostics()[0].code, "map.unclosed_quote");
    EXPECT_EQ(doc.diagnostics()[0].span.end, input.size());
    for (auto bytes :
         QList<QByteArray>{"{ \"k\" }{}", "}", "{{", QByteArray("{}\0{}", 5), "{{(x 0 0)}}", "", "// only"}) {
        auto invalid = MapDocument::parse(bytes);
        ASSERT_TRUE(invalid);
        expectRoundtrip(invalid.value(), bytes);
        EXPECT_EQ(invalid.value().region(), MapRegion::Damaged);
        for (const auto& diag : invalid.value().diagnostics()) {
            EXPECT_GE(diag.span.begin, 0);
            EXPECT_LE(diag.span.begin, diag.span.end);
            EXPECT_LE(diag.span.end, bytes.size());
        }
    }
}

TEST(MapDocument, OwnsInputAndReturnsBoundedViews) {
    // fromRawData does not own the backing buffer.
    QByteArray raw = "{\"a\" \"b\"}";
    auto parsed = MapDocument::parse(QByteArray::fromRawData(raw.data(), raw.size()));
    ASSERT_TRUE(parsed);
    raw[0] = '!';
    const auto& doc = parsed.value();
    EXPECT_TRUE(doc.originalBytes().startsWith('{'));
    EXPECT_TRUE(doc.view({-1, 3}).empty());
    EXPECT_TRUE(doc.view({5, 4}).empty());
    EXPECT_TRUE(doc.view({0, 100}).empty());
    auto copy = doc.originalBytes();
    copy[0] = '!';
    EXPECT_TRUE(doc.originalBytes().startsWith('{'));
}

TEST(MapDocument, BlockCommentsShieldStructuralCharacters) {
    const QByteArray bytes = "/* head\r\n{}\" */ { \"k\" /* }{ */ \"v\" }\n"
                             "vendor { /* } */ \"}\" } /* tail */ {}";
    const auto parsed = MapDocument::parse(bytes);
    ASSERT_TRUE(parsed);
    const auto& doc = parsed.value();
    expectRoundtrip(doc, bytes);
    ASSERT_EQ(doc.entities().size(), 2);
    ASSERT_EQ(doc.entities().first().pairs.size(), 1);
    ASSERT_EQ(doc.diagnostics().size(), 1);
    EXPECT_TRUE(doc.view(doc.diagnostics().first().span) == "vendor { /* } */ \"}\" }");
    const auto broken = MapDocument::parse("{} /* never closed\n{}");
    ASSERT_TRUE(broken);
    EXPECT_EQ(broken.value().region(), MapRegion::Damaged);
    EXPECT_EQ(broken.value().entities().size(), 1);
    EXPECT_EQ(broken.value().diagnostics().first().code, "map.unclosed_comment");
}

TEST(MapDocument, ReopensExactBytesAfterWritingSeparateTestCopy) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QByteArray bytes = QByteArray("\xef\xbb\xbf") + "// x\r\n{\r\"k\" \"a\" \"k\" \"" +
                             QByteArray(1, '\x81') + "\"\nunknown 42\r}\r\n";
    auto doc = MapDocument::parse(bytes);
    ASSERT_TRUE(doc);
    QFile copy(dir.filePath("copy.map"));
    ASSERT_TRUE(copy.open(QIODevice::NewOnly | QIODevice::WriteOnly));
    ASSERT_EQ(copy.write(doc.value().originalBytes()), bytes.size());
    copy.close();
    auto reopened = MapDocument::read(copy.fileName());
    ASSERT_TRUE(reopened);
    expectRoundtrip(reopened.value(), bytes);
    ASSERT_EQ(reopened.value().region(), MapRegion::Opaque);
    EXPECT_EQ(reopened.value().entities().first().pairs.size(), 2);
}

TEST(MapDocument, MissingFileAndOversizedStructureAreErrors) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    auto missing = MapDocument::read(dir.filePath("absent.map"));
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, "source.read");
    EXPECT_EQ(maxMapNodes,262144);
    const auto many = QByteArray("{}").repeated(maxMapNodes+1);
    EXPECT_TRUE(MapDocument::parse(QByteArrayView(many).chopped(2)));
    auto limit = MapDocument::parse(many);
    ASSERT_FALSE(limit);
    EXPECT_EQ(limit.error().code, "map.budget");
    QFile large(dir.filePath("too-large.map"));
    ASSERT_TRUE(large.open(QIODevice::WriteOnly));
    ASSERT_TRUE(large.resize(768LL * 1024 * 1024 + 1));
    large.close();
    auto oversized = MapDocument::read(large.fileName());
    ASSERT_FALSE(oversized);
    EXPECT_EQ(oversized.error().code, "source.size");
}
