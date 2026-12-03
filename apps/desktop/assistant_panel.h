#pragma once
#include "tutorial_library.h"
#include "assistant_build.h"
#include "services/ai/chatgpt_run.h"

#include <QWidget>
#include <QPointer>
#include <array>
#include <functional>

class QCheckBox;
class QLabel;
class QComboBox;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTextBrowser;
class QToolButton;

namespace gams {
class TutorialLibrary;
class McpServiceDialog;
class AssistantPanel final : public QWidget {
  public:
    AssistantPanel(std::function<QString()> mapSummary, std::function<void()> review, QWidget* parent,
                   std::function<TutorialMapContext()> tutorialContext = {});
    void setSelection(const QString& selection);
    void showMcpService();
    std::function<AssistantBuildContext()> buildContext;
    std::function<void()> draftChanged;

  private:
    struct Turn {
        QString question, reply;
        quint64 providerSession{};
    };
    struct Chat {
        QString title;
        QString draft;
        QList<Turn> turns;
        std::function<QString()> apply;
        QString selectedModel;
    };
    void openChat(qsizetype index);
    void send(const QString& message);
    void appendTurn(const Turn& turn);
    void recordTurn(Turn turn);
    void renderTurns();
    void sendToModel(const QString& question);
    void updateControls();
    void configureModel();
    void showEvent(QShowEvent* event) override;
    void populateModels();
    void loadAccountModels();
    void chooseModel(int index);
    QCheckBox* directBuild_;
    QComboBox* models_;
    QJsonArray modelChoices_;
    QString modelListError_;
    bool modelListRequested_{}, loadingModels_{};
    std::unique_ptr<ai::ChatGptRun> modelListRun_;
    std::optional<ai::LocalConfig> provider_;
    QString profileId_;
    quint64 providerSession_{1};
    std::unique_ptr<ai::LocalRun> run_;
    std::unique_ptr<ai::ChatGptRun> accountRun_;
    qsizetype runningChat_{-1};
    QPushButton *modelButton_, *apply_, *cancel_;
    QToolButton* submit_;

    std::function<QString()> mapSummary_;
    std::function<TutorialMapContext()> tutorialContext_;
    QString selection_;
    QList<Chat> chats_;
    qsizetype active_{-1};
    QMenu* history_;
    QPointer<TutorialLibrary> tutorials_;
    QPointer<McpServiceDialog> mcpService_;
    QLabel *title_, *context_;
    QStackedWidget* pages_;
    std::array<QPushButton*, 3> recent_;
    QTextBrowser* transcript_;
    QPlainTextEdit* input_;
};
} // namespace gams
