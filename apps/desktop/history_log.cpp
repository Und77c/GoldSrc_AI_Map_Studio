#include "history_log.h"
#include "ui_language.h"
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSaveFile>
#include <memory>

namespace gams::historyLog {
namespace {
constexpr qint64 chunkSize = 256 * 1024;
constexpr int maxRows = 8192;
constexpr int maxChars = 2 * 1024 * 1024;

// Both output widgets share the same document. Track the visible excerpt
// separately from messages appended after it, even across line jumps.
struct Archive {
    QString path, messages;
    qint64 size = 0;
    QDateTime modified;
    int end = 0;
    bool live = false, partial = false;
    QMap<int, qint64> offsets{{1, 0}};

    void stamp() {
        const QFileInfo info(path);
        size = info.size();
        modified = info.lastModified();
    }
    bool matches(const QFile& input) const {
        return live || (input.size() == size && QFileInfo(input).lastModified() == modified);
    }
    QString additions(QTextDocument& doc) const {
        if (doc.characterCount() - 1 <= end) return messages;
        QTextCursor tail(&doc);
        tail.setPosition(end);
        tail.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        return messages + tail.selectedText().replace(QChar(0x2029), '\n');
    }
};
using Source = std::shared_ptr<Archive>;
constexpr auto sourceKey = "gamsLogArchive";
Source source(const QPlainTextEdit& console) {
    return console.document()->property(sourceKey).value<Source>();
}
void attach(QPlainTextEdit& console, const Source& state) {
    state->end = console.document()->characterCount() - 1;
    console.document()->setProperty(sourceKey, QVariant::fromValue(state));
}
bool seekLine(QFile& input, int line, Archive& state) {
    if (line < 1) return false;
    auto checkpoint = state.offsets.upperBound(line);
    --checkpoint;
    int remaining = line - checkpoint.key();
    if (!input.seek(checkpoint.value())) return false;
    while (remaining > 0) {
        const auto chunk = input.read(chunkSize);
        if (chunk.isEmpty()) return false;
        const auto breaks = chunk.count('\n');
        const qint64 start = input.pos() - chunk.size();
        if (breaks < remaining) {
            remaining -= int(breaks);
            if (breaks && state.offsets.size() < 8192)
                state.offsets.insert(line - remaining, start + chunk.lastIndexOf('\n') + 1);
            continue;
        }
        qsizetype at = 0;
        for (int n = 0; n < remaining; ++n) at = chunk.indexOf('\n', at) + 1;
        if (!input.seek(start + at)) return false;
        if (state.offsets.size() < 8192) state.offsets.insert(line, input.pos());
        break;
    }
    return true;
}
} // namespace

void clear(QPlainTextEdit& console) {
    console.document()->setProperty(sourceKey, {});
    console.setToolTip({});
    console.setMaximumBlockCount(0);
    console.clear();
}

void appendLive(QPlainTextEdit& console, const QString& batch, const QString& path, bool dropped) {
    auto state = source(console);
    if (!state && !path.isEmpty()) {
        state = std::make_shared<Archive>();
        state->path = path;
        state->live = true;
        if (!console.document()->isEmpty()) state->messages = '\n' + console.toPlainText();
    } else if (state) {
        state->messages = state->additions(*console.document());
    }
    console.setMaximumBlockCount(maxRows);
    const bool overflow = dropped || console.blockCount() + batch.count('\n') + 1 > maxRows ||
        console.document()->characterCount() + batch.size() > maxChars;
    if (dropped || console.document()->characterCount() + batch.size() > maxChars)
        console.setPlainText(batch.right(maxChars));
    else
        console.appendPlainText(batch);
    if (state && overflow && !state->partial) {
        state->partial = true;
        console.setToolTip(uiText("仅显示最近的编译消息，导出可保存完整日志。"));
    }
    if (state) attach(console, state);
}

void finishLive(QPlainTextEdit& console) {
    console.setMaximumBlockCount(0);
    if (const auto state = source(console); state && state->live) {
        if (!state->partial) {
            console.document()->setProperty(sourceKey, {});
            return;
        }
        state->live = false;
        state->stamp();
    }
}

void load(QPlainTextEdit& console, const QString& path) {
    clear(console);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (file.exists()) console.setPlainText(file.errorString());
        return;
    }
    auto state = std::make_shared<Archive>();
    state->path = path;
    state->stamp();
    constexpr qint64 limit = 2 * 1024 * 1024;
    const bool partial = state->size > limit;
    state->partial = partial;
    if (partial && !file.seek(state->size - limit)) {
        console.setPlainText(file.errorString());
        return;
    }
    auto bytes = file.read(limit);
    if (file.error() != QFile::NoError || !state->matches(file)) {
        console.setPlainText(uiText("日志已变更或读取失败，请重新打开。"));
        return;
    }
    if (partial) {
        while (!bytes.isEmpty() && (uchar(bytes.front()) & 0xc0) == 0x80) bytes.remove(0, 1);
        console.setPlainText(uiText("仅显示文件末尾 2 MiB。\n") + QString::fromUtf8(bytes));
    } else {
        console.setPlainText(QString::fromUtf8(bytes));
    }
    attach(console, state);
}

QTextBlock locate(QPlainTextEdit& console, int line) {
    const auto state = source(console);
    if (!state) return console.document()->findBlockByNumber(line - 1);
    QFile file(state->path);
    if (!file.open(QIODevice::ReadOnly) || !state->matches(file)) return {};
    if (!state->partial) return console.document()->findBlockByNumber(line - 1);
    if (!seekLine(file, line, *state)) return {};
    const auto bytes = file.read(chunkSize);
    if (bytes.isEmpty() || file.error() != QFile::NoError || !state->matches(file)) return {};
    state->messages = state->additions(*console.document());
    console.setPlainText(uiText("从第 %1 行开始显示日志片段。").arg(line) + '\n' + QString::fromUtf8(bytes));
    attach(console, state);
    return console.document()->findBlockByNumber(1);
}

Result<bool> save(const QPlainTextEdit& console, const QString& path) {
    const auto state = source(console);
    if (!state) return writeFile(path, console.toPlainText().toUtf8());
    QFile input(state->path);
    if (!input.open(QIODevice::ReadOnly)) return Error{"file.read", input.errorString(), state->path};
    const Error changed{"file.read", uiText("日志已变更或读取失败，请重新打开。"), state->path};
    if (!state->matches(input)) return changed;
    auto extra = state->additions(*console.document()).toUtf8();
    if (QFileInfo(state->path) == QFileInfo(path)) {
        if (extra.isEmpty() && !state->live) return true;
        return Error{"file.write", uiText("请选择其他文件，保留原始编译日志。"), path};
    }
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly)) return Error{"file.write", output.errorString(), path};
    qint64 left = input.size();
    bool newline = false;
    while (left > 0) {
        const auto bytes = input.read(std::min(left, chunkSize));
        if (bytes.isEmpty() || input.error() != QFile::NoError) return changed;
        if (output.write(bytes) != bytes.size()) return Error{"file.write", output.errorString(), path};
        left -= bytes.size();
        newline = bytes.endsWith('\n');
    }
    if (!state->matches(input)) return changed;
    if (newline && extra.startsWith('\n')) extra.remove(0, 1);
    if ((!extra.isEmpty() && output.write(extra) != extra.size()) || !output.commit())
        return Error{"file.write", output.errorString(), path};
    return true;
}
} // namespace gams::historyLog
