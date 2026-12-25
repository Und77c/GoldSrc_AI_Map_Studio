#include "tests/fixtures/brush_operations.h"
#include "services/guidance/session.h"
#include "services/guidance/review.h"
#include "services/guidance/learning_record.h"
#include "services/guidance/coaching.h"
#include <gtest/gtest.h>

namespace gams::guidance {
namespace {
class GuidancePace : public ::testing::Test {
  protected:
    using Pace = Session::Pace;
    Session session;
    Frame frame;
    void SetUp() override { session.observe(frame); }
    void fail(int id, size_t value, int second, Skill skill = Skill::Spawn, size_t key = 1) {
        ++frame.revision;
        session.observe(frame);
        session.trackPlacement(skill, id, key, value, Session::Clock::time_point{} + std::chrono::seconds(second));
    }
    void fix(int id, size_t value, Skill skill = Skill::Spawn) {
        ++frame.revision;
        session.observe(frame);
        session.confirmPlacement(skill,id,value);
    }
};

TEST_F(GuidancePace, M29CorrectionNeedsRepeatedEvidenceAndNeverSurvivesUndo) {
    fail(7,1,0);
    fix(7,2);
    EXPECT_EQ(session.correction().skill, Skill::None);
    fail(8,1,1);
    fail(8,2,2);
    fail(8,3,3);
    ASSERT_TRUE(session.persistentIssue());
    fix(8,4);
    EXPECT_EQ(session.correction().entity,8);
    EXPECT_EQ(session.correction().skill, Skill::Spawn);
    session.observe(frame);
    EXPECT_EQ(session.correction().entity,8);
    ++frame.revision;
    session.observe(frame,"undo");
    EXPECT_EQ(session.correction().skill, Skill::None);
    fail(8,1,4);
    fail(8,2,5);
    fail(8,3,6);
    fix(8,3);
    EXPECT_EQ(session.correction().skill, Skill::None);
}

TEST_F(GuidancePace, TwoDifferentDirectCorrectionsDelayOnlyTheirOwnSkill) {
    for (int id : {4,4,4}) {
        fail(id,1,0);
        fix(id,2);
        EXPECT_EQ(session.pace(Skill::Spawn),Pace::Normal);
    }
    fail(5,1,1);
    fix(5,2);
    EXPECT_EQ(session.pace(Skill::Spawn),Pace::Later);
    EXPECT_EQ(session.pace(Skill::Lamp),Pace::Normal);
    fail(6,1,2);
    fail(6,2,3);
    fail(6,3,45);
    EXPECT_FALSE(session.persistentIssue());
    fail(6,4,49); // The three edits span 46s.
    EXPECT_FALSE(session.persistentIssue());
    fail(6,5,90); // Now 45s from first to last.
    EXPECT_TRUE(session.persistentIssue());
    fix(6,6);
    EXPECT_EQ(session.pace(Skill::Spawn),Pace::Earlier);
    fail(7,1,100);
    for (int i=0; i<20; ++i) fail(7,1,101);
    EXPECT_FALSE(session.persistentIssue());
    fail(7,2,102);
    EXPECT_TRUE(session.persistentIssue());
    fix(7,3);
    EXPECT_EQ(session.pace(Skill::Spawn),Pace::Normal);
}

TEST_F(GuidancePace, APassOnAnotherObjectOrUnchangedFieldCannotTrainThePace) {
    for (int id : {1,2,3}) {
        fail(id,10,0);
        fix(id+1,11);
        session.clearIssue();
        fail(id,10,1);
        fix(id,10);
        session.clearIssue();
        fail(id,10,2);
        fix(id,11,Skill::Brightness);
        session.clearIssue();
        fail(id,10,3);
        ++frame.revision;
        fix(id,11);
        session.clearIssue();
    }
    EXPECT_EQ(session.pace(Skill::Spawn),Pace::Normal);
    EXPECT_EQ(session.pace(Skill::Brightness),Pace::Normal);
}

TEST_F(GuidancePace, EditorClearingAfterEditDiffersFromPickingAnotherObject) {
    frame.selected = 5;
    fail(5,10,0);
    fail(5,11,1);
    frame.selected = -1;
    session.observe(frame,{},true);
    frame.selected = 5;
    session.observe(frame);
    fail(5,12,2);
    EXPECT_TRUE(session.persistentIssue());
    frame.selected = 6;
    session.observe(frame);
    frame.selected = 5;
    fail(5,13,3);
    EXPECT_FALSE(session.persistentIssue());
    fail(5,14,4);
    EXPECT_FALSE(session.persistentIssue());
    frame.selected = -1;
    session.observe(frame); // explicit deselection
    frame.selected = 5;
    fail(5,15,5);
    EXPECT_FALSE(session.persistentIssue());
}

TEST_F(GuidancePace, NoCreditForChangingCauseOrReplayingHistory) {
    for (int id : {1,2}) {
        fail(id,10,0);
        fail(id,11,1,Skill::Spawn,2);
        fix(id,12);
    }
    EXPECT_EQ(session.pace(Skill::Spawn),Pace::Normal);
    for (const QString reason : {"undo","redo","document","window"}) {
        fail(1,10,0);
        fail(1,11,1);
        fail(1,12,2);
        fix(1,13);
        ASSERT_EQ(session.pace(Skill::Spawn),Pace::Earlier);
        if (reason == "document") frame.document = QUuid::createUuid();
        if (reason == "window") frame.window = QUuid::createUuid();
        ++frame.revision;
        session.observe(frame,reason);
        EXPECT_EQ(session.pace(Skill::Spawn),Pace::Normal);
    }
}

TEST(GuidanceCoach, M29DismissalSurvivesEditsButNeverTransfersToAnotherTarget) {
    Coaching coach;
    const auto room = QUuid::createUuid();
    CoachTarget lamp{Skill::Lamp, 7, -1, room};
    coach.update(lamp, {}, room, 3);
    EXPECT_EQ(coach.view(), Coaching::View::Suggestion);
    coach.dismiss();
    for (int i = 3; i < 30; ++i) {
        coach.update(lamp, {}, room, i);
        EXPECT_EQ(coach.view(), Coaching::View::Hidden);
    }
    coach.update({}, {Skill::Lamp, 7}, room, 30);
    EXPECT_EQ(coach.view(), Coaching::View::Hidden);
    lamp.entity = 8;
    coach.update(lamp, {}, room, 31);
    EXPECT_EQ(coach.view(), Coaching::View::Suggestion);
    coach.dismiss();
    lamp.skill = Skill::Brightness;
    coach.update(lamp, {}, room, 32);
    EXPECT_EQ(coach.view(), Coaching::View::Suggestion);
    CoachTarget face{Skill::Texture, 0, -1, room, {0, 2, 3}};
    coach.update(face, {}, room, 33);
    coach.dismiss();
    face.detail[2] = 4;
    coach.update(face, {}, room, 33);
    EXPECT_EQ(coach.view(), Coaching::View::Suggestion);
}

TEST(GuidanceCoach, M29ConfirmationRequiresMatchingNextRevisionAndExpires) {
    const auto room = QUuid::createUuid();
    const CoachTarget spawn{Skill::Spawn, 5, -1, room};
    const Correction fixed{Skill::Spawn, 5};
    auto check = [&](Correction result, QUuid id, int revision) {
        Coaching coach;
        coach.update(spawn, {}, room, 10);
        coach.update({}, result, id, revision);
        return coach;
    };
    EXPECT_EQ(check({},room,11).view(), Coaching::View::Hidden);
    EXPECT_EQ(check({Skill::Lamp,5},room,11).view(), Coaching::View::Hidden);
    EXPECT_EQ(check({Skill::Spawn,6},room,11).view(), Coaching::View::Hidden);
    EXPECT_EQ(check(fixed,QUuid::createUuid(),11).view(), Coaching::View::Hidden);
    EXPECT_EQ(check(fixed,room,10).view(), Coaching::View::Hidden);
    EXPECT_EQ(check(fixed,room,12).view(), Coaching::View::Hidden);
    auto coach = check(fixed,room,11);
    EXPECT_EQ(coach.view(), Coaching::View::Confirmed);
    coach.update({},fixed,room,11);
    EXPECT_EQ(coach.view(), Coaching::View::Confirmed);
    coach.update({},fixed,room,12);
    EXPECT_EQ(coach.view(), Coaching::View::Hidden);
}

TEST(GuidanceReview, M28FixedRecordRoundTripsEachSkillAndSeparatesQuizFromPractice) {
    using R = LearningRecord;
    R record;
    EXPECT_EQ(record.suggest(Skill::None), Skill::None);
    for (auto skill : R::topics) {
        record.observe(skill, Skill::None, false);
        record.answer(skill, true);
        EXPECT_TRUE(record.has(skill, R::Passed));
        EXPECT_FALSE(record.has(skill, R::Practiced));
        record.observe(skill, skill, true);
        const auto loaded = R::decode(record.encode());
        ASSERT_TRUE(loaded);
        EXPECT_EQ(loaded->recent(), skill);
        EXPECT_TRUE(loaded->has(skill, R::Difficult) && loaded->has(skill, R::Practiced));
        EXPECT_EQ(loaded->suggest(skill), Skill::None);
    }
    const auto data = record.encode();
    EXPECT_EQ(data.size(), 12);
    for (int i = 0; i < 10000; ++i) record.observe(Skill::Compile, Skill::Compile, true);
    record.answer(Skill::None, false);
    EXPECT_EQ(record.encode(), data);
}

TEST(GuidanceReview, M28RetryThenObstacleThenUnansweredTopics) {
    LearningRecord r;
    r.observe(Skill::Room, Skill::Spawn, false);
    r.answer(Skill::Lamp, false);
    EXPECT_EQ(r.suggest(Skill::Bind), Skill::Lamp);
    r.answer(Skill::Lamp, true);
    EXPECT_EQ(r.suggest(Skill::Bind), Skill::Spawn);
    r.answer(Skill::Spawn, true);
    EXPECT_EQ(r.suggest(Skill::Bind), Skill::Bind);
    EXPECT_EQ(r.suggest(Skill::None), Skill::Room);
    r.answer(Skill::Room, true);
    EXPECT_EQ(r.suggest(Skill::Room), Skill::None);
    r.answer(Skill::Room, false);
    EXPECT_FALSE(r.has(Skill::Room, LearningRecord::Passed));
    EXPECT_EQ(r.retry(), Skill::Room);
}

TEST(GuidanceReview, M28InvalidSettingsCannotFabricateProgress) {
    const auto empty = LearningRecord{}.encode();
    for (int i = 0; i < empty.size(); ++i) EXPECT_FALSE(LearningRecord::decode(empty.left(i)));
    EXPECT_FALSE(LearningRecord::decode(empty + "x"));
    for (const auto [slot, value] : {std::pair{0, 50}, {1, 11}, {1, 1}, {2, 0xff}, {2, 25}, {2, 2}}) {
        auto bytes = empty;
        bytes[slot] = char(value);
        EXPECT_FALSE(LearningRecord::decode(bytes));
    }
}

TEST(GuidanceReview, PrioritizesRetriesThenRecentDifficultiesThenUnansweredLessons) {
    ReviewBook book;
    EXPECT_EQ(book.suggest(Skill::None),Skill::None);
    book.observe(Skill::Room,Skill::None);
    book.observe(Skill::Texture,Skill::Texture);
    for (int i=0; i<100; ++i) book.observe(Skill::Spawn,Skill::Spawn);
    EXPECT_EQ(book.difficulties().size(),2);
    EXPECT_EQ(book.suggest(Skill::Lamp),Skill::Spawn);
    book.answer(Skill::Spawn,false);
    book.observe(Skill::Lamp,Skill::Lamp);
    EXPECT_EQ(book.suggest(Skill::Lamp),Skill::Spawn);
    book.answer(Skill::Spawn,true);
    EXPECT_EQ(book.suggest(Skill::Brightness),Skill::Lamp);
    book.answer(Skill::Lamp,true);
    EXPECT_EQ(book.suggest(Skill::Brightness),Skill::Texture);
    book.answer(Skill::Texture,true);
    EXPECT_EQ(book.suggest(Skill::Brightness),Skill::Brightness);
    book.answer(Skill::Brightness,true);
    EXPECT_EQ(book.suggest(Skill::Brightness),Skill::Room);
    book.answer(Skill::Room,true);
    EXPECT_EQ(book.suggest(Skill::Room),Skill::None);
}

TEST(GuidanceReview, RecordsOnlyTheLatestResultPerTopicAndKeepsWindowsSeparate) {
    ReviewBook here, other;
    here.observe(Skill::Door,Skill::Door);
    for (int i=0; i<8; ++i) here.answer(Skill::Door,true);
    EXPECT_EQ(here.correctCount(),1);
    here.answer(Skill::Door,false);
    here.answer(Skill::None,false);
    EXPECT_EQ(here.correctCount(),0);
    EXPECT_EQ(here.retryCount(),1);
    EXPECT_EQ(other.retryCount(),0);
    EXPECT_TRUE(other.difficulties().isEmpty());
    here = {};
    EXPECT_EQ(here.suggest(Skill::None),Skill::None);
    EXPECT_EQ(here.retryCount(),0);
}

TEST(GuidanceAttempts, AuditSelectionChangeDuringViewSwitchInterruptsFailures) {
    Session session;
    Frame frame;
    frame.selected = 4;
    session.observe(frame);
    ASSERT_TRUE(session.finish(frame, Action::Bind, 0, "bind.failed"));
    frame.selected = 5;
    ++frame.view;
    session.observe(frame);
    frame.selected = 4;
    ++frame.view;
    session.observe(frame);
    ASSERT_TRUE(session.finish(frame, Action::Bind, 0, "bind.failed"));
    EXPECT_FALSE(session.repeated());
    ++frame.view;
    session.observe(frame);
    ASSERT_TRUE(session.finish(frame, Action::Bind, 0, "bind.failed"));
    EXPECT_TRUE(session.repeated());
}

TEST(GuidanceAttempts, AuditUnrelatedObjectInterruptsPairButClearingAndRepickingIsAllowed) {
    Session session;
    Frame frame;
    session.observe(frame);
    auto pick = [&](int first, int second) {
        frame.selected = frame.first = first;
        frame.second = second;
        session.observe(frame);
    };
    pick(7,8);
    pick(-1,-1);
    pick(5,-1);
    pick(7,-1);
    pick(7,8);
    EXPECT_EQ(session.matchingAttempts(),1);
    pick(-1,-1);
    pick(7,-1);
    pick(7,8);
    EXPECT_EQ(session.matchingAttempts(),2);
}

TEST(GuidanceAttempts, SameFailureMustMatchActionObjectCodeAndRevision) {
    Session session;
    Frame frame;
    session.observe(frame);
    for (int i=1; i<=3; ++i) {
        ASSERT_TRUE(session.finish(frame, Action::Bind, 0, "brush.edit"));
        EXPECT_EQ(session.matchingAttempts(),i);
    }
    ASSERT_TRUE(session.finish(frame, Action::Bind, 0, "busy"));
    EXPECT_EQ(session.matchingAttempts(),1);
    ++frame.solid;
    session.observe(frame);
    ASSERT_TRUE(session.finish(frame, Action::Bind, 0, "busy"));
    EXPECT_EQ(session.matchingAttempts(),1);
    ++frame.revision;
    session.observe(frame);
    ASSERT_TRUE(session.finish(frame, Action::Bind, 0));
    EXPECT_EQ(session.matchingAttempts(),0);
}

TEST(GuidanceAttempts, OnlyTwoRecentChangesToTheSameUnresolvedFieldCount) {
    Session session;
    Frame f;
    session.observe(f);
    auto change = [&](int key, int value, int seconds, QString reason = {}) {
        ++f.revision;
        session.observe(f, reason);
        session.trackPlacement(Skill::None, -1, key, value, Session::Clock::time_point{} + std::chrono::seconds(seconds));
        return session.persistentIssue();
    };
    EXPECT_FALSE(change(1,10,0));
    EXPECT_FALSE(change(1,11,1));
    EXPECT_FALSE(change(1,11,45));
    EXPECT_FALSE(change(1,12,47));
    EXPECT_TRUE(change(1,13,92));
    EXPECT_FALSE(change(2,14,93));
    EXPECT_FALSE(change(2,15,94));
    EXPECT_FALSE(change(2,14,95,"undo"));
    EXPECT_FALSE(change(2,15,96,"redo"));
    EXPECT_FALSE(change(2,16,97));
    f.walking = true;
    session.observe(f);
    f.walking = false;
    session.observe(f);
    EXPECT_FALSE(change(2,17,98));
    EXPECT_FALSE(change(2,18,99));
    EXPECT_TRUE(change(2,19,100));
    f.document = QUuid::createUuid();
    session.observe(f);
    EXPECT_FALSE(session.persistentIssue());
}

TEST(GuidanceAttempts, OnlyMatchingOutcomesOnTheSameFaceRepeat) {
    Session session;
    Frame f;
    f.document = QUuid::createUuid();
    session.observe(f);
    const FaceKey face{0, 2, 4};
    ASSERT_TRUE(session.finish(f, Action::Paint, 0, {}, face));
    session.observe(f);
    EXPECT_FALSE(session.repeated());
    ASSERT_TRUE(session.finish(f, Action::Paint, 0, {}, {0, 2, 5}));
    EXPECT_FALSE(session.repeated());
    ASSERT_TRUE(session.finish(f, Action::Paint, 0, {}, face));
    EXPECT_FALSE(session.repeated());
    ASSERT_TRUE(session.finish(f, Action::Paint, 0, {}, face));
    EXPECT_TRUE(session.repeated());
    ASSERT_TRUE(session.finish(f, Action::Paint, 0, "brush.edit", face));
    EXPECT_FALSE(session.repeated());
    ASSERT_TRUE(session.finish(f, Action::Paint, 0, "brush.edit", face));
    EXPECT_TRUE(session.repeated());
    ++f.revision;
    session.observe(f, "undo");
    EXPECT_FALSE(session.finish(f, Action::Paint, 0, {}, face));
    ASSERT_TRUE(session.finish(f, Action::Paint, 1, "brush.edit", face));
    EXPECT_FALSE(session.repeated());
}

TEST(GuidanceAttempts, SelectionNeedsTwoDistinctOrderedPairsAndToolChangesBreakTheRun) {
    Session session;
    Frame f;
    session.observe(f);
    f.first = 9;
    f.second = 12;
    session.observe(f);
    ++f.view;
    session.observe(f);
    ++f.brushes;
    session.observe(f);
    EXPECT_FALSE(session.repeated());
    f.second = -1;
    session.observe(f);
    f.second = 12;
    session.observe(f);
    EXPECT_TRUE(session.repeated());
    ++f.tool;
    session.observe(f);
    f.second = -1;
    session.observe(f);
    f.second = 12;
    session.observe(f);
    EXPECT_FALSE(session.repeated());
}

TEST(GuidanceState, ObservesOnlyChangesAndForgetsOtherWindowsAndDocuments) {
    Session session;
    Frame frame;
    frame.document = QUuid::createUuid();
    frame.window = QUuid::createUuid();
    session.observe(frame);
    session.observe(frame);
    EXPECT_EQ(session.events().size(), 1);
    frame.view = 1;
    session.observe(frame);
    EXPECT_EQ(session.events().last().action, Action::View);
    for (int i = 0; i < 24; ++i) {
        frame.selected = i;
        session.observe(frame);
    }
    ASSERT_EQ(session.events().size(), 20);
    EXPECT_EQ(session.events().last().sequence, 26);
    EXPECT_EQ(session.events().last().action, Action::Select);
    auto stale = frame;
    frame.window = QUuid::createUuid();
    session.observe(frame);
    EXPECT_EQ(session.events().size(), 1);
    frame.document = QUuid::createUuid();
    session.observe(frame);
    EXPECT_EQ(session.events().size(), 1);
    EXPECT_FALSE(session.finish(stale, Action::Link, 0, "invalid"));
    EXPECT_TRUE(session.finish(frame, Action::Link, 0, "invalid"));
    EXPECT_EQ(session.events().last().result, Outcome::Failed);
    frame.revision++;
    session.observe(frame, "undo");
    EXPECT_EQ(session.events().last().action, Action::Undo);
    EXPECT_FALSE(session.finish(frame, Action::Link, 0));
    frame.revision++;
    session.observe(frame, "redo");
    EXPECT_EQ(session.events().last().action, Action::Redo);
}

TEST(GuidanceState, RecognizesPreviewCancellationAndCommittedResultsOnlyAtMatchingRevision) {
    Session session;
    Frame frame;
    frame.window = QUuid::createUuid();
    frame.document = QUuid::createUuid();
    frame.preview = true;
    session.observe(frame);
    frame.preview = false;
    session.observe(frame);
    EXPECT_EQ(session.events().last().result, Outcome::Cancelled);
    auto prior = frame;
    frame.revision++;
    frame.selected = 7;
    session.observe(frame);
    EXPECT_FALSE(session.finish(prior, Action::Bind, 0));
    EXPECT_TRUE(session.finish(frame, Action::Bind, 0));
    const auto& event = session.events().last();
    EXPECT_EQ(event.before, 0);
    EXPECT_EQ(event.after, 1);
    EXPECT_EQ(event.subject, 7);
    EXPECT_EQ(event.result, Outcome::Applied);
    EXPECT_TRUE(session.finish(frame, Action::Link, 1));
    EXPECT_EQ(session.events().last().result, Outcome::Unchanged);
}

TEST(GuidanceLesson, DirectLinkTracksDraftAndCannotCrossDocuments) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,8,16}, "BTN"));
    auto source = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(source);
    ASSERT_TRUE(draft.addBox({32,0,0}, {48,8,64}, "GATE"));
    auto gate = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(gate);
    DoorConnection pair{source.value().first, gate.value().first};
    Session session;
    const auto original = draft.document().originalBytes();
    EXPECT_EQ(session.check(draft, pair).state, LinkState::Pending);
    EXPECT_EQ(session.check(draft, {pair.door, pair.source}).state, LinkState::Invalid);
    EXPECT_EQ(original, draft.document().originalBytes());
    ASSERT_TRUE(pair.apply(draft, draft.revision()));
    EXPECT_EQ(session.check(draft, pair).state, LinkState::Connected);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(session.check(draft, pair).state, LinkState::Pending);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(session.check(draft, pair).state, LinkState::Connected);
    MapDraft other(MapDocument::parse(original).value());
    EXPECT_NE(session.check(other, pair).state, LinkState::Connected);
}
} // namespace
} // namespace gams::guidance
