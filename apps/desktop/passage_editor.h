#pragma once
#include "core/map_core/terrain_section.h"
#include <QWidget>
#include <functional>

class QComboBox;
class QSpinBox;

namespace gams {
class PassageEditor final : public QWidget {
  public:
    explicit PassageEditor(bool compact = false);
    void display(TerrainSection section, const PassageProfile& profile, bool initial);
    void randomize(quint32 seed);
    static PassageProfile randomProfile(quint32 seed);
    std::function<void(const PassageProfile&)> changed;
    std::function<void()> restore;

  private:
    void updateFields();
    TerrainSection section_{TerrainSection::Tunnel};
    PassageProfile profile_{};
    QComboBox *position_, *width_;
    QSpinBox *offset_, *rise_;
    QWidget *plan_, *elevation_;
};
} // namespace gams
