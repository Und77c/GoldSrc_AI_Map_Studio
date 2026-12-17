#pragma once
#include "walk_gpu.h"
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QPushButton>
#include <deque>

namespace gams {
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
    void save(bool json);
  public:
    explicit ViewProfiler(QWidget* parent);
    void sample(const ViewFrameStats& stats, int brushes, int points);
    bool active() const { return isVisible() || record->isChecked(); }
};
} // namespace gams
