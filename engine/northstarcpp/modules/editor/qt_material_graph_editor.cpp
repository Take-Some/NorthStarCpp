#include "qt_material_graph_editor.hpp"
#include "qt_material_graph_document_defaults.hpp"
#include "qt_material_authoring.hpp"
#include "qt_material_function_editor.hpp"
#include "qt_material_node_visual.hpp"
#include "../material/material_expression_registry.hpp"
#include <QFile>
#include <QFileInfo>
#include <northstarcpp/material.hpp>
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QScrollArea>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QSplitter>
#include <QTimer>
#include <QFrame>
#include <QToolButton>
#include <QTabWidget>
#include <QSignalBlocker>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QCursor>
#include <QWidgetAction>
#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QLineEdit>
#include <QMimeData>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QLabel>
#include <QLineF>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QRegularExpression>
#include <QSet>
#include <cmath>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <exception>
#include <functional>

namespace northstarcpp::editor {
namespace {
using material_graph_defaults::materialOutputs;
using material_graph_defaults::starter;
constexpr auto materialOperationMime="application/x-northstar-material-expression";
QStringList const operations=[] {
    QStringList result;
    for(auto const& entry:northstarcpp::material_expressions::definitions)
        if(entry.palette)
            result.append(QString::fromLatin1(entry.operation.data(),
                                              int(entry.operation.size())));
    return result;
}();
QStringList const textureSlots{
    "base_color","normal","roughness","metallic","emissive"};
QString sourceNodeId(QString const& reference) {
    auto const dot=reference.indexOf('.');
    return dot<0?reference:reference.left(dot);
}
QString sourceOutputPort(QString const& reference) {
    auto const dot=reference.indexOf('.');
    return dot<0?QString{}:reference.mid(dot+1);
}
QStringList const parameters{
    "base_color","roughness","metallic","opacity","uv"};
QStringList inputs(QString const& op) {
    if(op=="get_attribute")return {"a"};
    if(op=="make_attributes")
        return {"base_color","roughness","metallic","emissive","opacity",
                "ambient_occlusion","clearcoat","sheen","normal"};
    if(op=="set_attributes")
        return {"a","base_color","roughness","metallic","emissive",
                "opacity","ambient_occlusion","clearcoat","sheen","normal"};
    using northstarcpp::material_expressions::Pins;
    auto const* definition=northstarcpp::material_expressions::find(
        op.toStdString());
    if(!definition)return {};
    switch(definition->inputs) {
    case Pins::Unary:return {"a"};
    case Pins::Binary:return {"a","b"};
    case Pins::Ternary:return {"a","b","t"};
    default:return {};
    }
}
QString paletteTitle(QString const& op) {
    if(op=="parameter")return "Parameter";
    if(op=="texture")return "Texture Sample";
    if(op=="scalar")return "Scalar Constant";
    if(op=="color")return "Color / Vector4";
    if(op=="function")return "Material Function";
    if(op=="static_switch")return "Static Switch Parameter";
    if(op=="make_attributes")return "Make Material Attributes";
    if(op=="get_attribute")return "Get Material Attribute";
    if(op=="set_attributes")return "Set Material Attributes";
    if(op=="blend_attributes")return "Blend Material Attributes";
    if(op=="layer_stack")return "Material Layer Stack";
    if(op=="component")return "Component Mask";
    if(op=="cast")return "Cast / Convert";
    if(op=="subtract")return "Subtract";
    if(op=="divide")return "Divide";
    if(op=="min")return "Min";
    if(op=="max")return "Max";
    if(op=="power")return "Power";
    if(op=="clamp")return "Clamp";
    if(op=="abs")return "Absolute Value";
    if(op=="floor")return "Floor";
    if(op=="ceil")return "Ceil";
    if(op=="frac")return "Fraction";
    if(op=="sine")return "Sine";
    if(op=="cosine")return "Cosine";
    if(op=="sqrt")return "Square Root";
    if(op=="length")return "Vector Length";
    if(op=="distance")return "Distance";
    if(op=="cross")return "Cross Product";
    if(op=="step")return "Step";
    if(op=="smoothstep")return "Smoothstep";
    if(op=="lerp")return "Linear Interpolate";
    if(op=="dot")return "Dot Product";
    if(op=="one_minus")return "One Minus";
    if(op=="saturate")return "Saturate";
    if(op=="normalize")return "Normalize";
    if(op=="vector2")return "Vector2 Constant";
    if(op=="vector3")return "Vector3 Constant";
    if(op=="add")return "Add";
    if(op=="multiply")return "Multiply";
    return op;
}
QString nodeTitle(QJsonObject const& node) {
    QString const op=node.value("op").toString();
    if(op=="parameter")return "Parameter: "+node.value("parameter").toString();
    if(op=="texture")return "Texture: "+node.value("slot").toString();
    if(op=="function")return "Function: "+QFileInfo(node.value("path").toString()).completeBaseName()+" / "+node.value("output").toString();
    if(op=="function_input")return "Input: "+node.value("name").toString();
    if(op=="static_switch")
        return "Static Switch: "+node.value("parameter").toString("Default")+
            (node.value("value").toBool(false)?" (True)":" (False)");
    if(op=="get_attribute")
        return "Get: "+node.value("attribute").toString("base_color");
    if(op=="make_attributes")return "Make Material Attributes";
    if(op=="set_attributes")return "Set Material Attributes";
    if(op=="blend_attributes")return "Blend Material Attributes";
    if(op=="layer_stack")
        return "Layer Stack ("+QString::number(node.value("layers").toArray().size())+")";
    if(op=="scalar")return "Scalar: "+QString::number(node.value("value").toDouble(),'g',4);
    if(op=="color")return "Color Constant";
    if(op=="vector2")return "Vector2 Constant";
    if(op=="vector3")return "Vector3 Constant";
    if(op=="subtract")return "Subtract";
    if(op=="divide")return "Divide";
    if(op=="min")return "Min";
    if(op=="max")return "Max";
    if(op=="power")return "Power";
    if(op=="clamp")return "Clamp";
    if(op=="abs")return "Absolute Value";
    if(op=="floor")return "Floor";
    if(op=="ceil")return "Ceil";
    if(op=="frac")return "Fraction";
    if(op=="sine")return "Sine";
    if(op=="cosine")return "Cosine";
    if(op=="sqrt")return "Square Root";
    if(op=="length")return "Vector Length";
    if(op=="distance")return "Distance";
    if(op=="cross")return "Cross Product";
    if(op=="step")return "Step";
    if(op=="smoothstep")return "Smoothstep";
    if(op=="dot")return "Dot Product";
    if(op=="normalize")return "Normalize";
    if(op=="component")return "Component "+node.value("component").toString("x");
    if(op=="cast")return "Cast to "+node.value("to").toString("vector4");
    if(op=="one_minus")return "One Minus";
    if(op=="saturate")return "Saturate";
    if(op=="lerp")return "Linear Interpolate";
    if(op=="multiply")return "Multiply";
    if(op=="add")return "Add";
    return op;
}
int estimatedWidth(QJsonArray const& array,QString const& id,
                   QSet<QString> seen={}) {
    if(id.isEmpty()||seen.size()>32||seen.contains(id))return 0;
    auto const dot=id.indexOf('.');
    if(dot>0) {
        auto const base=id.left(dot),port=id.mid(dot+1);
        if(port=="rgba")return estimatedWidth(array,base,seen);
        if(port=="r"||port=="g"||port=="b"||port=="a") {
            for(auto const& raw:array) {
                auto const candidate=raw.toObject();
                if(candidate.value("id").toString()==base &&
                   candidate.value("op").toString()=="texture")return 1;
            }
        }
        return 0;
    }
    seen.insert(id);
    QJsonObject node;
    for(auto const& raw:array) {
        if(raw.toObject().value("id").toString()==id) {
            node=raw.toObject();break;
        }
    }
    if(node.isEmpty())return 0;
    QString const op=node.value("op").toString();
    if(auto const* def=northstarcpp::material_expressions::find(op.toStdString())) {
        if(auto const w=northstarcpp::material_expressions::width(def->output))
            return int(w);
    }
    if(op=="scalar"||op=="dot"||op=="component")return 1;
    if(op=="vector2")return 2;
    if(op=="vector3")return 3;
    if(op=="color"||op=="texture")return 4;
    if(op=="get_attribute") {
        auto field=node.value("attribute").toString("base_color");
        return QStringList{"roughness","metallic","opacity",
            "ambient_occlusion","clearcoat","sheen"}.contains(field)?1:4;
    }
    if(op=="parameter") {
        QString value=node.value("parameter").toString();
        if(value=="uv")return 2;
        return value=="base_color"?4:1;
    }
    if(op=="cast") {
        auto const to=node.value("to").toString();
        if(to=="scalar")return 1;
        if(to=="vector2")return 2;
        if(to=="vector3")return 3;
        if(to=="vector4")return 4;
        return 0;
    }
    auto child=[&](QString const& input){
        return estimatedWidth(array,node.value(input).toString(),seen);
    };
    if(op=="static_switch")
        return child(node.value("value").toBool(false)?"a":"b");
    if(op=="one_minus"||op=="saturate"||op=="normalize"||
       op=="abs"||op=="floor"||op=="ceil"||op=="frac"||
       op=="sine"||op=="cosine"||op=="sqrt")
        return child("a");
    if(op=="add"||op=="multiply"||op=="subtract"||op=="divide"||
       op=="min"||op=="max"||op=="power"||op=="lerp"||op=="clamp"||
       op=="step"||op=="smoothstep") {
        int const a=child("a"),b=child("b");
        if(a<1||b<1 || (a!=b&&a!=1&&b!=1))return 0;
        auto combined=std::max(a,b);
        if(op=="clamp"||op=="smoothstep") {
            int const limit=child("t");
            if(limit<1 || (limit!=1 && limit!=combined))return 0;
        }
        return combined;
    }
    return 0;
}
QString sourceTypeLabel(QJsonObject const& node) {
    QString const op=node.value("op").toString();
    if(auto const* def=northstarcpp::material_expressions::find(op.toStdString())) {
        using northstarcpp::material_expressions::ValueKind;
        if(def->output==ValueKind::Scalar)return "Scalar";
        if(def->output==ValueKind::Vector2)return "Vector2";
        if(def->output==ValueKind::Vector3)return "Vector3";
        if(def->output==ValueKind::Vector4)return "Vector4";
        if(def->output==ValueKind::Attributes)return "Attributes";
    }
    if(op=="scalar"||op=="component"||op=="dot")return "Scalar";
    if(op=="vector2")return "Vector2";
    if(op=="vector3")return "Vector3";
    if(op=="color"||op=="texture")return "Vector4";
    if(op=="make_attributes"||op=="set_attributes"||
       op=="blend_attributes"||op=="layer_stack")
        return "Attributes";
    if(op=="get_attribute") {
        auto field=node.value("attribute").toString("base_color");
        return QStringList{"roughness","metallic","opacity",
            "ambient_occlusion","clearcoat","sheen"}.contains(field)?
            "Scalar":"Vector4";
    }
    if(op=="parameter") {
        QString const value=node.value("parameter").toString();
        return value=="uv"?"Vector2":value=="base_color"?"Vector4":"Scalar";
    }
    if(op=="cast") {
        QString const to=node.value("to").toString();
        return to=="scalar"?"Scalar":to=="vector2"?"Vector2":
               to=="vector3"?"Vector3":"Vector4";
    }
    return "Numeric";
}
QColor typeColor(QString const& type) {
    if(type=="Scalar")return QColor("#83c96f");
    if(type=="Vector2")return QColor("#5cc4c8");
    if(type=="Vector3")return QColor("#71a9e0");
    if(type=="Vector4")return QColor("#be94dd");
    if(type=="Attributes")return QColor("#e3a65c");
    if(type=="Vector")return QColor("#6aaff0");
    return QColor("#eac46e");
}
QPainterPath wirePath(QPointF const& start,QPointF const& end) {
    QPainterPath path(start);
    double d=std::clamp(std::abs(end.x()-start.x())*.55,55.0,180.0);
    path.cubicTo(start+QPointF(d,0),end-QPointF(d,0),end);
    return path;
}
// Palette drag/drop uses a dedicated stable native MIME type: no JSON
// serialization or editor-only graph mutations happen until a valid drop.
class GraphExpressionPalette final : public QTreeWidget {
public:
    explicit GraphExpressionPalette(QWidget* parent):QTreeWidget(parent) {
        setDragEnabled(true);
        setDragDropMode(QAbstractItemView::DragOnly);
        setDefaultDropAction(Qt::CopyAction);
    }
protected:
    void startDrag(Qt::DropActions) override {
        auto* selected=currentItem();
        if(!selected)return;
        auto const operation=selected->data(0,Qt::UserRole).toString();
        if(!operations.contains(operation))return;
        auto* drag=new QDrag(this);
        auto* payload=new QMimeData;
        payload->setData(materialOperationMime,operation.toUtf8());
        drag->setMimeData(payload);
        drag->exec(Qt::CopyAction);
    }
};
class GraphCanvas final : public QGraphicsView {
public:
    explicit GraphCanvas(MaterialGraphEditor* owner,QGraphicsScene* scene)
      :QGraphicsView(scene,owner),owner_(owner) {
        setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
        setDragMode(QGraphicsView::RubberBandDrag);
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        setBackgroundBrush(QColor("#17191d"));
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        setMinimumHeight(390);
    }
protected:
    void dragEnterEvent(QDragEnterEvent* event) override {
        if(event->mimeData()->hasFormat(materialOperationMime)) {
            event->acceptProposedAction();return;
        }
        QGraphicsView::dragEnterEvent(event);
    }
    void dragMoveEvent(QDragMoveEvent* event) override {
        if(event->mimeData()->hasFormat(materialOperationMime)) {
            event->acceptProposedAction();return;
        }
        QGraphicsView::dragMoveEvent(event);
    }
    void dropEvent(QDropEvent* event) override {
        if(event->mimeData()->hasFormat(materialOperationMime)) {
            const auto operation=QString::fromUtf8(
                event->mimeData()->data(materialOperationMime));
            if(operations.contains(operation)) {
                owner_->addOperationAt(operation,
                    mapToScene(event->position().toPoint()));
                event->acceptProposedAction();
            }else event->ignore();
            return;
        }
        QGraphicsView::dropEvent(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        // A right drag pans; a stationary right click opens the graph menu.
        if(event->button()==Qt::RightButton) {
            rightCandidate_=true;
            suppressContext_=false;
            rightPress_=event->position().toPoint();
            last_=rightPress_;
            event->accept();return;
        }
        if(event->button()==Qt::MiddleButton) {
            pan_=true;
            last_=event->position().toPoint();
            setCursor(Qt::ClosedHandCursor);
            event->accept();return;
        }
        if(event->button()==Qt::LeftButton) {
            int pin=owner_->pinAt(mapToScene(event->position().toPoint()));
            if(pin>=0) {
                // Alt + left-click disconnects an input without a popup.
                if(event->modifiers()&Qt::AltModifier) {
                    owner_->disconnectPin(pin);
                    event->accept();return;
                }
                pending_=pin;
                pendingStart_=mapToScene(event->position().toPoint());
                preview_=scene()->addPath(QPainterPath{},
                    QPen(QColor("#e7c45b"),2,Qt::DashLine));
                preview_->setZValue(-1);
                event->accept();return;
            }
        }
        if(event->button()==Qt::LeftButton && !heldSpawnOperation_.isEmpty() &&
           !itemAt(event->position().toPoint())) {
            owner_->addOperationAt(heldSpawnOperation_,
                mapToScene(event->position().toPoint()));
            event->accept();return;
        }
        QGraphicsView::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if(rightCandidate_ && (event->buttons()&Qt::RightButton)) {
            QPoint const current=event->position().toPoint();
            if(!pan_ && (current-rightPress_).manhattanLength()>5) {
                pan_=true;
                suppressContext_=true;
                setCursor(Qt::ClosedHandCursor);
            }
            if(pan_) {
                QPoint const delta=current-last_;
                horizontalScrollBar()->setValue(
                    horizontalScrollBar()->value()-delta.x());
                verticalScrollBar()->setValue(
                    verticalScrollBar()->value()-delta.y());
            }
            last_=current;
            event->accept();return;
        }
        if(pan_) {
            QPoint current=event->position().toPoint();
            QPoint delta=current-last_;
            last_=current;
            horizontalScrollBar()->setValue(horizontalScrollBar()->value()-delta.x());
            verticalScrollBar()->setValue(verticalScrollBar()->value()-delta.y());
            event->accept();return;
        }
        if(pending_>=0) {
            if(preview_) {
                // Endpoint follows the cursor; connections are validated on drop.
                auto start=pendingStart_;
                if(start.isNull())start=mapToScene(event->position().toPoint());
                preview_->setPath(wirePath(start,mapToScene(event->position().toPoint())));
            }
            event->accept();return;
        }
        QGraphicsView::mouseMoveEvent(event);
        if(event->buttons() & Qt::LeftButton)owner_->refreshWires();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if(rightCandidate_ && event->button()==Qt::RightButton) {
            rightCandidate_=false;
            pan_=false;
            unsetCursor();
            event->accept();return;
        }
        if(pan_ && event->button()==Qt::MiddleButton) {
            pan_=false;unsetCursor();event->accept();return;
        }
        if(pending_>=0 && event->button()==Qt::LeftButton) {
            int target=owner_->pinAt(mapToScene(event->position().toPoint()));
            if(preview_) {scene()->removeItem(preview_);delete preview_;preview_=nullptr;}
            int from=pending_;
            pending_=-1;
            if(target>=0 && target!=from)owner_->connectPins(from,target);
            else if(target<0)
                owner_->contextMenuFromPin(from,
                    mapToScene(event->position().toPoint()),
                    event->globalPosition().toPoint());
            event->accept();return;
        }
        QGraphicsView::mouseReleaseEvent(event);
        if(event->button()==Qt::LeftButton)owner_->moveFinished();
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        if(suppressContext_) {
            suppressContext_=false;
            event->accept();return;
        }
        owner_->contextMenu(mapToScene(event->pos()),event->globalPos());
        event->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if(event->button()==Qt::LeftButton) {
            owner_->editAt(mapToScene(event->position().toPoint()));
            event->accept();return;
        }
        QGraphicsView::mouseDoubleClickEvent(event);
    }
    void drawBackground(QPainter* painter,QRectF const& visible) override {
        painter->fillRect(visible,QColor("#17191d"));
        auto drawGrid=[&](int step,QColor tint) {
            painter->setPen(QPen(tint,0));
            const auto startX=qreal(std::floor(visible.left()/step))*step;
            const auto startY=qreal(std::floor(visible.top()/step))*step;
            for(qreal x=startX;x<=visible.right();x+=step)
                painter->drawLine(QPointF(x,visible.top()),QPointF(x,visible.bottom()));
            for(qreal y=startY;y<=visible.bottom();y+=step)
                painter->drawLine(QPointF(visible.left(),y),QPointF(visible.right(),y));
        };
        if(transform().m11()>=.52)
            drawGrid(16,QColor(37,40,45));
        drawGrid(128,QColor(54,58,65));
    }
    void keyPressEvent(QKeyEvent* event) override {
        if((event->key()==Qt::Key_Tab || event->key()==Qt::Key_Space) &&
           event->modifiers()==Qt::NoModifier) {
            auto local=viewport()->mapFromGlobal(QCursor::pos());
            if(!viewport()->rect().contains(local))
                local=viewport()->rect().center();
            owner_->contextMenu(mapToScene(local),viewport()->mapToGlobal(local));
            event->accept();return;
        }
        if(event->modifiers()==Qt::NoModifier ||
           event->modifiers()==Qt::ShiftModifier) {
            QString op;
            switch(event->key()) {
            case Qt::Key_A: op="add";break;
            case Qt::Key_M: op="multiply";break;
            case Qt::Key_D: op="divide";break;
            case Qt::Key_E: op="power";break;
            case Qt::Key_O: op="one_minus";break;
            case Qt::Key_L: op="lerp";break;
            case Qt::Key_T: op="texture";break;
            case Qt::Key_S: op="scalar";break;
            case Qt::Key_V: op="color";break;
            case Qt::Key_N: op="normalize";break;
            case Qt::Key_F: op="function";break;
            case Qt::Key_1: op="scalar";break;
            case Qt::Key_2: op="vector2";break;
            case Qt::Key_3: op="vector3";break;
            case Qt::Key_4: op="color";break;
            default:break;
            }
            if(!op.isEmpty()) {
                heldSpawnOperation_=op;
                event->accept();return;
            }
        }
        QGraphicsView::keyPressEvent(event);
    }
    void keyReleaseEvent(QKeyEvent* event) override {
        if(!event->isAutoRepeat())heldSpawnOperation_.clear();
        QGraphicsView::keyReleaseEvent(event);
    }
    void focusOutEvent(QFocusEvent* event) override {
        heldSpawnOperation_.clear();
        QGraphicsView::focusOutEvent(event);
    }
    void wheelEvent(QWheelEvent* event) override {
        double next=transform().m11()*(event->angleDelta().y()>0?1.12:1./1.12);
        if(next>=0.3 && next<=3.2)
            scale(event->angleDelta().y()>0?1.12:1./1.12,
                  event->angleDelta().y()>0?1.12:1./1.12);
        event->accept();
    }
public:
    void setPendingStart(QPointF start) {pendingStart_=start;}
private:
    MaterialGraphEditor* owner_;
    bool pan_=false;
    bool rightCandidate_=false;
    bool suppressContext_=false;
    QPoint rightPress_;
    QPoint last_;
    int pending_=-1;
    QString heldSpawnOperation_;
    QPointF pendingStart_;
    QGraphicsPathItem* preview_=nullptr;
};
} // namespace

QJsonObject MaterialGraphEditor::functionDescriptor(QString const& reference) const {
    if(functionRoot_.empty()||reference.isEmpty())return {};
    try {
        auto path=material_authoring::resolve_existing(functionRoot_,reference);
        QFile file(QString::fromStdWString(path.wstring()));
        if(!file.open(QIODevice::ReadOnly)||file.size()>northstarcpp::material_graph_limits::max_source_bytes)return {};
        auto doc=QJsonDocument::fromJson(file.readAll());
        if(!doc.isObject() ||
           doc.object().value("schema").toString()!="northstar.material-function.v1")
            return {};
        return doc.object();
    }catch(std::exception const&) {return {};}
}
QStringList MaterialGraphEditor::nodeInputs(QJsonObject const& node) const {
    if(node.value("op").toString()!="function")
        return inputs(node.value("op").toString());
    QStringList result;
    for(auto const& raw:functionDescriptor(node.value("path").toString())
                              .value("inputs").toArray())
        result.append(raw.toObject().value("name").toString());
    return result;
}
QString MaterialGraphEditor::nodePinType(
    QJsonObject const& node,QString const& input) const {
    if(node.value("op").toString()=="function_input") {
        for(auto const& raw:functionDefinition_.value("inputs").toArray()) {
            auto pin=raw.toObject();
            if(pin.value("name").toString()!=node.value("name").toString())continue;
            QString const type=pin.value("type").toString();
            return type=="scalar"?"Scalar":type=="vector2"?"Vector2":
                   type=="vector3"?"Vector3":type=="vector4"?"Vector4":"Numeric";
        }
        return "Numeric";
    }
    auto op=node.value("op").toString();
    if(op=="make_attributes"||op=="set_attributes"||
       op=="blend_attributes"||op=="layer_stack") {
        if(input.isEmpty()||input=="a"||input=="b")return "Attributes";
        if(input=="t"||QStringList{"roughness","metallic",
            "opacity","ambient_occlusion","clearcoat","sheen"}.contains(input))
            return "Scalar";
        return "Vector4";
    }
    if(op=="get_attribute")return input.isEmpty()?
        sourceTypeLabel(node):"Attributes";
    if(op=="static_switch") {
        // A Static Switch is polymorphic: unlike numeric switches, it may
        // choose between two whole Material Attributes bundles. Deduce its
        // semantic socket type from the connected authored branch. Do not
        // serialize a fake "type" that can become stale after graph edits.
        auto const nodes=document_.value("nodes").toArray();
        for(auto const& branch:{"a","b"}) {
            QString const ref=node.value(branch).toString();
            if(ref.isEmpty())continue;
            for(auto const& raw:nodes) {
                auto const src=raw.toObject();
                if(src.value("id").toString()!=ref)continue;
                auto const sourceOp=src.value("op").toString();
                if(sourceOp=="make_attributes"||sourceOp=="set_attributes"||
                   sourceOp=="blend_attributes"||sourceOp=="layer_stack")
                    return "Attributes";
                // One additional switch hop is enough for menu-generated
                // stacks; deeper cases remain compiler-validated.
                if(sourceOp=="static_switch")
                    for(auto const& nested:{"a","b"})
                        for(auto const& innerRaw:nodes) {
                            auto const inner=innerRaw.toObject();
                            if(inner.value("id").toString() !=
                                src.value(nested).toString())continue;
                            if(QStringList{"make_attributes","set_attributes",
                                "blend_attributes","layer_stack"}.contains(
                                    inner.value("op").toString()))
                                return "Attributes";
                        }
            }
        }
        return "Numeric";
    }
    if(op=="cross")return input.isEmpty()?"Vector3":"Vector3";
    if(op=="length"||op=="distance")
        return input.isEmpty()?"Scalar":"Vector";
    if(op!="function")return "Numeric";
    auto const details=functionDescriptor(node.value("path").toString());
    auto const field=input.isEmpty()?"outputs":"inputs";
    for(auto const& raw:details.value(field).toArray()) {
        auto pin=raw.toObject();
        if(input.isEmpty() && pin.value("name").toString()!=node.value("output").toString())
            continue;
        if(!input.isEmpty() && pin.value("name").toString()!=input)
            continue;
        auto type=pin.value("type").toString();
        return type=="scalar"?"Scalar":type=="vector2"?"Vector2":
               type=="vector3"?"Vector3":type=="vector4"?"Vector4":"Numeric";
    }
    return "Numeric";
}
MaterialGraphEditor::MaterialGraphEditor(QJsonObject const& graph,QWidget* parent,
    std::filesystem::path functionRoot)
    :QWidget(parent),document_(graph.isEmpty()?starter():graph),
     functionRoot_(std::move(functionRoot)),enabled_(!graph.isEmpty()) {
    setObjectName("northstarMaterialGraphEditor");
    auto* layout=new QVBoxLayout(this);
    auto* toolbar=new QHBoxLayout;
    palette_=new QComboBox(this);
    palette_->setObjectName("materialGraphNodePalette");
    for(auto const& op:operations)palette_->addItem(paletteTitle(op),op);
    search_=new QLineEdit(this);
    search_->setObjectName("materialGraphNodeSearch");
    search_->setPlaceholderText("Find node...");
    search_->setClearButtonEnabled(true);
    search_->setMinimumWidth(125);
    auto* add=new QPushButton("Add Node",this);
    auto* remove=new QPushButton("Delete",this);
    auto* groupButton=new QPushButton("Comment Group",this);
    auto* back=new QPushButton("Undo",this);
    auto* forward=new QPushButton("Redo",this);
    auto* reset=new QPushButton("Reset",this);
    auto* enable=new QPushButton("Enable Graph",this);
    auto* verify=new QPushButton("Validate",this);
    auto* source=new QPushButton("HLSL Source",this);
    source->setObjectName("materialGraphShaderSourceButton");
    source->setToolTip("Inspect validated graph expressions emitted by NorthStar");
    auto* frameAll=new QPushButton("Fit Graph",this);
    auto* frameSelected=new QPushButton("Focus",this);
    auto* findButton=new QPushButton("Find Results",this);
    findButton->setObjectName("materialGraphFindResultsButton");
    findButton->setCheckable(true);
    auto* snap=new QCheckBox("Snap 16",this);
    snap->setObjectName("materialGraphSnapToGrid");
    snap->setChecked(true);
    previewSelected_=new QCheckBox("Preview Node (GPU)",this);
    previewSelected_->setObjectName("materialGraphPreviewSelectedNode");
    previewSelected_->setToolTip("Preview the selected expression on the live GPU material; never changes YMAT outputs.");
    // Separate high-frequency graph actions from authoring controls.
    layout->setContentsMargins(8,8,8,6);
    layout->setSpacing(6);
    setStyleSheet(
        "QWidget#northstarMaterialGraphEditor{background:#121920;color:#dbe7f1;}"
        "QPushButton{background:#23303e;color:#dbe7f1;"
        " border:1px solid #3c5062;border-radius:4px;padding:6px 10px;}"
        "QPushButton:hover{border-color:#6fb2e1;background:#2b4154;}"
        "QPushButton:pressed{background:#36536c;}"
        "QLineEdit,QComboBox{background:#1b2936;color:#dbe7f1;"
        " border:1px solid #3c5062;border-radius:4px;padding:5px;}"
        "QLineEdit:focus,QComboBox:focus{border-color:#79b9e8;}"
        "QSplitter::handle{background:#314253;}");
    auto* title=new QLabel("MATERIAL GRAPH",this);
    title->setStyleSheet(
        "color:#89c4e7;font-weight:800;font-size:12px;letter-spacing:1.4px");
    toolbar->addWidget(title);
    toolbar->addStretch();
    for(QWidget* control:std::initializer_list<QWidget*>{
        enable,verify,previewSelected_,findButton,frameAll})
        toolbar->addWidget(control);
    auto* toolsToggle=new QToolButton(this);
    toolsToggle->setObjectName("materialGraphToolsToggle");
    toolsToggle->setCheckable(true);
    toolsToggle->setText("Graph Tools");
    toolsToggle->setToolTip("Show or hide extended graph editing tools");
    toolbar->addWidget(toolsToggle);
    layout->addLayout(toolbar);
    auto* toolsPanel=new QWidget(this);
    toolsPanel->setObjectName("materialGraphToolsPanel");
    auto* editRow=new QHBoxLayout(toolsPanel);
    editRow->setContentsMargins(1,0,1,0);
    editRow->setSpacing(5);
    editRow->addWidget(source);
    editRow->addWidget(frameSelected);
    editRow->addWidget(snap);
    auto* paletteLabel=new QLabel("EXPRESSION",this);
    paletteLabel->setStyleSheet("color:#90a5bb;font-size:10px;font-weight:700");
    editRow->addWidget(paletteLabel);
    editRow->addWidget(palette_,1);
    editRow->addWidget(add);
    editRow->addSpacing(8);
    for(QWidget* control:std::initializer_list<QWidget*>{
        remove,groupButton,back,forward,reset})editRow->addWidget(control);
    editRow->addSpacing(8);
    editRow->addWidget(search_,1);
    layout->addWidget(toolsPanel);
    toolsPanel->setVisible(false);
    connect(toolsToggle,&QToolButton::toggled,toolsPanel,&QWidget::setVisible);
    scene_=new QGraphicsScene(this);
    scene_->setSceneRect(-650,-450,2050,1300);
    view_=new GraphCanvas(this,scene_);
    view_->setObjectName("materialGraphCanvas");
    auto* workspace=new QSplitter(Qt::Horizontal,this);
    workspace->setObjectName("materialGraphWorkspace");
    // A native non-mutating Find Results dock alongside the graph canvas.
    auto* canvasSplit=new QSplitter(Qt::Vertical,workspace);
    canvasSplit->setObjectName("materialGraphCanvasSplitter");
    canvasSplit->addWidget(view_);
    findPanel_=new QWidget(canvasSplit);
    findPanel_->setObjectName("materialGraphFindResultsPanel");
    auto* findLayout=new QVBoxLayout(findPanel_);
    findLayout->setContentsMargins(6,5,6,5);
    findLayout->setSpacing(4);
    auto* heading=new QLabel("FIND RESULTS  /  expressions, parameters, assets",findPanel_);
    heading->setStyleSheet("color:#a6b9cb;font-weight:700;font-size:11px");
    findLayout->addWidget(heading);
    findQuery_=new QLineEdit(findPanel_);
    findQuery_->setObjectName("materialGraphFindQuery");
    findQuery_->setPlaceholderText("Find name, ID, type, parameter or asset...");
    findQuery_->setClearButtonEnabled(true);
    findLayout->addWidget(findQuery_);
    findResults_=new QTreeWidget(findPanel_);
    findResults_->setObjectName("materialGraphFindResults");
    findResults_->setColumnCount(2);
    findResults_->setHeaderLabels({"Expression / Property","Node ID"});
    findResults_->setRootIsDecorated(false);
    findResults_->setAlternatingRowColors(true);
    findResults_->setMinimumHeight(95);
    findLayout->addWidget(findResults_,1);
    canvasSplit->addWidget(findPanel_);
    canvasSplit->setStretchFactor(0,5);
    canvasSplit->setStretchFactor(1,1);
    canvasSplit->setSizes({680,180});
    findPanel_->hide();
    workspace->addWidget(canvasSplit);
    auto* sidebar=new QWidget(workspace);
    sidebar->setObjectName("materialGraphRightSidebar");
    auto* sidebarLayout=new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(3,3,3,3);
    sidebarLayout->setSpacing(2);
    auto* inspectorTabs=new QTabWidget(sidebar);
    inspectorTabs->setObjectName("materialGraphInspectorTabs");
    sidebarLayout->addWidget(inspectorTabs,1);
    auto* libraryPage=new QWidget(inspectorTabs);
    auto* libraryLayout=new QVBoxLayout(libraryPage);
    libraryLayout->setContentsMargins(3,5,3,4);
    libraryLayout->setSpacing(4);
    auto* detailsPage=new QWidget(inspectorTabs);
    auto* detailsLayout=new QVBoxLayout(detailsPage);
    detailsLayout->setContentsMargins(3,5,3,4);
    detailsLayout->setSpacing(4);
    inspectorTabs->addTab(detailsPage,"Details");
    inspectorTabs->addTab(libraryPage,"Palette");
    auto* libraryTitle=new QLabel("MATERIAL EXPRESSIONS",libraryPage);
    libraryTitle->setStyleSheet("color:#e9c76a;font-weight:600;padding:5px");
    libraryLayout->addWidget(libraryTitle);
    auto* librarySearch=new QLineEdit(libraryPage);
    librarySearch->setObjectName("materialGraphLibrarySearch");
    librarySearch->setPlaceholderText("Search expressions (Space)...");
    librarySearch->setClearButtonEnabled(true);
    libraryLayout->addWidget(librarySearch);
    auto* library=new GraphExpressionPalette(libraryPage);
    library->setObjectName("materialGraphNodeLibrary");
    library->setHeaderHidden(true);
    library->setRootIsDecorated(true);
    library->setIndentation(14);
    library->setMinimumHeight(130);
    libraryLayout->addWidget(library,1);
    auto* detailsTitle=new QLabel("NODE DETAILS",detailsPage);
    detailsTitle->setStyleSheet("color:#e9c76a;font-weight:600;padding:5px");
    detailsLayout->addWidget(detailsTitle);
    auto* detailsScroll=new QScrollArea(detailsPage);
    detailsScroll->setObjectName("materialGraphDetailsPanel");
    detailsScroll->setWidgetResizable(true);
    detailsScroll->setMinimumWidth(225);
    detailsScroll->setMaximumWidth(420);
    detailsScroll->setFrameShape(QFrame::StyledPanel);
    detailsContent_=new QWidget(detailsScroll);
    detailsForm_=new QFormLayout(detailsContent_);
    detailsForm_->setContentsMargins(12,12,12,12);
    detailsForm_->setSpacing(8);
    detailsHint_=new QLabel(detailsContent_);
    detailsHint_->setWordWrap(true);
    detailsScroll->setWidget(detailsContent_);
    auto addLibraryCategory=[library](QString const& title,
        std::initializer_list<char const*> entries) {
        auto* group=new QTreeWidgetItem(library,QStringList{title});
        group->setFlags(Qt::ItemIsEnabled);
        for(auto const* entry:entries) {
            QString const op=QString::fromLatin1(entry);
            auto* item=new QTreeWidgetItem(group,QStringList{
                paletteTitle(op)});
            item->setData(0,Qt::UserRole,op);
            item->setToolTip(0,"Double-click to add this expression to the graph");
        }
        group->setExpanded(true);
    };
    addLibraryCategory("Input / Constants",
        {"parameter","texture","scalar","vector2","vector3","color"});
    addLibraryCategory("Mathematics",
        {"add","subtract","multiply","divide","min","max","power",
         "lerp","clamp","dot","one_minus","saturate","normalize",
         "abs","floor","ceil","frac","sine","cosine","sqrt"});
    addLibraryCategory("Conversions",{"component","cast"});
    addLibraryCategory("Material Attributes / Layers",
        {"make_attributes","get_attribute","set_attributes",
         "blend_attributes","layer_stack","static_switch"});
    addLibraryCategory("Functions",{"function"});
    connect(librarySearch,&QLineEdit::textChanged,this,
        [library](QString const& query) {
        for(int i=0;i<library->topLevelItemCount();++i) {
            auto* category=library->topLevelItem(i);
            bool any=query.trimmed().isEmpty();
            for(int j=0;j<category->childCount();++j) {
                auto* item=category->child(j);
                bool match=query.trimmed().isEmpty() ||
                    item->text(0).contains(query,Qt::CaseInsensitive) ||
                    item->data(0,Qt::UserRole).toString().contains(
                        query,Qt::CaseInsensitive);
                item->setHidden(!match);
                any=any||match;
            }
            category->setHidden(!any);
            if(!query.isEmpty())category->setExpanded(true);
        }
    });
    connect(library,&QTreeWidget::itemDoubleClicked,this,
        [this](QTreeWidgetItem* item,int) {
        auto op=item->data(0,Qt::UserRole).toString();
        if(!op.isEmpty())
            addNode(op,view_->mapToScene(view_->viewport()->rect().center()));
    });
    detailsLayout->addWidget(detailsScroll,1);
    workspace->addWidget(sidebar);
    workspace->setStretchFactor(0,1);
    workspace->setStretchFactor(1,0);
    workspace->setSizes({760,265});
    layout->addWidget(workspace,1);
    message_=new QLabel(this);
    message_->setObjectName("materialGraphStatus");
    message_->setWordWrap(true);
    layout->addWidget(message_);
    stats_=new QLabel(this);
    stats_->setObjectName("materialGraphCompileStats");
    stats_->setStyleSheet("color:#91a9bc;font-size:11px");
    layout->addWidget(stats_);
    connect(scene_,&QGraphicsScene::selectionChanged,
            this,&MaterialGraphEditor::updateNodeDetails);
    connect(previewSelected_,&QCheckBox::toggled,this,
            [this](bool) { updatePreviewSelection(); });
    connect(findButton,&QPushButton::toggled,this,[this](bool open) {
        if(findPanel_)findPanel_->setVisible(open);
        if(open && findQuery_) {
            updateFindResults();
            findQuery_->setFocus();
            findQuery_->selectAll();
        }
    });
    connect(findQuery_,&QLineEdit::textChanged,this,
            &MaterialGraphEditor::updateFindResults);
    connect(findResults_,&QTreeWidget::currentItemChanged,this,
            [this](QTreeWidgetItem* current,QTreeWidgetItem*) {
        if(current && current->flags().testFlag(Qt::ItemIsSelectable))
            focusFindResult(current->data(0,Qt::UserRole).toString());
    });
    connect(frameAll,&QPushButton::clicked,this,&MaterialGraphEditor::focusAll);
    connect(frameSelected,&QPushButton::clicked,
            this,&MaterialGraphEditor::focusSelection);
    connect(snap,&QCheckBox::toggled,this,
            [this](bool checked){snapEnabled_=checked;});
    connect(search_,&QLineEdit::textChanged,this,
            [this](QString const& text){highlightSearch(text);});
    connect(search_,&QLineEdit::returnPressed,this,[this] {
        auto candidate=search_->text().trimmed();
        for(auto const& op:operations) {
            if(op.contains(candidate,Qt::CaseInsensitive) && !candidate.isEmpty()) {
                addNode(op,view_->mapToScene(view_->viewport()->rect().center()));
                search_->clear();return;
            }
        }
    });
    connect(add,&QPushButton::clicked,this,[this] {
        addAt(view_->mapToScene(view_->viewport()->rect().center()));
    });
    connect(remove,&QPushButton::clicked,this,[this]{deleteSelected();});
    connect(groupButton,&QPushButton::clicked,this,[this]{createCommentGroup();});
    connect(back,&QPushButton::clicked,this,[this]{undo();});
    connect(forward,&QPushButton::clicked,this,[this]{redo();});
    connect(reset,&QPushButton::clicked,this,[this] {
        if(functionMode_)setFunctionDocument(functionDefinition_,functionReference_);
        else commit(starter());
    });
    connect(enable,&QPushButton::clicked,this,[this] {
        enabled_=true;
        emit graphChanged();
        QString error;
        if(validate(&error))setMessage("Graph enabled: ready for material compilation.");
        else showDiagnostic(error);
    });
    connect(source,&QPushButton::clicked,this,
            &MaterialGraphEditor::showShaderCode);
    connect(verify,&QPushButton::clicked,this,[this] {
        QString error;
        if(validate(&error))
            setMessage(enabled_?
                "Graph validated by CPU compiler. GPU preview updates on save.":
                "Graph inactive; click Enable Graph to use it.");
        else showDiagnostic(error);
    });
    auto* copyKey=new QShortcut(QKeySequence::Copy,this);
    auto* pasteKey=new QShortcut(QKeySequence::Paste,this);
    auto* deleteKey=new QShortcut(QKeySequence::Delete,view_);
    auto* duplicateKey=new QShortcut(QKeySequence(Qt::CTRL|Qt::Key_D),view_);
    duplicateKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(duplicateKey,&QShortcut::activated,this,
            &MaterialGraphEditor::duplicateSelection);
    auto* findKey=new QShortcut(QKeySequence::Find,this);
    auto* findResultsKey=new QShortcut(
        QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_F),this);
    connect(findResultsKey,&QShortcut::activated,findButton,
            [findButton]{findButton->setChecked(true);});
    auto* spaceKey=new QShortcut(QKeySequence(Qt::Key_Space),view_);
    connect(spaceKey,&QShortcut::activated,librarySearch,
        [librarySearch]{librarySearch->setFocus();librarySearch->selectAll();});
    auto* groupKey=new QShortcut(QKeySequence(Qt::CTRL|Qt::Key_G),this);
    auto* frameKey=new QShortcut(QKeySequence(Qt::Key_F),view_);
    auto* allKey=new QShortcut(QKeySequence(Qt::Key_Home),view_);
    connect(frameKey,&QShortcut::activated,this,
            &MaterialGraphEditor::focusSelection);
    connect(allKey,&QShortcut::activated,this,
            &MaterialGraphEditor::focusAll);
    connect(groupKey,&QShortcut::activated,this,[this]{createCommentGroup();});
    connect(copyKey,&QShortcut::activated,this,[this]{copySelection();});
    connect(pasteKey,&QShortcut::activated,this,[this]{pasteSelection();});
    connect(deleteKey,&QShortcut::activated,this,[this]{deleteSelected();});
    connect(findKey,&QShortcut::activated,this,[this]{search_->setFocus();search_->selectAll();});
    auto* undoKey=new QShortcut(QKeySequence::Undo,this);
    auto* redoKey=new QShortcut(QKeySequence::Redo,this);
    connect(undoKey,&QShortcut::activated,this,[this]{undo();});
    connect(redoKey,&QShortcut::activated,this,[this]{redo();});
    draw();
    view_->centerOn(190,180);
    setMessage(enabled_?"Drag a pin to another pin. Double-click nodes to edit values."
                       :"Default graph preview. Click Enable Graph to save it.");
}

MaterialGraphEditor::~MaterialGraphEditor() {
    // QGraphicsScene::clear()/destruction emits selectionChanged while
    // QObject children outlive this class's C++ members. Disconnect before
    // graphics_ and detailsForm_ are destroyed to avoid UAF on shutdown.
    if(scene_) {
        QObject::disconnect(scene_,nullptr,this,nullptr);
        QSignalBlocker guard(scene_);
        scene_->clear();
    }
    pins_.clear();graphics_.clear();groupGraphics_.clear();wires_.clear();
}
void MaterialGraphEditor::applyNodeDetail(QString const& id,QString const& field,
                                          QJsonValue const& value) {
    auto next=withPositions();
    auto nodes=next.value("nodes").toArray();
    bool changed=false;
    for(int i=0;i<nodes.size();++i) {
        auto node=nodes[i].toObject();
        if(node.value("id").toString()!=id)continue;
        if(node.value(field)==value)return;
        // Do not create unknown attributes in the serialized graph.
        if(field!="value" && field!="parameter" && field!="slot" &&
           field!="component" && field!="to" && field!="output" &&
           field!="attribute" && field!="layers")return;
        node[field]=value;
        nodes.replace(i,node);
        changed=true;
        break;
    }
    if(!changed)return;
    next["nodes"]=nodes;
    commit(next);
    // Preserve the edited selection during the graph's visual rebuild.
    if(auto* item=graphics_.value(id,nullptr)) {
        QSignalBlocker block(scene_);
        item->setSelected(true);
    }
    updateNodeDetails();
}
void MaterialGraphEditor::updateFindResults() {
    if(!findResults_ || !findQuery_)return;
    QSignalBlocker block(findResults_);
    findResults_->clear();
    const QString query=findQuery_->text().trimmed();
    int matched=0;
    for(auto const& raw:document_.value("nodes").toArray()) {
        auto const node=raw.toObject();
        auto const id=node.value("id").toString();
        if(id.isEmpty())continue;
        const QString title=nodeTitle(node);
        const QString fields=QStringList{
            title,id,node.value("op").toString(),
            node.value("parameter").toString(),
            node.value("slot").toString(),
            node.value("path").toString(),
            node.value("output").toString(),
            node.value("component").toString(),
            node.value("to").toString()}.join(' ');
        if(!query.isEmpty() &&
           !fields.contains(query,Qt::CaseInsensitive))continue;
        auto* row=new QTreeWidgetItem(findResults_,{title,id});
        row->setData(0,Qt::UserRole,id);
        row->setToolTip(0,"Select this result to frame its live graph node.");
        if(++matched==500)break; // bounded UI work on very large graphs
    }
    if(matched==0) {
        auto* empty=new QTreeWidgetItem(findResults_,
            {"No matching expressions",""});
        empty->setFlags(Qt::ItemIsEnabled);
    }
}
void MaterialGraphEditor::focusFindResult(QString const& nodeId) {
    if(nodeId.isEmpty() || !view_ || !scene_)return;
    auto* item=graphics_.value(nodeId,nullptr);
    if(!item)return; // stale search result after a graph mutation
    scene_->clearSelection();
    item->setSelected(true);
    view_->centerOn(item->sceneBoundingRect().center());
}
void MaterialGraphEditor::focusSelection() {
    QRectF bounds;
    bool found=false;
    for(auto const* item:scene_->selectedItems()) {
        if(!found){bounds=item->sceneBoundingRect();found=true;}
        else bounds=bounds.united(item->sceneBoundingRect());
    }
    if(!found) {focusAll();return;}
    view_->fitInView(bounds.adjusted(-75,-75,75,75),Qt::KeepAspectRatio);
}
void MaterialGraphEditor::focusAll() {
    QRectF bounds=scene_->itemsBoundingRect();
    if(!bounds.isValid()||bounds.isEmpty())return;
    view_->fitInView(bounds.adjusted(-110,-100,110,100),Qt::KeepAspectRatio);
}
void MaterialGraphEditor::updateNodeDetails() {
    updatePreviewSelection();
    if(!detailsForm_ || !detailsContent_)return;
    while(detailsForm_->rowCount()>0)detailsForm_->removeRow(0);
    QString id;
    for(auto it=graphics_.constBegin();it!=graphics_.constEnd();++it) {
        if(it.value()->isSelected()) {id=it.key();break;}
    }
    if(id.isEmpty()) {
        auto* help=new QLabel(
            "Select a graph node to edit its parameters here.\n"
            "Drag pins to connect, middle-drag to pan, F to frame "
            "selection and Home to frame all nodes.",detailsContent_);
        help->setObjectName("materialGraphDetailsHelp");
        help->setWordWrap(true);
        detailsForm_->addRow(help);
        return;
    }
    QJsonObject node;
    for(auto const& raw:document_.value("nodes").toArray()) {
        auto candidate=raw.toObject();
        if(candidate.value("id").toString()==id) {
            node=candidate;break;
        }
    }
    if(node.isEmpty())return;
    auto const op=node.value("op").toString();
    auto* heading=new QLabel(nodeTitle(node),detailsContent_);
    heading->setObjectName("materialGraphSelectedNode");
    heading->setWordWrap(true);
    heading->setStyleSheet("font-size:13px;font-weight:600;color:#e4d0a2");
    detailsForm_->addRow(heading);
    auto* identifier=new QLabel("Entity: "+id+"  |  "+sourceTypeLabel(node),
                                detailsContent_);
    identifier->setWordWrap(true);
    identifier->setStyleSheet("color:#a4b4c5");
    detailsForm_->addRow(identifier);
    // Queue edits because an immediate commit rebuilds the QGraphicsScene
    // and details panel, deleting the widget that emitted editingFinished.
    auto deferred=[this,id](QString key,QJsonValue value) {
        QTimer::singleShot(0,this,[this,id,key=std::move(key),
                                   value=std::move(value)] {
            applyNodeDetail(id,key,value);
        });
    };
    auto choice=[&](QString field,QStringList const& values,QString label) {
        auto* combo=new QComboBox(detailsContent_);
        combo->setObjectName("materialGraphDetail_"+field);
        combo->addItems(values);
        auto idx=combo->findText(node.value(field).toString());
        combo->setCurrentIndex(idx>=0?idx:0);
        detailsForm_->addRow(label,combo);
        connect(combo,&QComboBox::currentTextChanged,this,
                [deferred,field](QString const& value) {
                    deferred(field,value);
                });
    };
    if(op=="parameter")choice("parameter",parameters,"Parameter");
    if(op=="texture")choice("slot",textureSlots,"Texture slot");
    if(op=="component")
        choice("component",{"x","y","z","w"},"Component");
    if(op=="get_attribute")
        choice("attribute",materialOutputs.mid(0,9),"Attribute");
    if(op=="get_attribute")
        choice("attribute",materialOutputs.mid(0,9),"Attribute");
    if(op=="cast")
        choice("to",{"scalar","vector2","vector3","vector4"},"Output type");
    if(op=="function") {
        auto const source=functionDescriptor(node.value("path").toString());
        QStringList outputs;
        for(auto const& raw:source.value("outputs").toArray())
            outputs.append(raw.toObject().value("name").toString());
        if(!outputs.isEmpty())choice("output",outputs,"Function output");
        auto* file=new QLabel(node.value("path").toString(),detailsContent_);
        file->setWordWrap(true);
        detailsForm_->addRow("Function",file);
    }
    if(op=="layer_stack") {
        auto const layers=node.value("layers").toArray();
        auto* help=new QLabel(
            "Layer order is bottom to top. Each layer is a material-attribute "
            "bundle; optional masks blend it over the preceding layers. "
            "Changes are stored in the YMAT graph and participate in Undo/Redo.",
            detailsContent_);
        help->setWordWrap(true);
        detailsForm_->addRow(help);
        QStringList attributeNodes,numericNodes;
        for(auto const& value:document_.value("nodes").toArray()) {
            auto const candidate=value.toObject();
            auto const key=candidate.value("id").toString();
            if(key==id || key.isEmpty())continue;
            auto const type=sourceTypeLabel(candidate);
            if(type=="Attributes"||
               candidate.value("op").toString()=="static_switch")
                attributeNodes.append(key);
            else numericNodes.append(key);
        }
        auto editLayer=[deferred,layers](int index,QString key,QJsonValue value) {
            auto changed=layers;
            if(index<0 || index>=changed.size())return;
            auto entry=changed[index].toObject();
            entry[key]=value;
            changed[index]=entry;
            deferred("layers",changed);
        };
        auto chooseNode=[&](QString const& label,QString const& value,
                           QStringList const& options,int index,
                           QString field) {
            auto* combo=new QComboBox(detailsContent_);
            combo->setObjectName("materialLayer_"+field+"_"+QString::number(index));
            combo->addItem("None",QString{});
            for(auto const& entry:options)combo->addItem(entry,entry);
            auto const selected=combo->findData(value);
            combo->setCurrentIndex(std::max(0,selected));
            detailsForm_->addRow(label,combo);
            connect(combo,QOverload<int>::of(&QComboBox::currentIndexChanged),
                    this,[combo,index,field,editLayer](int) {
                editLayer(index,field,combo->currentData().toString());
            });
        };
        for(int i=0;i<layers.size();++i) {
            auto const entry=layers[i].toObject();
            auto* row=new QWidget(detailsContent_);
            auto* buttons=new QHBoxLayout(row);
            buttons->setContentsMargins(0,0,0,0);
            auto* enabled=new QCheckBox(
                "Layer "+QString::number(i+1),row);
            enabled->setObjectName("materialLayerEnabled_"+QString::number(i));
            enabled->setChecked(entry.value("enabled").toBool(true));
            buttons->addWidget(enabled);
            connect(enabled,&QCheckBox::toggled,this,
                    [editLayer,i](bool state){
                editLayer(i,"enabled",state);
            });
            auto* up=new QPushButton("Up",row);
            auto* down=new QPushButton("Down",row);
            auto* remove=new QPushButton("Remove",row);
            up->setEnabled(i>0);
            down->setEnabled(i+1<layers.size());
            for(auto* button:{up,down,remove})buttons->addWidget(button);
            auto reorder=[deferred,layers,i](int destination) {
                if(destination<0||destination>=layers.size())return;
                auto changed=layers;
                auto item=changed[i];changed.removeAt(i);
                changed.insert(destination,item);
                deferred("layers",changed);
            };
            connect(up,&QPushButton::clicked,this,
                    [reorder,i]{reorder(i-1);});
            connect(down,&QPushButton::clicked,this,
                    [reorder,i]{reorder(i+1);});
            connect(remove,&QPushButton::clicked,this,
                    [deferred,layers,i] {
                auto changed=layers;
                changed.removeAt(i);
                deferred("layers",changed);
            });
            detailsForm_->addRow(row);
            chooseNode("Attributes",entry.value("node").toString(),
                       attributeNodes,i,"node");
            chooseNode("Blend Mask",entry.value("mask").toString(),
                       numericNodes,i,"mask");
        }
        auto* addLayer=new QPushButton("Add Material Layer",detailsContent_);
        addLayer->setObjectName("materialGraphAddLayer");
        detailsForm_->addRow(addLayer);
        connect(addLayer,&QPushButton::clicked,this,[deferred,layers] {
            auto changed=layers;
            if(changed.size()>=32)return;
            changed.append(QJsonObject{{"node",""},{"enabled",true}});
            deferred("layers",changed);
        });
    }
    if(op=="static_switch") {
        auto* enabled=new QCheckBox("Use A / True branch",detailsContent_);
        enabled->setObjectName("materialGraphStaticSwitchValue");
        enabled->setChecked(node.value("value").toBool(false));
        detailsForm_->addRow("Default state",enabled);
        connect(enabled,&QCheckBox::toggled,this,
                [deferred](bool checked){deferred("value",checked);});
        auto* name=new QLineEdit(node.value("parameter").toString(),detailsContent_);
        name->setObjectName("materialGraphStaticSwitchParameter");
        name->setPlaceholderText("Optional static parameter name");
        detailsForm_->addRow("Parameter",name);
        connect(name,&QLineEdit::editingFinished,this,
                [name,deferred]{deferred("parameter",name->text().trimmed());});
    }
    if(op=="scalar") {
        auto* control=new QDoubleSpinBox(detailsContent_);
        control->setObjectName("materialGraphDetailScalar");
        control->setRange(-64.,64.);
        control->setDecimals(5);
        control->setSingleStep(.05);
        control->setValue(node.value("value").toDouble(.5));
        detailsForm_->addRow("Value",control);
        connect(control,&QDoubleSpinBox::editingFinished,this,
                [control,deferred] {deferred("value",control->value());});
    }
    if(op=="vector2"||op=="vector3"||op=="color") {
        int const size=op=="vector2"?2:op=="vector3"?3:4;
        auto const initial=node.value("value").toArray();
        auto* row=new QWidget(detailsContent_);
        auto* line=new QHBoxLayout(row);
        line->setContentsMargins(0,0,0,0);
        line->setSpacing(3);
        for(int i=0;i<size;++i) {
            auto* control=new QDoubleSpinBox(row);
            control->setObjectName("materialGraphDetailChannel"+QString::number(i));
            control->setDecimals(4);
            control->setRange(op=="color"?0.:-64.,op=="color"?1.:64.);
            control->setSingleStep(op=="color"?.02:.1);
            control->setValue(i<initial.size()?initial[i].toDouble():0.);
            control->setPrefix(QString("RGBA").mid(i,1)+":");
            line->addWidget(control,1);
            connect(control,&QDoubleSpinBox::editingFinished,this,
                    [this,id,i,control] {
                double const updated=control->value();
                QTimer::singleShot(0,this,[this,id,i,updated] {
                    for(auto const& raw:document_.value("nodes").toArray()) {
                        auto n=raw.toObject();
                        if(n.value("id").toString()!=id)continue;
                        auto components=n.value("value").toArray();
                        if(components.size()>i) {
                            components[i]=updated;
                            applyNodeDetail(id,"value",components);
                        }
                        break;
                    }
                });
            });
        }
        detailsForm_->addRow("Channels",row);
        if(op=="color") {
            auto* swatch=new QPushButton("Choose Color...",detailsContent_);
            swatch->setObjectName("materialGraphChooseColor");
            detailsForm_->addRow(swatch);
            connect(swatch,&QPushButton::clicked,this,[this,id] {
                for(auto const& raw:document_.value("nodes").toArray()) {
                    auto n=raw.toObject();
                    if(n.value("id").toString()!=id)continue;
                    auto components=n.value("value").toArray();
                    QColor previous(Qt::white);
                    if(components.size()==4)
                        previous.setRgbF(components[0].toDouble(),
                            components[1].toDouble(),
                            components[2].toDouble(),
                            components[3].toDouble());
                    auto selected=QColorDialog::getColor(
                        previous,this,"Material Color",QColorDialog::ShowAlphaChannel);
                    if(selected.isValid()) {
                        QJsonArray next{selected.redF(),selected.greenF(),
                                        selected.blueF(),selected.alphaF()};
                        QTimer::singleShot(0,this,[this,id,next] {
                            applyNodeDetail(id,"value",next);
                        });
                    }
                    break;
                }
            });
        }
    }
    if(auto inputs=nodeInputs(node);!inputs.isEmpty()) {
        auto* hint=new QLabel("Inputs: "+inputs.join(", ")+
            "\nDrag typed pins in the graph to change connections.",
            detailsContent_);
        hint->setWordWrap(true);
        detailsForm_->addRow(hint);
    }
}

void MaterialGraphEditor::commit(QJsonObject const& next) {
    auto previous=withPositions();
    if(next==previous) {
        enabled_=true;return;
    }
    if(undo_.size()>=80)undo_.removeFirst();
    undo_.push_back(previous);
    redo_.clear();
    document_=next;
    enabled_=true;
    gpuNodePreviews_.clear();
    gpuNodeAtlasRegions_.clear();
    gpuNodeAtlases_.clear();
    nodeErrorId_.clear();nodeErrorText_.clear();
    draw();
    emit graphChanged();
    setMessage("Graph updated. Validate before saving.");
}
void MaterialGraphEditor::undo() {
    if(undo_.isEmpty())return;
    redo_.push_back(withPositions());
    document_=undo_.takeLast();
    gpuNodePreviews_.clear();
    gpuNodeAtlasRegions_.clear();
    gpuNodeAtlases_.clear();
    nodeErrorId_.clear();nodeErrorText_.clear();
    draw();
    emit graphChanged();
    setMessage("Undo graph edit.");
}
void MaterialGraphEditor::redo() {
    if(redo_.isEmpty())return;
    undo_.push_back(withPositions());
    document_=redo_.takeLast();
    gpuNodePreviews_.clear();
    gpuNodeAtlasRegions_.clear();
    gpuNodeAtlases_.clear();
    nodeErrorId_.clear();nodeErrorText_.clear();
    draw();
    emit graphChanged();
    setMessage("Redo graph edit.");
}
void MaterialGraphEditor::draw() {
    drawing_=true;
    QSignalBlocker sceneChangeBlocker(scene_);
    pins_.clear();graphics_.clear();groupGraphics_.clear();wires_.clear();
    scene_->clear();
    auto addText=[](QGraphicsItem* owner,QString const& text,qreal x,qreal y,
                    QColor color=QColor("#d7e2ea")) {
        auto* label=new QGraphicsSimpleTextItem(text,owner);
        label->setBrush(color);label->setPos(x,y);
    };
    auto addPin=[this](QGraphicsRectItem* box,QString node,QString field,
                       bool isSource,qreal x,qreal y,QString type) {
        auto* circle=new QGraphicsEllipseItem(-6,-6,12,12,box);
        circle->setPos(x,y);
        circle->setZValue(4);
        circle->setPen(QPen(typeColor(type).lighter(135),2.0));
        circle->setBrush(QColor("#161c25"));
        circle->setToolTip((isSource?"Output: ":"Input: ")+type+
            (isSource?". Drag to another pin.":
            ". Drop an output here; right-click to disconnect."));
        pins_.push_back({node,field,isSource,circle});
    };
    auto groups=document_.value("groups").toArray();
    for(auto const& raw:groups) {
        auto const desc=raw.toObject();
        QString const id=desc.value("id").toString();
        if(id.isEmpty()||groupGraphics_.contains(id))continue;
        qreal width=std::clamp(desc.value("w").toDouble(360.),180.,1400.);
        qreal height=std::clamp(desc.value("h").toDouble(220.),95.,1100.);
        auto* box=scene_->addRect(0,0,width,height,
            QPen(QColor("#697792"),1.5,Qt::DashLine),
            QBrush(QColor(38,51,74,130)));
        box->setFlag(QGraphicsItem::ItemIsMovable,true);
        box->setFlag(QGraphicsItem::ItemIsSelectable,true);
        box->setZValue(1);
        box->setPos(desc.value("x").toDouble(),desc.value("y").toDouble());
        addText(box,desc.value("title").toString("Comment Group").left(48),12,7,
                QColor("#c4d5ea"));
        groupGraphics_.insert(id,box);
    }
    auto nodes=document_.value("nodes").toArray();
    for(auto const& raw:nodes) {
        auto const item=raw.toObject();
        QString id=item.value("id").toString();
        QString op=item.value("op").toString();
        auto in=nodeInputs(item);
        qreal height=std::max<qreal>(86,58+in.size()*28);
        if(op=="texture")height=std::max<qreal>(height,196);
        if(material_visual::has_literal_preview(op))
            height=std::max<qreal>(height,168);
        auto* box=new material_visual::ExpressionCard(
            QRectF(0,0,212,height),item);
        scene_->addItem(box);
        box->setFlag(QGraphicsItem::ItemIsMovable,true);
        box->setFlag(QGraphicsItem::ItemIsSelectable,true);
        box->setFlag(QGraphicsItem::ItemSendsGeometryChanges,true);
        box->setZValue(2);
        box->setPos(item.value("x").toDouble(0),item.value("y").toDouble(0));
        box->setToolTip("Double click to edit; Delete removes selected node");
        // Rounded, layered Slate-style expression cards with type-category
        // headers and literal thumbnails, implemented entirely in Qt.
        auto* heading=new QGraphicsSimpleTextItem(
            nodeTitle(item).left(28),box);
        auto headingFont=heading->font();
        headingFont.setPointSize(9);
        headingFont.setWeight(QFont::DemiBold);
        heading->setFont(headingFont);
        heading->setBrush(QColor("#eaf0f7"));
        heading->setPos(10,5);
        addText(box,id,12,height-22,QColor("#79909f"));
        addPin(box,id,op=="texture"?"rgba":QString{},true,212,44,
               op=="function"||op=="function_input"||op=="static_switch"?
               nodePinType(item,{}):sourceTypeLabel(item));
        addText(box,material_visual::output_label(op),155,36,
                typeColor(sourceTypeLabel(item)));
        if(op=="texture") {
            constexpr char const* channels[]={"r","g","b","a"};
            for(int c=0;c<4;++c) {
                auto const port=QString::fromLatin1(channels[c]);
                auto const y=qreal(65+c*22);
                addPin(box,id,port,true,212,y,"Scalar");
                addText(box,port.toUpper(),185,y-9,
                        typeColor("Scalar"));
            }
        }
        for(int j=0;j<in.size();++j) {
            qreal y=44+j*28;
            QString required=op=="function"?nodePinType(item,in[j]):
               op=="dot"||op=="normalize"?"Vector":
               op=="component"?"Vector":nodePinType(item,in[j]);
            addPin(box,id,in[j],false,0,y,required);
            addText(box,in[j].toUpper(),12,y-10,QColor("#adcdd3"));
        }
        box->setData(0,id);
        if(previewSelected_ && previewSelected_->isChecked() &&
           id==previewNode_)box->setData(1,true);
        graphics_.insert(id,box);
        if(gpuNodeAtlases_.contains(id) && gpuNodeAtlasRegions_.contains(id))
            box->setGpuExpressionAtlas(gpuNodeAtlases_.value(id),gpuNodeAtlasRegions_.value(id));
        else if(auto const image=gpuNodePreviews_.value(id);!image.isNull())
            box->setGpuExpressionPreview(image);
    }
    // Each node belongs to at most one frame; children move with the frame.
    QSet<QString> grouped;
    for(auto const& raw:groups) {
        auto const desc=raw.toObject();
        auto* frame=groupGraphics_.value(desc.value("id").toString(),nullptr);
        if(!frame)continue;
        for(auto const& member:desc.value("members").toArray()) {
            QString const id=member.toString();
            auto* node=graphics_.value(id,nullptr);
            if(!node||grouped.contains(id))continue;
            QPointF absolute=node->scenePos();
            node->setParentItem(frame);
            node->setPos(absolute-frame->scenePos());
            grouped.insert(id);
        }
    }
    // Material Function output pins are derived from the selected asset's
    // typed signature; material outputs remain the existing five slots.
    auto names=outputNames();
    auto* output=new material_visual::ExpressionCard(
        QRectF(0,0,220,std::max(95,65+30*int(names.size()))),
        QJsonObject{{"op","material_output"}});
    scene_->addItem(output);
    output->setPos(625,80);
    output->setZValue(2);
    output->setToolTip(
        "Material root outputs: PBR surface channels and shading parameters");
    auto* rootTitle=new QGraphicsSimpleTextItem(
        functionMode_?"Function Outputs":"Material Output",output);
    auto titleFont=rootTitle->font();
    titleFont.setPointSize(10);
    titleFont.setBold(true);
    rootTitle->setFont(titleFont);
    rootTitle->setBrush(QColor("#f5e5c7"));
    rootTitle->setPos(14,7);
    for(int i=0;i<names.size();++i) {
        int y=60+i*30;
        addPin(output,{},names[i],false,0,y,outputType(names[i]));
        addText(output,names[i].toUpper(),14,y-11);
        if(names[i]=="ambient_occlusion"||names[i]=="clearcoat"||names[i]=="sheen")
            pins_.back().item->setToolTip("Extended GBuffer V2 output (D3D12/Vulkan deferred); forward renderers use defaults.");
    }
    refreshWires();
    updateTextureCards();
    updateFindResults();
    if(stats_)stats_->setText(QString("Nodes: %1  |  Links: %2  |  Comment groups: %3  |  Zoom: wheel | Pan: RMB/MMB | Add: Space/Tab or hold key + left-click | Duplicate: Ctrl+D | Frame: F/Home")
        .arg(nodes.size()).arg(wires_.size()).arg(groups.size()));
    updateNodeDetails();
    if(!nodeErrorId_.isEmpty()) {
        if(auto* item=graphics_.value(nodeErrorId_,nullptr)) {
            item->setPen(QPen(QColor("#f16c76"),2.6));
            item->setToolTip(nodeErrorText_);
        }
    }
    if(!previewNode_.isEmpty() && !graphics_.contains(previewNode_))
        previewNode_.clear();
    updateNodeDetails();
    drawing_=false;
    if(search_)highlightSearch(search_->text());
}
void MaterialGraphEditor::refreshWires() {
    for(auto* path:wires_){scene_->removeItem(path);delete path;}
    wires_.clear();
    auto wire=[this](QString const& source,QString const& target,QString const& input) {
        QGraphicsEllipseItem *from=nullptr,*to=nullptr;
        auto const node=sourceNodeId(source);
        auto const port=sourceOutputPort(source);
        for(auto const& p:pins_) {
            if(p.source && p.node==node &&
               (p.input==port || (port.isEmpty() && p.input=="rgba")))
                from=p.item;
            if(!p.source && p.node==target && p.input==input)to=p.item;
        }
        if(!from || !to)return;
        QColor tint=from->pen().color();
        if(!tint.isValid())tint=QColor("#c8cdd3");
        QPen stroke(tint,2.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
        auto* edge=scene_->addPath(wirePath(from->scenePos(),to->scenePos()),
            stroke);
        edge->setZValue(0);
        wires_.push_back(edge);
    };
    auto nodes=withPositions().value("nodes").toArray();
    for(auto const& raw:nodes) {
        auto node=raw.toObject();
        auto id=node.value("id").toString();
        for(auto const& input:nodeInputs(node)) {
            auto from=node.value("op").toString()=="function"?
                node.value("inputs").toObject().value(input).toString():
                node.value(input).toString();
            if(!from.isEmpty())wire(from,id,input);
        }
    }
    auto outputs=document_.value("outputs").toObject();
    for(auto const& field:outputNames()) {
        auto source=outputs.value(field).toString();
        if(!source.isEmpty())wire(source,{},field);
    }
}
int MaterialGraphEditor::pinAt(QPointF position) const {
    for(int i=0;i<pins_.size();++i)
        if(QLineF(position,pins_[i].item->scenePos()).length()<13)return i;
    return -1;
}
bool MaterialGraphEditor::wouldCycle(QString const& source,
                                     QString const& destination) const {
    if(sourceNodeId(source)==destination)return true;
    QHash<QString,QJsonObject> nodes;
    for(auto const& entry:document_.value("nodes").toArray()) {
        auto obj=entry.toObject();nodes.insert(obj.value("id").toString(),obj);
    }
    QSet<QString> visited;
    std::function<bool(QString const&)> traverse=[&](QString const& id)->bool {
        if(sourceNodeId(id)==destination)return true;
        if(visited.contains(id))return false;
        visited.insert(id);
        auto node=nodes.value(id);
        for(auto const& input:nodeInputs(node)) {
            auto child=node.value("op").toString()=="function"?
                node.value("inputs").toObject().value(input).toString():
                node.value(input).toString();
            if(!child.isEmpty() && traverse(sourceNodeId(child)))return true;
        }
        return false;
    };
    return traverse(source);
}
void MaterialGraphEditor::connectPins(int a,int b) {
    if(a<0 || b<0 || a>=pins_.size() || b>=pins_.size())return;
    Pin const source=pins_[a].source?pins_[a]:pins_[b];
    Pin const destination=pins_[a].source?pins_[b]:pins_[a];
    if(!source.source || destination.source)return;
    if(!destination.node.isEmpty() && wouldCycle(source.node,destination.node)) {
        setMessage("Connection rejected: material graph cannot contain a cycle.",true);
        return;
    }
    auto next=withPositions();
    if(destination.node.isEmpty()) {
        auto outputs=next.value("outputs").toObject();
        // As in UE's Use Material Attributes mode, one attribute bundle
        // drives all PBR pins. Switching modes must not retain the
        // starter graph's Base Color link as a hidden override.
        if(destination.input=="material_attributes") {
            for(auto const& name:materialOutputs)
                if(name!="material_attributes")outputs.remove(name);
        }else outputs.remove("material_attributes");
        outputs[destination.input]=source.node+
            ((source.input.isEmpty()||source.input=="rgba")?
              QString{}:"."+source.input);
        next["outputs"]=outputs;
    }else {
        auto nodes=next.value("nodes").toArray();
        for(int i=0;i<nodes.size();++i) {
            auto node=nodes[i].toObject();
            if(node.value("id").toString()!=destination.node)continue;
            if(node.value("op").toString()=="function") {
                auto bound=node.value("inputs").toObject();
                bound[destination.input]=source.node+
                    ((source.input.isEmpty()||source.input=="rgba")?
                     QString{}:"."+source.input);
                node["inputs"]=bound;
            }else node[destination.input]=source.node+
                ((source.input.isEmpty()||source.input=="rgba")?
                 QString{}:"."+source.input);
            nodes.replace(i,node);break;
        }
        next["nodes"]=nodes;
    }
    {
        QJsonObject sourceNode,targetNode;
        for(auto const& raw:next.value("nodes").toArray()) {
            auto const n=raw.toObject();
            if(n.value("id").toString()==source.node)sourceNode=n;
            if(n.value("id").toString()==destination.node)targetNode=n;
        }
        QString const actual=(sourceNode.value("op").toString()=="texture" &&
                              !source.input.isEmpty() &&
                              source.input!="rgba")?"Scalar":
            (nodePinType(sourceNode,{})=="Numeric"?
             sourceTypeLabel(sourceNode):nodePinType(sourceNode,{}));
        QString const expected=destination.node.isEmpty()?
            outputType(destination.input):nodePinType(targetNode,destination.input);
        auto const op=targetNode.value("op").toString();
        bool const allowedSwitch=(op=="static_switch" &&
                                  destination.input=="a" ||
                                  op=="static_switch" &&
                                  destination.input=="b");
        if(op=="static_switch" &&
           (destination.input=="a"||destination.input=="b")) {
            auto const other=targetNode.value(
                destination.input=="a"?"b":"a").toString();
            for(auto const& raw:next.value("nodes").toArray()) {
                auto const candidate=raw.toObject();
                if(candidate.value("id").toString()!=other)continue;
                auto const otherType=nodePinType(candidate,{} )=="Numeric"?
                    sourceTypeLabel(candidate):nodePinType(candidate,{});
                if((otherType=="Attributes")!=(actual=="Attributes")) {
                    setMessage("Static Switch requires both branches to have "
                               "the same semantic type.",true);
                    return;
                }
            }
        }
        if((actual=="Attributes")!=(expected=="Attributes") &&
           !(allowedSwitch && expected=="Numeric")) {
            setMessage("Connection rejected: Material Attributes can only connect "
                       "to attribute pins or a Static Switch. Use Get Material "
                       "Attribute to expose a numeric PBR channel.",true);
            return;
        }
    }
    if(!destination.node.isEmpty() || functionMode_) {
        QJsonArray const nodes=next.value("nodes").toArray();
        int sourceWidth=estimatedWidth(nodes,source.node+
            ((source.input.isEmpty()||source.input=="rgba")?
             QString{}:"."+source.input));
        if(sourceWidth==0) {
            for(auto const& raw:nodes) {
                auto const src=raw.toObject();
                if(src.value("id").toString()!=source.node)continue;
                auto type=nodePinType(src,{});
                sourceWidth=type=="Scalar"?1:type=="Vector2"?2:
                            type=="Vector3"?3:type=="Vector4"?4:0;
                break;
            }
        }
        if(destination.node.isEmpty()) {
            QString const to=outputType(destination.input);
            int const expected=to=="Scalar"?1:to=="Vector2"?2:
                               to=="Vector3"?3:to=="Vector4"?4:0;
            if(expected>0 && sourceWidth>0 && sourceWidth!=expected) {
                setMessage("Function output type mismatch. Insert an explicit Cast.",true);
                return;
            }
            commit(next);
            return;
        }
        QJsonObject target;
        for(auto const& raw:nodes) {
            if(raw.toObject().value("id").toString()==destination.node) {
                target=raw.toObject();break;
            }
        }
        QString const op=target.value("op").toString();
        auto incompatible=[&](QString const& otherInput) {
            int const other=estimatedWidth(nodes,target.value(otherInput).toString());
            return sourceWidth>1 && other>1 && sourceWidth!=other;
        };
        bool bad=false;
        if(op=="function") {
            auto expected=nodePinType(target,destination.input);
            QString actual=sourceWidth==1?"Scalar":
                           sourceWidth==2?"Vector2":
                           sourceWidth==3?"Vector3":
                           sourceWidth==4?"Vector4":"Numeric";
            if(actual=="Numeric") {
                for(auto const& raw:nodes) {
                    auto sourceNode=raw.toObject();
                    if(sourceNode.value("id").toString()==source.node &&
                       sourceNode.value("op").toString()=="function") {
                        actual=nodePinType(sourceNode,{});
                        break;
                    }
                }
            }
            bad=expected!="Numeric" && actual!="Numeric" &&
                actual!=expected;
        }
        if(op=="dot") {
            bad=sourceWidth==1 || incompatible(
                destination.input=="a"?"b":"a");
        }else if(op=="add"||op=="multiply"||op=="subtract"||
                 op=="divide"||op=="min"||op=="max"||op=="power"||
                 op=="lerp"||op=="clamp") {
            if(destination.input=="a")bad=incompatible("b");
            else if(destination.input=="b")bad=incompatible("a");
            if((op=="lerp"||op=="clamp") && destination.input=="t") {
                int const base=estimatedWidth(nodes,target.value("a").toString());
                bad=sourceWidth>1 && base>1 && sourceWidth!=base;
            }
        }else if(op=="normalize")bad=sourceWidth==1;
        else if(op=="component") {
            int const channel=QString("xyzw").indexOf(
                target.value("component").toString());
            bad=sourceWidth>0 && channel>=sourceWidth;
        }
        if(bad) {
            setMessage("Connection rejected: pin vector types are incompatible. "
                       "Insert Cast to convert explicitly.",true);
            return;
        }
    }
    commit(next);
}
void MaterialGraphEditor::disconnectPin(int index) {
    if(index<0 || index>=pins_.size() || pins_[index].source)return;
    Pin const p=pins_[index];
    auto next=withPositions();
    if(p.node.isEmpty()) {
        auto outputs=next.value("outputs").toObject();
        outputs.remove(p.input);next["outputs"]=outputs;
    }else {
        auto nodes=next.value("nodes").toArray();
        for(int i=0;i<nodes.size();++i) {
            auto node=nodes[i].toObject();
            if(node.value("id").toString()!=p.node)continue;
            if(node.value("op").toString()=="function") {
                auto bound=node.value("inputs").toObject();
                bound.remove(p.input);
                node["inputs"]=bound;
            }else node.remove(p.input);
            nodes.replace(i,node);break;
        }
        next["nodes"]=nodes;
    }
    commit(next);
}
QString MaterialGraphEditor::nodeAt(QPointF position) const {
    for(auto it=graphics_.cbegin();it!=graphics_.cend();++it)
        if(it.value()->sceneBoundingRect().contains(position))return it.key();
    return {};
}
void MaterialGraphEditor::moveFinished() {
    if(snapEnabled_) {
        auto snap=[](qreal x) {return std::round(x/16.)*16.;};
        auto alignItem=[&](QGraphicsRectItem* item) {
            if(!item->isSelected())return;
            auto const p=item->scenePos();
            item->setPos(item->pos()+QPointF(snap(p.x())-p.x(),
                                              snap(p.y())-p.y()));
        };
        for(auto* item:graphics_)alignItem(item);
        for(auto* item:groupGraphics_)alignItem(item);
    }
    auto next=withPositions();
    if(next==document_)return;
    if(undo_.size()>=80)undo_.removeFirst();
    undo_.push_back(document_);
    redo_.clear();
    document_=next;
    enabled_=true;
    refreshWires();
    emit graphChanged();
}
void MaterialGraphEditor::addNode(QString const& op,QPointF position) {
    auto next=withPositions();
    auto nodes=next.value("nodes").toArray();
    if(nodes.size()>=int(northstarcpp::material_graph_limits::max_nodes)) {setMessage("Material Graph exceeds configured node count.",true);return;}
    QSet<QString> ids;
    for(auto const& raw:nodes)ids.insert(raw.toObject().value("id").toString());
    QString id;
    for(int n=1;n<=999;++n) {
        id="node_"+QString::number(n);
        if(!ids.contains(id))break;
    }
    QJsonObject node{{"id",id},{"op",op},{"x",position.x()},{"y",position.y()}};
    if(op=="parameter")node["parameter"]="base_color";
    if(op=="texture")node["slot"]="base_color";
    if(op=="scalar")node["value"]=0.5;
    if(op=="vector2")node["value"]=QJsonArray{0.5,0.5};
    if(op=="vector3")node["value"]=QJsonArray{0.5,0.5,0.5};
    if(op=="color")node["value"]=QJsonArray{1.0,1.0,1.0,1.0};
    if(op=="component")node["component"]="x";
    if(op=="static_switch") {
        node["value"]=false;
        node["parameter"]="";
    }
    if(op=="get_attribute")node["attribute"]="base_color";
    if(op=="layer_stack")node["layers"]=QJsonArray{};
    if(op=="cast")node["to"]="vector4";
    if(op=="function") {
        auto paths=material_authoring::list_material_functions(functionRoot_);
        if(paths.isEmpty()) {
            setMessage("No Material Function assets in project. "
                       "Create a .material-function.json first.",true);
            return;
        }
        bool selected=false;
        auto reference=QInputDialog::getItem(this,"Add Material Function",
            "Function:",paths,0,false,&selected);
        if(!selected||reference.isEmpty())return;
        auto descriptor=functionDescriptor(reference);
        QStringList outputs;
        for(auto const& raw:descriptor.value("outputs").toArray())
            outputs.append(raw.toObject().value("name").toString());
        if(outputs.isEmpty()) {
            setMessage("Material Function has no valid outputs.",true);
            return;
        }
        auto output=QInputDialog::getItem(this,"Material Function Output",
            "Output:",outputs,0,false,&selected);
        if(!selected)return;
        node["path"]=reference;
        node["output"]=output;
        node["inputs"]=QJsonObject{};
    }
    nodes.append(node);next["nodes"]=nodes;
    commit(next);
}
void MaterialGraphEditor::addAt(QPointF position) {
    addOperationAt(palette_->currentData().toString(),position);
}
void MaterialGraphEditor::addOperationAt(QString const& operation,
                                         QPointF position) {
    if(!operations.contains(operation)) {
        setMessage("Unsupported expression: "+operation,true);
        return;
    }
    addNode(operation,position);
}
void MaterialGraphEditor::duplicateSelection() {
    auto next=withPositions();
    auto nodes=next.value("nodes").toArray();
    QSet<QString> selected,used;
    for(auto it=graphics_.cbegin();it!=graphics_.cend();++it)
        if(it.value()->isSelected())selected.insert(it.key());
    for(auto const& raw:nodes)
        used.insert(raw.toObject().value("id").toString());
    if(selected.isEmpty()) {
        setMessage("Select expressions before duplicating (Ctrl+D).");
        return;
    }
    if(nodes.size()+selected.size()>int(northstarcpp::material_graph_limits::max_nodes)) {
        setMessage("Duplicate rejected: graph exceeds node budget.",true);
        return;
    }
    QHash<QString,QString> remap;
    unsigned serial=1;
    for(auto const& raw:nodes) {
        auto const original=raw.toObject();
        auto const id=original.value("id").toString();
        if(!selected.contains(id))continue;
        if(original.value("op").toString()=="function_input") {
            setMessage("Function signature inputs cannot be duplicated.",true);
            return;
        }
        QString clone;
        do {clone="node_"+QString::number(serial++);}
        while(used.contains(clone));
        used.insert(clone);
        remap.insert(id,clone);
    }
    QJsonArray copies;
    for(auto const& raw:nodes) {
        auto node=raw.toObject();
        auto const id=node.value("id").toString();
        if(!remap.contains(id))continue;
        node["id"]=remap.value(id);
        node["x"]=std::clamp(node.value("x").toDouble()+64.,-9000.,9000.);
        node["y"]=std::clamp(node.value("y").toDouble()+48.,-9000.,9000.);
        if(node.value("op").toString()=="function") {
            QJsonObject internal;
            auto const inputs=node.value("inputs").toObject();
            for(auto const& key:inputs.keys()) {
                auto const origin=inputs.value(key).toString();
                if(remap.contains(sourceNodeId(origin)))
                    internal[key]=remap.value(sourceNodeId(origin))+
                        origin.mid(sourceNodeId(origin).size());
            }
            node["inputs"]=internal;
        }else for(auto const& pin:nodeInputs(node)) {
            auto const origin=node.value(pin).toString();
            if(remap.contains(sourceNodeId(origin)))
                node[pin]=remap.value(sourceNodeId(origin))+
                    origin.mid(sourceNodeId(origin).size());
            else node.remove(pin);
        }
        copies.append(node);
    }
    for(auto const& copy:copies)nodes.append(copy);
    next["nodes"]=nodes;
    if(QJsonDocument(next).toJson(QJsonDocument::Compact).size()>qint64(northstarcpp::material_graph_limits::max_source_bytes)) {
        setMessage("Duplicate rejected: graph exceeds CPU byte budget.",true);
        return;
    }
    commit(next);
    QSet<QString> copyIds;
    for(auto const& copy:copies)
        copyIds.insert(copy.toObject().value("id").toString());
    for(auto it=graphics_.cbegin();it!=graphics_.cend();++it)
        it.value()->setSelected(copyIds.contains(it.key()));
    setMessage(QString("%1 expressions duplicated; internal wires preserved.")
                   .arg(copies.size()));
}
void MaterialGraphEditor::deleteSelected() {
    QStringList selection;
    for(auto it=graphics_.cbegin();it!=graphics_.cend();++it)
        if(it.value()->isSelected())selection.push_back(it.key());
    if(selection.isEmpty()) {
        ungroupSelected();
        return;
    }
    if(functionMode_) {
        for(auto const& raw:document_.value("nodes").toArray()) {
            auto item=raw.toObject();
            if(selection.contains(item.value("id").toString()) &&
               item.value("op").toString()=="function_input") {
                setMessage("Function input nodes are managed by the signature editor.",true);
                return;
            }
        }
    }
    auto next=withPositions();
    QJsonArray nodes;
    for(auto const& raw:next.value("nodes").toArray()) {
        auto node=raw.toObject();
        if(selection.contains(node.value("id").toString()))continue;
        for(auto const& input:nodeInputs(node)) {
            if(node.value("op").toString()=="function") {
                auto bound=node.value("inputs").toObject();
                if(selection.contains(sourceNodeId(bound.value(input).toString())))
                    bound.remove(input);
                node["inputs"]=bound;
            }else if(selection.contains(sourceNodeId(node.value(input).toString())))
                node.remove(input);
        }
        nodes.push_back(node);
    }
    if(nodes.isEmpty()) {setMessage("Use Reset to restore the initial graph.",true);return;}
    next["nodes"]=nodes;
    auto groups=next.value("groups").toArray();
    for(int i=0;i<groups.size();++i) {
        auto group=groups[i].toObject();
        QJsonArray members;
        for(auto const& raw:group.value("members").toArray())
            if(!selection.contains(raw.toString()))members.append(raw);
        group["members"]=members;
        groups.replace(i,group);
    }
    if(next.contains("groups"))next["groups"]=groups;
    auto outputs=next.value("outputs").toObject();
    for(auto const& key:outputs.keys())
        if(selection.contains(sourceNodeId(outputs.value(key).toString())))
            outputs.remove(key);
    next["outputs"]=outputs;
    commit(next);
}
void MaterialGraphEditor::editNode(QString const& id) {
    auto next=withPositions();
    auto nodes=next.value("nodes").toArray();
    for(int i=0;i<nodes.size();++i) {
        auto node=nodes[i].toObject();
        if(node.value("id").toString()!=id)continue;
        QString op=node.value("op").toString();
        bool ok=false;
        if(op=="parameter" || op=="texture") {
            auto choices=op=="parameter"?parameters:textureSlots;
            QString property=op=="parameter"?"parameter":"slot";
            QString value=QInputDialog::getItem(this,"Edit Material Node",
                op=="parameter"?"Parameter":"Texture slot",choices,
                std::max(0,int(choices.indexOf(node.value(property).toString()))),
                false,&ok);
            if(ok)node[property]=value;
        }else if(op=="scalar") {
            double value=QInputDialog::getDouble(this,"Scalar Constant",
                "Value (-64..64)",node.value("value").toDouble(0.5),
                -64,64,5,&ok);
            if(ok)node["value"]=value;
        }else if(op=="function") {
            auto descriptor=functionDescriptor(node.value("path").toString());
            QStringList outputChoices;
            for(auto const& raw:descriptor.value("outputs").toArray())
                outputChoices.append(raw.toObject().value("name").toString());
            if(outputChoices.isEmpty()) {
                setMessage("Material Function missing or invalid.",true);
                return;
            }
            auto selected=QInputDialog::getItem(this,"Material Function Output",
                "Output:",outputChoices,
                std::max(0,int(outputChoices.indexOf(
                    node.value("output").toString()))),false,&ok);
            if(ok)node["output"]=selected;
        }else if(op=="vector2" || op=="vector3") {
            int const length=op=="vector2"?2:3;
            auto old=node.value("value").toArray();
            QStringList original;
            for(auto const& component:old)
                original.push_back(QString::number(component.toDouble(),'g',6));
            QString const entered=QInputDialog::getText(
                this,"Edit "+op,"Components, separated by commas:",
                QLineEdit::Normal,original.join(", "),&ok);
            if(!ok)return;
            auto parts=entered.split(',',Qt::KeepEmptyParts);
            if(parts.size()!=length) {
                setMessage("Expected "+QString::number(length)+
                           " comma-separated components.",true);return;
            }
            QJsonArray values;
            for(auto const& part:parts) {
                bool valid=false;
                double number=part.trimmed().toDouble(&valid);
                if(!valid || !std::isfinite(number) || number<(-64.) ||
                   number>64.) {
                    setMessage("Vector components must be finite in [-64,64].",true);
                    return;
                }
                values.append(number);
            }
            node["value"]=values;
        }else if(op=="component" || op=="cast") {
            QString const key=op=="cast"?"to":"component";
            QStringList const choices=op=="cast"?
                QStringList{"scalar","vector2","vector3","vector4"}:
                QStringList{"x","y","z","w"};
            QString const selected=QInputDialog::getItem(
                this,"Edit "+op,op=="cast"?"Output type":"Source channel",
                choices,std::max(0,int(choices.indexOf(node.value(key).toString()))),
                false,&ok);
            if(ok)node[key]=selected;
        }else if(op=="color") {
            auto old=node.value("value").toArray();
            QColor initial(Qt::white);
            if(old.size()>=3)initial.setRgbF(old[0].toDouble(),old[1].toDouble(),
                                                old[2].toDouble());
            auto value=QColorDialog::getColor(initial,this,"Color Constant",
                                              QColorDialog::ShowAlphaChannel);
            ok=value.isValid();
            if(ok)node["value"]=QJsonArray{value.redF(),value.greenF(),
                                            value.blueF(),value.alphaF()};
        }else {
            setMessage("Connect the pins to edit this operator.");
            return;
        }
        if(!ok)return;
        nodes.replace(i,node);
        next["nodes"]=nodes;
        commit(next);
        return;
    }
}
void MaterialGraphEditor::editAt(QPointF position) {
    auto id=nodeAt(position);
    if(!id.isEmpty())editNode(id);
}
void MaterialGraphEditor::contextMenuFromPin(
    int pinIndex,QPointF position,QPoint globalPosition) {
    if(pinIndex<0||pinIndex>=pins_.size())return;
    // Record stable identities BEFORE the dialog. Creating a node re-builds
    // the scene and invalidates all earlier graphics-item/pin indices.
    auto const original=pins_.at(pinIndex);
    QSet<QString> existing;
    for(auto const& raw:document_.value("nodes").toArray())
        existing.insert(raw.toObject().value("id").toString());
    contextMenu(position,globalPosition);
    QString created;
    for(auto const& raw:document_.value("nodes").toArray()) {
        auto const id=raw.toObject().value("id").toString();
        if(!existing.contains(id)) {created=id;break;}
    }
    if(created.isEmpty())return; // User cancelled the contextual search.
    int oldIndex=-1;
    int newIndex=-1;
    for(int i=0;i<pins_.size();++i) {
        auto const& pin=pins_[i];
        if(pin.node==original.node &&
           pin.input==original.input &&
           pin.source==original.source)oldIndex=i;
        if(pin.node!=created)continue;
        // When dragging FROM an output, connect to a new input;
        // when dragging FROM an input, use the new expression output.
        if(pin.source!=original.source && newIndex<0)
            newIndex=i;
    }
    if(oldIndex>=0&&newIndex>=0)
        connectPins(oldIndex,newIndex); // Reuses type/cycle validation.
}
void MaterialGraphEditor::contextMenu(QPointF position,QPoint globalPosition) {
    QMenu menu(this);
    int pin=pinAt(position);
    QString id=nodeAt(position);
    if(pin>=0 && !pins_[pin].source) {
        auto* disconnect=menu.addAction("Disconnect Input");
        if(menu.exec(globalPosition)==disconnect)disconnectPin(pin);
        return;
    }
    if(!id.isEmpty()) {
        auto* edit=menu.addAction("Edit Node...");
        QAction* previewAction=nullptr;
        if(previewSelected_ && previewSelected_->isEnabled()) {
            previewAction=menu.addAction(
                previewSelected_->isChecked() && previewNode_==id?
                "Stop Previewing Node (GPU)":
                "Start Previewing Node (GPU)");
        }
        auto* duplicate=menu.addAction("Duplicate Selection (Ctrl+D)");
        auto* remove=menu.addAction("Delete Node");
        auto* selected=menu.exec(globalPosition);
        if(selected==edit)editNode(id);
        if(selected==previewAction && previewAction) {
            bool const stopping=previewSelected_->isChecked() &&
                previewNode_==id;
            if(stopping) {
                previewSelected_->setChecked(false);
                updatePreviewSelection();
            }else {
                for(auto* item:graphics_)item->setSelected(false);
                if(auto* item=graphics_.value(id,nullptr))
                    item->setSelected(true);
                previewSelected_->setChecked(true);
                updatePreviewSelection();
            }
        }
        if(selected==duplicate) {
            bool any=false;
            for(auto* item:graphics_)any=any||item->isSelected();
            if(!any) {
                if(auto* item=graphics_.value(id,nullptr))
                    item->setSelected(true);
            }
            duplicateSelection();
        }
        if(selected==remove) {
            for(auto* item:graphics_)item->setSelected(false);
            if(auto* item=graphics_.value(id,nullptr))item->setSelected(true);
            deleteSelected();
        }
        return;
    }
    QString const group=groupAt(position);
    if(!group.isEmpty()) {
        auto* rename=menu.addAction("Rename Comment Group...");
        auto* ungroup=menu.addAction("Ungroup Nodes");
        auto* selected=menu.exec(globalPosition);
        if(selected==rename)renameCommentGroup(group);
        if(selected==ungroup) {
            for(auto* item:groupGraphics_)item->setSelected(false);
            if(auto* item=groupGraphics_.value(group,nullptr))item->setSelected(true);
            ungroupSelected();
        }
        return;
    }
    // Graph canvas quick-add: searchable, categorized native Qt palette.
    // This is original NorthStar UI; compiler operation identifiers are
    // unchanged and only compiler-supported nodes can be instantiated.
    menu.setObjectName("materialGraphQuickAddMenu");
    auto* searchAction=new QWidgetAction(&menu);
    auto* query=new QLineEdit(&menu);
    query->setObjectName("materialGraphQuickAddSearch");
    query->setPlaceholderText("Search material expressions...");
    query->setClearButtonEnabled(true);
    query->setMinimumWidth(265);
    searchAction->setDefaultWidget(query);
    menu.addAction(searchAction);
    menu.addSeparator();
    auto* comment=menu.addAction("Create Comment Group");
    comment->setShortcut(QKeySequence(Qt::Key_C));
    menu.addSeparator();

    struct Entry {
        QAction* action;
        QString op;
        QString label;
    };
    QList<Entry> entries;
    QList<QMenu*> categories;
    auto addCategory=[&](QString const& title,
                         std::initializer_list<char const*> expressions) {
        auto* category=menu.addMenu(title);
        categories.append(category);
        for(auto const* expression:expressions) {
            auto const op=QString::fromLatin1(expression);
            if(!operations.contains(op))continue;
            auto const label=paletteTitle(op);
            auto* action=category->addAction(label);
            action->setData(op);
            entries.append({action,op,label});
        }
    };
    addCategory("Inputs and Constants",
                {"parameter","texture","scalar","vector2","vector3","color"});
    addCategory("Math and Blending",
                {"add","subtract","multiply","divide","min","max","power",
          "lerp","clamp","dot","one_minus","saturate","normalize",
          "abs","floor","ceil","frac","sine","cosine","sqrt"});
    addCategory("Channels and Conversion",{"component","cast"});
    addCategory("Material Attributes and Layers",
        {"make_attributes","get_attribute","set_attributes",
         "blend_attributes","layer_stack","static_switch"});
    addCategory("Material Functions",{"function"});
    connect(query,&QLineEdit::textChanged,&menu,
            [query,entries,categories,comment](QString const& value) {
        auto const filter=value.trimmed();
        for(auto const& entry:entries)
            entry.action->setVisible(filter.isEmpty() ||
                entry.label.contains(filter,Qt::CaseInsensitive) ||
                entry.op.contains(filter,Qt::CaseInsensitive));
        for(auto* category:categories) {
            bool visible=false;
            for(auto* action:category->actions())
                visible=visible||action->isVisible();
            category->menuAction()->setVisible(visible);
        }
        comment->setVisible(filter.isEmpty() ||
            QStringLiteral("comment group").contains(
                filter,Qt::CaseInsensitive));
        Q_UNUSED(query);
    });
    QAction* viaKeyboard=nullptr;
    connect(query,&QLineEdit::returnPressed,&menu,
            [&menu,&viaKeyboard,entries,comment,query] {
        if(comment->isVisible() && !query->text().trimmed().isEmpty() &&
           QStringLiteral("comment group").contains(
               query->text().trimmed(),Qt::CaseInsensitive)) {
            viaKeyboard=comment;
        } else {
            for(auto const& entry:entries)
                if(entry.action->isVisible()) {
                    viaKeyboard=entry.action;break;
                }
        }
        if(viaKeyboard)menu.close();
    });
    QTimer::singleShot(0,query,[query]{query->setFocus();});
    auto* selected=menu.exec(globalPosition);
    if(!selected)selected=viaKeyboard;
    if(selected==comment)createCommentGroup();
    else if(selected && !selected->data().toString().isEmpty())
        addOperationAt(selected->data().toString(),position);
}
} // namespace northstarcpp::editor
