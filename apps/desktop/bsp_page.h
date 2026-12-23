#pragma once
#include <QMainWindow>

namespace gams {
struct BspSource;
struct BspProfile;
class BspView;
class ViewportLayout;
class BspPage final : public QMainWindow {
  public:
    BspPage(const QString& path, const BspSource& source, const BspProfile& profile, QWidget* parent,
            QString shapeLibraryDirectory = {});
    void setCompact(bool enabled);
    const QString path;
    ViewportLayout* layout;
    BspView* perspective;

  private:
    QByteArray normalLayout;
};
} // namespace gams
