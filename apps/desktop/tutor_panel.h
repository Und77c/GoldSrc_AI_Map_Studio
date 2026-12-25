#pragma once
#include "services/inspector/inspector.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTextBrowser;

namespace gams {
struct FirstMapProgress;
enum class CheckLevel { Review, Unknown, Matched };
struct TutorFinding {
    int entity{-1};
    CheckLevel level{};
    QString key, title, evidence, next;
    QList<int> related;
    int verifiedPeer() const {
        return level == CheckLevel::Matched && related.size() == 1 ? related.first() : -1;
    }
};
struct TutorReport {
    QList<TutorFinding> rows;
    QString notice;
    bool inspected{};
    void sortByLevel();
};
TutorReport checkDoorLinks(const MapDraft& draft);
TutorReport checkTutorSelection(const MapDraft& draft, const QList<int>& ids, const inspector::Inputs& inputs,
                                const FirstMapProgress* room = nullptr);

struct TutorContext {
    const MapDraft* draft{};
    QList<int> selection;
    bool walking{};
    const FirstMapProgress* room{};
};
class EntityStudio;
class TutorPanel final : public QWidget {
  public:
    TutorPanel(QWidget* parent, EntityStudio& studio, std::function<TutorContext()> read,
               std::function<void(int)> locate);
    void sync(bool force = false);
    void inspectSelection() { run(false); }
    std::function<void(int, int)> guidePair;
  protected:
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;
  private:
    void reset(const QString& message);
    void run(bool allDoors);
    void populate();
    void detail();
    void jump(int id);
    EntityStudio& studio;
    std::function<TutorContext()> read;
    std::function<void(int)> locate;
    QLabel *context, *summary;
    QListWidget* results;
    QTextBrowser* description;
    QPushButton *checkSelected, *inspectDetails, *checkDoors, *go, *goRelated, *coach;
    QComboBox* related;
    QUuid document;
    quint64 revision{};
    QString language;
    QList<int> selection;
    bool doors{}, walking{};
    TutorReport report;
};
} // namespace gams
