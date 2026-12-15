#pragma once
#include <QGroupBox>
#include "tutor_model.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace gams {
// Session-only. The credential never enters QSettings, TutorRequest or a signal.
class GeminiSession final : public QObject {
    Q_OBJECT
  public:
    static GeminiSession& current();
    bool enabled() const { return !key.isEmpty(); }
    void send(TutorModel& transport, const TutorRequest& request, std::function<void(TutorReply)> done) const;
  signals:
    void changed();
  private:
    friend class GeminiSettings;
    QByteArray key;
};

class GeminiSettings final : public QGroupBox {
  public:
    explicit GeminiSettings(QNetworkAccessManager* transport = nullptr);
    bool ready();
    void apply();
  private:
    void resetTest();
    void test();
    QCheckBox* enabled;
    QLineEdit* input;
    QLabel* status;
    QPushButton* check;
    TutorModel* probe;
    bool verified{}, reuse{};
};
} // namespace gams
