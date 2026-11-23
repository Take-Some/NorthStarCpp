// NorthStar Material Editor — native Qt graph workflow acceptance.
// Covers genuine graph JSON edits rather than screenshot-only UI checks.
#include "qt_material_graph_editor.hpp"
#include "qt_material_node_visual.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QImage>
#include <QPainter>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTreeWidget>
#include <QMimeData>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMenu>
#include <QTimer>
#include <QMouseEvent>
#include <QScrollBar>
#include <QPushButton>
#include <QSet>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool ok,char const* detail) {
    if(!ok)throw std::runtime_error(detail);
}
QJsonObject node(QString id,QString op,int x,int y) {
    return QJsonObject{{"id",id},{"op",op},{"x",x},{"y",y}};
}
QGraphicsRectItem* movableAt(QGraphicsScene* scene,QPointF at) {
    for(auto* item:scene->items()) {
        if(!item->flags().testFlag(QGraphicsItem::ItemIsSelectable))
            continue;
        if(std::abs(item->scenePos().x()-at.x())<.25 &&
           std::abs(item->scenePos().y()-at.y())<.25)
            return dynamic_cast<QGraphicsRectItem*>(item);
    }
    return nullptr;
}
void mouse(QWidget* widget,QEvent::Type type,QPoint at,
           Qt::MouseButton button,Qt::MouseButtons buttons,
           Qt::KeyboardModifiers modifiers=Qt::NoModifier) {
    QPointF const global(widget->mapToGlobal(at));
    QMouseEvent event(type,QPointF(at),global,button,buttons,modifiers);
    QCoreApplication::sendEvent(widget,&event);
}
}

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    try {
        auto base=node("base","parameter",-220,50);
        base["parameter"]="base_color";
        auto a=node("scalar_a","scalar",-240,240);
        a["value"]=0.2;
        auto b=node("scalar_b","scalar",-240,380);
        b["value"]=0.7;
        auto mul=node("mul","multiply",180,250);
        mul["a"]="scalar_a";
        mul["b"]="scalar_b";
        QJsonObject material{
            {"nodes",QJsonArray{base,a,b,mul}},
            {"outputs",QJsonObject{
                {"base_color","base"},{"roughness","mul"}}}
        };
        northstarcpp::editor::MaterialGraphEditor editor(material);
        editor.resize(1200,850);
        editor.show();
        app.processEvents();
        auto* view=editor.findChild<QGraphicsView*>("materialGraphCanvas");
        require(view && view->scene(),"Material Graph canvas missing");
        auto* expressionPalette=editor.findChild<QComboBox*>("materialGraphNodePalette");
        require(expressionPalette,"Material Expression registry palette missing");
        for(auto const* op:{"length","distance","cross","step","smoothstep"})
            require(expressionPalette->findData(op)>=0,
                    "New compiler-backed expression is absent from Qt Palette");
        // A Texture Sample node must display actual project texels, not a
        // generic slot rectangle, while keeping the graph JSON unchanged.
        QTemporaryDir thumbnailRoot;
        require(thumbnailRoot.isValid(),"Node thumbnail test root missing");
        QDir thumbnailFolder(thumbnailRoot.path());
        require(thumbnailFolder.mkpath("Textures"),
                "Node thumbnail test directory cannot be created");
        QImage expected(32,32,QImage::Format_ARGB32);
        expected.fill(QColor("#287ac4"));
        require(expected.save(thumbnailFolder.filePath(
                    "Textures/Diffuse.png")),"Could not write texture fixture");
        auto textureNode=node("sample","texture",-210,90);
        textureNode["slot"]="base_color";
        QJsonObject const textureGraph{
            {"nodes",QJsonArray{textureNode}},
            {"outputs",QJsonObject{{"base_color","sample"}}}};
        northstarcpp::editor::MaterialGraphEditor textureEditor(
            textureGraph,nullptr,
            std::filesystem::path(thumbnailRoot.path().toStdWString()));
        auto* textureView=textureEditor.findChild<QGraphicsView*>(
            "materialGraphCanvas");
        require(textureView&&textureView->scene(),
                "Texture Sample graph did not initialize");
        auto* textureCard=dynamic_cast<
            northstarcpp::editor::material_visual::ExpressionCard*>(
            movableAt(textureView->scene(),{-210,90}));
        require(textureCard&&!textureCard->hasTexturePreview(),
                "Texture Sample displays unbound/fabricated texels");
        textureEditor.setTextureBindings(QJsonObject{
            {"base_color_texture","Textures/Diffuse.png"}});
        require(textureCard->hasTexturePreview() &&
                textureEditor.graph()==textureGraph,
                "Bound project texture thumbnail failed or mutated graph");
        textureEditor.setTextureBindings(QJsonObject{});
        require(!textureCard->hasTexturePreview(),
                "Clearing a texture left stale cached node thumbnail");
        // Distinct Texture Sample output pins must connect to the selected
        // scalar material input, survive serialization and render the exact
        // corresponding edge when the graph is rebuilt.
        auto const redOutput=textureEditor.pinAt(QPointF(2,155));
        auto const roughInput=textureEditor.pinAt(QPointF(625,170));
        require(redOutput>=0 && roughInput>=0,
                "Texture R or root roughness pin not laid out");
        textureEditor.connectPins(redOutput,roughInput);
        require(textureEditor.graph().value("outputs").toObject()
                    .value("roughness").toString()=="sample.r",
                "Texture Sample R pin did not serialize as sample.r");
        require(textureEditor.validate(),
                "Typed scalar Texture Sample channel did not compile");
        textureEditor.setGraph(textureEditor.graph());
        require(textureEditor.graph().value("outputs").toObject()
                    .value("roughness").toString()=="sample.r",
                "Texture Sample component edge was not restored");
        // UE-style wire creation: dropping a pin on empty canvas opens
        // the searchable expression palette, and the chosen node is
        // automatically wired using the real pin type/cycle rules.
        {
            QJsonObject inputNode=node("input","parameter",-220,50);
            inputNode["parameter"]="base_color";
            QJsonObject const wireDocument{
                {"nodes",QJsonArray{inputNode}},
                {"outputs",QJsonObject{{"base_color","input"}}}};
            northstarcpp::editor::MaterialGraphEditor wireEditor(wireDocument);
            wireEditor.resize(900,600);
            wireEditor.show();
            app.processEvents();
            auto const sourcePin=wireEditor.pinAt(QPointF(-8,94));
            require(sourcePin>=0,"Source expression output pin unavailable");
            bool menuAppeared=false;
            QTimer::singleShot(0,&wireEditor,[&] {
                auto* popup=wireEditor.findChild<QMenu*>(
                    "materialGraphQuickAddMenu");
                auto* query=popup?popup->findChild<QLineEdit*>(
                    "materialGraphQuickAddSearch"):nullptr;
                if(!query)return;
                menuAppeared=true;
                query->setText("multiply");
                QKeyEvent accept(QEvent::KeyPress,Qt::Key_Return,
                                 Qt::NoModifier);
                QCoreApplication::sendEvent(query,&accept);
            });
            QTimer::singleShot(1500,&wireEditor,[&] {
                if(auto* popup=wireEditor.findChild<QMenu*>(
                    "materialGraphQuickAddMenu"))popup->close();
            });
            wireEditor.contextMenuFromPin(sourcePin,{250,290},{180,180});
            require(menuAppeared,
                    "Dragging a wire to empty canvas did not open search");
            bool autoConnected=false;
            for(auto const& raw:wireEditor.graph().value("nodes").toArray()) {
                auto const item=raw.toObject();
                if(item.value("op").toString()=="multiply" &&
                   item.value("a").toString()=="input")
                    autoConnected=true;
            }
            require(autoConnected,
                "Spawned expression was not auto-connected to source pin");
        }
        // Optional actual Qt scene screenshot, not a mocked diagram.
        if(auto const folder=qgetenv("NORTHSTAR_MATERIAL_GRAPH_QA_CAPTURE_DIR");
           !folder.isEmpty()) {
            QDir destination(QString::fromUtf8(folder));
            require(destination.exists() ||
                    QDir().mkpath(destination.absolutePath()),
                    "Cannot create Material Graph QA capture directory");
            QImage capture(1600,960,QImage::Format_ARGB32_Premultiplied);
            capture.fill(QColor("#17191d"));
            QPainter painter(&capture);
            painter.setRenderHint(QPainter::Antialiasing,true);
            view->scene()->render(&painter,QRectF(0,0,1600,960),
                                  QRectF(-345,-45,1345,775),
                                  Qt::KeepAspectRatio);
            painter.end();
            require(capture.save(destination.filePath("material_graph_nodes.png")),
                    "Qt Material Graph QA screenshot was not written");
        }
        QString reason;
        require(editor.validate(&reason),"Existing CPU graph failed validation");
        auto const compiled=editor.generatedShaderSource(&reason);
        require(reason.isEmpty() && compiled.contains("NS_GRAPH_BASE") &&
                compiled.contains("NS_GRAPH_ROUGH"),
                "Generated HLSL does not match the real Material Graph outputs");
        require(editor.findChild<QPushButton*>(
                    "materialGraphShaderSourceButton")!=nullptr,
                "Material Graph shader source viewer control missing");

        // UE-style Find Results is a non-mutating dock. It navigates to
        // native QGraphicsItems and is independent of the add-node search.
        auto* findButton=editor.findChild<QPushButton*>(
            "materialGraphFindResultsButton");
        auto* findPanel=editor.findChild<QWidget*>(
            "materialGraphFindResultsPanel");
        auto* findQuery=editor.findChild<QLineEdit*>(
            "materialGraphFindQuery");
        auto* findResults=editor.findChild<QTreeWidget*>(
            "materialGraphFindResults");
        require(findButton && findPanel && findQuery && findResults,
                "Find Results dock is incomplete");
        auto const beforeSearch=editor.graph();
        findButton->setChecked(true);
        app.processEvents();
        require(findPanel->isVisible(),"Find Results dock failed to open");
        findQuery->setText("multiply");
        require(findResults->topLevelItemCount()==1 &&
            findResults->topLevelItem(0)->data(0,Qt::UserRole).toString()=="mul",
            "Find Results failed to index material expression type");
        findResults->setCurrentItem(findResults->topLevelItem(0));
        require(movableAt(view->scene(),{180,250})->isSelected(),
                "Find Results did not navigate to the actual graph expression");
        findQuery->setText("roughness-unused-identifier");
        require(findResults->topLevelItemCount()==1 &&
                findResults->topLevelItem(0)->text(0)=="No matching expressions",
                "Find Results did not report zero matches");
        require(editor.graph()==beforeSearch,
                "Searching the graph incorrectly modified material YMAT data");
        findButton->setChecked(false);
        // Native shader preview is an isolated graph, never a write to YMAT.
        auto* previewToggle=editor.findChild<QCheckBox*>(
            "materialGraphPreviewSelectedNode");
        require(previewToggle,"Native node GPU preview toggle missing");
        view->scene()->clearSelection();
        auto* previewCandidate=movableAt(view->scene(),{-240,240});
        require(previewCandidate,"Preview candidate missing");
        // The node must now be a real rounded, category-themed expression
        // card with an authored literal preview, not the old flat rectangle.
        require(dynamic_cast<
            northstarcpp::editor::material_visual::ExpressionCard*>(
                previewCandidate)!=nullptr,
            "Slate-inspired Qt Material Expression visual is missing");
        require(previewCandidate->rect().height()>=160,
            "Scalar node has no literal visual preview area");
        previewCandidate->setSelected(true);
        previewToggle->setChecked(true);
        app.processEvents();
        auto const isolated=editor.gpuPreviewGraph(&reason);
        require(reason.isEmpty() &&
                editor.previewedNodeId()=="scalar_a" &&
                isolated.value("outputs").toObject().size()==1 &&
                isolated.value("outputs").toObject().value("base_color")
                    .toString()=="scalar_a" &&
                editor.graph().value("outputs").toObject().contains("roughness"),
                "Node preview altered authored material outputs");
        require(previewCandidate->data(1).toBool(),
            "GPU preview state is not rendered on selected expression");
        previewToggle->setChecked(false);
        require(!previewCandidate->data(1).toBool() &&
                editor.previewedNodeId().isEmpty(),
            "Deselecting GPU preview left stale node preview state");
        editor.showDiagnostic("Material Graph node scalar_a: test diagnostic");
        require(previewCandidate->pen().color()==QColor("#f16c76"),
                "Compiler diagnostic not attached to invalid node");

        // Creation must be limited to real compiler-supported expressions.
        editor.addOperationAt("unregistered_node",{5,5});
        require(editor.graph().value("nodes").toArray().size()==4,
                "Unknown material expression was inserted");
        editor.addOperationAt("color",{160,500});
        require(editor.graph().value("nodes").toArray().size()==5,
                "Quick-expression insertion failed");

        // Duplicate two selected nodes, keeping their internal wire but
        // never creating a hidden reference to the non-selected scalar_b.
        auto* originalScalar=movableAt(view->scene(),{-240,240});
        auto* originalMultiply=movableAt(view->scene(),{180,250});
        require(originalScalar && originalMultiply,
                "Original selectable nodes missing");
        originalScalar->setSelected(true);
        originalMultiply->setSelected(true);
        editor.duplicateSelection();
        auto const result=editor.graph().value("nodes").toArray();
        require(result.size()==7,"Ctrl+D duplication produced wrong node count");
        QJsonObject clonedScalar,clonedMultiply;
        for(auto const& raw:result) {
            auto const item=raw.toObject();
            if(item.value("id").toString()=="scalar_a" ||
               item.value("id").toString()=="mul")continue;
            if(item.value("op").toString()=="scalar" &&
               item.value("x").toInt()==-176 &&
               item.value("y").toInt()==288)
                clonedScalar=item;
            if(item.value("op").toString()=="multiply" &&
               item.value("x").toInt()==244 &&
               item.value("y").toInt()==298)
                clonedMultiply=item;
        }
        require(!clonedScalar.isEmpty() && !clonedMultiply.isEmpty(),
                "Duplicate positions or node types incorrect");
        require(clonedMultiply.value("a").toString()==
                    clonedScalar.value("id").toString() &&
                !clonedMultiply.contains("b"),
                "Duplicate incorrectly retained external wire");

        // Keyboard expression shortcuts must reach the graph canvas.
        int const before=editor.graph().value("nodes").toArray().size();
        QKeyEvent keyDown(QEvent::KeyPress,Qt::Key_M,Qt::NoModifier);
        QCoreApplication::sendEvent(view,&keyDown);
        require(editor.graph().value("nodes").toArray().size()==before,
                "Plain key press unexpectedly inserted a material expression");
        QPoint emptyPoint;
        bool foundBlank=false;
        for(int y=20;y<view->viewport()->height()-20&&!foundBlank;y+=24)
            for(int x=20;x<view->viewport()->width()-20;x+=24)
                if(!view->itemAt(QPoint(x,y))) {
                    emptyPoint={x,y};foundBlank=true;break;
                }
        require(foundBlank,"Graph viewport has no empty area for shortcut");
        mouse(view->viewport(),QEvent::MouseButtonPress,emptyPoint,
              Qt::LeftButton,Qt::LeftButton);
        mouse(view->viewport(),QEvent::MouseButtonRelease,emptyPoint,
              Qt::LeftButton,Qt::NoButton);
        QKeyEvent keyUp(QEvent::KeyRelease,Qt::Key_M,Qt::NoModifier);
        QCoreApplication::sendEvent(view,&keyUp);
        require(editor.graph().value("nodes").toArray().size()==before+1,
                "Holding M + left click did not create Multiply expression");

        // Quick-add creates expressions from the categorized search menu,
        // using Return (no mouse selection, no fake graph edits).
        bool popupReady=false;
        auto const quickBefore=editor.graph().value("nodes").toArray().size();
        QTimer::singleShot(0,&editor,[&] {
            auto* popup=editor.findChild<QMenu*>("materialGraphQuickAddMenu");
            auto* filter=popup?
                popup->findChild<QLineEdit*>("materialGraphQuickAddSearch"):
                nullptr;
            if(!popup||!filter)return;
            popupReady=true;
            filter->setText("saturate");
            QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
            QCoreApplication::sendEvent(filter,&enter);
        });
        QTimer::singleShot(1500,&editor,[&] {
            if(auto* menu=editor.findChild<QMenu*>("materialGraphQuickAddMenu"))
                menu->close();
        });
        editor.contextMenu({-500,-400},{180,180});
        require(popupReady,"Searchable Material Graph quick-add menu missing");
        require(editor.graph().value("nodes").toArray().size()==quickBefore+1,
                "Search+Return failed to insert a material expression");

        // Right-drag changes scroll position rather than opening a menu.
        auto* horizontal=view->horizontalScrollBar();
        auto* vertical=view->verticalScrollBar();
        int const originX=horizontal->value(),originY=vertical->value();
        QPoint const pos=view->viewport()->rect().center();
        mouse(view->viewport(),QEvent::MouseButtonPress,pos,
              Qt::RightButton,Qt::RightButton);
        mouse(view->viewport(),QEvent::MouseMove,pos+QPoint(-85,-65),
              Qt::NoButton,Qt::RightButton);
        mouse(view->viewport(),QEvent::MouseButtonRelease,
              pos+QPoint(-85,-65),Qt::RightButton,Qt::NoButton);
        require(horizontal->value()!=originX||vertical->value()!=originY,
                "RMB drag failed to pan Material Graph");

        // ALT + LMB on a material output breaks only that specific link.
        view->centerOn(600,160);
        app.processEvents();
        QPointF const slot(625,170);
        require(editor.pinAt(slot)>=0,"Material output input pin not hittable");
        QPoint const point=view->mapFromScene(slot);
        mouse(view->viewport(),QEvent::MouseButtonPress,point,
              Qt::LeftButton,Qt::LeftButton,Qt::AltModifier);
        mouse(view->viewport(),QEvent::MouseButtonRelease,point,
              Qt::LeftButton,Qt::NoButton,Qt::AltModifier);
        require(!editor.graph().value("outputs").toObject().contains("roughness"),
                "Alt+click did not disconnect the output input pin");
        require(editor.validate(&reason),
                "Graph became invalid after non-destructive authoring");
        // The red node marker must be grounded in an actual engine compiler
        // error, not an invented hand-authored error string.
        QJsonObject invalid{
            {"nodes",QJsonArray{
                QJsonObject{{"id","v"},{"op","vector2"},
                            {"value",QJsonArray{0.25,0.75}},
                            {"x",-120},{"y",90}},
                QJsonObject{{"id","bad_mask"},{"op","component"},
                            {"a","v"},{"component","z"},
                            {"x",210},{"y",90}}
            }},
            {"outputs",QJsonObject{{"base_color","bad_mask"}}}
        };
        editor.setGraph(invalid);
        reason.clear();
        require(!editor.validate(&reason) &&
                reason.contains("Material Graph node bad_mask"),
                "CPU compiler did not return the offending node ID");
        editor.showDiagnostic(reason);
        auto* marked=movableAt(view->scene(),{210,90});
        require(marked && marked->pen().color()==QColor("#f16c76") &&
                marked->toolTip().contains("bad_mask"),
                "Shader compiler diagnostic was not attached to the node");
        // Palette advertises real Qt drag, not a visual-only fake.
        auto* palette=editor.findChild<QTreeWidget*>(
            "materialGraphNodeLibrary");
        require(palette && palette->dragEnabled(),
                "Material expression Palette does not support drag-and-drop");
        // New UE-compatible math expressions are handled by the REAL typed
        // compiler, not merely displayed in the Palette.
        QJsonObject advanced{
            {"nodes",QJsonArray{
                QJsonObject{{"id","base"},{"op","color"},
                    {"value",QJsonArray{0.3,0.4,0.6,1.0}}},
                QJsonObject{{"id","limit"},{"op","scalar"},{"value",0.5}},
                QJsonObject{{"id","s"},{"op","subtract"},{"a","base"},{"b","limit"}},
                QJsonObject{{"id","a"},{"op","abs"},{"a","s"}},
                QJsonObject{{"id","p"},{"op","power"},{"a","a"},{"b","limit"}},
                QJsonObject{{"id","f"},{"op","frac"},{"a","p"}},
                QJsonObject{{"id","wave"},{"op","sine"},{"a","f"}},
                QJsonObject{{"id","clamped"},{"op","clamp"},
                    {"a","wave"},{"b","limit"},{"t","base"}}
            }},
            {"outputs",QJsonObject{{"base_color","clamped"}}}
        };
        editor.setGraph(advanced);
        reason.clear();
        require(editor.validate(&reason),
                "Advanced typed Material Expressions failed compiler validation");
        auto const hlsl=editor.generatedShaderSource(&reason);

        require(reason.isEmpty()&&hlsl.contains("pow(abs(")&&
            hlsl.contains("frac(")&&hlsl.contains("sin(")&&
            hlsl.contains("clamp(")&&hlsl.contains("NS_GRAPH_BASE")&&
            // Typed SSA constant folding removes literal subtraction.
            hlsl.contains("0.199999"),
            "Advanced material graph did not compile to real shader expressions");

        // Native Qt DnD goes through the same validated addOperationAt path
        // as Tab quick-add, with a bounded engine-specific MIME payload.
        auto const beforeDrop=editor.graph().value("nodes").toArray().size();
        QMimeData payload;
        payload.setData("application/x-northstar-material-expression","power");
        QPoint const dropPoint=view->viewport()->rect().center();
        QDragEnterEvent enter(dropPoint,Qt::CopyAction,&payload,
                              Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(view->viewport(),&enter);
        QDropEvent drop(QPointF(dropPoint),Qt::CopyAction,&payload,
                        Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(view->viewport(),&drop);
        require(editor.graph().value("nodes").toArray().size()==beforeDrop+1,
                "Palette expression drop did not create a native graph node");
        // Every new Palette operation must compile through native YMAT.
        for(auto const* operation:{"subtract","divide","min","max","power",
                                   "clamp","abs","floor","ceil","frac",
                                   "sine","cosine","sqrt"}) {
            auto const name=QString::fromLatin1(operation);
            QJsonObject expression{
                {"id","expression"},{"op",name},{"a","value"}};
            if(QStringList{"subtract","divide","min","max","power","clamp"}
                .contains(name))expression["b"]="limit";
            if(name=="clamp")expression["t"]="limit";
            QJsonObject material{
                {"nodes",QJsonArray{
                    QJsonObject{{"id","value"},{"op","scalar"},{"value",0.36}},
                    QJsonObject{{"id","limit"},{"op","scalar"},{"value",0.85}},
                    expression}},
                {"outputs",QJsonObject{{"roughness","expression"}}}
            };
            editor.setGraph(material);
            reason.clear();
            require(editor.validate(&reason) &&
                    !editor.generatedShaderSource(&reason).isEmpty(),
                    "New material expression unavailable in the typed compiler");
        }
        // Semantic wiring: the Static Switch can select full Material
        // Attribute bundles. Numeric colors must not be silently connected
        // to its opposite branch, and root Use Material Attributes must
        // replace prior PBR connections without corrupting YMAT.
        QJsonObject attrs{
            {"nodes",QJsonArray{
                QJsonObject{{"id","red"},{"op","color"},
                    {"value",QJsonArray{1.,0.,0.,1.}},{"x",-570},{"y",100}},
                QJsonObject{{"id","blue"},{"op","color"},
                    {"value",QJsonArray{0.,0.,1.,1.}},{"x",-570},{"y",370}},
                QJsonObject{{"id","attr_a"},{"op","make_attributes"},
                    {"base_color","red"},{"x",-300},{"y",100}},
                QJsonObject{{"id","attr_b"},{"op","make_attributes"},
                    {"base_color","blue"},{"x",-300},{"y",370}},
                QJsonObject{{"id","choice"},{"op","static_switch"},
                    {"parameter","UseA"},{"value",true},
                    {"x",200},{"y",100}}
            }},
            {"outputs",QJsonObject{{"base_color","red"}}}
        };
        editor.setGraph(attrs);
        int const aa=editor.pinAt({-88,144}),bb=editor.pinAt({-88,414});
        int const switchA=editor.pinAt({200,144});
        int const switchB=editor.pinAt({200,172});
        require(aa>=0 && bb>=0 && switchA>=0 && switchB>=0,
                "Typed Material Attribute graph pins missing");
        editor.connectPins(aa,switchA);
        editor.connectPins(bb,switchB);
        auto const switchOut=editor.pinAt({412,144});
        auto const materialOut=editor.pinAt({625,410});
        require(switchOut>=0 && materialOut>=0,
                "Material Attributes root output or Static Switch missing");
        editor.connectPins(switchOut,materialOut);
        auto composed=editor.graph();
        require(composed.value("outputs").toObject()
                  .value("material_attributes").toString()=="choice" &&
                !composed.value("outputs").toObject().contains("base_color"),
                "Material Attribute output failed to replace legacy PBR links");
        require(editor.validate(&reason),
                "Typed Material Attribute / Static Switch compiler rejected Qt graph");
        // A Vector4 color cannot replace the alternate Attribute branch.
        auto const colorPin=editor.pinAt({-358,144});
        require(colorPin>=0,"RGBA color pin not found");
        editor.connectPins(colorPin,editor.pinAt({200,172}));
        auto after=editor.graph().value("nodes").toArray();
        QString branchB;
        for(auto const& raw:after)if(raw.toObject().value("id")=="choice")
            branchB=raw.toObject().value("b").toString();
        require(branchB=="attr_b",
                "Static Switch accepted invalid mixed Attributes/RGBA branches");
        editor.close();
        std::cout<<"NorthStar Material Graph quick-add/duplicate/pan: PASS\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"NorthStar Material Graph workflow: "<<error.what()<<"\n";
        return 1;
    }
}
