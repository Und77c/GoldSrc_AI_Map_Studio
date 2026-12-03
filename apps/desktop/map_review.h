#pragma once
#include "core/map_core/map_copy.h"
#include <QDialog>

namespace gams {
class MapReview final : public QDialog {
  public:
    MapReview(const MapDraft& draft, const Result<DiskSource>& disk, const QString& destination,
              QWidget* parent);
};
} // namespace gams
