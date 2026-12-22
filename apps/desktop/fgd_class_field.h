#pragma once
#include <QString>
#include <Qt>

class QComboBox;
class QLabel;
class QWidget;
namespace gams {
class FgdCatalog;
// A saved template displays its own name and keeps its lookup key in UserRole.
inline constexpr int fgdClassNameRole = Qt::UserRole + 2;
QWidget* fgdClassField(QComboBox& classes, const FgdCatalog& catalog);
QLabel* fgdSourceLabel(const QString& name);
void refreshFgdSources(QComboBox& classes, const FgdCatalog& catalog);
} // namespace gams
