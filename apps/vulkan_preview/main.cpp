#include "vulkan_view.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
using namespace gams;
using namespace gams::vulkan;

bool containsGeometry(const QImage& image) {
    if (image.isNull())
        return false;
    const auto pixels = image.convertToFormat(QImage::Format_RGB32);
    const QRgb background = pixels.pixel(0, 0);
    int different = 0;
    for (int y = 0; y < pixels.height(); y += 2) {
        const auto* row = reinterpret_cast<const QRgb*>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); x += 2)
            if (row[x] != background && ++different >= 64)
                return true;
    }
    return false;
}

class PreviewWindow final : public QMainWindow {
  public:
    explicit PreviewWindow(QVulkanInstance& instance, const QString& smokeCapture, bool smokeBenchmark)
        : capture_(smokeCapture), measure_(smokeBenchmark) {
        setWindowTitle("GAMS · Vulkan 3D 浏览测试");
        resize(1120, 740);
        auto* page = new QWidget(this);
        auto* layout = new QVBoxLayout(page);
        auto* bar = new QHBoxLayout;
        layout->addLayout(bar);
        open_ = button(bar, "打开 MAP / BSP…", [this] {
            const auto path = QFileDialog::getOpenFileName(this, "打开 GoldSrc 地图", {}, "GoldSrc 地图 (*.map *.bsp)");
            if (!path.isEmpty())
                load(path);
        });
        demo_ = button(bar, "合成场景", [this] { load({}); });
        reset_ = button(bar, "重置机位", [this] { view_->cancelBenchmark(); view_->resetCamera(); });
        benchmark_ = button(bar, "运行 5 秒帧率测试", [this] { startBenchmark(); });
        bar->addStretch();
        adapter_ = new QLabel("正在初始化 Vulkan…", page);
        bar->addWidget(adapter_);

        view_ = new VulkanView;
        view_->setVulkanInstance(&instance);
        const auto devices = view_->availablePhysicalDevices();
        for (qsizetype i = 0; i < devices.size(); ++i) {
            if (devices[i].deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                view_->setPhysicalDeviceIndex(int(i));
                break;
            }
        }
        if (devices.isEmpty())
            view_->failure = "Vulkan 未找到可用设备。";
        auto* container = QWidget::createWindowContainer(view_, page);
        container->setFocusPolicy(Qt::StrongFocus);
        layout->addWidget(container, 1);
        setCentralWidget(page);
        sceneInfo_ = new QLabel(this);
        statusBar()->addWidget(sceneInfo_, 1);
        statusBar()->addPermanentWidget(new QLabel("右键旋转 · 中键平移 · 滚轮缩放 · WASD / Q/E 移动", this));
        auto* openShortcut = new QShortcut(QKeySequence::Open, this);
        connect(openShortcut, &QShortcut::activated, open_, &QPushButton::click);
        view_->benchmarkFinished = [this](const Benchmark& result) {
            measuring_ = false;
            if (!result.intervals) {
                statusBar()->showMessage("帧率测试已中断。", 5000);
                return;
            }
            const auto summary = QString("%1 FPS · P95 %2 ms · %3 × %4 · %5 个帧间隔")
                                     .arg(result.fps, 0, 'f', 1).arg(result.p95Ms, 0, 'f', 2)
                                     .arg(result.pixels.width()).arg(result.pixels.height()).arg(result.intervals);
            statusBar()->showMessage(summary);
            if (measure_) {
                QFile report(capture_ + ".txt");
                const auto bytes = (view_->gpuName + '\n' + sceneInfo_->text() + '\n' + summary + '\n').toUtf8();
                const bool saved = report.open(QIODevice::WriteOnly) && report.write(bytes) == bytes.size() && report.flush();
                QTimer::singleShot(0, this, [saved] { qApp->exit(saved ? 0 : 6); });
            }
        };

        connect(&loader_, &QFutureWatcher<Result<MeshPtr>>::finished, this, [this] { applyLoad(); });
        elapsed_.start();
        auto* status = new QTimer(this);
        connect(status, &QTimer::timeout, this, [this] { refresh(); });
        status->start(100);
    }

    void load(const QString& path) {
        if (pending_)
            return;
        view_->cancelBenchmark();
        pending_ = true;
        pendingName_ = path.isEmpty() ? QString("合成场景") : QFileInfo(path).fileName();
        statusBar()->showMessage(QString("正在读取 %1…").arg(pendingName_));
        loader_.setFuture(QtConcurrent::run([path] { return path.isEmpty() ? demoMesh() : loadMesh(path); }));
    }

  private:
    template<class Fn> QPushButton* button(QHBoxLayout* row, const QString& label, Fn&& clicked) {
        auto* control = new QPushButton(label, this);
        connect(control, &QPushButton::clicked, this, std::forward<Fn>(clicked));
        row->addWidget(control);
        return control;
    }

    void startBenchmark() {
        if (!view_->drewMesh || measuring_)
            return;
        measuring_ = true;
        statusBar()->showMessage("正在测试帧率，自动环绕场景…");
        view_->benchmark();
    }

    void applyLoad() {
        const auto result = loader_.result();
        pending_ = false;
        statusBar()->clearMessage();
        if (!result) {
            if (!capture_.isEmpty())
                qApp->exit(3);
            else
                QMessageBox::warning(this, "读取失败", result.error().message);
            return;
        }
        view_->setMesh(result.value());
        const auto& mesh = *result.value();
        QString label = QString("%1 · %2 个面 · %3 个三角形")
                            .arg(pendingName_).arg(mesh.faces).arg(mesh.vertices.size() / 3);
        if (mesh.skippedBrushes)
            label += QString(" · 跳过 %1 个无法网格化的笔刷").arg(mesh.skippedBrushes);
        sceneInfo_->setText(label);
    }

    void refresh() {
        QString status = view_->failure;
        if (status.isEmpty()) {
            status = view_->gpuName;
            if (status.isEmpty())
                status = elapsed_.elapsed() < 8000 ? "正在初始化 Vulkan…" : "Vulkan 尚未初始化，请检查显卡驱动。";
        }
        adapter_->setText(status);
        open_->setEnabled(!pending_);
        demo_->setEnabled(!pending_);
        reset_->setEnabled(view_->drewMesh);
        benchmark_->setEnabled(view_->drewMesh && !pending_ && !measuring_);
        if (capture_.isEmpty())
            return;
        if (!view_->failure.isEmpty() || elapsed_.elapsed() >= 25000) {
            qApp->exit(4);
            return;
        }
        if (view_->drewMesh && !captureRequested_) {
            captureRequested_ = true;
            const auto frame = view_->supportsGrab() ? view_->grab() : QImage{};
            if (!containsGeometry(frame) || !frame.save(capture_, "PNG")) {
                qApp->exit(5);
                return;
            }
            if (measure_)
                startBenchmark();
            else
                qApp->exit(0);
        }
    }

    QString capture_, pendingName_;
    bool measure_{}, pending_{}, measuring_{}, captureRequested_{};
    QElapsedTimer elapsed_;
    VulkanView* view_{};
    QPushButton *open_{}, *demo_{}, *reset_{}, *benchmark_{};
    QLabel *adapter_{}, *sceneInfo_{};
    QFutureWatcher<Result<MeshPtr>> loader_;
};
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("GAMS Vulkan Preview");
    app.setWindowIcon(QIcon(":/icons/gams.png"));
    QCommandLineParser args;
    args.setApplicationDescription("GoldSrc Vulkan 3D geometry preview");
    args.addHelpOption();
    args.addPositionalArgument("map-or-bsp", "GoldSrc MAP or BSP v30 to open", "[map-or-bsp]");
    const QCommandLineOption smoke("smoke-capture", "Check that Vulkan renders geometry and save a PNG before exiting.", "png");
    const QCommandLineOption measure("measure", "Run the frame cadence benchmark after a smoke capture and save its result.");
    args.addOption(smoke);
    args.addOption(measure);
    args.process(app);
    const auto capture = args.value(smoke);
    QVulkanInstance instance;
    if (!instance.create()) {
        if (capture.isEmpty())
            QMessageBox::critical(nullptr, "无法启动 Vulkan", QString("无法创建 Vulkan 实例（VkResult %1）。").arg(int(instance.errorCode())));
        return 2;
    }
    PreviewWindow window(instance, capture, args.isSet(measure) && !capture.isEmpty());
    window.show();
    window.load(args.positionalArguments().value(0));
    return app.exec();
}
