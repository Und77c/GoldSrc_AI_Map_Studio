#pragma once
#include "services/guidance/session.h"
#include "services/guidance/review.h"
#include "build_evidence.h"
#include "lesson_focus.h"
#include <QDialog>
#include <QHash>
#include <QSet>
#include <QVector3D>
#include <array>
#include <functional>

class QLabel;
class QPushButton;
class QProgressBar;
class QComboBox;

namespace gams {
enum class LessonCourse { Door, Block, Bind, Light, Room, Texture, Brightness, Compile, FirstMap };
struct LessonInfo {
    LessonCourse course;
    QString title, article, practice;
    std::optional<LessonCourse> next;
    QStringList anchors;
    QString id;
};
const QList<LessonInfo>& lessonList();
const LessonInfo& lessonInfo(LessonCourse course);
struct DoorLessonInput {
    int selected = -1;
    qsizetype brushes{};
    bool mixed{}, selecting{}, drawing{}, block{}, preview{}, canBind{}, canLink{}, walking{};
    QString brushClass;
    bool placingPoint{}, lightAvailable{}, practiceRoom{};
    QString pointClass, useKey;
    std::optional<DoorConnection> link;
    guidance::Frame frame;
    bool hasBrushes{}, canHollow{}, painting{};
    QString material, spawnClass;
    BuildEvidence::State build = BuildEvidence::State::Missing;
    bool clearingAfterEdit{};
    double thickness{}, viewHeight{};
};

// Session-only evidence for the latest rectangular room made in this window.
struct FirstMapProgress {
    QUuid document, roomId;
    int world = -1, first = -1;
    QVector3D low, high;
    QList<QList<decltype(MapFace::points)>> planes;
    QStringList textures;
    std::optional<quint64> revision;
    enum Step { Room, Texture, Spawn, Lamp, Brightness, Compile, Count };
    std::array<bool, Count> done{};
    // Zero keeps the original six-step course. A task specifies just its own steps.
    unsigned plan{};
    static constexpr unsigned bit(Step step) { return 1u << step; }
    static constexpr unsigned starterPlan() { return bit(Room) | bit(Spawn); }
    bool wants(Step step) const { return !plan || (plan & bit(step)); }
    int total() const;
    int completed() const;
    int issueCount() const;
    static QString stepName(Step step);
    static guidance::Skill placementSkill(Step step);
    std::optional<QVector3D> suggestedSpawn;
    struct Placement {
        Step step;
        enum Issue { Invalid, Outside, Blocked, Dim, Uncertain } issue;
        int id = -1, blocker = -1, brush = -1;
        QString cause(const MapDraft& draft) const;
    };
    QList<Placement> issues;
    QHash<int, size_t> fingerprints;
    int focused = -1, selected = -1;
    void focus(int selection, int delta = 0);
    const Placement* current() const;
    Step displayed() const;
    bool small{};
    // Returns the previously focused problem only if this exact object now passes.
    std::optional<Placement> check(const MapDraft&, BuildEvidence::State, int selection);
    Step next() const;
    QString checklist() const;
};
class DoorLesson final : public QDialog {
  public:
    explicit DoorLesson(QWidget* parent, std::function<void()> refresh, std::function<void()> practice,
                        std::function<void()> openRoom = {});
    LessonCourse course() const;
    void selectCourse(LessonCourse next);
    void showHint();
    void startBeginnerGuide(QWidget* buildButton);
    bool guidingBeginner() const;
    QString beginnerTarget() const { return guidingBeginner() ? hintControl : QString{}; }
    void hideHint();
    int highlightedEntity(const QWidget* view) const;
    LessonTarget highlight(const QWidget* view, const QUuid& doc, quint64 revision) const;
    void advance();
    bool canAdvance() const;
    bool stageReady() const;
    struct StageFindings {
        static constexpr int limit = 6;
        int count{};
        QStringList items;
        QString dependency;
        void add(const QString& text) {
            if (count++ < limit) items.append(text);
        }
    };
    struct StageReview {
        int first = -1, total{};
        QList<StageFindings> steps;
    };
    void clearStages();
    void saveStage(int index, const MapDraft& draft);
    void restoreStage(int index);
    const StageReview& reviewStages(const MapDraft& draft, int count);
    std::function<QWidget*()> topView, cameraView;
    void committed(LessonCourse kind, const MapDraft& draft, FaceKey key, int count = 1);
    void cycleIssue(int delta);
    void setRoomPlan(unsigned steps);
    unsigned roomPlan() const { return course() == LessonCourse::FirstMap ? firstMap.plan : 0; }
    const FirstMapProgress* roomProgress() const;
    void rememberRoom(const MapDraft&, int world, int first, QVector3D low, QVector3D high);
    void present(const MapDraft& draft, const DoorLessonInput& input);
    const guidance::Session& session() const { return activity; }
    void finish(const MapDraft&, guidance::Action, quint64 before, const QString& errorCode = {},
                FaceKey face = {-1,-1,-1});
    void reset();
    bool paused() const;
    void setPaused(bool value);
    void suspend();
    int completedSteps() const;
    int totalSteps() const;
    bool awaitingFeedback() const;
    void reportMovement(bool moved);
    QString helpText() const;
    QString currentHint() const;
    QString coachingAdvice(bool detailed) const;
    QString paceReport() const;
    guidance::Skill difficulty() const { return obstacle; }
    void guideConnection(const MapDraft& draft, int subject, int counterpart);
    std::function<void(const QUuid&, quint64, int)> locate;
  private:
    void setupGuidance(const std::function<void()>& refresh);
    void updateGuidance(const MapDraft&, bool walking);
    void showPlan(const MapDraft& draft);
    void cue(int progress, const QString& action, const QString& why, const char* control = nullptr);
    QString operationNote() const;
    FirstMapProgress firstMap;
    void firstMapLesson(const MapDraft&, const DoorLessonInput&);
    void workshop(const MapDraft&, const DoorLessonInput&);
    void basics(const MapDraft&, const DoorLessonInput&);
    void verifyPreview(const MapDraft&, const DoorLessonInput&, const QString& name);
    void updateHelp();
    void updatePauseUi(bool stopped);
    QString keys(QString text) const;
    LessonFocus* focusHint;
    QComboBox* courses;
    QPushButton *help, *room{}, *yes, *no, *nextLesson;
    QLabel* extra;
    QString hintControl, appliedMaterial;
    struct BrushProof {
        FaceKey key{-1,-1,-1};
        QList<QList<decltype(MapFace::points)>> geometry;
        std::optional<quint64> checked;
        bool valid{};
        bool matches(const MapDraft& draft, const QString& material = {});
    } blockProof, roomProof, paintProof;
    struct StageProof {
        LessonCourse course;
        QUuid document;
        int subject = -1, peer = -1;
        BrushProof brush;
        QString material;
        std::optional<FirstMapProgress> room;
        QSet<int> roomPoints;
        void collect(const MapDraft&, StageFindings&, QSet<int>& invalidLights);
        QString objectProblem(const MapDraft&);
    };
    QList<StageProof> stages;
    StageReview review;
    std::optional<quint64> reviewed;
    QUuid reviewedDocument;
    QString reviewedLanguage;
    LessonTarget hint;
    bool practiceCue{}, reverseSelection{}, beginner{};
    QPointer<QWidget> beginnerBuild;
    guidance::Skill obstacle = guidance::Skill::None;
    int light = -1;
    enum class Observation { None, Walking, Ask, Moved, Still };
    Observation observation = Observation::None;
    int viewedButton = -1, viewedDoor = -1;
    quint64 viewedRevision{};
    QUuid document;
    int button = -1, door = -1;
    const QUuid windowId = QUuid::createUuid();
    guidance::Session activity;
    QLabel *task, *reason, *roles;
    QProgressBar* progress;
    QPushButton* pause;
    QPushButton *guided, *findButton, *findDoor;
    QWidget* pairBox;
    QComboBox *buttonChoice, *doorChoice;
    QLabel* preview;
    QUuid listedDocument;
    quint64 listedRevision{};
    QString listedLanguage;
    int plannedButton = -1, plannedDoor = -1;
    QString blocked;
};
} // namespace gams
