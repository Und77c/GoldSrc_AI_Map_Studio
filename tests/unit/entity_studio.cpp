#include "core/map_core/entity_index.h"
#include "core/map_core/source.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool put(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
const QString schema = R"(
@BaseClass = Named [
    targetname(target_source) : "Entity name"
    target(target_destination) : "Next"
]
@BaseClass base(Named) = Moving [speed(integer) : "Speed" : 24]
@PointClass base(Moving) size(-8 -8 -8, 8 8 8) = probe : "Probe" [
    mode(choices) : "Mode" : 2 = [1 : "Manual" 2 : "Auto"]
    spawnflags(flags) = [1 : "Start on" : 1 4 : "Quiet" : 0]
    center(vector) : "Center"
]
@SolidClass base(Named) = gate []
)";
} // namespace
TEST(MapDraft, ExactBytesAcrossRepeatedFieldsOpaqueSyntaxAndLegacyEncoding) {
    QTemporaryDir dir;
    QByteArray input = "\xef\xbb\xbf{\r\n\"classname\" \"remec_custom\"\n\"k\" /*inside*/ \"one\"\r\n"
                       "extension { odd \"brace}\" }\n\"k\" \"two\"\r\n\"legacy\" \"\xff\"}";
    const auto path = dir.filePath("draft.map");
    ASSERT_TRUE(put(path, input));
    auto parsed = MapDocument::read(path);
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    const auto first = draft.pairId(0, 1), second = draft.pairId(0, 2);
    const auto digest = hashFile(path).value();
    auto result = draft.apply(0, {{PairAction::Set, 0, second, "k", "changed length"}});
    ASSERT_TRUE(result);
    auto expected = input;
    expected.replace("\"two\"", "\"changed length\"");
    EXPECT_EQ(draft.document().originalBytes(), expected);
    ASSERT_TRUE(draft.apply(1, {{PairAction::Remove, 0, first, {}, {}}}));
    expected.replace("\"k\" /*inside*/ \"one\"", " /*inside*/ ");
    EXPECT_EQ(draft.document().originalBytes(), expected);
    EXPECT_EQ(draft.pairId(0, 1), second);
    ASSERT_TRUE(draft.apply(2, {{PairAction::Append, 0, 0, "k", ""}}));
    expected.insert(expected.size() - 1, "\r\n\"k\" \"\"\r\n");
    EXPECT_EQ(draft.document().originalBytes(), expected);
    EXPECT_EQ(draft.document().entities()[0].pairs.size(), 4);
    EXPECT_EQ(draft.original().originalBytes(), input);
    EXPECT_EQ(hashFile(path).value(), digest);
    RecordProperty("source_sha256_before", digest.toStdString());
    RecordProperty("source_sha256_after", hashFile(path).value().toStdString());
    EXPECT_EQ(digest, draft.original().sha256());
    EXPECT_FALSE(draft.apply(3, {{PairAction::Set, 0, second, "k", QStringLiteral("坐标")}}));
    EXPECT_EQ(draft.revision(), 3);
}
TEST(MapDraft, BatchIsAtomicAndStaleOrDamagedFieldsCannotChangeDraft) {
    auto parsed = MapDocument::parse("{\"k\" \"1\"}\n{\"k\" \"2\"}\n{\"k\" \"unfinished");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    const auto a = d.pairId(0, 0), b = d.pairId(1, 0);
    int historyCount = 0;
    d.setHistorySink([&](quint64 revision, const DraftSnapshot& old, const DraftSnapshot& now) {
        EXPECT_EQ(revision, 1);
        EXPECT_EQ(old.document.originalBytes(), parsed.value().originalBytes());
        EXPECT_NE(old.document.sha256(), now.document.sha256());
        EXPECT_EQ(old.ids, now.ids);
        ++historyCount;
    });
    EXPECT_FALSE(d.apply(0, {{PairAction::Set, 0, a, "k", "new"}, {PairAction::Append, 2, 0, "k", "unsafe"}}));
    EXPECT_FALSE(d.apply(0, {{PairAction::Set, 0, a, "k", "new"}, {PairAction::Set, 1, b, "k", "\"bad"}}));
    EXPECT_FALSE(d.apply(0, {{PairAction::Remove, 0, a, {}, {}}, {PairAction::Set, 0, a, "k", "x"}}));
    EXPECT_FALSE(d.apply(0, {{PairAction::Set, 0, b, "k", "x"}}));
    EXPECT_EQ(d.document().sha256(), d.original().sha256());
    ASSERT_TRUE(d.apply(0, {{PairAction::Set, 0, a, "newkey", "long"}, {PairAction::Set, 1, b, "k", ""}}));
    EXPECT_FALSE(d.apply(0, {{PairAction::Remove, 0, a, {}, {}}}));
    EXPECT_EQ(d.firstValue(0, "newkey"), "long");
    EXPECT_TRUE(d.firstValue(1, "k").isEmpty());
    EXPECT_EQ(historyCount, 1);
    MapDraft damaged(MapDocument::parse("}{\"a\" \"b\"}").value());
    EXPECT_FALSE(damaged.editable(0));
    EXPECT_FALSE(d.createPoint(1, {{"classname", "info_target"}}));
}
TEST(MapDraft, TemplateAssignsNewIdsAndOnlyExplicitValuesBecomePairs) {
    auto input = QByteArray("{\"classname\" \"worldspawn\"}\n// trailing comment");
    MapDraft d(MapDocument::parse(input).value());
    auto catalog = FgdCatalog::parse(schema);
    ASSERT_TRUE(catalog);
    auto created = d.createPoint(0, {{"classname", "probe"}, {"note", QStringLiteral("广东")}, {"note", ""}});
    ASSERT_TRUE(created);
    EXPECT_EQ(created.value(), 1);
    EXPECT_EQ(
        d.document().originalBytes(),
        input + QStringLiteral("\n{\n\"classname\" \"probe\"\n\"note\" \"广东\"\n\"note\" \"\"\n}\n").toUtf8());
    EXPECT_LT(d.pairId(0, 0), d.pairId(1, 0));
    EXPECT_FALSE(d.createPoint(0, {{"classname", "probe"}}));
    EXPECT_FALSE(d.createPoint(1, {{"classname", "worldspawn"}}));
    EXPECT_FALSE(d.createPoint(1, {{"classname", "probe"}, {"classname", "probe"}}));
}

TEST(MapDraft, BrushAndOpaqueSiblingsRemainByteIdenticalAfterBatch) {
    const QByteArray brush = "{\r\n( 0 0 0 ) ( 0 16 0 ) ( 16 0 0 ) WALL 0 0 0 1 1\r\n}";
    const QByteArray opaque = "custom_extension { x { y } }";
    const QByteArray input = "{\n\"left\" \"before\"\n" + opaque + "\n" + brush + "\n\"right\" \"after\"\n}";
    MapDraft draft(MapDocument::parse(input).value());
    ASSERT_TRUE(draft.editable(0));
    ASSERT_EQ(draft.document().entities()[0].brushes.size(), 1);
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 0), "left", "a"},
                                {PairAction::Set, 0, draft.pairId(0, 1), "right", "expanded"},
                                {PairAction::Append, 0, 0, "new", "v"}}));
    auto expected = input;
    expected.replace("\"before\"", "\"a\"").replace("\"after\"", "\"expanded\"");
    expected.insert(expected.size() - 1, "\n\"new\" \"v\"\n");
    EXPECT_EQ(draft.document().originalBytes(), expected);
    EXPECT_EQ(draft.document().view(draft.document().entities()[0].brushes[0].span), QByteArrayView(brush));
}
TEST(Fgd, ClassesInheritanceOptionsFlagsAndHints) {
    auto result = FgdCatalog::parse(schema);
    ASSERT_TRUE(result);
    const auto& fgd = result.value();
    ASSERT_EQ(fgd.classes().size(), 4);
    EXPECT_TRUE(fgd.diagnostics().isEmpty());
    EXPECT_EQ(fgd.classes()["gate"].kind, "solidclass");
    auto speed = fgd.field("PROBE", "Speed");
    ASSERT_TRUE(speed && speed->defaultValue);
    EXPECT_EQ(*speed->defaultValue, "24");
    EXPECT_FALSE(speed->hint("fast").isEmpty());
    auto mode = fgd.field("probe", "mode"), flags = fgd.field("probe", "spawnflags");
    ASSERT_TRUE(mode && flags);
    ASSERT_EQ(mode->options.size(), 2);
    EXPECT_EQ(mode->options[1].label, "Auto");
    EXPECT_TRUE(mode->hint("2").isEmpty());
    EXPECT_FALSE(mode->hint("5").isEmpty());
    EXPECT_TRUE(flags->options.first().checked);
    EXPECT_TRUE(flags->hint("5").isEmpty());
    EXPECT_FALSE(flags->hint("2").isEmpty());
    EXPECT_FALSE(fgd.field("probe", "center")->hint("NaN 0 0").isEmpty());
    EXPECT_FALSE(fgd.field("unknown", "speed"));
    EXPECT_FALSE(fgd.field("probe", "unknown"));
}
TEST(Fgd, PlacementBoundsReadDimensionsCornersAndInheritance) {
    const auto parsed = FgdCatalog::parse(R"(
        @BaseClass size(-8 -9 -10, 4 5 6) = Volume []
        @PointClass base(Volume) = inherited []
        @PointClass base(Volume) size(10 12 14) = centered []
        @PointClass size(bad) = unspecified []
    )");
    ASSERT_TRUE(parsed);
    const auto& classes = parsed.value().classes();
    const auto inherited = classes.value("inherited").bounds;
    ASSERT_TRUE(inherited);
    EXPECT_EQ(inherited->low, (std::array<float,3>{-8,-9,-10}));
    EXPECT_EQ(inherited->high, (std::array<float,3>{4,5,6}));
    const auto centered = classes.value("centered").bounds;
    ASSERT_TRUE(centered);
    EXPECT_EQ(centered->low, (std::array<float,3>{-5,-6,-7}));
    EXPECT_EQ(centered->high, (std::array<float,3>{5,6,7}));
    EXPECT_FALSE(classes.value("unspecified").bounds);
}
TEST(Fgd, ModelAndSpriteHelpersInheritAndAllowFieldDrivenOverrides) {
    const auto parsed = FgdCatalog::parse(R"fgd(
        @BaseClass Studio("models/shared.mdl") = Display []
        @PointClass base(Display) = inherited []
        @PointClass base(Display) iconsprite("sprites/sound.spr") = icon []
        @PointClass base(Display) sprite() = dynamic [model(sprite) : "Sprite" : "sprites/glow.spr"]
    )fgd");
    ASSERT_TRUE(parsed);
    const auto classes = parsed.value().classes();
    const auto inherited = classes["inherited"].visual;
    const auto icon = classes["icon"].visual;
    const auto dynamic = classes["dynamic"].visual;
    ASSERT_TRUE(inherited && icon && dynamic);
    EXPECT_EQ(inherited->helper, "studio");
    EXPECT_EQ(inherited->path, "models/shared.mdl");
    EXPECT_EQ(icon->helper, "iconsprite");
    EXPECT_EQ(icon->path, "sprites/sound.spr");
    EXPECT_EQ(dynamic->helper, "sprite");
    EXPECT_TRUE(dynamic->path.isEmpty());
}
TEST(Fgd, SharedBaseAndEntityNameResolvesInEitherDeclarationOrder) {
    const QString base = "@BaseClass = Light [brightness(integer)]\n";
    const QString point = "@PointClass base(Light) = light [style(integer)]\n";
    for (const auto& source : {base + point, point + base}) {
        auto result = FgdCatalog::parse(source + "@PointClass base(Light) = light_spot []");
        ASSERT_TRUE(result);
        const auto& catalog = result.value();
        EXPECT_TRUE(catalog.diagnostics().isEmpty());
        EXPECT_EQ(catalog.classes().value("light").kind, "pointclass");
        EXPECT_TRUE(catalog.field("light", "brightness"));
        EXPECT_TRUE(catalog.field("light", "style"));
        EXPECT_TRUE(catalog.field("light_spot", "brightness"));
        EXPECT_FALSE(catalog.field("light_spot", "style"));
    }
}
TEST(Fgd, CyclesDuplicateFieldsAndDiamond) {
    auto result = FgdCatalog::parse(R"(
        @BaseClass base(B) = A [x(string)]
        @BaseClass base(A) = B []
        @BaseClass = Root [shared(integer)]
        @BaseClass base(Root) = Left []
        @BaseClass base(Root) = Right []
        @PointClass base(Left,Right) = Clean []
        @PointClass base(Left,Right) = Conflict [shared(string) dup(float) dup(integer)]
    )");
    ASSERT_TRUE(result);
    const auto& catalog = result.value();
    auto messages = catalog.diagnostics().join('\n');
    EXPECT_TRUE(messages.contains("Circular inheritance"));
    EXPECT_TRUE(messages.contains("Duplicate field"));
    EXPECT_TRUE(messages.contains("Duplicate inherited field"));
    ASSERT_TRUE(catalog.field("clean", "shared"));
    EXPECT_FALSE(catalog.field("clean", "shared")->ambiguous);
    EXPECT_TRUE(catalog.field("conflict", "shared")->ambiguous);
    EXPECT_TRUE(catalog.field("conflict", "dup")->ambiguous);
}
TEST(Fgd, LocalFilesMatchingBundledNamesKeepConflictDiagnostics) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QFile file(dir.filePath("op4.fgd"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(R"(@BaseClass = Door [ spawnflags(flags) = [ 1 : "Custom" : 0 ] ]
        @SolidClass base(Door) = func_door_rotating [ spawnflags(flags) = [ 2 : "Local" : 1 ] ]
        @SolidClass = func_plat [ speed(integer) : "Speed" : 100 speed(integer) : "Speed" : 50 ])");
    file.close();
    const auto result = FgdCatalog::read(file.fileName());
    ASSERT_TRUE(result);
    for (const auto* field : {result.value().field("func_door_rotating", "spawnflags"),
                              result.value().field("func_plat", "speed")}) {
        ASSERT_TRUE(field);
        EXPECT_TRUE(field->ambiguous);
        EXPECT_FALSE(field->reconciled);
    }
}
TEST(Fgd, ConcatenationRequiresAnotherValueAndKeepsExplicitEmptyDefaults) {
    for (const auto* invalid : {R"(@PointClass = probe : "class" + [])",
                                R"(@PointClass = probe [x(string) : "label" + : "0"])",
                                R"(@PointClass = probe [x(choices) = [0 : "zero" + ]])"})
        EXPECT_FALSE(FgdCatalog::parse(invalid)) << invalid;
    const auto valid = FgdCatalog::parse(R"(@PointClass = probe : "one" + "two" [
        x(choices) : "lab" + "el" : "" = [0 : "ze" + "ro"]
        y(string) : "unset"
    ])");
    ASSERT_TRUE(valid);
    const auto* x = valid.value().field("probe", "x");
    const auto* y = valid.value().field("probe", "y");
    ASSERT_TRUE(x && y && x->options.size() == 1);
    EXPECT_EQ(x->label, "label");
    EXPECT_EQ(x->options.first().label, "zero");
    EXPECT_TRUE(x->defaultValue && x->defaultValue->isEmpty());
    EXPECT_FALSE(y->defaultValue);
}
TEST(Fgd, InheritedFieldKeepsAuthorHelpSeparateFromDefaultsAndOptions) {
    const auto result = FgdCatalog::parse(R"(
        @BaseClass = Base [
            mode(choices) : "Mode" : 0 : "Select " + "a mode." = [0 : "Off" 1 : "On"]
            note(string) : "Note" : : "Plain <text>"
        ]
        @PointClass base(Base) = probe []
    )");
    ASSERT_TRUE(result);
    const auto* mode = result.value().field("probe", "mode");
    const auto* note = result.value().field("probe", "note");
    ASSERT_TRUE(mode && note);
    EXPECT_EQ(mode->helpText, "Select a mode.");
    EXPECT_EQ(mode->defaultValue, QString("0"));
    EXPECT_EQ(mode->options.size(), 2);
    EXPECT_EQ(note->helpText, "Plain <text>");
    EXPECT_FALSE(note->defaultValue);
}
TEST(Fgd, FieldSourceSurvivesSameNamedBaseAndCaptionTranslation) {
    QTemporaryDir dir;
    const auto base = dir.filePath("base.fgd"), game = dir.filePath("game.fgd");
    const auto captions = dir.filePath("captions.fgd");
    ASSERT_TRUE(put(base, "@BaseClass = Light [shared(string)]"));
    ASSERT_TRUE(put(game, "@include \"base.fgd\"\n@PointClass base(Light) = light ["
                          "local(string) : \"Original\" : : \"Original help\" extra(integer) : \"Extra\" : 4 : \"Keep me\"]"));
    ASSERT_TRUE(put(captions, "@PointClass = light [local(string) : \"Caption\" : : \"Translated help\" "
                              "extra(integer) : \"Other\"]"));
    const auto result = FgdCatalog::readFiles({game}, {{game, captions}});
    ASSERT_TRUE(result);
    const auto* inherited = result.value().field("light", "shared");
    const auto* local = result.value().field("light", "local");
    ASSERT_TRUE(inherited && local);
    EXPECT_EQ(inherited->sourceFile, QFileInfo(base).canonicalFilePath());
    EXPECT_EQ(local->sourceFile, QFileInfo(game).canonicalFilePath());
    EXPECT_EQ(local->label, "Caption");
    EXPECT_EQ(local->helpText, "Translated help");
    const auto* extra = result.value().field("light", "extra");
    ASSERT_TRUE(extra);
    EXPECT_EQ(extra->helpText, "Keep me");
    const auto memory = FgdCatalog::parse("@PointClass = test [key(string)]");
    ASSERT_TRUE(memory && memory.value().field("test", "key"));
    EXPECT_TRUE(memory.value().field("test", "key")->sourceFile.isEmpty());
}
TEST(Fgd, RelativeIncludeCycleAndMalformedInput) {
    QTemporaryDir dir;
    const auto root = dir.filePath("root.fgd"), base = dir.filePath("base.fgd");
    ASSERT_TRUE(put(base, "@BaseClass = Base [x(string)]"));
    ASSERT_TRUE(put(root, "@include \"base.fgd\"\n@PointClass base(Base) = probe []"));
    auto result = FgdCatalog::read(root);
    ASSERT_TRUE(result);
    EXPECT_TRUE(result.value().field("probe", "x"));
    EXPECT_EQ(result.value().classes().value("probe").sourceFile, QFileInfo(root).canonicalFilePath());
    EXPECT_EQ(result.value().classes().value("base").sourceFile, QFileInfo(base).canonicalFilePath());
    EXPECT_TRUE(FgdCatalog::parse("@PointClass = probe []").value().classes().value("probe").sourceFile.isEmpty());
    ASSERT_TRUE(put(base, "@include \"root.fgd\""));
    EXPECT_FALSE(FgdCatalog::read(root));
    EXPECT_FALSE(FgdCatalog::parse("@PointClass = broken [key(choices) = [1 : \"one\""));
    EXPECT_FALSE(FgdCatalog::parse("@PointClass = broken [key(string) : \"unclosed"));
}
TEST(EntityIndex, ForwardDuplicateDynamicAndFgdRolesTrackDraftChanges) {
    MapDraft d(MapDocument::parse(R"(
        {"classname" "probe" "destination" "end" "target" "!activator" "custom" "end"}
        {"classname" "dest" "targetname" "end"} {"targetname" "end"}
        {"classname" "unknown" "master" "end" "killtarget" "missing"}
    )")
                   .value());
    auto fgd = FgdCatalog::parse("@PointClass = probe [destination(target_destination)]").value();
    EntityIndex index(d, fgd);
    EXPECT_EQ(index.definitions["end"].size(), 2);
    EXPECT_EQ(index.references["end"].size(), 2);
    EXPECT_EQ(index.references["end"].first().row, 1);
    EXPECT_TRUE(index.references.contains("missing"));
    EXPECT_FALSE(index.references.contains("!activator"));
    ASSERT_TRUE(d.apply(0, {{PairAction::Set, 1, d.pairId(1, 1), "targetname", "new"}}));
    EntityIndex changed(d, fgd);
    EXPECT_EQ(changed.definitions["end"].size(), 1);
    EXPECT_EQ(changed.definitions["new"].first().entity, 1);
    EXPECT_EQ(changed.references["end"].size(), 2);
}
TEST(EntityIndex, TenThousandEntitiesAndAtomicBatch) {
    constexpr int count = 10000;
    QByteArray bytes;
    for (int i = 0; i < count; ++i)
        bytes += "{\"classname\" \"node\" \"targetname\" \"n" + QByteArray::number(i) + "\" \"target\" \"n" +
                 QByteArray::number((i + 1) % count) + "\"}\n";
    QElapsedTimer timer;
    timer.start();
    MapDraft d(MapDocument::parse(bytes).value());
    const EntityIndex index(d, {});
    ASSERT_EQ(index.entities.size(), count);
    EXPECT_EQ(index.references["n0"].first().entity, count - 1);
    QList<PairEdit> edits;
    for (int i = 0; i < count; ++i)
        edits.append({PairAction::Set, i, d.pairId(i, 0), "classname", "changed"});
    ASSERT_TRUE(d.apply(0, edits));
    EXPECT_EQ(d.firstValue(count - 1, "classname"), "changed");
    EXPECT_EQ(d.original().originalBytes(), bytes);
    RecordProperty("entity_count", count);
    RecordProperty("parse_index_batch_ms", int(timer.elapsed()));
}

TEST(MapDraft, ReportDeletesWholeBrushEntityAndUndoRestoresIdentity) {
    auto parsed=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    const int world=draft.entityIdAt(0);
    ASSERT_TRUE(draft.addBox({0,0,0},{32,32,32},"GRID"));
    ASSERT_TRUE(draft.addBox({64,0,0},{96,32,32},"GRID"));
    auto bound=draft.convertBrushes({{world,0},{world,1}},"func_wall");
    ASSERT_TRUE(bound);
    const int id=bound.value().cbegin()->first;
    const auto before=draft.document().originalBytes();
    const auto revision=draft.revision();
    EXPECT_FALSE(draft.removePoint(id));
    EXPECT_FALSE(draft.removeEntity(world));
    EXPECT_EQ(draft.revision(),revision);
    ASSERT_TRUE(draft.removeEntity(id));
    EXPECT_EQ(draft.rowOfEntity(id),-1);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),before);
    EXPECT_EQ(draft.firstValue(id,"classname"),"func_wall");
}
