#pragma once

#include <QString>

class QSettings;
class QComboBox;
class QWidget;

namespace gams {
inline constexpr auto languageSetting = "appearance/language";
void loadUiLanguage(const QSettings& settings);
bool switchUiLanguage(const QString& code, QWidget& window);
void populateLanguageChoice(QComboBox& choice, const QSettings& settings);
QString uiLanguage();
QString studioTitle();
QString uiText(const char* source);
QString manualSource(const QString& filename);
}
