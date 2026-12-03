#pragma once
#include <QAbstractButton>
#include <QComboBox>
#include <QDialog>
#include <QSettings>
#include <QSpinBox>

namespace gams::userPreferences {
inline QSettings store() {
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
}

inline int index(const QString& key, int count, int fallback) {
    bool ok{};
    const int value = store().value(key).toInt(&ok);
    return ok && value >= 0 && value < count ? value : fallback;
}

// Only use for fixed option lists. Resource-dependent choices need a stable name.
inline void remember(QComboBox& box, const QString& key, bool userOnly = false) {
    box.setCurrentIndex(index(key, box.count(), box.currentIndex()));
    QObject::connect(&box, userOnly ? &QComboBox::activated : &QComboBox::currentIndexChanged,
                     &box, [key](int value) { if (value >= 0) store().setValue(key, value); });
}

inline void remember(QAbstractButton& button, const QString& key) {
    button.setChecked(store().value(key, button.isChecked()).toBool());
    QObject::connect(&button, &QAbstractButton::toggled, &button,
                     [key](bool value) { store().setValue(key, value); });
}

template<class SpinBox>
void restoreNumber(SpinBox& box, const QString& key) {
    using Number = decltype(box.value());
    const auto saved = store().value(key);
    bool ok{};
    const double value = saved.toDouble(&ok);
    if (ok && value >= box.minimum() && value <= box.maximum() && Number(value) == value)
        box.setValue(Number(value));
}
template<class SpinBox>
void rememberNumber(SpinBox& box, const QString& key) {
    restoreNumber(box, key);
    QObject::connect(&box, &SpinBox::valueChanged, &box, [key](auto n) { store().setValue(key, n); });
}
template<class SpinBox>
void rememberOnAccept(QDialog& dialog, SpinBox& box, const QString& key) {
    restoreNumber(box, key);
    QObject::connect(&dialog, &QDialog::accepted, &box, [&box, key] { store().setValue(key, box.value()); });
}
} // namespace gams::userPreferences
