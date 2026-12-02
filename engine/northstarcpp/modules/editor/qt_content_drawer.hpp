#pragma once
#include "qt_content_browser.hpp"
#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
namespace northstarcpp::editor {
class QtContentDrawer final : public QFrame {
public:
    explicit QtContentDrawer(QWidget* editor,
        std::shared_ptr<api::EngineApiRegistry> registry={}):QFrame(editor) {
        setObjectName("contentDrawerOverlay");
        setFrameShape(QFrame::StyledPanel);
        setAttribute(Qt::WA_StyledBackground,true);
        setStyleSheet("QFrame#contentDrawerOverlay {background:#151a22;"
                      "border:1px solid #5c7490;border-radius:5px;}");
        auto* root=new QVBoxLayout(this);
        root->setContentsMargins(5,5,5,5);
        auto* bar=new QHBoxLayout;
        auto* title=new QLabel("CONTENT DRAWER",this);
        bar->addWidget(title);bar->addStretch();
        dockButton_=new QPushButton("Dock in Layout",this);
        dockButton_->setObjectName("contentDrawerDockInLayout");
        dockButton_->setToolTip("Open a persistent Content Browser tab");
        bar->addWidget(dockButton_);
        auto* close=new QPushButton("Close [Esc]",this);
        close->setObjectName("contentDrawerClose");
        connect(close,&QPushButton::clicked,this,&QtContentDrawer::hide);
        bar->addWidget(close);
        root->addLayout(bar);
        browser_=new QtContentBrowser(this,std::move(registry),false);
        browser_->setObjectName("contentDrawerBrowser");
        browser_->setEditorDockMode(true);
        root->addWidget(browser_,1);
        hide();
        if(editor)editor->installEventFilter(this);
        if(qApp)qApp->installEventFilter(this);
    }
    ~QtContentDrawer() override {
        if(qApp)qApp->removeEventFilter(this);
        if(parentWidget())parentWidget()->removeEventFilter(this);
    }
    QtContentBrowser* contentBrowser() const {return browser_;}
    QPushButton* dockButton() const {return dockButton_;}
    void setToggleButton(QWidget* button) {toggleButton_=button;}
    void setRoots(QString const& project,QString const& shared) {
        if(browser_->sharedContentRoot()!=shared)
            browser_->setSharedContentRoot(shared);
        if(browser_->contentRoot()!=project)
            browser_->setContentRoot(project);
    }
    void showDrawer() {
        fitToEditor();show();raise();
        QTimer::singleShot(0,this,[this] {
            if(isVisible())browser_->focusSearch();
        });
    }
    void toggleDrawer() {
        if(isVisible())hide();else showDrawer();
    }
protected:
    bool eventFilter(QObject* source,QEvent* event) override {
        if(event->type()==QEvent::Resize && source==parentWidget() &&
           isVisible())fitToEditor();
        if(!isVisible())return QFrame::eventFilter(source,event);
        auto* target=qobject_cast<QWidget*>(source);
        // The application filter must not consume Escape in a modal asset
        // editor, popup, or another top-level window.
        if(!target || target->window()!=window() || QApplication::activeModalWidget() ||
           QApplication::activePopupWidget())
            return QFrame::eventFilter(source,event);
        if(event->type()==QEvent::KeyPress &&
           static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape) {
            hide();return true;
        }
        if(event->type()==QEvent::MouseButtonPress) {
            auto* toggle=toggleButton_.data();
            if(target!=this && !isAncestorOf(target) &&
               (!toggle || (target!=toggle && !toggle->isAncestorOf(target))))
                hide();
        }
        return QFrame::eventFilter(source,event);
    }
private:
    void fitToEditor() {
        auto* host=parentWidget();
        if(!host)return;
        // Keep the overlay inside the host even on small or DPI-scaled windows.
        const int margin=std::min(12,host->width()/4);
        const int bottom=std::min(32,host->height()/4);
        const int availableHeight=std::max(0,host->height()-bottom);
        const int h=std::min(availableHeight,
            std::clamp(host->height()*52/100,255,530));
        const int w=std::max(0,host->width()-2*margin);
        setGeometry(margin,availableHeight-h,w,h);
    }
    QtContentBrowser* browser_{};
    QPushButton* dockButton_{};
    QPointer<QWidget> toggleButton_;
};
}
