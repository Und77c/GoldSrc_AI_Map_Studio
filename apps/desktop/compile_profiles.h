#pragma once
#include <QStringList>
#include <QVariantMap>

class QComboBox;
class QWidget;
namespace gams {
inline constexpr int profileKeyRole = Qt::UserRole + 2;
void editCompileProfiles(QWidget* parent, QComboBox& profiles, int firstUser, const QStringList& currentQuality,
                         const QVariantMap& currentPlan, bool validPlan);
}
