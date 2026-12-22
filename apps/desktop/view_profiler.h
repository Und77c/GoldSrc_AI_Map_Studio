#pragma once
#include "walk_gpu.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QJsonObject>
#include <QPushButton>
#include <deque>

namespace gams {
QJsonObject viewFrameJson(const ViewFrameStats&,double interval,int brushes,int points);
#ifdef GAMS_QA_TRACE
class QaTrace;
#endif
class ViewProfiler final : public QDialog {
    QLabel *readout, *plot;
    QPushButton* record;
    std::deque<double> history;
    QElapsedTimer last, refresh;
    struct Sample {
        double interval;
        ViewFrameStats stats;
        int brushes, points;
    };
    std::vector<Sample> samples;
#ifdef GAMS_QA_TRACE
    std::unique_ptr<QaTrace> trace;
#endif
    void save(bool json);
  public:
    explicit ViewProfiler(QWidget* parent);
    ~ViewProfiler() override;
    static ViewProfiler* on(const QWidget* view);
    void follow(QWidget* view);
    void sample(const ViewFrameStats& stats, int brushes, int points);
    bool active() const { return isVisible() || record->isChecked(); }
};
} // namespace gams
