#pragma once
class QMainWindow;
class QAction;
class QDialog;
class QWidget;
class QString;
class QVBoxLayout;
class QNetworkAccessManager;
namespace gams {
namespace updates { struct Release; }
void addAppUpdateControls(QDialog& dialog, QVBoxLayout& layout, QNetworkAccessManager& network,
                          const updates::Release& app);
void showCompilerUpdates(QWidget* parent);
void addCompilerUpdateControls(QDialog& dialog, QVBoxLayout& layout, const updates::Release& release,
                               const QString& root, const QString& downloads);
void enableReleaseUpdates(QMainWindow& window, QAction& action, bool automatic);
}
