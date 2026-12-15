#include "diagnostics.h"
#include <QCoreApplication>
#include <QDir>
#include <QRegularExpression>
#include <QUuid>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <atomic>
#endif

namespace gams::diagnostics {
#ifdef Q_OS_WIN
namespace {
std::atomic<HANDLE> marker{INVALID_HANDLE_VALUE};
LPTOP_LEVEL_EXCEPTION_FILTER priorFilter{};

LONG WINAPI recordException(EXCEPTION_POINTERS* failure) {
    // Do not allocate, unwind, read process memory or contact the network here.
    HANDLE file = marker.load();
    if (file != INVALID_HANDLE_VALUE && failure && failure->ExceptionRecord) {
        DWORD written{};
        const DWORD code = failure->ExceptionRecord->ExceptionCode;
        WriteFile(file, &code, sizeof(code), &written, nullptr);
    }
    return priorFilter ? priorFilter(failure) : EXCEPTION_CONTINUE_SEARCH;
}

QJsonObject consume(const QString& path) {
    // A running instance has an exclusive handle. Opening and claiming are atomic.
    HANDLE f = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | DELETE, 0, nullptr,
                           OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (f == INVALID_HANDLE_VALUE) return {};
    char bytes[80]{};
    DWORD n{};
    const bool ok = ReadFile(f, bytes, sizeof(bytes), &n, nullptr);
    CloseHandle(f);
    if (!ok || !n || n == sizeof(bytes)) return {};
    const QByteArray data(bytes, n);
    const auto end = data.indexOf('\n');
    if (end < 0) return {};
    const auto version = QString::fromLatin1(data.first(end));
    if (!QRegularExpression(R"(^[0-9]+\.[0-9]+\.[0-9]+(?:-[a-zA-Z0-9.]+)? x(?:64|86)$)").match(version).hasMatch())
        return {};
    QJsonObject result{{"previousBuild", version}, {"exit", "unclean"}};
    if (data.size() == end + 1 + qsizetype(sizeof(DWORD))) {
        DWORD code{};
        memcpy(&code, bytes + end + 1, sizeof(code));
        result["exit"] = QString("0x%1").arg(code, 8, 16, QChar('0'));
    }
    return result;
}
} // namespace
#endif

Session::Session(const QString& directory) {
#ifdef Q_OS_WIN
    if (directory.isEmpty() || marker.load() != INVALID_HANDLE_VALUE) return;
    QDir dir(directory);
    if (!dir.mkpath(".")) return;
    for (const auto& name : dir.entryList({"run-*.flag"}, QDir::Files | QDir::NoSymLinks, QDir::Time)) {
        const auto incident = consume(dir.filePath(name));
        if (previous.isEmpty()) previous = incident;
    }
    const auto candidate = dir.filePath("run-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".flag");
    auto file = CreateFileW(reinterpret_cast<LPCWSTR>(candidate.utf16()), GENERIC_WRITE | DELETE, 0, nullptr,
                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const auto header = QCoreApplication::applicationVersion().toLatin1() + (sizeof(void*) == 8 ? " x64\n" : " x86\n");
    DWORD written{};
    if (!WriteFile(file, header.constData(), DWORD(header.size()), &written, nullptr) || written != header.size()) {
        CloseHandle(file);
        QFile::remove(candidate);
        return;
    }
    path = candidate;
    marker.store(file);
    priorFilter = SetUnhandledExceptionFilter(recordException);
#else
    Q_UNUSED(directory);
#endif
}

Session::~Session() {
#ifdef Q_OS_WIN
    if (path.isEmpty()) return;
    SetUnhandledExceptionFilter(priorFilter);
    auto file = marker.exchange(INVALID_HANDLE_VALUE);
    FILE_DISPOSITION_INFO discard{TRUE};
    const bool removed = SetFileInformationByHandle(file, FileDispositionInfo, &discard, sizeof(discard));
    CloseHandle(file);
    if (!removed) QFile::remove(path);
#endif
}
} // namespace gams::diagnostics
