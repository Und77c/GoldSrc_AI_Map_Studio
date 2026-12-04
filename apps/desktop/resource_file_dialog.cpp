#include "resource_file_dialog.h"
#include "model_browser.h"
#include "sprite_browser.h"
#include "ui_language.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QLabel>
#include <QScreen>
#include <QStackedWidget>
#include <QtConcurrentRun>
#include <variant>

namespace gams {
namespace {
using Preview = std::variant<mdl::Model, spr::Sprite, Error>;

Preview loadPreview(const QString& path) {
    if (path.endsWith(".mdl", Qt::CaseInsensitive)) {
        const auto model = mdl::open(path);
        if (model) return model.value();
        return model.error();
    }
    const auto sprite = spr::open(path);
    if (sprite) return sprite.value();
    return sprite.error();
}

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
            if (auto* model = std::get_if<mdl::Model>(&result))
                setCurrentIndex(addWidget(createModelFilePreview(std::move(*model), this)));
            else if (auto* sprite = std::get_if<spr::Sprite>(&result))
                setCurrentIndex(addWidget(createSpriteFilePreview(std::move(*sprite), this)));
            else
                message->setText(uiText("无法预览 %1").arg(QFileInfo(completed).fileName()) + "\n" +
                                 std::get<Error>(result).message);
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
    QFutureWatcher<Preview> job;

    void showPrompt() { message->setText(uiText("单击文件查看预览。")); }
    void startPending() {
        // Keep one read in flight. After it finishes, only the latest selection matters.
        if (!loading.isEmpty() || selected.isEmpty()) return;
        loading = selected;
        job.setFuture(QtConcurrent::run(loadPreview, loading));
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
