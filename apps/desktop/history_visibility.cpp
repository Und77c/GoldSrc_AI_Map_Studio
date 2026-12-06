#include "core/bsp_core/visibility.h"
#include "window.h"
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonDocument>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
struct Sample {
    int eyeLeaf = -1;
    std::optional<int> leaves, faces, targetLeaf;
    std::optional<bool> targetVisible;
    QString issue;
};

std::optional<QVector3D> coordinates(const QString& text) {
    const auto fields = text.simplified().split(' ');
    if (fields.size() != 3)
        return {};
    QVector3D point;
    for (int i = 0; i < 3; ++i) {
        bool ok;
        point[i] = fields[i].toFloat(&ok);
        if (!ok || !std::isfinite(point[i]))
            return {};
    }
    return point;
}

template<class T>
Result<T> loadArchivedBsp(const QString& directory, Result<T> (*load)(const QByteArray&)) {
    const QDir dir(directory);
    QFile manifest(dir.filePath("manifest.json"));
    if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 4 * 1024 * 1024) {
        return Error{"history.manifest", uiText("无法读取构建清单"), directory};
    }
    const auto info = QJsonDocument::fromJson(manifest.readAll()).object();
    const auto expected = info["artifacts"].toObject()["level.bsp"].toString();
    if (expected.isEmpty()) {
        return Error{"history.artifact", uiText("清单未记录 BSP 产物"), directory};
    }
    const auto bytes = readBspBytes(dir.filePath("level.bsp"));
    if (!bytes)
        return bytes.error();
    auto parsed = load(bytes.value());
    if (!parsed)
        return parsed.error();
    if (parsed.value().sha256 != expected)
        return Error{"history.hash", uiText("BSP 与清单的 SHA-256 不一致"), directory};
    return parsed;
}

Sample sampleBuild(const QString& directory, QVector3D eye, std::optional<QVector3D> target) {
    Sample result;
    const auto parsed = loadArchivedBsp(directory, BspWorld::loadVisibility);
    if (!parsed) {
        result.issue = parsed.error().message;
        return result;
    }
    const auto& world = parsed.value();
    result.eyeLeaf = world.leafAt(eye);
    const auto pvs = world.visibility(result.eyeLeaf);
    if (!pvs.unavailable.isEmpty()) {
        result.issue = uiText(pvs.unavailable.toUtf8().constData());
        return result;
    }
    result.leaves = pvs.visibleLeaves;
    result.faces = int(pvs.faces.count(true));
    if (target) {
        const int leaf = world.leafAt(*target);
        if (world.isWorldLeaf(leaf)) {
            result.targetLeaf = leaf;
            result.targetVisible = pvs.leaves.testBit(leaf - 1);
        } else {
            result.issue = uiText("目标点位于实心或非世界叶区");
        }
    }
    return result;
}
std::array<QString, 2> orderedPaths(const QListWidget& history, QList<QListWidgetItem*> selected) {
    const auto firstStart = selected[0]->data(Qt::UserRole + 1).toDateTime();
    const auto secondStart = selected[1]->data(Qt::UserRole + 1).toDateTime();
    const bool dated = firstStart.isValid() && secondStart.isValid() && firstStart != secondStart;
    if (dated ? firstStart > secondStart : history.row(selected[0]) > history.row(selected[1]))
        selected.swapItemsAt(0, 1);
    return {selected[0]->data(Qt::UserRole).toString(), selected[1]->data(Qt::UserRole).toString()};
}
} // namespace

void Window::compareHistoryVisibility() {
    const auto selected = history.selectedItems();
    if (selected.size() != 2)
        return;
    const auto paths = orderedPaths(history, selected);

    QDialog dialog(this);
    dialog.setWindowTitle(uiText("同视点比较 BSP"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    auto* eye = new QLineEdit;
    auto* target = new QLineEdit;
    eye->setObjectName("visibilityEye");
    target->setObjectName("visibilityTarget");
    eye->setPlaceholderText("X Y Z");
    target->setPlaceholderText("X Y Z");
    form->addRow(uiText("观察点坐标"), eye);
    form->addRow(uiText("目标点坐标（可选）"), target);
    layout->addLayout(form);

    auto* table = new QTableWidget(6, 3);
    table->setObjectName("visibilityComparison");
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setVerticalHeaderLabels({uiText("观察点叶区"), uiText("潜在可见叶区数"), uiText("候选世界面数"),
                                    uiText("目标点叶区"), uiText("目标在 PVS 内"), uiText("说明")});
    QStringList headers;
    for (int i = 0; i < 2; ++i) {
        const auto name = QDir(historyRoot).relativeFilePath(paths[i]);
        headers << QString("%1 · %2").arg(i == 0 ? "A" : "B", name);
    }
    headers << uiText("差值（B − A）");
    table->setHorizontalHeaderLabels(headers);
    for (int i = 0; i < 2; ++i)
        table->horizontalHeaderItem(i)->setToolTip(headers[i]);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(table);
    auto* hint = new QLabel;
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* compare = buttons->addButton(uiText("比较"), QDialogButtonBox::ActionRole);
    compare->setObjectName("runVisibilityComparison");
    compare->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    using Results = std::array<Sample, 2>;
    QFutureWatcher<Results> comparisonJob;
    auto changed = [&] {
        table->clearContents();
        const bool valid = coordinates(eye->text()).has_value() &&
                           (target->text().trimmed().isEmpty() || coordinates(target->text()).has_value());
        compare->setEnabled(valid);
        hint->setText(valid ? uiText("按 BSP 的潜在可见集统计，世界面去重计数。")
                            : uiText("用空格分隔 X Y Z 三个坐标。"));
    };
    connect(eye, &QLineEdit::textChanged, &dialog, changed);
    connect(target, &QLineEdit::textChanged, &dialog, changed);
    changed();
    connect(compare, &QPushButton::clicked, &dialog, [&] {
        const auto origin = coordinates(eye->text());
        if (!origin)
            return;
        const auto destination = coordinates(target->text());
        compare->setEnabled(false);
        eye->setEnabled(false);
        target->setEnabled(false);
        table->clearContents();
        hint->setText(uiText("正在读取两版 BSP…"));
        comparisonJob.setFuture(QtConcurrent::run([paths, origin, destination]() -> Results {
            return {sampleBuild(paths[0], *origin, destination), sampleBuild(paths[1], *origin, destination)};
        }));
    });
    connect(&comparisonJob, &QFutureWatcher<Results>::finished, &dialog, [&] {
        const auto samples = comparisonJob.result();
        eye->setEnabled(true);
        target->setEnabled(true);
        changed();
        auto put = [&](int row, int col, const QString& text) {
            auto* cell = new QTableWidgetItem(text);
            cell->setToolTip(text);
            table->setItem(row, col, cell);
        };
        const auto number = [](std::optional<int> n) { return n ? QString::number(*n) : QStringLiteral("—"); };
        for (int i = 0; i < 2; ++i) {
            const auto& s = samples[i];
            put(0, i, s.eyeLeaf >= 0 ? QString::number(s.eyeLeaf) : QStringLiteral("—"));
            put(1, i, number(s.leaves));
            put(2, i, number(s.faces));
            put(3, i, number(s.targetLeaf));
            put(4, i, s.targetVisible ? (*s.targetVisible ? uiText("是") : uiText("否")) : QStringLiteral("—"));
            put(5, i, s.issue.isEmpty() ? QStringLiteral("—") : uiText("无法判断：%1").arg(s.issue));
        }
        auto delta = [&](int row, std::optional<int> a, std::optional<int> b) {
            if (!a || !b) {
                put(row, 2, QStringLiteral("—"));
                return;
            }
            const int d = *b - *a;
            put(row, 2, d > 0 ? "+" + QString::number(d) : QString::number(d));
        };
        delta(1, samples[0].leaves, samples[1].leaves);
        delta(2, samples[0].faces, samples[1].faces);
        table->resizeRowsToContents();
    });
    dialog.resize(760, 380);
    dialog.exec();
}

void Window::compareHistoryTextures() {
    const auto selected = history.selectedItems();
    if (selected.size() != 2)
        return;
    const auto paths = orderedPaths(history, selected);
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("按纹理比较世界面"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = new QLabel(uiText("正在读取两版 BSP…"));
    summary->setObjectName("textureComparisonSummary");
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* table = new QTableWidget(0, 4);
    table->setObjectName("worldTextureComparison");
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setHorizontalHeaderLabels({uiText("纹理名"), "A · " + QDir(historyRoot).relativeFilePath(paths[0]),
                                       "B · " + QDir(historyRoot).relativeFilePath(paths[1]), uiText("差值（B − A）")});
    for (int col : {1, 2})
        table->horizontalHeaderItem(col)->setToolTip(table->horizontalHeaderItem(col)->text());
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->hide();
    layout->addWidget(table);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    using Counts = Result<QMap<QString, int>>;
    using Pair = std::array<Counts, 2>;
    QFutureWatcher<Pair> job;
    connect(&job, &QFutureWatcher<Pair>::finished, &dialog, [&] {
        const auto pair = job.result();
        QStringList errors;
        for (int i : {0, 1}) {
            if (!pair[i])
                errors << table->horizontalHeaderItem(i + 1)->text() + " · " +
                              uiText("无法判断：%1").arg(pair[i].error().message);
        }
        if (!errors.isEmpty()) {
            summary->setText(errors.join('\n'));
            return;
        }
        struct Row {
            QString texture;
            int before{}, after{};
            int delta() const { return after - before; }
        };
        const auto& before = pair[0].value();
        const auto& after = pair[1].value();
        QMap<QString, int> names = before;
        names.insert(after);
        QList<Row> changed;
        int totalA = 0, totalB = 0;
        for (auto it = names.cbegin(); it != names.cend(); ++it) {
            const Row row{it.key(), before.value(it.key()), after.value(it.key())};
            totalA += row.before;
            totalB += row.after;
            if (row.delta())
                changed << row;
        }
        std::sort(changed.begin(), changed.end(), [](const Row& x, const Row& y) {
            return x.delta() != y.delta() ? x.delta() > y.delta() : x.texture < y.texture;
        });
        const auto signedCount = [](int n) { return (n > 0 ? "+" : "") + QString::number(n); };
        auto line = uiText("世界面总数：A %1，B %2，差值 %3。").arg(totalA).arg(totalB).arg(signedCount(totalB - totalA));
        if (changed.isEmpty())
            line += " " + uiText("各纹理的世界面数均未变化。");
        summary->setText(line);
        table->setRowCount(changed.size());
        for (int i = 0; i < changed.size(); ++i) {
            const auto& row = changed.at(i);
            const QStringList cells{row.texture.isEmpty() ? uiText("（纹理名缺失）") : row.texture,
                                    QString::number(row.before), QString::number(row.after), signedCount(row.delta())};
            for (int col = 0; col < cells.size(); ++col)
                table->setItem(i, col, new QTableWidgetItem(cells.at(col)));
        }
    });
    job.setFuture(QtConcurrent::run([paths] {
        const auto counts = [](const QString& path) -> Counts {
            const auto bsp = loadArchivedBsp(path, inspectBsp);
            if (!bsp)
                return bsp.error();
            return bsp.value().worldFacesByTexture();
        };
        return Pair{counts(paths[0]), counts(paths[1])};
    }));
    dialog.resize(780, 420);
    dialog.exec();
}
} // namespace gams
