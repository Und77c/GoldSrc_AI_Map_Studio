#pragma once
#include "core/map_core/terrain_section.h"
#include <QWidget>
#include <functional>
#include <optional>

class QComboBox;
class QSpinBox;
namespace gams {
class RoadEditor final : public QWidget {
  public:
    explicit RoadEditor(bool compact, bool river = false, bool terrain = false);
    void display(const CurvedRoad& road);
    void displayRiver(int length, int width, int height, const RiverProfile& profile);
    void displayCustom(const struct CustomTerrain&);
    std::function<void(const PassageProfile&)> changed;
    std::function<void(const RiverProfile&)> riverChanged;

  private:
    void updateFields();
    PassageProfile points_{};
    std::optional<RiverProfile> river_;
    QComboBox* position_;
    QSpinBox *offset_, *width_, *rise_;
    class Diagram;
    Diagram* diagram_;
};
} // namespace gams
