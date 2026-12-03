#pragma once
#include "services/ai/local_run.h"
#include "services/ai/offline_run.h"
#include <QDialog>
#include <memory>

namespace gams {
class AiProposalDialog final : public QDialog {
  public:
    AiProposalDialog(MapDraft& draft, const QList<int>& selection, QWidget* parent = nullptr,
                     inspector::Inputs inputs = {});
    ~AiProposalDialog() override;

  private:
    ai::Broker broker_;
    std::unique_ptr<ai::OfflineRun> run_;
    std::unique_ptr<ai::LocalRun> localRun_;
    std::unique_ptr<ai::LocalRun> connectionTest_;
};
} // namespace gams
