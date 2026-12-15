#include "sound_browser.h"
#include "sound_output.h"
#include "ui_language.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <QtEndian>
#include <algorithm>
#include <functional>

namespace gams {
namespace {
QString seconds(int frame, int rate) { return QString::number(double(frame) / rate, 'f', 3) + " s"; }
} // namespace
class Waveform final : public QWidget {
  public:
    using QWidget::QWidget;
    std::function<void(int)> jump;
    int cursor{}, marker{};
    void setSound(const assets::Wave& sound) {
        frames = sound.frames();
        // Cache peak envelopes once. Playback only redraws a bounded number of columns.
        const int bins = qMin(frames, 4096);
        peaks.fill(0, bins);
        const auto pcm = sound.samples().data();
        for (int bin = 0; bin < bins; ++bin) {
            const auto end = (qint64(bin + 1) * frames / bins) * sound.channels();
            int peak = 0;
            for (int i = int(qint64(bin) * frames / bins) * sound.channels(); i < end; ++i) {
                const int v = sound.bits() == 8 ? (int(quint8(pcm[i])) - 128) * 256
                                                : qFromLittleEndian<qint16>(pcm + 2 * i);
                peak = qMax(peak, qAbs(v));
            }
            peaks[bin] = peak;
        }
        update();
    }

  protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (frames && e->button() == Qt::LeftButton)
            jump(qBound(0, int(e->position().x() * frames / qMax(1, width() - 1)), frames - 1));
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#152333"));
        if (!frames) {
            p.setPen(Qt::white);
            p.drawText(rect(), Qt::AlignCenter, uiText("打开 WAV 查看波形"));
            return;
        }
        const int w = qMax(1, width()), h = height() / 2;
        auto x = [&](int frame) { return int(qint64(frame) * (w - 1) / qMax(1, frames - 1)); };
        p.fillRect(x(marker), 0, w - x(marker), height(), QColor(42, 148, 140, 32));
        p.setPen(QColor("#304657"));
        for (int i = 1; i < 10; ++i)
            p.drawLine(w * i / 10, 0, w * i / 10, height());
        p.setPen(QColor("#68dbce"));
        for (int i = 0; i < w; ++i) {
            const auto a = i * peaks.size() / w, b = qMax(a + 1, (i + 1) * peaks.size() / w);
            const int peak = *std::max_element(peaks.cbegin() + a, peaks.cbegin() + b);
            const int dy = peak * (h - 20) / 32768;
            p.drawLine(i, h - dy, i, h + dy);
        }
        p.setPen(Qt::white);
        p.drawLine(x(cursor), 0, x(cursor), height());
        p.setPen(QPen(QColor("#ffbe55"), 2));
        p.drawLine(x(marker), 0, x(marker), height());
        p.drawText(qBound(3, x(marker) + 5, qMax(3, w - 45)), 16, "Cue");
    }

  private:
    int frames{};
    QVector<int> peaks;
};
SoundBrowser::SoundBrowser(QWidget* parent, const std::optional<QString>& treeDirectory) : QWidget(parent) {
    auto* root = new QHBoxLayout(this);
    auto* panes = new QSplitter;
    root->addWidget(panes);
    auto* open = new QPushButton(uiText("打开 WAV…"));
    open->setObjectName("soundOpen");
    auto* right = new QWidget;
    auto* layout = new QVBoxLayout(right);
    if (treeDirectory) {
        directory = *treeDirectory;
        layout->addWidget(open, 0, Qt::AlignLeft);
    } else {
        auto* left = new QWidget;
        auto* sidebar = new QVBoxLayout(left);
        sidebar->addWidget(open);
        auto* filter = new QLineEdit;
        filter->setPlaceholderText(uiText("筛选同目录 WAV"));
        sidebar->addWidget(filter);
        files = new QFileSystemModel(this);
        files->setFilter(QDir::Files | QDir::NoDotAndDotDot);
        files->setNameFilterDisables(false);
        files->setNameFilters({"*.wav"});
        list = new QListView;
        list->setModel(files);
        list->setEditTriggers(QAbstractItemView::NoEditTriggers);
        list->setUniformItemSizes(true);
        sidebar->addWidget(list);
        panes->addWidget(left);
        connect(filter, &QLineEdit::textChanged, this,
                [this](const QString& s) { files->setNameFilters({"*" + s + "*.wav"}); });
        connect(list, &QListView::activated, this, [this](const QModelIndex& ix) {
            if (files->isDir(ix))
                showDirectory(files->filePath(ix));
            else
                openSound(files->filePath(ix));
        });
    }
    panes->addWidget(right);
    panes->setChildrenCollapsible(false);
    if (list) {
        panes->setStretchFactor(1, 1);
        panes->setSizes({220, 700});
    }
    title = new QLabel(uiText("声音浏览器"));
    title->setObjectName("soundTitle");
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    auto font = title->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.3);
    title->setFont(font);
    layout->addWidget(title);
    metadata = new QLabel;
    metadata->setWordWrap(true);
    layout->addWidget(metadata);
    auto* panel = new QWidget;
    panel->setEnabled(false);
    layout->addWidget(panel, 1);
    auto* body = new QVBoxLayout(panel);
    body->setContentsMargins(0, 0, 0, 0);
    graph = new Waveform;
    graph->setMinimumSize(240, 120);
    graph->setCursor(Qt::PointingHandCursor);
    body->addWidget(graph, 1);
    auto* timeline = new QHBoxLayout;
    body->addLayout(timeline);
    seek = new QSlider(Qt::Horizontal);
    seek->setObjectName("soundSeek");
    seek->setAccessibleName(uiText("播放位置"));
    timeline->addWidget(seek, 1);
    time = new QLabel("0.000 s");
    timeline->addWidget(time);
    auto* transport = new QHBoxLayout;
    body->addLayout(transport);
    start = new QPushButton(uiText("播放"));
    start->setObjectName("soundPlay");
    auto* reset = new QPushButton(uiText("停止"));
    reset->setObjectName("soundStop");
    loop = new QCheckBox(uiText("循环试听"));
    loop->setObjectName("soundLoop");
    transport->addWidget(start);
    transport->addWidget(reset);
    transport->addWidget(loop);
    transport->addStretch();
    transport->addWidget(new QLabel(uiText("音量")));
    volume = new QSlider(Qt::Horizontal);
    volume->setObjectName("soundVolume");
    volume->setRange(0, 100);
    volume->setValue(35);
    volume->setMaximumWidth(120);
    transport->addWidget(volume);
    auto* points = new QHBoxLayout;
    body->addLayout(points);
    points->addWidget(new QLabel(uiText("Cue 起点（帧）")));
    cue = new QSpinBox;
    cue->setObjectName("soundCue");
    cue->setKeyboardTracking(false);
    points->addWidget(cue);
    cueTime = new QLabel;
    points->addWidget(cueTime);
    points->addStretch();
    auto* set = new QPushButton(uiText("取当前位置"));
    set->setObjectName("soundMark");
    auto* zero = new QPushButton(uiText("从头循环"));
    points->addWidget(set);
    points->addWidget(zero);
    auto* hint =
        new QLabel(uiText("播放到末尾后回到黄色 Cue 线。GoldSrc 建议使用单声道 11025 或 22050 "
                          "Hz，从第 0 帧循环，取消勾选 ambient_generic 的「不可开关」(Not Toggled)。"));
    hint->setWordWrap(true);
    body->addWidget(hint);
    auto* save = new QPushButton(uiText("另存循环副本…"));
    save->setObjectName("soundSave");
    body->addWidget(save, 0, Qt::AlignRight);
    status = new QLabel;
    status->setObjectName("soundStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(status);
    connect(open, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, uiText("打开 WAV…"),
                                                      source.isEmpty() ? directory : source, "WAV (*.wav)");
        if (!path.isEmpty())
            openSound(path);
    });
    connect(save, &QPushButton::clicked, this, [this] {
        const QFileInfo info(source);
        auto path = QFileDialog::getSaveFileName(this, uiText("另存循环副本…"),
                                                 info.dir().filePath(info.completeBaseName() + "_loop.wav"),
                                                 "WAV (*.wav)", nullptr, QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty()) {
            if (QFileInfo(path).suffix().isEmpty())
                path += ".wav";
            saveLoopCopy(path);
        }
    });
    connect(start, &QPushButton::clicked, this, [this] {
        if (output)
            stop();
        else
            play();
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        stop();
        position(0);
    });
    connect(volume, &QSlider::valueChanged, this, [this](int v) {
        if (output)
            output->setVolume(v);
    });
    connect(set, &QPushButton::clicked, this, [this] {
        cue->setValue(seek->value());
        loop->setChecked(true);
    });
    connect(zero, &QPushButton::clicked, this, [this] {
        cue->setValue(0);
        loop->setChecked(true);
    });
    connect(cue, &QSpinBox::valueChanged, this, [this](int frame) {
        graph->marker = frame;
        graph->update();
        cueTime->setText(seconds(frame, sound.rate()));
        if (output && loop->isChecked())
            play();
    });
    connect(loop, &QCheckBox::toggled, this, [this] {
        if (output)
            play();
    });
    graph->jump = [this](int frame) { seek->setValue(frame); };
    connect(seek, &QSlider::valueChanged, this, [this](int frame) {
        position(frame);
        if (output && !seek->isSliderDown())
            play();
    });
    connect(seek, &QSlider::sliderReleased, this, [this] {
        if (output)
            play();
    });
    connect(&clock, &QTimer::timeout, this, &SoundBrowser::tick);
}
SoundBrowser::~SoundBrowser() = default;
QString SoundBrowser::chooseSound(QWidget* parent, const QString& start, const QStringList& directories) {
    QDialog dialog(parent);
    dialog.setObjectName("entitySoundPicker");
    dialog.setWindowTitle(uiText("声音浏览器"));
    QVBoxLayout layout(&dialog);
    QComboBox roots;
    roots.addItems(directories);
    roots.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layout.addWidget(&roots);
    roots.setVisible(directories.size() > 1);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    SoundBrowser browser;
    browser.setObjectName("entitySoundBrowser");
    layout.addWidget(&browser, 1);
    layout.addWidget(&buttons);
    auto* use = buttons.button(QDialogButtonBox::Ok);
    use->setText(uiText("使用此声音"));
    use->setObjectName("useEntitySound");
    use->setEnabled(false);
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    browser.useSound = use;
    browser.list->setObjectName("entitySoundFiles");
    browser.files->setFilter(QDir::Files | QDir::AllDirs | QDir::NoDot);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&roots, &QComboBox::activated, &browser, [&](int index) {
        browser.showDirectory(roots.itemText(index));
    });
    // A directory refresh may move the current index after saving a loop copy.
    // Only a user action should change which WAV is returned to the property.
    connect(browser.list, &QListView::clicked, &browser, [&](const QModelIndex& ix) {
        if (browser.files->isDir(ix))
            use->setEnabled(false);
        else
            browser.openSound(browser.files->filePath(ix));
    });
    auto highlightSource = [&] {
        if (use->isEnabled() && !browser.source.isEmpty())
            browser.list->setCurrentIndex(browser.files->index(browser.source));
    };
    connect(browser.files, &QFileSystemModel::directoryLoaded, &browser, highlightSource, Qt::QueuedConnection);
    connect(browser.files, &QFileSystemModel::layoutChanged, &browser, highlightSource, Qt::QueuedConnection);
    const QFileInfo initial(start);
    for (int i = 0; i < directories.size(); ++i)
        if (start == directories[i] || start.startsWith(directories[i] + "/", Qt::CaseInsensitive)) {
            roots.setCurrentIndex(i);
            break;
        }
    if (initial.isFile())
        browser.openSound(start);
    else
        browser.showDirectory(start);
    dialog.resize(QSize(960, 600).boundedTo(parent->screen()->availableGeometry().size() - QSize(24, 64)));
    return dialog.exec() == QDialog::Accepted ? browser.source : QString{};
}
void SoundBrowser::showDirectory(const QString& path) {
    stop();
    if (useSound) {
        useSound->setEnabled(false);
        graph->parentWidget()->setEnabled(false);
        sound = {};
        source.clear();
        title->setText(uiText("声音浏览器"));
        title->setToolTip({});
        graph->setSound({});
        time->setText("0.000 s");
        cueTime->clear();
        metadata->clear();
        status->clear();
        window()->setWindowTitle(uiText("声音浏览器") + " · " + QDir::toNativeSeparators(path));
    }
    directory = path;
    if (list) list->setRootIndex(files->setRootPath(path));
}
void SoundBrowser::hideEvent(QHideEvent* event) {
    stop();
    QWidget::hideEvent(event);
}
bool SoundBrowser::openSound(const QString& path, const QString& expectedHash) {
    stop();
    const auto result = assets::Wave::open(path, expectedHash);
    if (!result) {
        if (useSound)
            showDirectory(QFileInfo(path).absolutePath());
        status->setText(QFileInfo(path).fileName() + " · " + result.error().message);
        return false;
    }
    const auto folder = QFileInfo(path).absolutePath();
    if (directory != folder)
        showDirectory(folder);
    sound = result.value();
    source = QFileInfo(path).absoluteFilePath();
    if (list) list->setCurrentIndex(files->index(source));
    if (useSound)
        useSound->setEnabled(true);
    title->setText(QFileInfo(source).fileName());
    title->setToolTip(source);
    graph->parentWidget()->setEnabled(true);
    const auto fileCue = sound.cue() < 0
                             ? uiText("无 Cue")
                             : uiText("%1 个 Cue · 首点 %2 帧").arg(sound.cueCount()).arg(sound.cue());
    metadata->setText(QString("PCM %1-bit   ·   %2 Hz   ·   %3   ·   %4   ·   %5")
                          .arg(sound.bits())
                          .arg(sound.rate())
                          .arg(sound.channels() == 1 ? uiText("单声道") : uiText("双声道"),
                               seconds(sound.frames(), sound.rate()), fileCue));
    graph->setSound(sound);
    seek->setRange(0, sound.frames() - 1);
    position(0);
    cue->setRange(0, sound.frames() - 1);
    cue->setValue(qMax(0, sound.cue()));
    cueTime->setText(seconds(cue->value(), sound.rate()));
    loop->setChecked(sound.cue() >= 0);
    status->setText(sound.cueCount() > 1 ? uiText("仅使用并更新第一个 Cue，保留其余标记。") : QString());
    return true;
}
bool SoundBrowser::saveLoopCopy(const QString& path) {
    auto result = sound.saveLoopCopy(path, cue->value());
    if (result && useSound && !openSound(path))
        return false;
    status->setText(result ? uiText("已另存循环副本：%1").arg(path) : result.error().message);
    return bool(result);
}
void SoundBrowser::stop() {
    clock.stop();
    output.reset();
    start->setText(uiText("播放"));
}
void SoundBrowser::play() {
    stop();
    firstFrame = seek->value();
    output = std::make_unique<SoundOutput>();
    if (!output->start(sound, firstFrame, loop->isChecked() ? cue->value() : -1, volume->value())) {
        stop();
        status->setText(uiText("无法播放，请检查 Windows 音频输出设备。仍可另存循环副本。"));
        return;
    }
    start->setText(uiText("暂停"));
    clock.start(25);
}
void SoundBrowser::position(int frame) {
    QSignalBlocker block(seek);
    seek->setValue(frame);
    graph->cursor = frame;
    graph->update();
    time->setText(seconds(frame, sound.rate()));
}
void SoundBrowser::tick() {
    if (!output || seek->isSliderDown())
        return;
    const auto played = output->played();
    const auto current = firstFrame + played;
    if (played < 0 || (!loop->isChecked() && current >= sound.frames())) {
        stop();
        position(0);
    } else if (current >= sound.frames()) {
        position(cue->value() + int((current - sound.frames()) % (sound.frames() - cue->value())));
    } else
        position(int(current));
}
} // namespace gams
