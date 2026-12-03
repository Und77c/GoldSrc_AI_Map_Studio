#include "apps/desktop/ai_proposal.h"
#include "apps/desktop/asset_manager.h"
#include "apps/desktop/inspector_view.h"
#include "apps/desktop/window.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFile>
#include <QTest>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool write(const QString& path, const QByteArray& text) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
}
template <class T> T* tab(QTabWidget* tabs) {
    for (int i = 0; i < tabs->count(); ++i)
        if (auto* result = dynamic_cast<T*>(tabs->widget(i)))
            return result;
    return nullptr;
}
} // namespace
TEST(InspectorDesktop, LocatesDuplicateFieldWithoutChangingSource) {
    QTemporaryDir dir;
    const auto map = dir.filePath("input.map"), fgd = dir.filePath("input.fgd");
    const QByteArray bytes = "{\"classname\" \"node\" \"count\" \"7\" \"count\" \"bad\" \"target\" \"missing\" "
                             "\"model\" \"missing.spr\"}";
    ASSERT_TRUE(write(map, bytes));
    ASSERT_TRUE(write(fgd, "@PointClass = node [count(integer)]"));
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(map));
    ASSERT_TRUE(studio.importFgd(fgd));
    studio.show();
    const auto hash = hashFile(map).value();
    bool inspected = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto* table = dialog->findChild<QTableWidget*>("inspectorFindings");
        if (!table) {
            dialog->reject();
            return;
        }
        const auto png = qEnvironmentVariable("GAMS_P52_IMAGE");
        if (!png.isEmpty()) {
            QTest::qWait(40);
            EXPECT_TRUE(dialog->grab().save(png));
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, 1)->text() == "field.fgd") {
                inspected = true;
                table->cellDoubleClicked(row, 0);
                return;
            }
        }
        dialog->reject();
    });
    studio.findChild<QPushButton*>("mapInspector")->click();
    ASSERT_TRUE(inspected);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    ASSERT_TRUE(pairs);
    EXPECT_EQ(pairs->currentRow(), 2);
    EXPECT_EQ(pairs->item(2, 1)->text(), "bad");
    EXPECT_EQ(studio.draft()->revision(), 0);
    EXPECT_EQ(hashFile(map).value(), hash);
}
TEST(InspectorDesktop, WarningsNeedSeparateAcknowledgementAndCancelPreservesDraft) {
    for (bool confirm : {false, true}) {
        const QByteArray bytes = "{\"classname\" \"node\" \"origin\" \"1 2 3\" \"target\" \"missing\"}";
        MapDraft draft(MapDocument::parse(bytes).value());
        AiProposalDialog dialog(draft, {0});
        dialog.show();
        auto* apply = dialog.findChild<QPushButton*>("aiApply");
        auto* ack = dialog.findChild<QCheckBox*>("aiAcknowledge");
        dialog.findChild<QPushButton*>("aiGenerate")->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return !apply->property("proposalId").toString().isEmpty(); }, 7000));
        ASSERT_TRUE(ack->isVisible());
        EXPECT_FALSE(apply->isEnabled());
        auto* checks = dialog.findChild<QTableWidget*>("aiSemantic");
        ASSERT_TRUE(checks);
        EXPECT_GT(checks->rowCount(), 0);
        apply->click();
        EXPECT_EQ(draft.document().originalBytes(), bytes);
        const auto png = qEnvironmentVariable("GAMS_P52_REVIEW_IMAGE");
        if (!confirm && !png.isEmpty()) {
            auto* tabs = dialog.findChild<QTabWidget*>();
            ASSERT_TRUE(tabs);
            tabs->setCurrentWidget(checks);
            QTest::qWait(40);
            EXPECT_TRUE(dialog.grab().save(png));
        }
        if (!confirm)
            dialog.findChild<QPushButton*>("aiCancel")->click();
        else {
            ack->setChecked(true);
            ASSERT_TRUE(apply->isEnabled());
            apply->click();
            EXPECT_EQ(draft.firstValue(0, "origin"), "1 2 11");
            ASSERT_TRUE(draft.undo());
        }
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    }
}
TEST(InspectorDesktop, ProcessProposalCannotBypassLoadedFgdConstraint) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"node\" \"origin\" \"1 2 3\"}").value());
    const auto catalog = FgdCatalog::parse("@PointClass = node [origin(choices) = [\"1 2 3\" : \"Fixed\"]]");
    ASSERT_TRUE(catalog);
    AiProposalDialog dialog(draft, {0}, nullptr, {catalog.value(), {}});
    dialog.show();
    dialog.findChild<QPushButton*>("aiGenerate")->click();
    auto* status = dialog.findChild<QLabel*>("aiStatus");
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("SEMANTIC_REJECTED"); }, 7000));
    EXPECT_FALSE(dialog.findChild<QPushButton*>("aiApply")->isEnabled());
    EXPECT_EQ(draft.revision(), 0);
}
TEST(InspectorDesktop, AssetManagerSnapshotFollowsDraftRefreshAndProjectIdentity) {
    const QString root = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/");
    Window window;
    ASSERT_TRUE(window.openProject(root + "project.gams"));
    window.show();
    auto* tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    ASSERT_TRUE(tabs);
    auto* studio = tab<EntityStudio>(tabs);
    auto* assets = tab<AssetManager>(tabs);
    ASSERT_TRUE(studio && assets);
    ASSERT_TRUE(studio->openMap(root + "beacon.map"));
    const auto sourceHash = hashFile(root + "beacon.map").value();
    tabs->setCurrentWidget(assets);
    ASSERT_TRUE(QTest::qWaitFor([&] { return assets->evidence().has_value(); }, 10000));
    ASSERT_TRUE(studio->assetEvidence);
    auto snapshot = studio->assetEvidence();
    ASSERT_TRUE(snapshot);
    auto evidence = inspector::inspect(*studio->draft(), {1, 3}, {studio->catalog(), snapshot});
    ASSERT_TRUE(evidence);
    EXPECT_EQ(evidence.value().resources[0].toObject().value("status"), "Resolved");
    EXPECT_EQ(evidence.value().resources[1].toObject().value("status"), "Missing");
    tabs->setCurrentWidget(studio);
    auto* tree = studio->findChild<QTreeWidget*>("mapEntityTree");
    ASSERT_TRUE(tree);
    tree->clearSelection();
    tree->setCurrentItem(tree->topLevelItem(1));
    auto* pairs = studio->findChild<QTableWidget*>("mapPairs");
    pairs->setCurrentCell(2, 1);
    studio->findChild<QLineEdit*>("mapEditValue")->setText("0 0 56");
    studio->findChild<QPushButton*>("mapSet")->click();
    ASSERT_TRUE(studio->draft()->dirty());
    auto stale = inspector::inspect(*studio->draft(), {1}, {studio->catalog(), studio->assetEvidence()});
    ASSERT_TRUE(stale);
    EXPECT_EQ(stale.value().assetState, "Stale");
    assets->refresh();
    ASSERT_TRUE(QTest::qWaitFor(
        [&] {
            auto s = studio->assetEvidence();
            return s && s->mapHash == studio->draft()->document().sha256();
        },
        10000));
    EXPECT_EQ(inspector::inspect(*studio->draft(), {1}, {studio->catalog(), studio->assetEvidence()})
                  .value()
                  .assetState,
              "Snapshot");
    studio->findChild<QPushButton*>("mapUndo")->click();
    QTemporaryDir dir;
    const auto other = dir.filePath("other.map");
    ASSERT_TRUE(write(other, "{\"origin\" \"0 0 0\"}"));
    ASSERT_TRUE(studio->openMap(other));
    EXPECT_FALSE(studio->assetEvidence());
    EXPECT_EQ(hashFile(root + "beacon.map").value(), sourceHash);
}
TEST(InspectorProcess, NewReadToolsCrossTheProcessBoundaryBeforeProposal) {
    QTemporaryDir dir;
    const auto script = dir.filePath("read_tools.py");
    ASSERT_TRUE(write(script, R"PY(import json,sys
initial=json.loads(sys.stdin.readline());seed=initial['seed'];serial=0
def call(method,params):
    global serial
    serial+=1
    r=dict(seed,requestId=str(serial),method=method,params=params)
    print(json.dumps({'type':'tool','request':r}),flush=True)
    reply=json.loads(sys.stdin.readline())
    assert reply['requestId']==r['requestId'] and 'error' not in reply
    return reply['result']
qa=call('qa.list',{'cursor':0,'limit':16});assert qa['items']
refs=call('entity.references',{'entityId':0,'direction':'outgoing','cursor':0,'limit':16})
assert refs['items'][0]['status']=='Missing'
assets=call('asset.lookup',{'name':'missing.spr','cursor':0,'limit':16})
assert assets['items'][0]['status']=='Unavailable'
entity=call('entity.get',{'entityId':0})
pair=next(p for p in entity['orderedPairs'] if p['key']=='origin')
proposal=call('map.propose',{'baseRevision':seed['revision'],'reason':'synthetic process test',
  'ops':[{'op':'SetValue','entityId':0,'pairId':pair['pairId'],'expected':pair['value'],'value':'1 2 11'}]})
assert proposal['semantic']['acknowledgementRequired']
print(json.dumps({'type':'done','proposalId':proposal['proposalId']}),flush=True)
)PY"));
    MapDraft draft(
        MapDocument::parse("{\"origin\" \"1 2 3\" \"target\" \"missing\" \"model\" \"missing.spr\"}").value());
    ai::Broker broker(draft, {0});
    ai::OfflineRun run(broker, ai::offlinePython(), script);
    bool completed = false, success = false;
    QString id;
    run.finished = [&](bool ok, const QString& result) {
        success = ok;
        completed = true;
        id = result;
    };
    run.start(8);
    ASSERT_TRUE(QTest::qWaitFor([&] { return completed; }, 7000));
    ASSERT_TRUE(success) << id.toStdString();
    EXPECT_EQ(draft.revision(), 0);
    const auto view = broker.proposal(id).value("result").toObject();
    EXPECT_TRUE(broker.commitReviewed(id, view.value("diffDigest").toString(), true).contains("result"));
}
