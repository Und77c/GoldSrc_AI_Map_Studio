#pragma once
#include "core/project/rad_bounces.h"
#include "core/project/result.h"
#include <QFile>
#include <QStringList>

namespace gams {
inline Result<std::optional<int>> readRadBounces(const QString& path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const auto header = file.readLine(128);
        if (file.error() == QFileDevice::NoError) return radBounceHeader(header);
    }
    return Error{"rad.read", file.errorString(), path};
}

// The count saved with the texture lights overrides all profile -bounce switches.
inline QStringList withSavedRadBounces(QStringList args, int count) {
    for (qsizetype i = args.size(); i-- > 0;) {
        if (args[i].compare("-bounce", Qt::CaseInsensitive) != 0) continue;
        if (i + 1 < args.size()) {
            bool numeric = false;
            args[i + 1].toInt(&numeric);
            if (numeric || !args[i + 1].startsWith('-')) args.removeAt(i + 1);
        }
        args.removeAt(i);
    }
    return args << "-bounce" << QString::number(count);
}
} // namespace gams
