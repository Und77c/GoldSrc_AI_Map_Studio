#include "core/map_core/autosave.h"
#include "core/map_core/map_copy.h"
#include "core/map_core/source.h"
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
