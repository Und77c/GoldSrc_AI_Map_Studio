#pragma once
#ifdef GAMS_QA_TRACE
#include "walk_gpu.h"
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QWidget>
#include <QTimer>
#include <optional>

namespace gams {
// Only the editor thread observes widgets. The writer owns its file and
// receives value snapshots, never document or widget pointers.
class QaTrace final : public QObject {
    struct Writer;
    std::unique_ptr<Writer> writer;
    QPointer<QWidget> owner, viewport;
    QElapsedTimer clock;
    QTimer heartbeat;
    int sequence{}, latestAction{}, frames{}, gridFrames{}, slow{}, slowGrid{}, errors{}, gaps{}, marks{};
    QHash<QString,qint64> previousUs;
    qint64 lastBeat{}, inputUs{};
    int inputSeq{};
    QHash<QString,int> paintedInput;
    QString path;
    bool limit{};
    static thread_local QaTrace* current;
    QSet<QObject*> watched;
    int pageSerial{};
    void watch(QWidget* page,const QList<QWidget*>& panes);
    bool eventFilter(QObject*,QEvent*) override;
    void beat();
    int add(const char* type, QJsonObject fields = {}, bool action = false);
    friend struct QaPaint;
    friend struct QaSpan;
    friend struct QaOperation;
  public:
    explicit QaTrace(QWidget* view);
    ~QaTrace() override;
    static QaTrace* forWidget(QWidget*);
    static void follow(QWidget* workspace,QWidget* page,const QList<QWidget*>& panes);
    static QString directory();
    bool start(const QString& folder);
    QString stop();
    bool done() const;
    QString status() const;
    QString filePath() const { return path; }
    void mark() { add("marker",{{"index",++marks}},true); }
    void error(const QString& code);
    void action(const char* name, int value);
    void revision(qint64 revision,const QString& reason);
};

struct QaOperation {
    QPointer<QaTrace> session;
    const char* name;
    const char* result = "finished";
    const char* previous{};
    int touched{-1}, topology{-1};
    qint64 startUs{};
    int id{};
    QaOperation(QWidget* widget,const char* operation);
    ~QaOperation();
};

struct QaPaint {
    static thread_local QaPaint* current;
    QaPaint* outer{};
    QPointer<QaTrace> session;
    bool perspective{};
    qint64 startUs{}, renderStart{};
    const char* previous{};
    double handlesMs{}, gridMs{}, geometryMs{}, selectionMs{}, pointsMs{}, smoothingMs{};
    double imagesMs{-1}, buffersMs{-1}, linkMs{}, modelMs{}, poseMs{}, maskMs{};
    bool linkHit{}, layered{}, fixedStrokes{};
    int changedBrushes{}, linkCount{};
    const char* worldReason = "none";
    const char *depthReason = "no_links", *patchReason = "not_checked", *gridReason = "draw";
    int movingOccluders{}, changedTopology{}, indexBytes{};
    double staticDepthMs{}, liveDepthMs{}, lightSetupMs{}, lightSampleMs{}, lightUploadMs{}, lightWorkerMs{};
    const char* lightState = "none";
    bool cachedGrid{}, grid{};
    QString pane;
    const char *state = "cached_or_skipped", *style = "", *tool = "";
    bool walking{}, links{}, animated{}, direct{};
    int selected{}, vertices{}, brushes{}, points{}, fpsLimit{};
    QVector3D eye;
    float yaw{}, pitch{};
    std::optional<ViewFrameStats> stats;
    explicit QaPaint(QWidget* view,bool isGrid=false);
    ~QaPaint();
    qint64 now() const;
    void stage(const char* name);
};
struct QaSpan {
    QaPaint* paint = QaPaint::current;
    double QaPaint::*metric;
    qint64 start{};
    const char* previous{};
    QaSpan(double QaPaint::*field,const char* phase);
    ~QaSpan();
};
} // namespace gams
#endif
