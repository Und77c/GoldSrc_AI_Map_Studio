#pragma once
#include "core/fgd/catalog.h"

namespace gams {
struct FieldHelp {
    QString meaning, range, example, effect;
};

// Plain text. Examples are independent of the draft and the FGD default.
FieldHelp chineseFieldHelp(const FgdClass& cls, const FgdField& field);
FieldHelp rawFieldHelp(const QString& entity, const QString& key, const QString& value);
QString chineseOptionLabel(const QString& original);
} // namespace gams
