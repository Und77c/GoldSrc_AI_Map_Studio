#pragma once
#include <QString>

class QDialog;
class QPushButton;
class QWidget;
namespace gams {
void showTutorialLessons(QWidget* parent, const QString& initial = {});
QPushButton* relatedLessonButton(QDialog* parent);
void setRelatedLesson(QPushButton* button, const QString& topic);
} // namespace gams
