#include "sky_browser.h"
#include "core/assets/index.h"
#include "core/assets/sky_face.h"
#include "ui_language.h"
#include "user_preferences.h"
#include <QCryptographicHash>
#include <QFileDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QtConcurrentRun>

namespace gams {
namespace {
// Keep the texture edges visible. File names appear on hover and on failed faces.
class SkyTile final : public QLabel {
  public:
    SkyTile(QWidget* parent, int index)
        : QLabel(parent), letter(QString(assets::skySides[index]).left(1).toUpper()) {
        setObjectName(QString("skyFace_") + assets::skySides[index]);
        setTextFormat(Qt::PlainText);
        setAttribute(Qt::WA_Hover);
    }

  private:
    const QString letter;

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const auto image = pixmap();
        const bool empty = image.isNull() && text().isEmpty();
        const auto bg = palette().color(QPalette::Button);
        p.fillRect(rect(), bg);
        p.setPen(palette().color(QPalette::ButtonText));
        if (empty) {
            p.drawText(rect(), Qt::AlignCenter, letter);
        } else {
            if (!image.isNull()) {
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                const QRect area(QPoint(), image.size().scaled(size(), Qt::KeepAspectRatio));
                p.drawPixmap(area.translated(rect().center() - area.center()), image);
            } else {
                p.drawText(rect().adjusted(3, 0, -3, 0), Qt::AlignCenter | Qt::TextWordWrap, text());
            }
            const int h = fontMetrics().height() + 4;
            const QRect badge(4, 4, h, h);
            p.setPen(Qt::white);
            p.fillRect(badge, QColor(0, 0, 0, 140));
            p.drawText(badge, Qt::AlignCenter, letter);
            if (underMouse() || image.isNull()) {
                const QRect caption(0, height() - h, width(), h);
                p.fillRect(caption, QColor(0, 0, 0, 165));
                p.drawText(caption, Qt::AlignCenter,
                           fontMetrics().elidedText(toolTip(), Qt::ElideLeft, width() - 6));
            }
        }
        if (underMouse()) {
            p.setPen(palette().color(QPalette::Highlight));
            p.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }
};

class SkyCross final : public QWidget {
  public:
    SkyCross() {
        setMinimumSize(4 * 96 + 3, 3 * 96 + 2);
        reset.setObjectName("resetSky");
        reset.setAutoDefault(false);
        const std::array directions{uiText("右面"), uiText("左面"), uiText("后面"),
                                    uiText("前面"), uiText("顶面"), uiText("底面")};
        for (int i = 0; i < int(images.size()); ++i) {
            images[i] = new SkyTile(this, i);
            images[i]->setAccessibleName(directions[i]);
        }
    }

    QPushButton reset{uiText("重置"), this};
    std::array<SkyTile*, assets::skySides.size()> images;

    void showFace(int index, const QImage& image) {
        auto pixmap = QPixmap::fromImage(image);
        // In the viewport, the right (+X) face meets the bottom of U and the top of D.
        // Turn the +Y edge of both poles to the left, toward B.
        if (index == 4 || index == 5)
            pixmap = pixmap.transformed(QTransform().rotate(index == 4 ? -90 : 90));
        images[index]->setPixmap(pixmap);
    }

  private:
    void resizeEvent(QResizeEvent*) override {
        // Column and row in rt, lf, bk, ft, up, dn order. Keep one pixel between adjacent faces.
        static constexpr std::array cells{QPoint(2, 1), QPoint(0, 1), QPoint(1, 1),
                                          QPoint(3, 1), QPoint(2, 0), QPoint(2, 2)};
        const int step = qMin((width() + 1) / 4, (height() + 1) / 3);
        const QPoint origin((width() + 1 - 4 * step) / 2, (height() + 1 - 3 * step) / 2);
        for (int i = 0; i < int(images.size()); ++i)
            images[i]->setGeometry(QRect(origin + cells[i] * step, QSize(step - 1, step - 1)));
        reset.resize(reset.sizeHint().boundedTo(QSize(step - 1, step - 1)));
        reset.move(origin + QPoint((3 * step - reset.width()) / 2, (step - reset.height()) / 2));
    }
};

class SkyBrowser final : public QWidget {
  public:
    SkyBrowser(QWidget* parent, QStringList roots, const SkyChoice& current, QDialog* picker = nullptr)
        : QWidget(parent), roots(std::move(roots)), folder(current.directory) {
        setObjectName("skyBrowser");
        auto* layout = new QGridLayout(this);
        auto* sidebar = new QVBoxLayout;
        search.setPlaceholderText(uiText("搜索天空盒"));
        search.setClearButtonEnabled(true);
        search.setObjectName("skyFilter");
        list.setObjectName("skyNames");
        list.setMinimumWidth(158);
        sidebar->addWidget(&search);
        sidebar->addWidget(&list);
        auto* refresh = new QPushButton(uiText("刷新列表"));
        refresh->setObjectName("refreshSkies");
        refresh->setAutoDefault(false);
        sidebar->addWidget(refresh);
        layout->addLayout(sidebar, 0, 0, 3, 1);
        status.setObjectName("skyStatus");
        status.setTextFormat(Qt::PlainText);
        status.setWordWrap(true);
        auto font = status.font();
        font.setBold(true);
        status.setFont(font);
        layout->addWidget(&status, 0, 1);
        layout->addWidget(&cross, 1, 1);
        layout->setColumnStretch(0, 1);
        layout->setColumnStretch(1, 3);
        layout->setRowStretch(1, 1);
        directory.setObjectName("resourcePathSky");
        directory.setPlaceholderText(picker || this->roots.value(0).isEmpty() ? QString("gfx/env") :
            QDir::toNativeSeparators(QDir(this->roots.first()).filePath("gfx/env")));
        auto* paths = new QHBoxLayout;
        paths->addWidget(&directory, 1);
        const auto button = [&](const QString& text, const char* id) {
            auto* b = new QPushButton(text);
            b->setObjectName(id);
            b->setAutoDefault(false);
            paths->addWidget(b);
            return b;
        };
        auto* chooseFolder = button(uiText("选择目录…"), "browseSkyDirectory");
        auto* chooseFile = button(uiText("文件…"), "browseSkyFile");
        auto* defaults = button(uiText("游戏目录"), "skyGameRoots");
        layout->addLayout(paths, 2, 1);
        directory.setToolTip(uiText("输入文件夹或任一面 TGA 的路径，按回车。"));
        chooseFile->setToolTip(uiText("选择任一面 TGA，自动查找同目录的其余五面。"));
        connect(chooseFolder, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getExistingDirectory(this, uiText("选择目录…"), directory.text());
            if (!path.isEmpty()) openPath(path);
        });
        connect(chooseFile, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getOpenFileName(this, uiText("天空盒浏览器"), directory.text(), "TGA (*.tga)");
            if (!path.isEmpty()) openPath(path);
        });
        connect(defaults, &QPushButton::clicked, this, [this] { changeFolder({}, selected()); });
        connect(&directory, &QLineEdit::textEdited, this, [this] {
            ++generation;
            editing = true;
            if (use) use->setEnabled(false);
            status.setText(uiText("输入文件夹或任一面 TGA 的路径，按回车。"));
        });
        connect(&directory, &QLineEdit::returnPressed, this, [this] { openPath(directory.text()); });
        if (picker) {
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            use = buttons->button(QDialogButtonBox::Ok);
            use->setText(uiText("使用此天空盒"));
            use->setAutoDefault(false);
            buttons->button(QDialogButtonBox::Cancel)->setAutoDefault(false);
            use->setObjectName("useSkybox");
            buttons->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
            layout->addWidget(buttons, 3, 0, 1, 2);
            connect(buttons, &QDialogButtonBox::rejected, picker, &QDialog::reject);
            connect(buttons, &QDialogButtonBox::accepted, this, [this] { request(true); });
            connect(&list, &QListWidget::itemDoubleClicked, this, [this] {
                if (use->isEnabled()) request(true);
            });
        }
        connect(&list, &QListWidget::currentTextChanged, this, [this] { request(false); });
        connect(&search, &QLineEdit::textChanged, this, [this] { filter(selected()); });
        connect(refresh, &QPushButton::clicked, this, [this] {
            if (editing) openPath(directory.text());
            else reload(selected());
        });
        connect(&job, &QFutureWatcherBase::finished, this, [this, picker] {
            busy = false;
            if (loading != generation) {
                start();
                return;
            }
            const auto result = job.result();
            if (!result) {
                status.setText(uiText("天空盒名称无效"));
                return;
            }
            const auto& sky = result.value();
            if (picker && confirm && sky.complete()) {
                picker->accept();
                return;
            }
            for (int i = 0; i < sky.paths.size(); ++i) {
                const auto& path = sky.paths[i];
                if (path.isEmpty())
                    cross.images[i]->setText(uiText("缺失"));
                else {
                    if (directory.text().isEmpty())
                        directory.setText(QDir::toNativeSeparators(QFileInfo(path).absolutePath()));
                    if (sky.previews[i].isNull())
                        cross.images[i]->setText(uiText("损坏或不支持"));
                    else
                        cross.showFace(i, sky.previews[i]);
                }
            }
            const int count = int(sky.paths.size() - sky.missing.size() - sky.invalid.size());
            status.setText(selected() + "    ·    " + uiText("%1/6 面可用").arg(count));
            directory.setCursorPosition(directory.text().size());
            if (use) use->setEnabled(sky.complete());
        });
        if (picker) reload(current.name);
        connect(&cross.reset, &QPushButton::clicked, this, [this, current] {
            changeFolder(current.directory, current.name);
        });
    }

    SkyChoice choice() const { return {selected(), folder}; }
    QString selected() const { return list.currentItem() ? list.currentItem()->text() : QString{}; }

  private:
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        if (!generation) reload({});
    }

    QStringList roots;
    QString folder;
    QLineEdit search, directory;
    QListWidget list;
    QLabel status;
    QPushButton* use{};
    SkyCross cross;
    QFutureWatcher<Result<assets::SkyBox>> job;
    int generation = 0, loading = 0;
    bool busy = false, confirm = false, editing = false;

    void changeFolder(const QString& path, const QString& preferred) {
        const QSignalBlocker block(search);
        search.clear();
        folder = path;
        reload(preferred);
    }

    void openPath(const QString& path) {
        const auto input = QDir::fromNativeSeparators(path.trimmed());
        if (input.isEmpty()) return changeFolder({}, selected());
        const QFileInfo info(input);
        if (info.isDir()) return changeFolder(info.canonicalFilePath(), {});
        const auto name = assets::skyNameFromFile(info.fileName());
        if (info.isFile() && !name.isEmpty()) return changeFolder(info.canonicalPath(), name);
        ++generation;
        editing = true;
        if (use) use->setEnabled(false);
        status.setText(uiText("请选择文件夹或以 rt、lf、bk、ft、up、dn 结尾的 TGA 文件。"));
    }

    void reload(const QString& preferred) {
        const QSignalBlocker block(list);
        list.clear();
        auto names = assets::skyNames(roots, folder);
        if (use && !preferred.isEmpty() && !names.contains(preferred, Qt::CaseInsensitive))
            names.prepend(preferred);
        list.addItems(names);
        filter(preferred);
    }

    void filter(const QString& preferred) {
        const QSignalBlocker block(list);
        QListWidgetItem* next = nullptr;
        for (int i = 0; i < list.count(); ++i) {
            auto* item = list.item(i);
            item->setHidden(!item->text().contains(search.text().trimmed(), Qt::CaseInsensitive));
            if (!item->isHidden() && (!next || item->text().compare(preferred, Qt::CaseInsensitive) == 0))
                next = item;
        }
        list.setCurrentItem(next);
        request(false);
    }

    void request(bool apply) {
        ++generation;
        confirm = apply;
        if (use) use->setEnabled(false);
        const auto name = selected();
        if (!apply) {
            editing = false;
            directory.setText(QDir::toNativeSeparators(folder));
            for (int i = 0; i < int(cross.images.size()); ++i) {
                cross.images[i]->clear();
                const auto file = name.isEmpty() ? QString{} : name + assets::skySides[i] + ".tga";
                cross.images[i]->setToolTip(file);
            }
        }
        if (name.isEmpty()) {
            status.setText(list.count() || !folder.isEmpty()
                               ? uiText("没有匹配的天空盒")
                               : uiText("未在资源目录的 gfx/env 下找到天空盒。"));
            return;
        }
        status.setText(uiText("正在检查六面贴图…"));
        start();
    }

    // Coalesce rapid changes. The worker owns its input even if the dialog is closed.
    void start() {
        if (busy || editing || selected().isEmpty())
            return;
        busy = true;
        loading = generation;
        job.setFuture(QtConcurrent::run(assets::inspectSky, selected(), roots, true, folder));
    }
};
} // namespace

QWidget* createSkyPreview(QWidget* parent, const QStringList& roots) {
    return new SkyBrowser(parent, roots, {});
}

SkyChoice chooseSkyBox(QWidget* parent, const QStringList& roots, const SkyChoice& current) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("天空盒浏览器"));
    dialog.setObjectName("skyBrowser");
    dialog.resize(820, 564);
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(0, 0, 0, 0);
    SkyBrowser browser(&dialog, roots, current, &dialog);
    layout.addWidget(&browser);
    return dialog.exec() == QDialog::Accepted ? browser.choice() : SkyChoice{};
}

static QString skyKey(const QString& mapPath) {
    const auto path = QDir::cleanPath(QFileInfo(mapPath).absoluteFilePath()).toCaseFolded();
    return "editor/customSkies/" + QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex();
}
QMap<QString, QString> skyDirectories(const QString& mapPath) {
    QMap<QString, QString> result;
    if (mapPath.isEmpty()) return result;
    auto prefs = userPreferences::store();
    prefs.beginGroup(skyKey(mapPath));
    for (const auto& name : prefs.childKeys())
        result.insert(name, prefs.value(name).toString());
    return result;
}
void inheritSkyDirectory(const MapDocument& map, const QString& source, const QString& target) {
    if (source.isEmpty() || target.isEmpty() || skyKey(source) == skyKey(target)) return;
    const auto name = assets::mapSkyName(map);
    if (!name.isEmpty())
        rememberSkyDirectory(target, {name, skyDirectories(source).value(name.toLower())});
}
void rememberSkyDirectory(const QString& mapPath, const SkyChoice& choice) {
    if (mapPath.isEmpty() || choice.name.isEmpty() || assets::skyNameFromFile(choice.name + "rt.tga") != choice.name)
        return;
    const auto key = skyKey(mapPath) + "/" + choice.name.toLower();
    auto prefs = userPreferences::store();
    if (choice.directory.isEmpty()) prefs.remove(key);
    else prefs.setValue(key, choice.directory);
}
} // namespace gams
