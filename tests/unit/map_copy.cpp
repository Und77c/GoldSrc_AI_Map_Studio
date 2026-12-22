#include "core/map_core/autosave.h"
#include "core/map_core/map_copy.h"
#include "core/map_core/source.h"
#include "core/wad_core/archive.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <filesystem>
#include <future>
#include <gtest/gtest.h>
#include <latch>

using namespace gams;
namespace {
bool write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
const QByteArray links = "{\"classname\" \"trigger_teleport\" \"target\" \"cp_old\"}\n"
                         "{\"classname\" \"info_teleport_destination\" \"targetname\" \"cp_old\"}";
} // namespace
TEST(DraftHistory, AtomicTeleportRelinkUndoRedoAndNewBranch) {
    MapDraft draft(MapDocument::parse(links).value());
    const auto a = draft.pairId(0, 1), b = draft.pairId(1, 1);
    ASSERT_TRUE(draft.apply(
        0, {{PairAction::Set, 0, a, "target", "cp_top"}, {PairAction::Set, 1, b, "targetname", "cp_top"}}));
    const auto changed = draft.document().originalBytes();
    auto diff = draft.changes();
    ASSERT_EQ(diff.size(), 2);
    EXPECT_EQ(diff[0].pairId, a);
    EXPECT_EQ(diff[1].pairId, b);
    EXPECT_TRUE(draft.dirty());
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.revision(), 2);
    EXPECT_EQ(draft.document().originalBytes(), links);
    EXPECT_FALSE(draft.dirty());
    EXPECT_TRUE(draft.changes().isEmpty());
    EXPECT_FALSE(draft.undo());
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.revision(), 3);
    EXPECT_EQ(draft.document().originalBytes(), changed);
    EXPECT_EQ(draft.pairId(1, 1), b);
    ASSERT_TRUE(draft.undo());
    EXPECT_FALSE(draft.apply(1, {{PairAction::Set, 0, a, "target", "stale"}}));
    EXPECT_FALSE(draft.apply(4, {{PairAction::Set, 0, a, "target", "bad\""}}));
    EXPECT_TRUE(draft.canRedo());
    ASSERT_TRUE(draft.apply(4, {{PairAction::Set, 0, a, "target", "branch"}}));
    EXPECT_FALSE(draft.canRedo());
    EXPECT_EQ(draft.changes().size(), 1);
}
TEST(DraftHistory, AbandonedTemplateIdsNeverCollideWithNewBranch) {
    MapDraft draft(MapDocument::parse(links).value());
    auto point = draft.createPoint(0, {{"classname", "info_target"}});
    ASSERT_TRUE(point);
    const auto originalPair = draft.pairId(point.value(), 0);
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.pairId(point.value(), 0), originalPair);
    ASSERT_TRUE(draft.undo());
    auto alternate = draft.createPoint(draft.revision(), {{"classname", "other"}});
    ASSERT_TRUE(alternate);
    EXPECT_GT(alternate.value(), point.value());
    EXPECT_EQ(draft.rowOfEntity(point.value()), -1);
    EXPECT_EQ(draft.pairId(point.value(), 0), 0);
    EXPECT_EQ(draft.rowOfEntity(alternate.value()), 2);
    EXPECT_FALSE(draft.editable(point.value()));
    EXPECT_FALSE(draft.apply(draft.revision(), {{PairAction::Append, point.value(), 0, "x", "stale"}}));
    EXPECT_GT(draft.pairId(alternate.value(), 0), originalPair);
    EXPECT_EQ(draft.firstValue(alternate.value(), "classname"), "other");
    auto diff = draft.changes();
    ASSERT_EQ(diff.size(), 1);
    EXPECT_EQ(diff.first().entityId, alternate.value());
    EXPECT_EQ(diff.first().entityRow, 2);
}
TEST(MapCopy, BackupRetentionValidatesNameSourceAndContentBeforeRemoval) {
    QTemporaryDir dir;
    const auto path = dir.filePath("room.02.map");
    ASSERT_TRUE(write(path,links));
    const auto prior = hashFile(path).value();
    for (const auto& suffix : {".source.bak",".map.bak",".old.bak",".0.bak",".1.bak.tmp"}) {
        const auto other = path+suffix;
        ASSERT_TRUE(write(other,links));
        auto refused = removeVerifiedBackup({path,other,prior});
        ASSERT_TRUE(refused);
        EXPECT_FALSE(refused.value());
        EXPECT_TRUE(QFileInfo::exists(other));
    }
    const auto backup = path+".3.bak";
    auto edited = links;
    edited[5] = 'A';
    ASSERT_TRUE(write(backup,edited));
    auto kept = removeVerifiedBackup({path,backup,prior});
    ASSERT_TRUE(kept);
    EXPECT_FALSE(kept.value());
    EXPECT_EQ(readMapBytes(backup).value(),edited);
    ASSERT_TRUE(write(backup,links));
    auto removed = removeVerifiedBackup({path,backup,prior});
    ASSERT_TRUE(removed && removed.value());
    EXPECT_FALSE(QFileInfo::exists(backup));
    EXPECT_EQ(readMapBytes(path).value(),links);
}

TEST(MapCopy, DirectSaveBacksUpEveryChangedRevisionAndRetainsUndo) {
    QTemporaryDir dir;
    const auto path = dir.filePath("123.map");
    const QByteArray original = "// original\r\n{\r\n\"classname\" \"worldspawn\"\r\n}\r\n";
    ASSERT_TRUE(write(path,original));
    MapDraft draft(MapDocument::read(path).value(),path);
    auto prepare = [&] {return PendingMapCopy::prepare(draft,draft.revision(),path,{},MapSaveMode::Current);};
    auto noop = prepare();
    ASSERT_TRUE(noop && noop.value()->publish(draft));
    EXPECT_FALSE(QFileInfo::exists(path+".bak"));
    ASSERT_TRUE(draft.addBox({0,0,0},{64,64,64},"GRID"));
    const auto one = draft.document().originalBytes();
    auto first = prepare();
    ASSERT_TRUE(first);
    EXPECT_EQ(readMapBytes(path).value(),original);
    const auto saved = first.value()->publish(draft);
    ASSERT_TRUE(saved) << saved.error().message.toStdString();
    EXPECT_EQ(first.value()->mapBackup(),path+".bak");
    EXPECT_EQ(readMapBytes(path+".bak").value(),original);
    EXPECT_EQ(readMapBytes(path).value(),one);
    EXPECT_EQ(draft.original().originalBytes(),one);
    EXPECT_FALSE(draft.dirty());
    EXPECT_TRUE(draft.canUndo());
    ASSERT_TRUE(draft.undo());
    EXPECT_TRUE(draft.dirty());
    ASSERT_TRUE(draft.redo());
    EXPECT_FALSE(draft.dirty());
    ASSERT_TRUE(draft.apply(draft.revision(),{{PairAction::Append,0,0,"message","updated"}}));
    auto second = prepare();
    ASSERT_TRUE(second && second.value()->publish(draft,{},true));
    EXPECT_EQ(second.value()->mapBackup(),path+".1.bak");
    EXPECT_EQ(readMapBytes(path+".bak").value(),original);
    EXPECT_EQ(readMapBytes(path+".1.bak").value(),one);
    EXPECT_EQ(readMapBytes(path).value(),draft.document().originalBytes());
    EXPECT_TRUE(draft.changes().isEmpty());
    EXPECT_FALSE(draft.dirty());
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.changes().size(),1);
    EXPECT_TRUE(draft.dirty());
}

TEST(MapCopy, DirectSaveRejectsConflictAliasesAndSupersededSnapshots) {
    QTemporaryDir dir;
    const auto path = dir.filePath("current.map");
    ASSERT_TRUE(write(path,links));
    MapDraft draft(MapDocument::read(path).value(),path);
    auto prepare = [&] {return PendingMapCopy::prepare(draft,draft.revision(),path,{},MapSaveMode::Current);};
    ASSERT_TRUE(draft.apply(0,{{PairAction::Append,0,0,"message","A"}}));
    EXPECT_FALSE(PendingMapCopy::prepare(draft,1,dir.filePath("other.map"),{},MapSaveMode::Current));
    const auto first = prepare();
    ASSERT_TRUE(first);
    ASSERT_TRUE(write(path,links+"\n// external"));
    const auto changed = inspectDiskSource(path);
    ASSERT_TRUE(changed);
    EXPECT_FALSE(first.value()->publish(draft,changed.value().fingerprint));
    EXPECT_EQ(readMapBytes(path).value(),changed.value().bytes);
    EXPECT_FALSE(QFileInfo::exists(path+".bak"));
    ASSERT_TRUE(write(path,links));
    const auto snapshot = draft.forkForBrushEdit();
    auto saved = prepare();
    ASSERT_TRUE(saved);
    ASSERT_TRUE(draft.apply(1,{{PairAction::Append,0,0,"other","B"}}));
    ASSERT_TRUE(saved.value()->publish(*snapshot));
    ASSERT_TRUE(saved.value()->recordPublication(draft));
    EXPECT_EQ(draft.firstValue(0,"other"),"B");
    EXPECT_TRUE(draft.dirty());
    EXPECT_EQ(draft.changes().size(),1);
    EXPECT_FALSE(first.value()->publish(draft));
    auto latest = prepare();
    ASSERT_TRUE(latest && latest.value()->publish(draft));
    EXPECT_FALSE(draft.dirty());
    EXPECT_EQ(readMapBytes(path+".1.bak").value(),snapshot->document().originalBytes());
    ASSERT_TRUE(QFile::remove(path));
    EXPECT_FALSE(prepare());
}

#ifdef Q_OS_WIN
TEST(MapCopy, DirectSaveCannotReplaceHardLinksOrBusyFiles) {
    QTemporaryDir dir;
    const auto path = dir.filePath("123.map"), alias = dir.filePath("alias.map");
    ASSERT_TRUE(write(path,links));
    MapDraft draft(MapDocument::read(path).value(),path);
    ASSERT_TRUE(draft.apply(0,{{PairAction::Append,0,0,"message","new"}}));
    auto pending = PendingMapCopy::prepare(draft,1,path,{},MapSaveMode::Current);
    ASSERT_TRUE(pending);
    QFile writer(path);
    ASSERT_TRUE(writer.open(QIODevice::ReadWrite));
    EXPECT_FALSE(pending.value()->publish(draft));
    writer.close();
    std::error_code ec;
    std::filesystem::create_hard_link(QFileInfo(path).filesystemFilePath(),
                                      QFileInfo(alias).filesystemFilePath(),ec);
    ASSERT_FALSE(ec);
    EXPECT_FALSE(pending.value()->publish(draft));
    EXPECT_TRUE(draft.dirty());
    EXPECT_FALSE(QFileInfo::exists(path+".bak"));
    EXPECT_EQ(readMapBytes(path).value(),links);
    EXPECT_EQ(readMapBytes(alias).value(),links);
}
#endif
TEST(MapCopy, DirectSaveRestoresMapAndWadOnFailedInstall) {
    QTemporaryDir dir;
    const auto path = dir.filePath("123.map"), wadPath = dir.filePath("123.wad");
    const QByteArray original = "{\n\"classname\" \"worldspawn\"\n\"wad\" \"123.wad\"\n}";
    ASSERT_TRUE(write(path,original));
    MapDraft draft(MapDocument::read(path).value(),path);
    QImage image(16,16,QImage::Format_RGB32);
    image.fill(Qt::cyan);
    wad::ImagePack pack;
    ASSERT_TRUE(pack.append(wad::fromImage(image,"ONE").value()));
    const auto old = pack.finish();
    ASSERT_TRUE(write(wadPath,old));
    ASSERT_TRUE(pack.append(wad::fromImage(image,"TWO").value()));
    auto staged = draft.stageTextureWad("TWO",pack.finish());
    ASSERT_TRUE(staged);
    ASSERT_TRUE(draft.apply(0,{{PairAction::Set,0,draft.pairId(0,1),"wad","123.wad;"+staged.value()}}));
    ASSERT_TRUE(draft.addBox({0,0,0},{64,64,64},"TWO"));
    auto prepare = [&] {return PendingMapCopy::prepare(draft,draft.revision(),path,{},MapSaveMode::Current);};
    {
        auto broken = prepare();
        ASSERT_TRUE(broken);
        const auto temps = QDir(dir.path()).entryList({".gams-*.tmp"},QDir::Files|QDir::Hidden);
        ASSERT_EQ(temps.size(),1);
        ASSERT_TRUE(write(dir.filePath(temps.first()),"partial"));
        auto failed = broken.value()->publish(draft);
        ASSERT_FALSE(failed);
        EXPECT_EQ(failed.error().code,"copy.install");
        EXPECT_TRUE(broken.value()->publishedBackups().isEmpty());
        EXPECT_EQ(readMapBytes(path).value(),original);
        EXPECT_EQ(readMapBytes(wadPath).value(),old);
        EXPECT_TRUE(draft.dirty());
    }
    auto retry = prepare();
    ASSERT_TRUE(retry && retry.value()->publish(draft));
    EXPECT_EQ(readMapBytes(path+".bak").value(),original);
    EXPECT_EQ(readMapBytes(wadPath+".bak").value(),old);
    EXPECT_EQ(wad::Archive::open(wadPath).value().entries().size(),2);
    EXPECT_EQ(draft.firstValue(0,"wad"),"123.wad");
    EXPECT_EQ(draft.original().sha256(),draft.document().sha256());
    EXPECT_EQ(MapDocument::read(path).value().sha256(),draft.document().sha256());
    EXPECT_FALSE(draft.dirty());
}
TEST(MapCopy, NoEditAndLocalEditRoundTripAreByteExact) {
    QTemporaryDir dir;
    const auto source = dir.filePath("original.map");
    const QByteArray bytes = "\xef\xbb\xbf{\r\n\"classname\" \"custom\"\n\"dup\" \"a\"\r\n"
                             "opaque { nested { thing } }\r\n\"dup\" /* keep */ \"b\"\n\"legacy\" \"\xff\"}";
    ASSERT_TRUE(write(source, bytes));
    MapDraft d(MapDocument::read(source).value(), source);
    const auto digest = hashFile(source).value();
    auto first = PendingMapCopy::prepare(d, 0, dir.filePath(QStringLiteral("原样.map")));
    ASSERT_TRUE(first);
    ASSERT_TRUE(first.value()->publish(d));
    EXPECT_FALSE(d.dirty());
    EXPECT_EQ(readMapBytes(d.lastCopy()).value(), bytes);
    auto dup = d.pairId(0, 2);
    ASSERT_TRUE(d.apply(0, {{PairAction::Set, 0, dup, "dup", "longer"}}));
    auto changes = d.changes();
    ASSERT_EQ(changes.size(), 1);
    EXPECT_EQ(changes.first().pairId, dup);
    auto expected = bytes;
    expected.replace("\"b\"", "\"longer\"");
    auto second = PendingMapCopy::prepare(d, 1, dir.filePath("edited.map"));
    ASSERT_TRUE(second);
    ASSERT_TRUE(second.value()->publish(d));
    auto reopened = MapDocument::read(d.lastCopy());
    ASSERT_TRUE(reopened);
    EXPECT_EQ(reopened.value().originalBytes(), expected);
    EXPECT_EQ(reopened.value().sha256(), d.document().sha256());
    EXPECT_EQ(hashFile(source).value(), digest);
    RecordProperty("source_sha256_before", digest.toStdString());
    RecordProperty("source_sha256_after", hashFile(source).value().toStdString());
    RecordProperty("edited_copy_sha256", reopened.value().sha256().toStdString());
}
TEST(MapCopy, ExportPinsRevisionAndRejectsOtherSessionsAndStaleReview) {
    QTemporaryDir dir;
    const auto path = dir.filePath("base.map"), out = dir.filePath("chosen.map");
    ASSERT_TRUE(write(path, links));
    auto base = MapDocument::read(path).value();
    MapDraft d(base, path), other(base, path);
    const auto pair = d.pairId(0, 1);
    ASSERT_TRUE(d.apply(0, {{PairAction::Set, 0, pair, "target", "r1"}}));
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, out));
    auto frozen = PendingMapCopy::prepare(d, 1, out);
    ASSERT_TRUE(frozen);
    const auto r1 = d.document().sha256();
    ASSERT_TRUE(d.apply(1, {{PairAction::Set, 0, pair, "target", "r2"}}));
    EXPECT_FALSE(frozen.value()->publish(other));
    ASSERT_TRUE(frozen.value()->publish(d));
    EXPECT_EQ(hashFile(out).value(), r1);
    EXPECT_EQ(d.savedRevision(), 1);
    EXPECT_EQ(d.revision(), 2);
    EXPECT_TRUE(d.dirty());
    EXPECT_FALSE(frozen.value()->publish(d));
    ASSERT_TRUE(d.undo());
    EXPECT_FALSE(d.dirty());
    ASSERT_TRUE(d.redo());
    EXPECT_TRUE(d.dirty());
}
TEST(MapCopy, OnlyCompletedForkExportUpdatesTheSameSessionAndLeavesNewEditsDirty) {
    QTemporaryDir dir;
    const auto path = dir.filePath("base.map"), out = dir.filePath("snapshot.map");
    ASSERT_TRUE(write(path,links));
    const auto base = MapDocument::read(path).value();
    MapDraft d(base,path), other(base,path);
    auto fork = d.forkForBrushEdit();
    const auto pair = d.pairId(0,1);
    ASSERT_TRUE(fork->apply(0,{{PairAction::Set,0,pair,"target","snapshot"}}));
    auto copy = PendingMapCopy::prepare(*fork,1,out);
    ASSERT_TRUE(copy);
    EXPECT_FALSE(copy.value()->recordPublication(d));
    ASSERT_TRUE(copy.value()->publish(*fork));
    EXPECT_FALSE(copy.value()->recordPublication(other));
    ASSERT_TRUE(d.commitBrushEdit(0,*fork));
    ASSERT_TRUE(d.apply(1,{{PairAction::Set,0,pair,"target","newer"}}));
    ASSERT_TRUE(copy.value()->recordPublication(d));
    EXPECT_EQ(d.savedRevision(),1);
    EXPECT_TRUE(d.dirty());
    ASSERT_TRUE(d.undo());
    EXPECT_FALSE(d.dirty());
    EXPECT_EQ(hashFile(out).value(),d.document().sha256());
}
TEST(MapCopy, RefusesExistingSourceAliasesAndGameTree) {
    QTemporaryDir dir;
    const auto source = dir.filePath("source.map");
    ASSERT_TRUE(write(source, links));
    MapDraft d(MapDocument::read(source).value(), source);
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, source));
    auto alias = dir.filePath("alias.map");
    std::error_code ec;
    std::filesystem::create_hard_link(QFileInfo(source).filesystemFilePath(),
                                      QFileInfo(alias).filesystemFilePath(), ec);
    ASSERT_FALSE(ec) << ec.message();
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, alias));
    EXPECT_EQ(readMapBytes(alias).value(), links);
    ASSERT_TRUE(QDir(dir.path()).mkpath("example_mod/maps"));
    ASSERT_TRUE(write(dir.filePath("example_mod/liblist.gam"), "synthetic marker"));
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, dir.filePath("example_mod/maps/output.map")));
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, dir.filePath("absent/output.map")));
#ifdef Q_OS_WIN
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, dir.filePath("source.map:stream.map")));
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, dir.filePath("NUL.map")));
#endif
}
TEST(MapCopy, ChangedOrMissingSourceNeedsCurrentReviewAndNeverBecomesOutput) {
    QTemporaryDir dir;
    auto source = dir.filePath("source.map"), out = dir.filePath("copy.map");
    ASSERT_TRUE(write(source, links));
    MapDraft d(MapDocument::read(source).value(), source);
    auto staged = PendingMapCopy::prepare(d, 0, out);
    ASSERT_TRUE(staged);
    ASSERT_TRUE(write(source, "{} // new source"));
    auto first = staged.value()->publish(d);
    ASSERT_FALSE(first);
    EXPECT_EQ(first.error().code, "copy.conflict");
    EXPECT_FALSE(QFileInfo::exists(out));
    auto reviewed = inspectDiskSource(source).value();
    ASSERT_TRUE(write(source, "{} // changed again"));
    EXPECT_FALSE(staged.value()->publish(d, reviewed.fingerprint));
    auto latest = inspectDiskSource(source).value();
    ASSERT_TRUE(staged.value()->publish(d, latest.fingerprint));
    EXPECT_EQ(readMapBytes(source).value(), latest.bytes);
    EXPECT_EQ(readMapBytes(out).value(), links);
    ASSERT_TRUE(QFile::remove(source)); // Owned temporary fixture.
    EXPECT_FALSE(PendingMapCopy::prepare(d, 0, source));
    auto rescue = PendingMapCopy::prepare(d, 0, dir.filePath("rescue.map"));
    ASSERT_TRUE(rescue);
    EXPECT_FALSE(rescue.value()->publish(d));
    EXPECT_EQ(inspectDiskSource(source).value().fingerprint, "missing");
    ASSERT_TRUE(rescue.value()->publish(d, "missing"));
    EXPECT_FALSE(QFileInfo::exists(source));
}
TEST(MapCopy, MergeWadChecksDestinationAgainAndRollsBackOnFailedMap) {
    QTemporaryDir dir;
    const auto source = dir.filePath("start.map"), target = dir.filePath("123.map");
    const auto wadPath = dir.filePath("123.wad");
    ASSERT_TRUE(write(source,"{\"classname\" \"worldspawn\"}"));
    MapDraft draft(MapDocument::read(source).value(),source);
    QImage tile(32,32,QImage::Format_RGB32);
    tile.fill(Qt::red);
    const auto foreign = wad::fromImage(tile,"RED").value();
    wad::ImagePack pack;
    ASSERT_TRUE(pack.append(foreign));
    const auto prior = pack.finish();
    tile.fill(Qt::green);
    ASSERT_TRUE(pack.append(wad::fromImage(tile,"GREEN").value()));
    const auto staged = draft.stageTextureWad("GREEN",pack.finish());
    ASSERT_TRUE(staged);
    ASSERT_TRUE(draft.apply(0,{{PairAction::Append,0,0,"wad",staged.value()}}));
    auto corrupt = prior;
    corrupt[31] ^= 1;
    for (const auto& other : {foreign,corrupt}) {
        ASSERT_TRUE(write(wadPath,other));
        const auto blocked = PendingMapCopy::prepare(draft,1,target);
        ASSERT_FALSE(blocked);
        EXPECT_EQ(blocked.error().code,"copy.wad_exists");
        ASSERT_TRUE(write(wadPath,prior));
        auto late = PendingMapCopy::prepare(draft,1,target);
        ASSERT_TRUE(late);
        ASSERT_TRUE(write(wadPath,other));
        EXPECT_FALSE(late.value()->publish(draft));
        EXPECT_EQ(wad::Archive::open(wadPath).value().contents(),other);
        EXPECT_FALSE(QFileInfo::exists(wadPath+".bak"));
        EXPECT_FALSE(QFileInfo::exists(target));
    }
    ASSERT_TRUE(write(wadPath,prior));
    {
        auto copy = PendingMapCopy::prepare(draft,1,target);
        ASSERT_TRUE(copy);
        const auto temps = QDir(dir.path()).entryList({".gams-*.tmp"},QDir::Files|QDir::Hidden);
        ASSERT_EQ(temps.size(),1);
        ASSERT_TRUE(write(dir.filePath(temps.first()),"partial"));
        const auto failed = copy.value()->publish(draft);
        ASSERT_FALSE(failed);
        EXPECT_EQ(failed.error().code,"copy.verify");
        EXPECT_EQ(failed.error().location,dir.filePath(temps.first()));
        EXPECT_FALSE(QFileInfo::exists(target));
        EXPECT_EQ(wad::Archive::open(wadPath).value().contents(),prior);
        EXPECT_TRUE(draft.dirty());
    }
    ASSERT_TRUE(write(wadPath+".bak","reserved"));
    auto retry = PendingMapCopy::prepare(draft,1,target);
    ASSERT_TRUE(retry);
    auto published = retry.value()->publish(draft);
    ASSERT_TRUE(published) << published.error().message.toStdString();
    EXPECT_EQ(wad::Archive::open(wadPath+".1.bak").value().contents(),prior);
    EXPECT_EQ(readMapBytes(wadPath+".bak").value(),"reserved");
    const auto merged = wad::Archive::open(wadPath);
    ASSERT_TRUE(merged && merged.value().isImagePack());
    ASSERT_EQ(merged.value().entries().size(),2);
    EXPECT_EQ(merged.value().entries().first().name,"RED");
    EXPECT_EQ(merged.value().entries().last().name,"GREEN");
}

TEST(MapCopy, MergeWadProtectsDamagedReferencedPackAndNewerDraftEdits) {
    QTemporaryDir dir;
    const auto source = dir.filePath("123.map");
    const auto wadPath = dir.filePath("custom.wad");
    ASSERT_TRUE(write(source,"{\n\"classname\" \"worldspawn\"\n\"wad\" \"custom.wad\"\n}"));
    MapDraft draft(MapDocument::read(source).value(),source);
    QImage tile(16,16,QImage::Format_RGB32);
    tile.fill(Qt::red);
    wad::ImagePack pack;
    ASSERT_TRUE(pack.append(wad::fromImage(tile,"OLD").value()));
    const auto prior = pack.finish();
    auto corrupt = prior;
    corrupt[28] ^= 1;
    ASSERT_TRUE(write(wadPath,corrupt));
    ASSERT_TRUE(pack.append(wad::fromImage(tile,"NEW").value()));
    const auto path = draft.stageTextureWad("NEW",pack.finish());
    ASSERT_TRUE(path);
    ASSERT_TRUE(draft.apply(0,{{PairAction::Set,0,draft.pairId(0,1),"wad","custom.wad;"+path.value()}}));
    auto blocked = PendingMapCopy::prepare(draft,1,source);
    ASSERT_FALSE(blocked);
    EXPECT_EQ(blocked.error().code,"copy.wad_changed");
    EXPECT_EQ(wad::Archive::open(wadPath).value().contents(),corrupt);
    EXPECT_FALSE(QFileInfo::exists(wadPath+".bak"));
    ASSERT_TRUE(write(wadPath,prior));
    auto staged = PendingMapCopy::prepare(draft,1,source);
    ASSERT_TRUE(staged);
    ASSERT_TRUE(draft.apply(1,{{PairAction::Append,0,0,"message","newer"}}));
    ASSERT_TRUE(staged.value()->publish(draft));
    EXPECT_TRUE(draft.dirty());
    EXPECT_EQ(draft.firstValue(0,"message"),"newer");
    EXPECT_EQ(wad::Archive::open(wadPath+".bak").value().contents(),prior);
    EXPECT_EQ(wad::Archive::open(wadPath).value().entries().size(),2);
    auto more = PendingMapCopy::prepare(draft,2,dir.filePath("more.map"));
    ASSERT_TRUE(more && more.value()->publish(draft));
    EXPECT_FALSE(QFileInfo::exists(wadPath+".1.bak"));
    EXPECT_EQ(draft.firstValue(0,"wad"),"custom.wad");
    EXPECT_FALSE(draft.dirty());
}

TEST(MapCopy, ImagePackRollsBackWhenMapVerificationFailsAndProtectsForeignRecoveryFiles) {
    QTemporaryDir dir;
    const auto source = dir.filePath("source.map"), target = dir.filePath("123.map");
    ASSERT_TRUE(write(source,"{\"classname\" \"worldspawn\"}"));
    MapDraft draft(MapDocument::read(source).value(),source);
    QImage image(32,32,QImage::Format_RGB32);
    image.fill(Qt::red);
    const auto original = wad::fromImage(image,"RED");
    ASSERT_TRUE(original);
    wad::ImagePack pack;
    ASSERT_TRUE(pack.append(original.value()));
    const auto path = draft.stageTextureWad("RED",pack.finish());
    ASSERT_TRUE(path);
    ASSERT_TRUE(draft.apply(0,{{PairAction::Append,0,0,"wad",path.value()}}));
    auto staged = PendingMapCopy::prepare(draft,1,target);
    ASSERT_TRUE(staged);
    const auto temps = QDir(dir.path()).entryList({".gams-*.tmp"}, QDir::Files | QDir::Hidden);
    ASSERT_EQ(temps.size(),1);
    ASSERT_TRUE(write(dir.filePath(temps.first()),"partial"));
    EXPECT_FALSE(staged.value()->publish(draft));
    EXPECT_FALSE(QFileInfo::exists(target));
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("123.wad")));
    EXPECT_TRUE(draft.dirty());
    auto prior = saveRecoveryMap(draft,dir.path(),1);
    ASSERT_TRUE(prior);
    auto priorPack = prior.value().chopped(4)+".wad";
    ASSERT_TRUE(write(priorPack,original.value()));
    ASSERT_TRUE(saveRecoveryMap(draft,dir.path(),1));
    EXPECT_FALSE(QFileInfo::exists(prior.value()));
    EXPECT_TRUE(QFileInfo::exists(priorPack));
}
TEST(MapCopy, VerificationFailureLeavesHistoryAndLastSavedMarkerIntactForRetry) {
    QTemporaryDir dir;
    auto source = dir.filePath("source.map"), out = dir.filePath("copy.map");
    ASSERT_TRUE(write(source, links));
    MapDraft d(MapDocument::read(source).value(), source);
    auto saved = PendingMapCopy::prepare(d, 0, dir.filePath("previous.map"));
    ASSERT_TRUE(saved);
    ASSERT_TRUE(saved.value()->publish(d));
    const auto previous = d.lastCopy();
    ASSERT_TRUE(d.apply(0, {{PairAction::Remove, 0, d.pairId(0, 1), {}, {}}}));
    ASSERT_TRUE(d.createPoint(1, {{"classname", "node"}}));
    ASSERT_TRUE(d.undo());
    const auto snapshot = d.document().sha256();
    {
        auto stage = PendingMapCopy::prepare(d, 3, out);
        ASSERT_TRUE(stage);
        auto temps = QDir(dir.path()).entryList({".gams-*.tmp"}, QDir::Files | QDir::Hidden);
        ASSERT_EQ(temps.size(), 1);
        ASSERT_TRUE(write(dir.filePath(temps.first()), "partial"));
        auto failed = stage.value()->publish(d);
        ASSERT_FALSE(failed);
        EXPECT_EQ(failed.error().code, "copy.verify");
        EXPECT_FALSE(QFileInfo::exists(out));
        EXPECT_EQ(d.revision(), 3);
        EXPECT_TRUE(d.dirty());
        EXPECT_EQ(d.savedRevision(), 0);
        EXPECT_EQ(d.lastCopy(), previous);
        EXPECT_TRUE(d.canUndo());
        EXPECT_TRUE(d.canRedo());
        EXPECT_EQ(d.document().sha256(), snapshot);
    }
    EXPECT_TRUE(QDir(dir.path()).entryList({".gams-*.tmp"}, QDir::Files | QDir::Hidden).isEmpty());
    auto retry = PendingMapCopy::prepare(d, 3, out);
    ASSERT_TRUE(retry);
    ASSERT_TRUE(retry.value()->publish(d));
    EXPECT_EQ(hashFile(out).value(), snapshot);
    EXPECT_EQ(readMapBytes(source).value(), links);
    EXPECT_TRUE(d.canRedo());
}
#ifdef Q_OS_WIN
TEST(MapCopy, ActiveSourceWriterBlocksPublicationUntilReleased) {
    QTemporaryDir dir;
    auto source = dir.filePath("source.map"), target = dir.filePath("private.map");
    ASSERT_TRUE(write(source, links));
    MapDraft d(MapDocument::read(source).value(), source);
    auto pending = PendingMapCopy::prepare(d, 0, target);
    ASSERT_TRUE(pending);
    QFile writer(source);
    ASSERT_TRUE(writer.open(QIODevice::ReadWrite));
    auto busy = pending.value()->publish(d);
    ASSERT_FALSE(busy);
    EXPECT_EQ(busy.error().code, "copy.busy");
    EXPECT_FALSE(QFileInfo::exists(target));
    writer.close();
    ASSERT_TRUE(pending.value()->publish(d));
    EXPECT_EQ(readMapBytes(target).value(), links);
}
#endif
TEST(MapCopy, ConcurrentPublishHasExactlyOneCompleteWinner) {
    QTemporaryDir dir;
    auto source = dir.filePath("source.map"), out = dir.filePath("contended.map");
    ASSERT_TRUE(write(source, links));
    auto base = MapDocument::read(source).value();
    MapDraft a(base, source), b(base, source);
    ASSERT_TRUE(a.apply(0, {{PairAction::Set, 0, a.pairId(0, 1), "target", "A"}}));
    ASSERT_TRUE(b.apply(0, {{PairAction::Set, 0, b.pairId(0, 1), "target", "B"}}));
    auto first = PendingMapCopy::prepare(a, 1, out), second = PendingMapCopy::prepare(b, 1, out);
    ASSERT_TRUE(first && second);
    std::latch start(2);
    auto attempt = [&](PendingMapCopy& staged, MapDraft& draft) {
        start.arrive_and_wait();
        return bool(staged.publish(draft));
    };
    auto result = std::async(std::launch::async, attempt, std::ref(*first.value()), std::ref(a));
    const bool wonB = attempt(*second.value(), b);
    const bool wonA = result.get();
    ASSERT_NE(wonA, wonB);
    EXPECT_EQ(readMapBytes(out).value(), (wonA ? a : b).document().originalBytes());
    EXPECT_TRUE((wonA ? b : a).dirty());
    EXPECT_EQ(readMapBytes(source).value(), links);
}

TEST(MapCopy, RecoveryKeepsOwnCopiesAndBackupPreservesOriginal) {
    QTemporaryDir dir;
    const auto source = dir.filePath("original.map");
    ASSERT_TRUE(write(source, links));
    MapDraft draft(MapDocument::read(source).value(), source);
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "target", "new"}}));
    auto first = saveRecoveryMap(draft, dir.path(), 0);
    ASSERT_TRUE(first) << first.error().message.toStdString();
    QDir copies = QFileInfo(first.value()).dir();
    ASSERT_TRUE(write(copies.filePath("mine.map"), "user file"));
    ASSERT_TRUE(saveRecoveryMap(draft, dir.path(), 0));
    auto latest = saveRecoveryMap(draft, dir.path(), 2);
    ASSERT_TRUE(latest);
    EXPECT_EQ(copies.entryList({"*.map"}, QDir::Files).size(), 3);
    EXPECT_FALSE(QFile::exists(first.value()));
    EXPECT_TRUE(QFile::exists(copies.filePath("mine.map")));
    EXPECT_EQ(readMapBytes(latest.value()).value(), draft.document().originalBytes());
    EXPECT_TRUE(draft.dirty());
    const auto target = dir.filePath("export.map");
    auto copy = PendingMapCopy::prepare(draft, draft.revision(), target);
    ASSERT_TRUE(copy);
    auto published = copy.value()->publish(draft, {}, true);
    ASSERT_TRUE(published) << published.error().message.toStdString();
    EXPECT_EQ(readMapBytes(target + ".source.bak").value(), links);
    EXPECT_EQ(readMapBytes(source).value(), links);
    EXPECT_EQ(readMapBytes(target).value(), draft.document().originalBytes());
}
TEST(DraftHistory, ConfigurableUndoLimitTrimsHistory) {
    MapDraft draft(MapDocument::parse(links).value());
    draft.setUndoLimit(2);
    for (const auto& name : {"one", "two", "three"})
        ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, 0, draft.pairId(0, 1), "target", name}}));
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.undo());
    EXPECT_FALSE(draft.undo());
    draft.setUndoLimit(0);
    EXPECT_FALSE(draft.canRedo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, 0, draft.pairId(0, 1), "target", "last"}}));
    EXPECT_FALSE(draft.canUndo());
}
