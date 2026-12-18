#include "core/map_core/document.h"
#include "core/map_core/brush_mesh.h"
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

TEST(MapDocument, LargeBrushFacesHaveBoundedHeadroomOnReadAndAppend) {
    const QByteArray face = "( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) GRID 0 0 0 1 1\n";
    const QByteArray box = "{\n" + face.repeated(6) + "}\n";
    // Syntax only. The independent editor workload checks actual closed meshes.
    const auto input = "{\n" + box.repeated(1171456) + "}";
    auto doc = MapDocument::parse(input);
    ASSERT_TRUE(doc);
    ASSERT_EQ(doc.value().entities().first().brushes.size(),1171456);
    auto append = appendMapBrushes(doc.value(),0,box);
    ASSERT_TRUE(append);
    EXPECT_EQ(append.value().entities().first().brushes.size(),1171457);
    const auto extra = box.repeated(32000);
    auto block = MapDocument::parse("{"+extra+"}");
    ASSERT_TRUE(block);
    EXPECT_FALSE(joinMapBrushes(doc.value(),{block.value()},true));
    EXPECT_FALSE(appendMapBrushes(doc.value(),0,extra));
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
