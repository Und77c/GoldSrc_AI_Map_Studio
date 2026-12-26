#pragma once
#include "catalog.h"

namespace gams {
inline bool isBundledHLTools(const QString& path) {
    return path == ":/fgd-locales/hltools.fgd" || path == ":/fgd-locales/hltools.zh-CN.fgd";
}
void addHLToolsFields(QMap<QString, FgdClass>& classes);
// The caller checks that both declarations belong to the same resource.
bool reconcileBundledField(const FgdClass& owner, FgdField& current, const FgdField& incoming);
} // namespace gams
