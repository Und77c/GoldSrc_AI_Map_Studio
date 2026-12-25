#pragma once
#include "problem_location.h"
#include "core/assets/index.h"
#include "services/guidance/review.h"
#include "services/guidance/coaching.h"
#include <QDockWidget>
#include <QPointer>
#include <QUuid>
#include <QSet>
#include <functional>
#include <optional>

class QLabel;
class QFrame;
class QVBoxLayout;
class QNetworkAccessManager;
class QLineEdit;
class QPushButton;
class QProgressBar;
class QTextBrowser;
class QToolBar;
class QTabBar;
class QMenu;
class QComboBox;
class QTableWidget;
class QPlainTextEdit;
class QDoubleSpinBox;

namespace gams {
namespace guidance { class Session; }
struct FirstMapProgress;
class MapDraft;
class MapEditor;
struct BrushScene;
class FgdCatalog;
class TutorModel;
class ToolGuide;
class ToolPractice;
class DoorLesson;
class LessonFocus;
class BuildEvidence;
enum class LessonCourse;
enum class LessonControl { Pause, Resume, End, Moved, Still, Hint, HideHint, Next, Repair, NextIssue, PreviousIssue, ReturnToStep };

struct MappingGoal {
    LessonCourse course;
    unsigned roomSteps{};
    QList<LessonCourse> following;
    static QString stageTitle(LessonCourse course, int number, int total);
    static bool unsupportedFeature(const QString& text);
    QStringList steps() const;
    QString sources() const;
};

// Borrowed only during the synchronous capture of evidence on the GUI thread.
struct QuestionContext {
    const MapDraft* draft{};
    const FgdCatalog* catalog{};
    int selected = -1;
    bool multiple{};
    QString lesson;
    std::function<QStringList()> compilerIssues;
    QString linkHint, lessonArticle;
    int chatProgress = -1;
    bool paused{}, awaitingFeedback{};
    QString lessonHelp;
    QString nextCourse;
    QList<int> selection;
    std::function<std::optional<assets::Index>()> assetEvidence;
    QString previousField;
    int course = -1;
    bool walking{};
    const FirstMapProgress* room{};
    unsigned roomPlan{};
    int progressMaximum{};
    QString stageList, stageReview;
    int repairStage = -1;
    std::function<QString()> readHelp;
    std::function<QString(bool)> readAdvice;
    std::function<QString()> readPace;
    QString repairPlan, firstRepair;
    void reviewPlan(DoorLesson& lessonPanel, const QList<LessonCourse>& stages, const QStringList& titles, int index);
    bool stageReady{};
    guidance::Skill difficulty = guidance::Skill::None;
    const BuildEvidence* buildEvidence{};
    bool beginner{};
    QAction* lessonTool{};
    const guidance::Session* practice{};
    QSet<QPair<int,int>> brushes;
    const BrushScene* selectionScene{};
    QPair<int,int> linkPair{-1,-1};
    QString helpText() const { return readHelp ? readHelp() : lessonHelp; }
};

struct FixHint {
    enum Kind { Review, Delay, Count, Target, Master, Timer, TimerTarget, Bind, Clearance, Origin,
                Build, World, Brush, Spawn, Field };
    int number, entity;
    Kind kind;
    QString evidence, advice;
    QString key;
    int brush = -1;
    QList<int> sides;
    int diagnostic{};
    bool operator==(const FixHint&) const = default;
};

struct TutorialAnswer {
    QString subject, facts, guidance, source;
    QStringList references; // Only bundled teaching material is eligible for optional inference.
    bool search{};
    QString field;
    bool buildAnswer{}, chooseDoor{};
    int guidedSubject = -1, guidedPeer = -1;
    enum class Topic { None, Entity, Field, Inspection, Door, Build, Step, Issue, Map, Chain, Inputs, Outputs, Faults, MapFaults };
    Topic topic = Topic::None;
    bool offerQuiz{};
    QString choiceField;
    Topic choiceTopic = Topic::None;
    bool chooseScope{};
    enum class MemoryPanel { None, Disabled, Enabled, Retry, Confirm };
    MemoryPanel memoryPanel = MemoryPanel::None;
    bool reviewResult{};
    QString operation, defaultKey;
    bool mountainExample{};
    int operationStep = -1, operationCount{}, toolIndex = -1;
    // Displayed finding number and stable entity ID, never parsed from map text.
    QList<QPair<int, int>> issueEntities;
    QList<FixHint> fixes;
    bool operator==(const TutorialAnswer&) const = default;
};
TutorialAnswer answerQuestion(const QString& question, const QuestionContext& context, const QString& previous = {});
bool isMapOverviewQuestion(const QString& text);
TutorialAnswer reviewLastBuild(const QuestionContext&);
TutorialAnswer reviewSelectedEntities(const QuestionContext&);
TutorialAnswer inspectBrushes(const QuestionContext&);
TutorialAnswer mappingGuide(const QString& id);
TutorialAnswer mapOverview(const QuestionContext& context);
TutorialAnswer::Topic triggerQuestion(const QString& text);
TutorialAnswer triggerChain(const QuestionContext& context, TutorialAnswer::Topic topic);
bool isDiagnosisQuestion(const QString& question);
TutorialAnswer diagnoseFaults(const QuestionContext& context, bool wholeMap, int itemNumber = 0);
QString doorConnections(const MapDraft& draft, int id, bool upstream);

class AssistantQuestions final : public QDockWidget {
  public:
    QWidget* mainPage() const { return assistantPage; }
    void displayPage(QWidget* page);
    enum class SelectionAction { None, Mountains, Bend, Extend, Properties, Link };
    std::function<void(SelectionAction)> runSelectionAction;
    explicit AssistantQuestions(QWidget* parent, std::function<QuestionContext()> capture,
                                QNetworkAccessManager* transport = nullptr);
    enum class ApiState { Disabled, Enabled, Unavailable };
    void setApiState(ApiState state);
    void sync(bool force = false);
    void ask(const QString& question);
    void leaveDocument();
    void offerBeginnerGuide(std::function<bool(bool tools)> start);
    void setToolPractice(ToolPractice* practice, QWidget* card);
    void attachTools(QToolBar* bar);
    void setGuideAction(QAction* action);
    using LaunchExample = std::function<bool(LessonCourse, unsigned)>;
    void setExampleLauncher(LaunchExample launch);
    void refreshBuildAnswers();
    void attachFixEditor(MapEditor* editor, std::function<void()> openProperties, std::function<QWidget*()> topView);
    void guideBrushSource(int owner, int index, QPlainTextEdit& source, QPushButton& save, QLabel& tip);
    void guideBrushSize(int owner, int index, const QList<QDoubleSpinBox*>& sizes, QPushButton& ok, QLabel& tip);
    void guideBuild(QDialog& dialog);
    void guideProperties(int id, QTableWidget& fields, QComboBox& schema, QPushButton& add,
                         QPushButton& ok, QLabel& tip);
    std::function<bool(int)> openToolDemo;
    std::function<bool()> openPointLinkPractice;
    std::function<QString()> openMountainDemo;
    std::function<TutorialAnswer(bool)> checkDrawing;
    std::function<TutorialAnswer(const QString&)> checkCarve;
    std::function<TutorialAnswer(const QString&)> checkInterior;
    std::function<QString(const QString&)> openInteriorDemo;
    std::function<void()> openSelectionCheck;
    std::function<void(int, int)> guidePair;
    std::function<void(int)> locateIssueEntity;
    std::function<void(LessonCourse)> startCourse;
    std::function<void(MappingGoal)> startGoal;
    std::function<void(LessonControl)> controlCourse;
  protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
  private:
    QWidget* assistantPage{};
    void setupMapOptions(QVBoxLayout* layout, QMenu* guides, QMenu* courses);
    void refreshMapOptions();
    void showOperationGuide();
    void showLessonExamples(LaunchExample launch = {});
    TutorialAnswer operationPreview(const QString& title) const;
    void updateSelectionAction(const QuestionContext&);
    SelectionAction selectionAction = SelectionAction::None;
    QPushButton* selectionButton{};
    bool selectionReady{};
    QPair<int,int> linkPair{-1,-1};
    void updateAssistantMode();
    bool inChat() const;
    QString brushSummary(const QuestionContext& state) const;
    ApiState apiState = ApiState::Disabled;
    QTabBar *assistantTabs{}, *categories{};
    QWidget *mapOptions{}, *inputRow{};
    QPushButton *handoff{}, *mapRecheck{};
    struct FixWalk {
        FixHint hint;
        TutorialAnswer::Topic topic;
        QString entityType;
        int step{};
        bool verified{};
        QString feedback;
        ProblemLocation site;
        QUuid run;
        QString buildGroup;
        int logLine{}, owner = -1;
        QByteArray neighbours, original;
        bool unavailable{}, localError{}, pending{};
    };
    std::optional<FixWalk> fix;
    QWidget* fixControls{};
    void setupFixControls(QVBoxLayout*);
    void startFix(const QUrl&);
    void finishFix(bool verify);
    QString fixPage(const QString& accent);
    void checkFixProgress(const QuestionContext& state);
    QPointer<MapEditor> repairEditor;
    bool structureFix() const;
    void startStructure(const QuestionContext&);
    void checkStructure(const QuestionContext&);
    void locateStructure();
    void actOnStructure();
    QString structureControls(QPushButton* locate, QPushButton* nextButton, QPushButton* back);
    LessonFocus* fixFocus{};
    std::function<void()> openFixProperties;
    std::function<QWidget*()> fixTopView;
    QPointer<QComboBox> fixPointClass;
    QPointer<QAction> fixPointTool;
    QLabel* apiNotice{};
    QSet<QPair<int,int>> selectedBrushes;
    bool worldBrush{};
    void clear(const QString& greeting = {});
    void render();
    void explain();
    enum class GuidanceMode { Automatic, Brief, Detailed };
    GuidanceMode mode = GuidanceMode::Automatic;
    bool handleGoal(const QString& text, TutorialAnswer& answer);
    bool handleReview(const QString& text, TutorialAnswer& answer);
    void observePractice(const QuestionContext& state, bool changedDocument);
    void setupCoach(QVBoxLayout* layout);
    void updateCoach(const QuestionContext& state, bool changedDocument);
    guidance::Coaching coaching;
    bool coachMuted{};
    QFrame* practiceCoach;
    QFrame* welcome{};
    QWidget* conversation;
    QPushButton *optionsToggle, *openGuide;
    ToolGuide* toolGuide;
    QPointer<ToolPractice> practiceSession;
    bool beginner{};
    void dismissWelcome();
    QLabel* coachStep;
    QPushButton *coachShow, *coachDismiss;
    QAction *coachOff, *coachOn;
    guidance::ReviewBook practiceBook;
    QList<LessonCourse> visited;
    guidance::Skill currentSkill = guidance::Skill::None, questionSkill = guidance::Skill::None;
    QWidget *reviewChoices, *referenceChoices, *scopeChoices, *memoryActions;
    bool memoryWriteFailed{};
    QPushButton* reviewAgain;
    std::optional<MappingGoal> proposal, previousProposal;
    bool reviseGoal(QString text, TutorialAnswer& answer);
    QWidget* goalActions{};
    QPushButton* repair;
    int repairStage = -1;
    unsigned roomPlan{};
    int progressMaximum{};
    bool stageReady{};
    guidance::Skill difficulty = guidance::Skill::None;
    bool handleLesson(const QString& question, TutorialAnswer& answer);
    // Keep identity, never the old answer, draft pointer, coordinates, log or field value.
    using Topic = TutorialAnswer::Topic;
    struct Focus {
        Topic topic = Topic::None;
        int entity = -1;
        QString type, field;
        QUuid room;
        quint64 revision{};
        bool explicitTarget{}, continuingLesson{}, draftOnly{};
    };
    Focus discussed, displayed;
    static Focus lessonFocus(const QuestionContext&);
    void remember(const QuestionContext&, const TutorialAnswer&);
    bool handleConversation(const QString&, TutorialAnswer&);
    bool fieldDialogue(const QString&, TutorialAnswer&);
    bool clarify(const QuestionContext&, TutorialAnswer&, const QString& field = {}) const;
    bool followUp(const QString&, QuestionContext, TutorialAnswer&);
    struct Turn {
        QString question;
        TutorialAnswer answer;
        QString supplement;
    };
    std::function<QuestionContext()> capture;
    QList<Turn> turns;
    QLabel* context;
    QLineEdit* entry;
    QTextBrowser* history;
    QPushButton* coach;
    QWidget *controls, *doorChoices;
    QProgressBar* progress;
    QPushButton *pause, *stuck, *moved, *still, *next;
    QPushButton *more{}, *cancel{};
    TutorModel* model{};
    QUuid document;
    quint64 revision{}, generation{};
    int selected = -1, port = 11434;
    int chatProgress = -1, course = -1;
    bool paused{}, awaitingFeedback{};
    QString language, lesson, linkHint, modelName, introduction, nextCourse;
    QList<int> selection;
    bool multiple{}, searching{}, walking{};
};
} // namespace gams
