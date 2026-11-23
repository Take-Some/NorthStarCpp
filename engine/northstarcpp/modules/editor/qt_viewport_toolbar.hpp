// NorthStar editor-owned viewport chrome. Never owns scene or renderer state.
#pragma once
#include <QWidget>
#include <QHBoxLayout>
#include <QToolButton>
#include <QMenu>
#include <QFrame>
#include <QAction>
#include <QSizePolicy>
#include <QScrollArea>
#include <QResizeEvent>
#include <initializer_list>
#include <vector>

namespace northstarcpp::editor {
class QtViewportToolbar final : public QWidget {
public:
    explicit QtViewportToolbar(QWidget* parent) : QWidget(parent) {
        setObjectName("viewportOverlayToolbar");
        setAttribute(Qt::WA_StyledBackground,true);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFixedHeight(42);
        setStyleSheet(
            "QWidget#viewportOverlayToolbar{background:rgba(23,32,45,239);"
            "border-bottom:1px solid #405065;color:#e4edf5;}"
            "QWidget#viewportOverlayToolbar QToolButton{background:#2c3a4a;"
            "border:1px solid #46576c;border-radius:4px;padding:2px;"
            "color:#dce8f3;min-height:26px;min-width:26px;}"
            "QWidget#viewportOverlayToolbar QToolButton:checked{"
            "background:#31638e;border-color:#5689b4;color:#ffffff;}"
            "QWidget#viewportOverlayToolbar QToolButton:hover{background:#405771;}"
            "QWidget#viewportOverlayToolbar QComboBox,"
            "QWidget#viewportOverlayToolbar QDoubleSpinBox{background:#263444;"
            "border:1px solid #46576c;border-radius:4px;padding:3px;"
            "color:#e6edf5;min-height:22px;}"
            "QWidget#viewportOverlayToolbar QLabel{color:#b5c5d7;}");
        // At narrow viewport widths, keep every command reachable instead
        // of letting Qt silently clip the rightmost camera controls.
        auto* host=new QHBoxLayout(this);
        host->setContentsMargins(0,0,0,0);
        host->setSpacing(0);
        auto* scroll=new QScrollArea(this);
        scroll->setObjectName("viewportToolbarScroll");
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setStyleSheet(
            "QScrollArea#viewportToolbarScroll{background:transparent;border:0;}"
            "QScrollBar:horizontal{height:7px;background:#202e3c;}"
            "QScrollBar::handle:horizontal{background:#5a7590;border-radius:3px;}"
            "QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal{width:0;}");
        auto* strip=new QWidget(scroll);
        strip->setObjectName("viewportToolbarStrip");
        strip->setAttribute(Qt::WA_StyledBackground,true);
        strip->setStyleSheet(
            "QWidget#viewportToolbarStrip{background:#17202d;color:#e4edf5;}");
        scroll->viewport()->setStyleSheet("background:#17202d;");
        row_=new QHBoxLayout(strip);
        row_->setContentsMargins(6,3,6,3);
        row_->setSpacing(3);
        scroll->setWidget(strip);
        host->addWidget(scroll);
    }
    QToolButton* menu(QString const& title,QString const& id,
                      QString const& tooltip={}) {
        auto* result=new QToolButton(this);
        result->setObjectName(id);
        result->setText(title);
        result->setAccessibleName(title);
        result->setToolTip(tooltip.isEmpty()?title:tooltip);
        result->setToolButtonStyle(Qt::ToolButtonIconOnly);
        result->setIconSize(QSize(19,19));
        result->setFixedSize(32,32);
        result->setPopupMode(QToolButton::InstantPopup);
        result->setMenu(new QMenu(result));
        row_->addWidget(result);
        return result;
    }
    QToolButton* action(QAction* command,QString const& id,
                        QString const& label={}) {
        auto* result=new QToolButton(this);
        result->setObjectName(id);
        result->setDefaultAction(command);
        result->setAccessibleName(label.isEmpty()?command->text():label);
        result->setToolButtonStyle(Qt::ToolButtonIconOnly);
        result->setIconSize(QSize(19,19));
        result->setFixedSize(32,32);
        result->setToolTip(command->toolTip().isEmpty()?
            command->text():command->toolTip());
        row_->addWidget(result);
        return result;
    }
    void add(QWidget* control) {row_->addWidget(control);}
    void separator() {
        auto* line=new QFrame(this);
        line->setFrameShape(QFrame::VLine);
        line->setFrameShadow(QFrame::Plain);
        line->setStyleSheet("color:#526277;background:#526277;");
        line->setFixedWidth(1);
        row_->addWidget(line);
    }
    void stretch() {row_->addStretch(1);}
    void setContextLabels(std::initializer_list<QToolButton*> controls) {
        contextLabels_=controls;
        updateContextLabels();
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        updateContextLabels();
    }
private:
    void updateContextLabels() {
        const bool show=width()>=760;
        const auto style=show?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonIconOnly;
        for(auto* button:contextLabels_) {
            if(button->toolButtonStyle()==style)continue;
            button->setMaximumWidth(show?QWIDGETSIZE_MAX:32);
            button->setToolButtonStyle(style);
        }
    }
    std::vector<QToolButton*> contextLabels_;
    QHBoxLayout* row_{};
};
} // namespace northstarcpp::editor
