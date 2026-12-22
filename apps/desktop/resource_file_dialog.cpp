#include "resource_file_dialog.h"
#include "model_browser.h"
#include "sprite_browser.h"
#include "ui_language.h"
#include "visual_preview.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QLabel>
#include <QScreen>
#include <QStackedWidget>
#include <QtConcurrentRun>
#include <QVBoxLayout>
#include <QtEndian>

namespace gams {
VisualPreview loadVisualPreview(const QString& path) {
    // The selected reader checks the signature and all bounds again on its own snapshot.
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error{"preview.open", uiText("无法打开文件：%1").arg(file.errorString()), path};
    const auto header = file.read(8);
    const auto size = file.size();
    file.close();
    if (header.startsWith("IDST")) {
        if (size > 64 * 1024 * 1024)
            return Error{"preview.size", uiText("MDL 文件超过 64 MiB 上限。"), path};
        if (size < 244)
            return Error{"preview.header", uiText("检测到 MDL 模型，但文件头已截断，需要至少 244 字节。"), path};
        if (header.size() != 8 || qFromLittleEndian<qint32>(header.constData() + 4) != 10)
            return Error{"preview.version", uiText("检测到 IDST 文件头，仅支持 GoldSrc MDL v10 模型。"), path};
        const auto model = mdl::open(path);
        if (model) return model.value();
        auto error = model.error();
        error.message = uiText("MDL 模型校验失败：%1").arg(error.message);
        return error;
    }
    if (!header.startsWith("IDSP") && path.endsWith(".mdl", Qt::CaseInsensitive))
        return Error{"preview.header", uiText("无法识别模型文件头，预期 IDST 或 IDSP。"), path};
    const auto sprite = spr::openForPreview(path);
    if (sprite) return sprite.value();
    return sprite.error();
}

QString visualPreviewWarning(const VisualPreview& preview, const QString& path) {
    if (std::holds_alternative<mdl::Model>(preview) && path.endsWith(".spr", Qt::CaseInsensitive))
        return uiText("扩展名为 .spr，实际是 MDL 模型。当前按模型预览，原文件未改动。");
    QStringList notices;
    if (auto* sprite = std::get_if<spr::Sprite>(&preview)) {
        if (path.endsWith(".mdl", Qt::CaseInsensitive))
            notices << uiText("扩展名为 .mdl，实际是 SPR 精灵。当前按精灵预览。");
        if (sprite->trailingBytes)
            notices << uiText("最后一帧之后还有 %1 字节。预览已忽略这些数据，严格检查仍会报错。")
                           .arg(sprite->trailingBytes);
    }
    return notices.join('\n');
}

namespace {
class PreviewPane final : public QStackedWidget {
  public:
    explicit PreviewPane(QWidget* parent) : QStackedWidget(parent), message(new QLabel) {
        setMinimumWidth(220);
        message->setObjectName("resourcePreviewMessage");
        message->setAlignment(Qt::AlignCenter);
        message->setWordWrap(true);
        message->setTextFormat(Qt::PlainText);
        addWidget(message);
        showPrompt();
        connect(&job, &QFutureWatcherBase::finished, this, [this] {
            const auto completed = loading;
            loading.clear();
            if (completed != selected) {
                startPending();
                return;
            }
            auto result = job.result();
            if (auto* error = std::get_if<Error>(&result)) {
                message->setText(uiText("无法预览 %1").arg(QFileInfo(completed).fileName()) + "\n" + error->message);
                return;
            }
            const auto notice = visualPreviewWarning(result, completed);
            auto* pane = new QWidget(this);
            auto* layout = new QVBoxLayout(pane);
            layout->setContentsMargins(0, 0, 0, 0);
            if (auto* model = std::get_if<mdl::Model>(&result))
                layout->addWidget(createModelFilePreview(std::move(*model), pane), 1);
            else
                layout->addWidget(createSpriteFilePreview(std::move(std::get<spr::Sprite>(result)), pane), 1);
            if (!notice.isEmpty()) {
                auto* warning = new QLabel(notice, pane);
                warning->setObjectName("resourcePreviewWarning");
                warning->setTextFormat(Qt::PlainText);
                warning->setWordWrap(true);
                layout->addWidget(warning);
            }
            setCurrentIndex(addWidget(pane));
        });
    }

    void select(const QString& path) {
        const QFileInfo info(path);
        const auto ext = info.suffix().toLower();
        const auto next = (ext == "mdl" || ext == "spr") && info.isFile() ? info.absoluteFilePath() : QString{};
        if (selected == next) return;
        selected = next;
        if (currentWidget() != message) delete currentWidget();
        if (selected.isEmpty()) {
            showPrompt();
            return;
        }
        message->setText(uiText("正在载入预览…"));
        startPending();
    }

  private:
    QLabel* message;
    QString selected, loading;
    QFutureWatcher<VisualPreview> job;

    void showPrompt() { message->setText(uiText("单击文件查看预览。")); }
    void startPending() {
        // Keep one read in flight. After it finishes, only the latest selection matters.
        if (!loading.isEmpty() || selected.isEmpty()) return;
        loading = selected;
        job.setFuture(QtConcurrent::run(loadVisualPreview, loading));
    }
};
} // namespace

QString chooseVisualResource(QWidget* parent, const QString& start, const QString& filter) {
    QFileDialog dialog(parent);
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setWindowTitle(uiText("浏览…"));
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setNameFilter(filter);
    dialog.setLabelText(QFileDialog::LookIn, uiText("目录"));
    dialog.setLabelText(QFileDialog::FileName, uiText("文件名"));
    dialog.setLabelText(QFileDialog::FileType, uiText("文件类型"));
    dialog.setLabelText(QFileDialog::Accept, uiText("打开"));
    dialog.setLabelText(QFileDialog::Reject, uiText("取消"));
    const QFileInfo initial(start);
    if (initial.isFile()) {
        dialog.setDirectory(initial.absolutePath());
        dialog.selectFile(initial.fileName());
    } else if (!start.isEmpty()) {
        dialog.setDirectory(start);
    }

    auto* grid = qobject_cast<QGridLayout*>(dialog.layout());
    auto* preview = new PreviewPane(&dialog);
    const int column = grid->columnCount();
    grid->addWidget(preview, 0, column, grid->rowCount(), 1);
    grid->setColumnStretch(column, 1);
    QObject::connect(&dialog, &QFileDialog::currentChanged, preview, &PreviewPane::select);
    QObject::connect(&dialog, &QFileDialog::directoryEntered, preview, [preview] { preview->select({}); });
    if (initial.isFile()) preview->select(start);
    dialog.resize(QSize(940, 500).boundedTo(parent->screen()->availableGeometry().size() - QSize(24, 64)));
    return dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString{};
}
} // namespace gams
