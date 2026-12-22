#include "qa_trace.h"
#include "view_profiler.h"
#include "ui_language.h"
#include <QAction>
#include <QApplication>
#include <QAbstractSpinBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QShortcutEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSysInfo>
#include <QThread>
#include <QUuid>
#include <QWheelEvent>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace gams {
namespace {
constexpr int maxRows = 100000;
constexpr qint64 stallUs = 200000;
constexpr double slowMs = 1000./30;
QByteArray line(const QJsonObject& row) {
    return QJsonDocument(row).toJson(QJsonDocument::Compact)+'\n';
}
QString token(QString value) {
    if (value.size()>64) return "unknown";
    for (auto c : value)
        if (!(c.isLetterOrNumber() || c=='_' || c=='.' || c=='-')) return "unknown";
    return value;
}
}

struct QaTrace::Writer {
    struct Entry {
        QJsonObject row;
        std::optional<ViewFrameStats> stats;
        double interval{};
        int brushes{},points{};
    };
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Entry> pending;
    bool finishing{};
    std::atomic<bool> failed{};
    std::atomic<qint64> heartbeatUs{};
    // Only static stage names cross the thread boundary.
    std::atomic<const char*> stage{"event_loop"};
    std::thread thread;
    int dropped{};
    void push(Entry entry) {
        std::lock_guard lock(mutex);
        if (pending.size()>=2048) {
            ++dropped;
            return;
        }
        pending.push_back(std::move(entry));
        if (pending.size()==128) wake.notify_one();
    }
    void run(const QString& path,const QElapsedTimer& clock) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly|QIODevice::Append)) {
            failed = true;
            return;
        }
        std::vector<double> paints, intervals, grids;
        QHash<QString,std::vector<double>> byView;
        QJsonArray worst;
        auto write = [&](const QJsonObject& row) {
            const auto data = line(row);
            if (file.write(data)!=data.size()) failed = true;
        };
        qint64 warned = -1;
        for (;;) {
            std::deque<Entry> batch;
            bool end;
            {
                std::unique_lock lock(mutex);
                wake.wait_for(lock,std::chrono::milliseconds(100),[&]{return finishing || pending.size()>=128;});
                pending.swap(batch);
                end = finishing;
            }
            for (auto& item : batch) {
                auto& row = item.row;
                if (item.stats) {
                    auto fields = viewFrameJson(*item.stats,item.interval,item.brushes,item.points);
                    fields["device"] = item.stats->device;
                    row["render"] = fields;
                    if (item.interval>0) intervals.push_back(item.interval);
                }
                if (row["type"]=="frame" || row["type"]=="grid") {
                    const auto ms = row["paint_ms"].toDouble();
                    (row["type"]=="grid" ? grids : paints).push_back(ms);
                    byView[row["view"].toString()].push_back(ms);
                    if (worst.size()<10 || ms>worst.last().toObject()["paint_ms"].toDouble()) {
                        int i=0;
                        while (i<worst.size() && worst.at(i).toObject()["paint_ms"].toDouble()>=ms) ++i;
                        worst.insert(i,QJsonObject{{"seq",row.value("seq")},{"paint_ms",ms},
                            {"visit",row.value("visit")},{"last_action",row.value("last_action")},{"stage",row.value("largest_stage")},{"view",row.value("view")}});
                        if (worst.size()>10) worst.removeLast();
                    }
                }
                write(row);
                if (failed) return;
            }
            const auto beat = heartbeatUs.load();
            const auto now = clock.nsecsElapsed()/1000;
            // The UI can be blocked indefinitely. Leave a usable last line
            // without waiting for its event loop to resume.
            if (!end && now-beat>=stallUs && warned!=beat) {
                write({{"type","ui_unresponsive"},{"t_us",now},{"last_beat_us",beat},{"stage",stage.load()}});
                warned = beat;
            }
            if (end) {
                auto distribution = [](std::vector<double>& values) {
                    QJsonObject result{{"n",int(values.size())}};
                    if (values.empty()) return result;
                    std::sort(values.begin(),values.end());
                    const auto n = values.size();
                    result["p50"] = (values[(n-1)/2]+values[n/2])*.5;
                    result["p95"] = values[(95*n+99)/100-1];
                    result["p99"] = values[(99*n+99)/100-1];
                    result["max"] = values.back();
                    return result;
                };
                QJsonObject views;
                for (auto it=byView.begin();it!=byView.end();++it)
                    views.insert(it.key(),distribution(it.value()));
                write({{"type","summary"},{"t_us",now},{"view_paint_ms",views},{"paint_ms",distribution(paints)},
                       {"grid_ms",distribution(grids)},{"render_interval_ms",distribution(intervals)},{"worst_frames",worst},{"dropped",dropped}});
            }
            if (!file.flush()) failed = true;
            if (failed || end) return;
        }
    }
};

thread_local QaTrace* QaTrace::current = nullptr;
QaTrace* QaTrace::forWidget(QWidget* widget) {
    return current && widget->window()==current->owner ? current : nullptr;
}
QaTrace::QaTrace(QWidget* view) : owner(view->window()), viewport(view) {}
QaTrace::~QaTrace() { stop(); }
QString QaTrace::directory() {
    return QDir(QCoreApplication::applicationDirPath()).filePath("qa-traces");
}
bool QaTrace::start(const QString& folder) {
    if (current || !owner || !viewport || !QDir().mkpath(folder)) return false;
    path = QDir(folder).filePath("trace-"+QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss-")+
                                 QUuid::createUuid().toString(QUuid::Id128).left(8)+".jsonl");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return false;
    const auto header = line({{"type","session"},{"schema","gams.qa/1"},
        {"utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
        {"build",GAMS_TRACE_BUILD},{"qt",qVersion()},{"arch",QSysInfo::buildCpuArchitecture()},
        {"threads",QThread::idealThreadCount()},{"dpr",viewport->devicePixelRatioF()},
        {"view",viewport->objectName()},{"slow_paint_ms",slowMs},{"heartbeat_ms",50},
        {"stall_ms",stallUs/1000},{"row_limit",maxRows}});
    if (file.write(header)!=header.size() || !file.flush()) {
        file.remove();
        return false;
    }
    file.close();
    writer = std::make_unique<Writer>();
    clock.start();
    current = this;
    try {
        writer->thread = std::thread([this]{writer->run(path,clock);});
    } catch (const std::system_error&) {
        current = nullptr;
        writer.reset();
        file.remove();
        return false;
    }
    heartbeat.setTimerType(Qt::PreciseTimer);
    connect(&heartbeat,&QTimer::timeout,this,&QaTrace::beat);
    heartbeat.start(50);
    // Install filters on the actual view widgets only. No global keyboard
    // hooks, text events, dialog fields, clipboard or arbitrary action labels.
    QList<QWidget*> panes{viewport.data()};
    for (auto* pane : owner->findChildren<QWidget*>()) {
        if (pane==viewport || pane->window()!=owner) continue;
        const auto id = pane->objectName();
        if (id=="cameraView" || id=="topView" || id=="frontView" || id=="sideView" || id=="bspView")
            panes.append(pane);
    }
    watch(owner,panes);
    return true;
}
void QaTrace::watch(QWidget* page,const QList<QWidget*>& panes) {
    auto first = [this](QObject* object) {
        if (watched.contains(object)) return false;
        watched.insert(object);
        connect(object,&QObject::destroyed,this,[this](QObject* obj){ watched.remove(obj); });
        return true;
    };
    for (auto* pane : panes)
        if (first(pane)) pane->installEventFilter(this);
    for (auto* item : page->findChildren<QAction*>()) {
        if (!first(item)) continue;
        const auto id = item->objectName();
        if (!item->shortcuts().empty()) item->installEventFilter(this);
        if (id=="newEditorMap" || id=="openEditorMap" || id=="saveEditorMap" || id=="saveEditorMapAs" ||
            id=="barLinks" || id=="compileEditorDraft" || id=="cutSelection" || id=="clearMapSelection" ||
            id=="bindBrushSelection" || id=="detachBrushSelection" || id=="selectionProperties")
            connect(item,&QAction::triggered,this,[this,id](bool checked) {
                add("action",{{"name",id},{"checked",checked}},true);
            });
    }
}

void QaTrace::follow(QWidget* workspace,QWidget* page,const QList<QWidget*>& panes) {
    auto* trace = forWidget(workspace);
    if (!trace || !trace->viewport) return;
    trace->watch(page,panes);
    QWidget* next = nullptr;
    for (auto* pane : panes) {
        if (!pane) continue;
        const int mode = pane->property("viewMode").toInt();
        if (mode>0 && mode<4 && pane->objectName()!="bspView") continue;
        if (!next || (pane->isVisible() && !next->isVisible())) next = pane;
        if (pane==trace->viewport && pane->isVisible()) { next = pane; break; }
    }
    if (!next && !panes.isEmpty()) next = panes.first();
    if (!next || next==trace->viewport) return;
    auto* panel = ViewProfiler::on(trace->viewport);
    if (!panel) return;
    trace->viewport = next;
    trace->previousUs.clear();
    trace->inputSeq = 0;
    trace->paintedInput.clear();
    trace->add("page",{{"view",next->objectName()},{"visit",++trace->pageSerial}},true);
    panel->follow(next);
}
void QaTrace::beat() {
    const qint64 now = clock.nsecsElapsed()/1000;
    writer->heartbeatUs = now;
    if (now-lastBeat>=stallUs) {
        ++gaps;
        add("ui_gap",{{"since_us",lastBeat},{"gap_ms",(now-lastBeat)/1000.}});
    }
    lastBeat = now;
}
bool QaTrace::done() const { return limit || (writer && writer->failed); }
QString QaTrace::status() const {
    if (!writer) return {};
    if (writer->failed) return uiText("写入失败，请检查磁盘空间和文件权限");
    return uiText("绘制 %1 次 · 慢帧 %2 · 界面停顿 %3 · 错误 %4 · 丢弃 %5 · 标记 %6")
        .arg(frames+gridFrames).arg(slow+slowGrid).arg(gaps).arg(errors).arg(writer->dropped).arg(marks);
}
QString QaTrace::stop() {
    if (!writer) return {};
    heartbeat.stop();
    beat();
    current = nullptr;
    add("stop",{{"reason",limit ? "limit" : "stopped"},{"frames",frames},{"slow",slow},{"grid_frames",gridFrames},{"slow_grid",slowGrid},
                {"ui_gaps",gaps},{"errors",errors}});
    {
        std::lock_guard lock(writer->mutex);
        writer->finishing = true;
    }
    writer->wake.notify_one();
    writer->thread.join();
    const auto result = status() + (limit ? uiText(" · 达到记录上限") : QString{});
    writer.reset();
    return result;
}
int QaTrace::add(const char* type,QJsonObject fields,bool action) {
    if (!writer) return 0;
    fields["type"] = type;
    fields["seq"] = ++sequence;
    fields["visit"] = pageSerial;
    fields["t_us"] = clock.nsecsElapsed()/1000;
    fields["last_action"] = latestAction;
    if (!qstrcmp(type,"pointer") || !qstrcmp(type,"key") || !qstrcmp(type,"shortcut")) {
        inputUs = fields["t_us"].toInteger();
        inputSeq = sequence;
    }
    if (action) latestAction = sequence;
    writer->push({std::move(fields)});
    limit = sequence>=maxRows;
    return sequence;
}
void QaTrace::error(const QString& code) {
    ++errors;
    add("error",{{"code",token(code)}});
}
void QaTrace::action(const char* name,int value) {
    add("action",{{"name",name},{"value",value}},true);
}
void QaTrace::revision(qint64 revision,const QString& reason) {
    add("revision",{{"revision",revision},{"reason",token(reason)}},true);
}
bool QaTrace::eventFilter(QObject* target,QEvent* event) {
    const auto type = event->type();
    if (type==QEvent::Shortcut || type==QEvent::KeyPress || type==QEvent::KeyRelease) {
        // Text editors may propagate unhandled controls to their parent.
        const auto* focus = QApplication::focusWidget();
        if (qobject_cast<const QLineEdit*>(focus) || qobject_cast<const QTextEdit*>(focus) ||
            qobject_cast<const QPlainTextEdit*>(focus) || qobject_cast<const QAbstractSpinBox*>(focus)) return false;
        if (type==QEvent::Shortcut) {
            if (focus && focus->window()==owner) {
                const auto* shortcut = static_cast<QShortcutEvent*>(event);
                add("shortcut",{{"keys",shortcut->key().toString(QKeySequence::PortableText)}},true);
            }
            return false;
        }
    }
    if (type==QEvent::KeyPress || type==QEvent::KeyRelease) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const int k = key->key();
        if (key->isAutoRepeat() || k==Qt::Key_unknown || k<=0) return false;
        // Limit plain keys to editor and navigation controls.
        if (!key->modifiers().testFlag(Qt::ControlModifier) && !key->modifiers().testFlag(Qt::AltModifier)
            && !(k>=Qt::Key_F1 && k<=Qt::Key_F12) && !(k>=Qt::Key_Escape && k<=Qt::Key_PageDown)
            && k!=Qt::Key_Shift && k!=Qt::Key_Control && k!=Qt::Key_Alt && k!=Qt::Key_Space
            && !(k<128 && QByteArrayView("WASDQEZVXC[]+-").contains(char(k)))) return false;
        add("key",{{"view",target->objectName()},{"down",type==QEvent::KeyPress},
            {"key",QKeySequence(k).toString(QKeySequence::PortableText)},{"key_id",k},
            {"modifiers",int(key->modifiers())}},true);
    } else if (type==QEvent::MouseMove) {
        const auto* p = static_cast<QMouseEvent*>(event);
        if (p->buttons() && clock.nsecsElapsed()/1000-inputUs>=16000)
            add("pointer",{{"view",target->objectName()},{"phase","drag"},{"buttons",int(p->buttons())},
                {"x",p->position().x()},{"y",p->position().y()},{"modifiers",int(p->modifiers())}},true);
    } else if (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonRelease ||
               type==QEvent::MouseButtonDblClick || type==QEvent::Wheel) {
        const auto* p = static_cast<QSinglePointEvent*>(event);
        QJsonObject row{{"view",target->objectName()},{"x",p->position().x()},{"y",p->position().y()},
            {"button",int(p->button())},{"modifiers",int(p->modifiers())}};
        if (type==QEvent::Wheel) row["wheel_y"] = static_cast<QWheelEvent*>(event)->angleDelta().y();
        row["phase"] = type==QEvent::Wheel ? "wheel" : type==QEvent::MouseButtonPress ? "down" :
                       type==QEvent::MouseButtonDblClick ? "double" : "up";
        add("pointer",row,true);
    } else if (type==QEvent::FocusOut) {
        add("focus_out",{{"view",target->objectName()}});
    }
    return false;
}
QaOperation::QaOperation(QWidget* widget,const char* operation) : session(widget ? QaTrace::forWidget(widget) : QaTrace::current), name(operation) {
    if (!session) return;
    previous = session->writer->stage.exchange(name);
    startUs = session->clock.nsecsElapsed()/1000;
    id = session->add("operation_begin",{{"name",name}},true);
}
QaOperation::~QaOperation() {
    if (!session || !session->writer) return;
    session->writer->stage = previous;
    QJsonObject fields{{"name",name},{"operation",id},{"result",result},
        {"duration_ms",(session->clock.nsecsElapsed()/1000-startUs)/1000.}};
    if (touched>=0) fields["changed_brushes"] = touched;
    if (topology>=0) fields["face_count_changes"] = topology;
    session->add("operation_end",fields);
}

thread_local QaPaint* QaPaint::current = nullptr;
QaSpan::QaSpan(double QaPaint::*field,const char* phase) : metric(field) {
    if (paint && paint->session) {
        previous = paint->session->writer->stage.exchange(phase);
        start = paint->now();
    }
}
QaSpan::~QaSpan() {
    if (previous && paint->session) {
        paint->*metric += (paint->now()-start)/1000.;
        paint->stage(previous);
    }
}

QaPaint::QaPaint(QWidget* view,bool isGrid) : session(QaTrace::forWidget(view)), grid(isGrid) {
    outer = current;
    current = session ? this : nullptr;
    if (!session) return;
    perspective = !grid;
    previous = session->writer->stage.exchange(grid ? "grid" : "prepare");
    startUs = now();
    pane = view->objectName();
}
qint64 QaPaint::now() const { return session ? session->clock.nsecsElapsed()/1000 : 0; }
void QaPaint::stage(const char* name) {
    if (session && session->writer) session->writer->stage = name;
}
QaPaint::~QaPaint() {
    current = outer;
    if (!session || !session->writer) return;
    const qint64 end = now();
    stage(previous);
    const double paint = (end-startUs)/1000.;
    auto& t = *session;
    const double prepare = renderStart ? (renderStart-startUs)/1000. : 0;
    const double render = stats ? stats->renderMs : 0;
    const double other = std::max(0.,paint-prepare-render-handlesMs-gridMs-(grid ? geometryMs+pointsMs+selectionMs : 0.));
    const double largest = std::max({prepare,render,handlesMs,other,gridMs,grid ? geometryMs : 0.,
                                     grid ? selectionMs : 0.,grid ? pointsMs : 0.});
    const auto stage = largest==render && stats ? "render" : largest==handlesMs && handlesMs>0 ? "vertex_handles" :
                       largest==prepare && prepare>0 ? "prepare" : largest==gridMs && grid ? "grid" :
                       largest==geometryMs && grid ? "geometry" : largest==pointsMs && grid ? "points" :
                       largest==selectionMs && grid ? "selection" : "other_paint";
    // Interleaved paints from adjacent views are not consecutive frames.
    const auto clockKey = grid ? pane+QStringLiteral("/grid") : pane;
    const auto last = t.previousUs.value(clockKey,-1);
    const double interval = (stats || grid) && last>=0 ? (end-last)/1000. : 0;
    if (stats || grid) t.previousUs.insert(clockKey,end);
    if (paint>=slowMs) ++(grid ? t.slowGrid : t.slow);
    QJsonObject row{{"type",grid ? "grid" : "frame"},{"seq",++t.sequence},{"t_us",end},{"start_us",startUs},
        {"frame",grid ? ++t.gridFrames : ++t.frames},{"visit",t.pageSerial},{"view",pane},{"last_action",t.latestAction},
        {"grid_ms",gridMs},{"geometry_ms",geometryMs},{"points_ms",pointsMs},{"selection_ms",selectionMs},
        {"grid_cached",cachedGrid},{"smoothing_ms",smoothingMs},{"brushes",brushes},{"points",points},
        {"image_enqueue_ms",imagesMs<0 ? QJsonValue::Null : QJsonValue(imagesMs)},
        {"buffer_enqueue_ms",buffersMs<0 ? QJsonValue::Null : QJsonValue(buffersMs)},{"state",state},{"style",style},{"tool",tool},
        {"walking",walking},{"links",links},{"animate_models",animated},{"direct",direct},{"fps_limit",fpsLimit},
        {"selected",selected},{"selected_vertices",vertices},{"eye",QJsonArray{eye.x(),eye.y(),eye.z()}},
        {"yaw",yaw},{"pitch",pitch},{"paint_ms",paint},{"handles_ms",handlesMs},{"other_ms",other},
        {"prepare_ms",renderStart ? QJsonValue(prepare) : QJsonValue::Null},
        {"largest_stage",stage},{"slow",paint>=slowMs},{"long_interval",interval>=slowMs},
        {"interval_ms",interval>0 ? QJsonValue(interval) : QJsonValue::Null},
        {"fps",interval>0 ? QJsonValue(1000./interval) : QJsonValue::Null}};
    // Measure event dispatch to the first subsequent paint of each pane.
    // Multiple inputs can coalesce. Never attribute a cached older paint.
    if (t.inputSeq && t.inputUs<=startUs && t.paintedInput.value(pane)!=t.inputSeq) {
        row["input_seq"] = t.inputSeq;
        row["input_wait_ms"] = (startUs-t.inputUs)/1000.;
        row["input_to_paint_ms"] = (end-t.inputUs)/1000.;
        t.paintedInput.insert(pane,t.inputSeq);
    }
    if (grid) {
        row["layered"] = layered;
        row["fixed_strokes"] = fixedStrokes;
        row["grid_reason"] = cachedGrid ? "reuse" : gridReason;
    } else {
        row["wire_links_ms"] = linkMs;
        row["wire_mask_ms"] = maskMs;
        row["wire_link_count"] = linkCount;
        row["wire_depth_hit"] = linkHit;
        row["wire_models_ms"] = modelMs;
        row["pose_ms"] = poseMs;
        row["world_reason"] = worldReason;
        row["patched_brushes"] = changedBrushes;
        if (linkCount) {
            row["wire_depth_reason"] = depthReason;
            row["animated_occluders"] = movingOccluders;
            row["static_depth_ms"] = staticDepthMs;
            row["live_depth_ms"] = liveDepthMs;
        }
        if (qstrcmp(worldReason,"none")!=0) {
            row["patch_reason"] = patchReason;
            row["wire_repacked"] = changedTopology;
            row["index_patch_bytes"] = indexBytes;
        }
        if (lightSetupMs || lightSampleMs || lightUploadMs) {
            row["light_state"] = lightState;
            if (lightWorkerMs) row["light_worker_ms"] = lightWorkerMs;
            row["light_setup_ms"] = lightSetupMs;
            row["light_sample_ms"] = lightSampleMs;
            row["light_submit_ms"] = lightUploadMs;
        }
    }
    t.writer->push({std::move(row),std::move(stats),interval,brushes,points});
    t.limit = t.sequence>=maxRows;
}
} // namespace gams
