#pragma once
#include "core/assets/wave.h"
#include <QTimer>
#include <QWidget>
#include <memory>
#include <optional>
class QCheckBox;
class QFileSystemModel;
class QLabel;
class QListView;
class QPushButton;
class QSlider;
class QSpinBox;
namespace gams {
class Waveform;
class SoundOutput;
class SoundBrowser final : public QWidget {
  public:
    explicit SoundBrowser(QWidget* parent = nullptr, const std::optional<QString>& treeDirectory = {});
    ~SoundBrowser() override;
    static QString chooseSound(QWidget* parent, const QString& start, const QStringList& directories);
    bool openSound(const QString& path, const QString& expectedHash = {});
    bool saveLoopCopy(const QString& path);

  protected:
    void hideEvent(QHideEvent* event) override;

  private:
    void showDirectory(const QString& path);
    void stop();
    void play();
    void position(int frame);
    void tick();
    assets::Wave sound;
    std::unique_ptr<SoundOutput> output;
    QTimer clock;
    QString source;
    QString directory;
    QPushButton* useSound = nullptr;
    QFileSystemModel* files{};
    QListView* list{};
    Waveform* graph;
    QLabel *title, *metadata, *time, *status, *cueTime;
    QPushButton* start;
    QSpinBox* cue;
    QSlider *seek, *volume;
    QCheckBox* loop;
    int firstFrame{};
};
} // namespace gams
