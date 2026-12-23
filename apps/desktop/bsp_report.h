#pragma once
#include "ui_language.h"
#include <QAction>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <algorithm>

namespace gams {
// Keep the report inside its own 3D view when MDI windows change size or tabs switch.
class BspReport final : public QDockWidget {
    QLabel* handle{};
    QToolButton* fold{};
    QPoint offset{24,24}, drag;
    bool details{};

    void fit() {
        const auto available = parentWidget()->size();
        const int w = std::min(details ? 510 : 366,available.width());
        const int h = fold->isChecked() ? 34 : std::min(details ? 550 : 492,available.height());
        const int x = std::clamp(offset.x(),0,std::max(0,available.width()-w));
        const int y = std::clamp(offset.y(),0,std::max(0,available.height()-h));
        setGeometry(x,y,w,h);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),QColor(15,19,25,236));
        p.setPen(QColor(65,75,89));
        p.drawRect(rect().adjusted(0,0,-1,-1));
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched==parentWidget() && event->type()==QEvent::Resize) fit();
        if (watched==handle) {
            if (event->type()==QEvent::MouseButtonPress) {
                auto* e = static_cast<QMouseEvent*>(event);
                if (e->button()==Qt::LeftButton) {
                    drag = e->globalPosition().toPoint()-pos();
                    return true;
                }
            } else if (event->type()==QEvent::MouseMove) {
                auto* e = static_cast<QMouseEvent*>(event);
                if (e->buttons() & Qt::LeftButton) {
                    offset = e->globalPosition().toPoint()-drag;
                    fit();
                    offset = pos();
                    return true;
                }
            } else if (event->type()==QEvent::MouseButtonDblClick) {
                fold->click();
                return true;
            }
        }
        return QDockWidget::eventFilter(watched,event);
    }
  public:
    QAction* toggle;
    void setDetails(bool on) {
        details = on;
        fit();
    }
    void reveal() {
        toggle->setChecked(true);
        fold->setChecked(false);
        show();
        raise();
    }
    explicit BspReport(QWidget* view) : QDockWidget(uiText("实体报告"),view) {
        setObjectName("bspEntitiesDock");
        setFeatures(NoDockWidgetFeatures);
        setAllowedAreas(Qt::NoDockWidgetArea);
        setAttribute(Qt::WA_NoMousePropagation);
        setStyleSheet(R"(
            QDockWidget#bspEntitiesDock { border:1px solid #414b59; }
            QWidget#reportTitle { background:#10151c; }
            QLabel { color:#dee7f1; background:transparent; }
            QCheckBox { color:#dee7f1; }
            QLabel#reportDrag { font-size:15px; font-weight:bold; }
            QLabel#bspEntityCount { color:#a9c7e7; }
            QLabel#bspPropertyTitle { font-weight:bold; color:#b9dafb; }
            QPlainTextEdit#bspPropertyValue { background:#131e2b; color:#e9f3ff; border:1px solid #34485d; }
            QLabel#bspCopyStatus { color:#ffcc8b; }
            QListWidget, QTableWidget { border:0; background:rgba(8,12,17,166); color:#eff4fa;
                alternate-background-color:rgba(20,26,34,166); gridline-color:#384451; }
            QListWidget#entityList { font-size:14px; }
            QListWidget::item { padding:5px 6px; }
            QListWidget::item:hover { background:#24364a; }
            QListWidget::item:selected, QTableWidget::item:selected { color:white; background:#285682; }
            QHeaderView::section { color:#acc3df; background:#1b2633; border:none; padding:4px; }
            QLineEdit, QComboBox, QPushButton, QToolButton { color:#e9f3ff; background:#203248;
                selection-background-color:#3873ae; padding:5px; border:1px solid #34485d; border-radius:3px; }
            QLineEdit:focus, QComboBox:focus { border-color:#71abe4; }
            QToolButton { background:transparent; border:0; font-size:18px; }
            QPushButton:hover, QToolButton:hover, QPushButton:checked { background:#325981; }
            QComboBox QAbstractItemView { color:#e9f3ff; background:#192737; selection-background-color:#285682; }
        )");
        auto* title = new QWidget;
        title->setObjectName("reportTitle");
        title->setFixedHeight(32);
        auto* row = new QHBoxLayout(title);
        row->setContentsMargins(3,0,3,0);
        row->setSpacing(4);
        fold = new QToolButton;
        fold->setObjectName("bspFoldReport");
        fold->setCheckable(true);
        fold->setArrowType(Qt::DownArrow);
        fold->setToolTip(uiText("收起或展开实体报告"));
        fold->setFixedSize(26,26);
        row->addWidget(fold);
        handle = new QLabel(windowTitle());
        handle->setObjectName("reportDrag");
        handle->setCursor(Qt::SizeAllCursor);
        handle->installEventFilter(this);
        row->addWidget(handle,1);
        auto* close = new QToolButton;
        close->setObjectName("bspHideReport");
        close->setText("×");
        close->setToolTip(uiText("关闭"));
        close->setFixedSize(26,26);
        row->addWidget(close);
        setTitleBarWidget(title);
        toggle = new QAction(windowTitle(),this);
        toggle->setObjectName("bspToggleReport");
        toggle->setCheckable(true);
        toggle->setChecked(true);
        connect(close,&QToolButton::clicked,this,[this] { toggle->setChecked(false); });
        connect(fold,&QToolButton::toggled,this,[this](bool collapsed) {
            widget()->setVisible(!collapsed);
            fold->setArrowType(collapsed ? Qt::RightArrow : Qt::DownArrow);
            fit();
        });
        view->installEventFilter(this);
        fit();
    }
};
} // namespace gams
