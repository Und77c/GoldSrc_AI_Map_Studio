#pragma once
class QMainWindow;
class QAction;
class QDialog;
class QVBoxLayout;
class QNetworkAccessManager;
namespace gams {
namespace updates { struct Release; }
void addAppUpdateControls(QDialog& dialog, QVBoxLayout& layout, QNetworkAccessManager& network,
                          const updates::Release& app);
void enableReleaseUpdates(QMainWindow& window, QAction& action, bool automatic);
}
