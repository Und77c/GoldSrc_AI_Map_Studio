#include "apps/desktop/ai_proposal.h"
#include "apps/desktop/entity_studio.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFile>
#include <QJsonDocument>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTest>
#include <QTreeWidget>
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray sample = "// original\n{\"classname\" \"info_target\" \"origin\" \"10 20 30\"}\n"
                          "{\"classname\" \"info_target\" \"origin\" \"0 0 0\"}";
bool write(const QString& path, const QByteArray& data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
struct Outcome {
    bool complete{}, success{};
    QString result;
};
void observe(OfflineRun& run, Outcome& out) {
    run.finished = [&](bool success, const QString& result) { out = {true, success, result}; };
}
} // namespace
TEST(AiProcess, RealPythonQueriesProposesAndCannotChangeTheDraft) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0, 1});
    OfflineRun run(broker, offlinePython(), offlineScript());
    Outcome out;
    observe(run, out);
    run.start(8);
    ASSERT_TRUE(QTest::qWaitFor([&] { return out.complete; }, 7000));
    ASSERT_TRUE(out.success) << out.result.toStdString();
    const auto view = broker.proposal(out.result).value("result").toObject();
    ASSERT_EQ(view.value("diff").toArray().size(), 2);
    EXPECT_EQ(draft.document().originalBytes(), sample);
    EXPECT_GT(run.sentBytes(), 0);
    EXPECT_GT(run.receivedBytes(), 0);
    ASSERT_TRUE(broker.commitReviewed(out.result, view.value("diffDigest").toString()).contains("result"));
    EXPECT_EQ(draft.firstValue(0, "origin"), "10 20 38");
    EXPECT_EQ(draft.firstValue(1, "origin"), "0 0 8");
    EXPECT_EQ(draft.revision(), 1);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(AiProcess, MissingAmbiguousAndNonFiniteOriginsRejectTheWholeBatch) {
    for (const auto& fields : {QByteArray("\"k\" \"v\""), QByteArray("\"origin\" \"nan 0 1\""),
                               QByteArray("\"origin\" \"1 2 3\" \"origin\" \"4 5 6\"")}) {
        const auto input = sample + "\n{" + fields + "}";
        MapDraft draft(MapDocument::parse(input).value());
        Broker broker(draft, {0, 2});
        OfflineRun run(broker, offlinePython(), offlineScript());
        Outcome out;
        observe(run, out);
        run.start(8);
        ASSERT_TRUE(QTest::qWaitFor([&] { return out.complete; }, 7000));
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), input);
    }
}
TEST(AiProcess, TimeoutCancelRevocationAndMissingExecutableDoNotFallback) {
    QTemporaryDir dir;
    auto script = dir.filePath("wait.py");
    ASSERT_TRUE(write(script, "import sys,time\nsys.stdin.readline()\ntime.sleep(10)\n"));
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        OfflineRun run(broker, mode == 3 ? dir.filePath("absent.exe") : offlinePython(),
                       mode == 2 ? offlineScript() : script);
        Outcome out;
        observe(run, out);
        run.start(8, mode == 0 ? 60 : 3000);
        if (mode == 1)
            run.cancel();
        if (mode == 2)
            broker.revoke();
        ASSERT_TRUE(QTest::qWaitFor([&] { return out.complete; }, 5000));
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        if (mode == 0)
            EXPECT_EQ(out.result, "TIMEOUT");
        if (mode == 1)
            EXPECT_EQ(out.result, "CANCELLED");
        if (mode == 2)
            EXPECT_EQ(out.result, "PERMISSION_DENIED");
        if (mode == 3)
            EXPECT_EQ(out.result, "PROVIDER_UNAVAILABLE");
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(AiProcess, MalformedOversizedForgedAndCrashedProvidersAreRejected) {
    const QList<QByteArray> scripts{
        "import sys\nsys.stdin.readline()\nprint('not-json',flush=True)\n",
        "import sys\nsys.stdin.readline()\nprint('x'*70000,flush=True)\n",
        "import sys\nsys.stdin.readline()\nsys.exit(7)\n",
        "import sys,json\na=json.loads(sys.stdin.readline());r=a['seed'];r['method']='map.commit'\n"
        "print(json.dumps({'type':'tool','request':r}),flush=True)\n",
        "import sys,json\na=json.loads(sys.stdin.readline());r=a['seed'];r['params']={'entityId':1}\n"
        "print(json.dumps({'type':'tool','request':r}),flush=True)\n",
        "import "
        "sys,json\nsys.stdin.readline()\nprint(json.dumps({'type':'done','proposalId':'forged'}),flush=True)"
        "\n"};
    for (const auto& text : scripts) {
        QTemporaryDir dir;
        auto script = dir.filePath("fault.py");
        ASSERT_TRUE(write(script, text));
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        OfflineRun run(broker, offlinePython(), script);
        Outcome out;
        observe(run, out);
        run.start(8);
        ASSERT_TRUE(QTest::qWaitFor([&] { return out.complete; }, 7000));
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(AiProcess, ManualEditDuringRequestInvalidatesTheResult) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    OfflineRun run(broker, offlinePython(), offlineScript());
    Outcome out;
    observe(run, out);
    run.start(8);
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "10 20 31"}}));
    ASSERT_TRUE(QTest::qWaitFor([&] { return out.complete; }, 7000));
    EXPECT_FALSE(out.success);
    EXPECT_EQ(out.result, "REVISION_CONFLICT");
    EXPECT_EQ(draft.firstValue(0, "origin"), "10 20 31");
    EXPECT_EQ(draft.revision(), 1);
}
TEST(AiProcess, ProposalThenCrashTrailingOutputOrHangIsNeverAccepted) {
    const auto quoted = QJsonDocument(QJsonArray{offlineScript()}).toJson(QJsonDocument::Compact);
    for (const auto& tail : {QByteArray("sys.exit(9)\n"), QByteArray("print('trailing',flush=True)\n"),
                             QByteArray("import time; time.sleep(10)\n")}) {
        QTemporaryDir dir;
        const auto script = dir.filePath("after_proposal.py");
        ASSERT_TRUE(
            write(script, "import runpy,sys\nrunpy.run_path(" + quoted + "[0],run_name='__main__')\n" + tail));
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        OfflineRun run(broker, offlinePython(), script);
        Outcome out;
        observe(run, out);
        run.start(8, 1000);
        ASSERT_TRUE(QTest::qWaitFor([&] { return out.complete; }, 3000));
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(AiDesktop, PreviewCancelAndStaleApprovalKeepDraftUntouched) {
    for (int mode = 0; mode < 2; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        AiProposalDialog dialog(draft, {0});
        dialog.show();
        auto* apply = dialog.findChild<QPushButton*>("aiApply");
        auto* generate = dialog.findChild<QPushButton*>("aiGenerate");
        ASSERT_TRUE(apply && generate);
        EXPECT_FALSE(apply->isEnabled());
        generate->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return apply->isEnabled(); }, 7000));
        EXPECT_EQ(draft.document().originalBytes(), sample);
        auto* diff = dialog.findChild<QTableWidget*>("aiDiff");
        ASSERT_TRUE(diff);
        ASSERT_EQ(diff->rowCount(), 1);
        EXPECT_EQ(diff->item(0, 2)->text(), "10 20 30");
        EXPECT_EQ(diff->item(0, 3)->text(), "10 20 38");
        const auto image = qEnvironmentVariable("GAMS_P51_IMAGE");
        if (mode == 0 && !image.isEmpty()) {
            QTest::qWait(30);
            ASSERT_TRUE(dialog.grab().save(image));
        }
        if (mode == 0) {
            dialog.findChild<QPushButton*>("aiCancel")->click();
            EXPECT_EQ(draft.document().originalBytes(), sample);
        } else {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "1 2 3"}}));
            apply->click();
            EXPECT_NE(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(draft.firstValue(0, "origin"), "1 2 3");
            EXPECT_TRUE(dialog.findChild<QLabel*>("aiStatus")->text().contains("REVISION_CONFLICT"));
        }
    }
}
TEST(AiDesktop, EntityStudioEntryExplicitApprovalUndoAndSourceHash) {
    QTemporaryDir dir;
    const auto path = dir.filePath("sample.map");
    ASSERT_TRUE(write(path, sample));
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    const auto hash = hashFile(path).value();
    auto* entry = studio.findChild<QPushButton*>("mapAiProposal");
    ASSERT_TRUE(entry);
    QTimer poll;
    bool requested = false, reviewed = false;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "aiProposalDialog")
            return;
        if (!requested) {
            requested = true;
            dialog->findChild<QPushButton*>("aiGenerate")->click();
        }
        auto* apply = dialog->findChild<QPushButton*>("aiApply");
        if (apply->isEnabled()) {
            EXPECT_EQ(studio.draft()->document().originalBytes(), sample);
            reviewed = true;
            apply->click();
        }
    });
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    poll.start(20);
    watchdog.start(8000);
    entry->click();
    poll.stop();
    watchdog.stop();
    ASSERT_TRUE(reviewed);
    EXPECT_EQ(studio.draft()->firstValue(0, "origin"), "10 20 38");
    auto* undo = studio.findChild<QPushButton*>("mapUndo");
    ASSERT_TRUE(undo && undo->isEnabled());
    undo->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), sample);
    EXPECT_EQ(hashFile(path).value(), hash);
}
