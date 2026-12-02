#pragma once
#include "editor_outliner_reparent.hpp"
#include <QTreeWidget>
#include <QMouseEvent>
#include <QDropEvent>
#include <QDrag>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <optional>
namespace northstarcpp::editor {
class ActorTreeWidget final : public QTreeWidget {
public:
    explicit ActorTreeWidget(QWidget* parent):QTreeWidget(parent) {}
    // Synchronous single-actor adapter for existing native callers.
    std::function<void(int,int,QString)> moveActor;
    std::function<void(OutlinerReparentRequest const&)> moveActors;
    std::function<std::uint64_t()> sceneRevision;
    std::function<void(int)> toggleVisibility;
protected:
    void mousePressEvent(QMouseEvent* event) override {
        // The UE-style eye control toggles visibility without changing selection.
        if(event->button()==Qt::LeftButton &&
           columnAt(int(event->position().x()))==1 && toggleVisibility) {
            auto* item=itemAt(event->position().toPoint());
            if(item) {
                auto const index=item->data(0,Qt::UserRole).toInt();
                if(index>=0) {
                    auto callback=toggleVisibility;
                    QTimer::singleShot(0,this,[callback,index]{callback(index);});
                    event->accept();
                    return;
                }
            }
        }
        QTreeWidget::mousePressEvent(event);
    }
    void startDrag(Qt::DropActions supportedActions) override {
        if(!(supportedActions & Qt::MoveAction) || !moveActors || !sceneRevision)return;
        OutlinerReparentRequest request;
        request.expected_revision=sceneRevision();
        QList<QTreeWidgetItem*> actors;
        for(auto* item:selectedItems()) {
            auto const index=item->data(0,Qt::UserRole).toInt();
            if(index<0)continue;
            request.actors.push_back({item->data(0,Qt::UserRole+1).toULongLong(),index});
            actors.push_back(item);
        }
        if(actors.isEmpty())return;
        dragSnapshot_=std::move(request);
        // The scene transaction owns tree rebuilding. QAbstractItemView's
        // default Move drag can remove model rows after exec(), so use QDrag
        // directly and never let the view mutate the actor model itself.
        QPointer<ActorTreeWidget> alive(this);
        QPointer<QDrag> drag=new QDrag(this);
        drag->setMimeData(mimeData(actors));
        drag->exec(Qt::MoveAction);
        if(drag)drag->deleteLater();
        if(alive)dragSnapshot_.reset();
    }
    void dropEvent(QDropEvent* event) override {
        if(event->source()!=this || !moveActors || !dragSnapshot_) {
            event->ignore();
            return;
        }
        auto request=*dragSnapshot_;
        auto* target=itemAt(event->position().toPoint());
        if(target) {
            int const targetIndex=target->data(0,Qt::UserRole).toInt();
            request.actor_target=targetIndex>=0;
            if(request.actor_target)
                request.target={target->data(0,Qt::UserRole+1).toULongLong(),targetIndex};
            else request.target_layer=target->text(0).toUtf8().toStdString();
        }
        auto callback=moveActors;
        QTimer::singleShot(0,this,[callback,request=std::move(request)] {
            callback(request);
        });
        event->setDropAction(Qt::MoveAction);
        event->accept();
    }
private:
    std::optional<OutlinerReparentRequest> dragSnapshot_;
};
}
