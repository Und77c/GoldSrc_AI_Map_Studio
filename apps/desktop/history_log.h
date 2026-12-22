#pragma once
#include "services/qa/qa.h"
#include <QPlainTextEdit>
#include <QTextBlock>

namespace gams::historyLog {
void clear(QPlainTextEdit& console);
void appendLive(QPlainTextEdit& console, const QString& batch, const QString& path, bool dropped);
void finishLive(QPlainTextEdit& console);
void load(QPlainTextEdit& console, const QString& path);
QTextBlock locate(QPlainTextEdit& console, int line);
Result<bool> save(const QPlainTextEdit& console, const QString& path);
} // namespace gams::historyLog
