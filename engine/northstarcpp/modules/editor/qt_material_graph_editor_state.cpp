#include "qt_material_graph_editor.hpp"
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

#include "qt_material_graph_document_defaults.hpp"
namespace northstarcpp::editor {
using material_graph_defaults::materialOutputs;
using material_graph_defaults::starter;
QJsonObject MaterialGraphEditor::graph() const {
    return enabled_?withPositions():QJsonObject{};
}
void MaterialGraphEditor::setNodeGpuPreview(
    QString const& nodeId,QImage image) {
    if(image.isNull())return;
    if(!graphics_.contains(nodeId))return;
    image=image.scaled(160,110,Qt::KeepAspectRatio,
                       Qt::SmoothTransformation);
    gpuNodeAtlasRegions_.remove(nodeId);
    gpuNodeAtlases_.remove(nodeId);
    gpuNodePreviews_.insert(nodeId,std::move(image));
    if(auto* item=dynamic_cast<material_visual::ExpressionCard*>(
           graphics_.value(nodeId,nullptr))) {
        item->setGpuExpressionPreview(gpuNodePreviews_.value(nodeId));
        refreshWires();
    }
}
void MaterialGraphEditor::setNodeGpuAtlasPreview(
    QString const& id,std::shared_ptr<QImage> atlas,QRect region) {
    if(!graphics_.contains(id) || !atlas || region.isEmpty())return;
    gpuNodePreviews_.remove(id);
    gpuNodeAtlases_.insert(id,std::move(atlas));
    gpuNodeAtlasRegions_.insert(id,region);
    if(auto* card=dynamic_cast<material_visual::ExpressionCard*>(
           graphics_.value(id,nullptr))) {
        card->setGpuExpressionAtlas(gpuNodeAtlases_.value(id),region);
        refreshWires();
    }
}
void MaterialGraphEditor::clearNodeGpuPreviews() {
    if(gpuNodePreviews_.isEmpty() && gpuNodeAtlasRegions_.isEmpty())return;
    gpuNodeAtlasRegions_.clear();
    gpuNodeAtlases_.clear();
    gpuNodePreviews_.clear();
    for(auto* raw:graphics_)
        if(auto* card=dynamic_cast<material_visual::ExpressionCard*>(raw))
            card->setGpuExpressionPreview({});
    refreshWires();
}
void MaterialGraphEditor::setTextureBindings(QJsonObject const& material) {
    QJsonObject next;
    for(auto const* slot:{"base_color","normal","roughness",
                          "metallic","emissive"}) {
        auto const key=QString::fromLatin1(slot);
        next.insert(key,material.value(key+"_texture").toString());
    }
    if(next==textureBindings_)return;
    clearNodeGpuPreviews();
    textureBindings_=next;
    texturePreviewCache_.clear();
    updateTextureCards();
}
void MaterialGraphEditor::updateTextureCards() {
    if(!scene_)return;
    for(auto const& raw:document_.value("nodes").toArray()) {
        auto const descriptor=raw.toObject();
        if(descriptor.value("op").toString()!="texture")continue;
        auto* item=dynamic_cast<material_visual::ExpressionCard*>(
            graphics_.value(descriptor.value("id").toString(),nullptr));
        if(!item)continue;
        auto const slot=descriptor.value("slot").toString("base_color");
        auto const reference=textureBindings_.value(slot).toString();
        QImage preview;
        if(!reference.isEmpty() && !functionRoot_.empty()) {
            if(!texturePreviewCache_.contains(reference)) {
                QImage decoded;
                try {
                    decoded=material_authoring::preview_texture_reference(
                        functionRoot_,reference,160);
                }catch(std::exception const&) {}
                texturePreviewCache_.insert(reference,std::move(decoded));
            }
            preview=texturePreviewCache_.value(reference);
        }
        item->setTexturePreview(preview,reference);
        if(!reference.isEmpty())
            item->setToolTip(QString("Texture slot: %1\nVFS: %2\n%3")
                .arg(slot,reference,
                     preview.isNull()?QStringLiteral("GPU texture; CPU preview unavailable")
                                     :QStringLiteral("Decoded project texture")));
    }
}
void MaterialGraphEditor::setGraph(QJsonObject const& graph) {
    if(functionMode_)
        throw std::invalid_argument("Cannot apply material document to Function editor");
    document_=graph.isEmpty()?starter():graph;
    nodeErrorId_.clear();nodeErrorText_.clear();
    previewNode_.clear();
    if(previewSelected_)previewSelected_->setChecked(false);
    enabled_=!graph.isEmpty();
    undo_.clear();
    redo_.clear();
    draw();
    emit graphChanged();
}
QStringList MaterialGraphEditor::outputNames() const {
    if(!functionMode_)return materialOutputs;
    QStringList names;
    for(auto const& value:functionDefinition_.value("outputs").toArray())
        names.append(value.toObject().value("name").toString());
    return names;
}
QString MaterialGraphEditor::outputType(QString const& name) const {
    if(!functionMode_)
        return name=="material_attributes"?"Attributes":
            name=="roughness"||name=="metallic"||name=="opacity"||
            name=="ambient_occlusion"||name=="clearcoat"||name=="sheen"?
            "Scalar":"Vector4";
    for(auto const& value:functionDefinition_.value("outputs").toArray()) {
        auto pin=value.toObject();
        if(pin.value("name").toString()!=name)continue;
        auto type=pin.value("type").toString();
        return type=="scalar"?"Scalar":type=="vector2"?"Vector2":
               type=="vector3"?"Vector3":type=="vector4"?"Vector4":"Numeric";
    }
    return "Numeric";
}
void MaterialGraphEditor::setFunctionDocument(
    QJsonObject const& function,std::string reference) {
    if(function.value("schema").toString()!="northstar.material-function.v1")
        throw std::invalid_argument("Invalid Material Function graph schema");
    functionMode_=true;
    if(previewSelected_) {
        previewSelected_->setChecked(false);
        previewSelected_->setEnabled(false);
        previewSelected_->setToolTip("Node GPU preview requires a material document, not a Material Function signature.");
    }
    nodeErrorId_.clear();nodeErrorText_.clear();
    previewNode_.clear();
    functionReference_=std::move(reference);
    functionDefinition_=function;
    QJsonObject outputs;
    for(auto const& raw:function.value("outputs").toArray()) {
        auto pin=raw.toObject();
        outputs[pin.value("name").toString()]=pin.value("node").toString();
    }
    // Imported functions may have no canvas coordinates. Preserve their
    // IDs and references: the compiler treats the same nodes as executable.
    auto nodes=function.value("nodes").toArray();
    for(int i=0;i<nodes.size();++i) {
        auto node=nodes[i].toObject();
        if(!node.contains("x"))node["x"]=-220.+(i%4)*235.;
        if(!node.contains("y"))node["y"]=45.+(i/4)*150.;
        nodes[i]=node;
    }
    document_=QJsonObject{{"nodes",nodes},{"outputs",outputs}};
    if(function.contains("groups"))document_["groups"]=function.value("groups");
    undo_.clear();redo_.clear();
    enabled_=true;
    draw();
    emit graphChanged();
    setMessage("Material Function graph: connect typed inputs to output pins.");
}
QJsonObject MaterialGraphEditor::functionDocument() const {
    if(!functionMode_)return {};
    QJsonObject function=functionDefinition_;
    auto doc=withPositions();
    function["nodes"]=doc.value("nodes").toArray();
    auto outputs=function.value("outputs").toArray();
    auto map=doc.value("outputs").toObject();
    for(int i=0;i<outputs.size();++i) {
        auto pin=outputs[i].toObject();
        pin["node"]=map.value(pin.value("name").toString()).toString();
        outputs[i]=pin;
    }
    function["outputs"]=outputs;
    if(doc.contains("groups"))function["groups"]=doc.value("groups");
    else function.remove("groups");
    return function;
}
QJsonObject MaterialGraphEditor::gpuPreviewGraph(QString* reason) const {
    auto document=withPositions();
    if(reason)reason->clear();
    if(!previewSelected_ || !previewSelected_->isChecked() ||
       previewNode_.isEmpty())return document;
    try {
        auto const source=QJsonDocument(document).toJson(QJsonDocument::Compact);
        auto const isolated=northstarcpp::material_graph_node_preview_document(
            source.toStdString(),previewNode_.toStdString());
        QJsonParseError error;
        auto const result=QJsonDocument::fromJson(
            QByteArray::fromStdString(isolated),&error);
        if(error.error!=QJsonParseError::NoError||!result.isObject())
            throw std::runtime_error("Invalid temporary node preview graph");
        return result.object();
    }catch(std::exception const& error) {
        if(reason)*reason=QString::fromUtf8(error.what());
        return {};
    }
}
void MaterialGraphEditor::updatePreviewSelection() {
    if(!previewSelected_||drawing_)return;
    QString next;
    if(previewSelected_->isChecked())
        for(auto it=graphics_.cbegin();it!=graphics_.cend();++it)
            if(it.value()->isSelected()) {
                next=it.key();break;
            }
    if(next==previewNode_)return;
    if(auto* previous=graphics_.value(previewNode_,nullptr)) {
        previous->setData(1,false);
        previous->update();
    }
    previewNode_=next;
    if(auto* current=graphics_.value(previewNode_,nullptr)) {
        current->setData(1,true);
        current->update();
    }
    previewSelected_->setProperty("previewNodeId",next);
    previewSelected_->setToolTip(next.isEmpty()?
        "Select an expression to preview it on the GPU.":
        "GPU previews expression '"+next+
        "' as temporary Base Color. Saved YMAT outputs are unchanged.");
    emit previewNodeChanged();
}
QString MaterialGraphEditor::generatedShaderSource(QString* reason) const {
    // Emit the compiler's actual graph HLSL macros, not reconstructed node
    // captions or a misleading "full shader" approximation.
    if(!enabled_) {
        if(reason)*reason="Material Graph is not enabled.";
        return {};
    }
    if(functionMode_) {
        if(reason)*reason=
            "A Material Function emits shader expressions when referenced "
            "by a parent material. Open that material to inspect HLSL.";
        return {};
    }
    try {
        auto const data=QJsonDocument(withPositions()).toJson(
            QJsonDocument::Compact);
        auto const generated=northstarcpp::compile_material_graph_with_functions(
            data.toStdString(),[this](std::string const& reference) {
                return material_authoring::material_function_source(
                    functionRoot_,reference);
            });
        if(reason)reason->clear();
        return QString::fromStdString(generated);
    }catch(std::exception const& error) {
        if(reason)*reason=QString::fromUtf8(error.what());
        return {};
    }
}
void MaterialGraphEditor::showShaderCode() {
    QString error;
    QString const generated=generatedShaderSource(&error);
    QDialog dialog(this);
    dialog.setObjectName("materialGraphGeneratedShaderDialog");
    dialog.setWindowTitle("NorthStar Material Graph — Generated Shader");
    dialog.resize(850,620);
    auto* layout=new QVBoxLayout(&dialog);
    auto* title=new QLabel(
        "GENERATED HLSL EXPRESSIONS  /  NATIVE NORTHSTAR COMPILER",&dialog);
    title->setStyleSheet("color:#8ecbf0;font-weight:700");
    layout->addWidget(title);
    auto* info=new QLabel(&dialog);
    info->setWordWrap(true);
    info->setText(error.isEmpty() ?
        "The verified graph compiler emits these HLSL definitions. "
        "Final shader assembly and GPU compilation occur in the render pipeline." :
        "Compilation unavailable: "+error);
    info->setStyleSheet(error.isEmpty()?
        "color:#9dc3dc":"color:#ed9ca4");
    layout->addWidget(info);
    auto* source=new QPlainTextEdit(&dialog);
    source->setObjectName("materialGraphGeneratedShaderCode");
    source->setReadOnly(true);
    auto font=QFont("Consolas",10);
    font.setStyleHint(QFont::Monospace);
    source->setFont(font);
    source->setLineWrapMode(QPlainTextEdit::NoWrap);
    source->setPlainText(error.isEmpty()?generated:error);
    layout->addWidget(source,1);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);
    auto* copy=buttons->addButton("Copy HLSL",QDialogButtonBox::ActionRole);
    copy->setEnabled(error.isEmpty()&&!generated.isEmpty());
    connect(copy,&QPushButton::clicked,&dialog,
            [generated]{QApplication::clipboard()->setText(generated);});
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}
bool MaterialGraphEditor::validate(QString* reason) const {
    if(!enabled_)return true;
    try {
        if(functionMode_) {
            validateMaterialFunctionDocument(
                functionDocument(),functionRoot_,functionReference_);
            if(reason)reason->clear();
            return true;
        }
        auto data=QJsonDocument(withPositions()).toJson(QJsonDocument::Compact);
        (void)northstarcpp::compile_material_graph_with_functions(
            data.toStdString(),[this](std::string const& reference) {
                return material_authoring::material_function_source(
                    functionRoot_,reference);
            });
        if(reason)reason->clear();
        return true;
    }catch(std::exception const& e) {
        if(reason)*reason=QString::fromUtf8(e.what());
        return false;
    }
}
void MaterialGraphEditor::showDiagnostic(QString const& message) {
    // Preserve the real compiler/driver text, and attach it to the offending
    // graph node when the compiler supplies a node ID.
    static QRegularExpression const graphNode(
        "Material Graph node ([A-Za-z0-9_]{1,48}):");
    static QRegularExpression const functionCall(
        "called at node ([A-Za-z0-9_]{1,48}):");
    auto match=graphNode.match(message);
    if(!match.hasMatch())match=functionCall.match(message);
    nodeErrorId_=match.hasMatch()?match.captured(1):QString{};
    nodeErrorText_=message;
    for(auto it=graphics_.cbegin();it!=graphics_.cend();++it) {
        auto* item=it.value();
        if(it.key()==nodeErrorId_) {
            item->setPen(QPen(QColor("#f16c76"),2.6));
            item->setToolTip(message);
            view_->centerOn(item);
        }else item->setPen(QPen(QColor("#5e7890"),1.3));
    }
    setMessage(message,true);
}
void MaterialGraphEditor::setMessage(QString const& value,bool failure) {
    message_->setText(value);
    message_->setStyleSheet(failure?"color:#e99595;":"color:#a8c2d4;");
}
QJsonObject MaterialGraphEditor::withPositions() const {
    auto result=document_;
    auto nodes=result.value("nodes").toArray();
    for(int i=0;i<nodes.size();++i) {
        auto node=nodes[i].toObject();
        auto* item=graphics_.value(node.value("id").toString(),nullptr);
        if(item) {
            node["x"]=item->scenePos().x();
            node["y"]=item->scenePos().y();
            nodes.replace(i,node);
        }
    }
    result.insert("nodes",nodes);
    auto groups=result.value("groups").toArray();
    for(int i=0;i<groups.size();++i) {
        auto group=groups[i].toObject();
        if(auto* item=groupGraphics_.value(group.value("id").toString(),nullptr)) {
            group["x"]=item->scenePos().x();
            group["y"]=item->scenePos().y();
            groups.replace(i,group);
        }
    }
    if(result.contains("groups"))result["groups"]=groups;
    return result;
}
} // namespace northstarcpp::editor
