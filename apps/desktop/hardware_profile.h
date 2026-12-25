#pragma once
#include <QString>
#include <QtGlobal>

class QSettings;
class QScreen;
namespace gams::hardware {
constexpr qint64 MiB=1ll<<20;
struct Device {
    QString gpu;
    qint64 local{}, available{-1}, hostAvailable{-1};
    bool discrete{};
};
struct Report {
    Device device;
    QString cpu;
    qint64 ram{};
    int threads{};
    double hz{}, medianMs{}, p95Ms{}, elapsedMs{};
    int frames{};
    bool valid() const;
};
// Same indices as the F2 performance selector.
enum Preset { Compatible, Performance, Balanced, Quality };
Preset recommend(const Report& result);
bool firstRun(const QSettings& settings);
bool initialize(QSettings& settings,const Report& result);
Report measure(QScreen* screen);
QString summary(const Report& result);
qint64 cacheCap(const Device& device, qint64 previous);
} // namespace gams::hardware
