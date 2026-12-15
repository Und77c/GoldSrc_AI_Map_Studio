#include "core/map_core/document.h"
#include "core/map_core/source.h"
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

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
    ASSERT_TRUE(large.resize(128LL * 1024 * 1024 + 1));
    large.close();
    auto oversized = MapDocument::read(large.fileName());
    ASSERT_FALSE(oversized);
    EXPECT_EQ(oversized.error().code, "source.size");
}
