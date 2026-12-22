#pragma once
#include <QString>

class QMenu;
namespace gams {
class AssistantQuestions;
struct TutorialAnswer;
bool hasLiveDemo(const TutorialAnswer& answer);
void addBasicOperations(QMenu& prompts, AssistantQuestions& panel);
bool basicOperation(QString question, TutorialAnswer& answer, const TutorialAnswer* previous = nullptr);
} // namespace gams
