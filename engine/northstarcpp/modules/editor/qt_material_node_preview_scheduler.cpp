#include "qt_material_node_preview_scheduler.hpp"
#include "qt_material_graph_editor.hpp"
#include "qt_material_gpu_preview.hpp"
#include "qt_material_authoring.hpp"
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <northstarcpp/material.hpp>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QToolButton>
#include <algorithm>
#include <stdexcept>

namespace northstarcpp::editor {
MaterialNodeGpuPreviewScheduler::MaterialNodeGpuPreviewScheduler(
    MaterialGraphEditor* graph,MaterialGpuPreview* gpu,QToolButton* button,
    QLabel* status,Factory descriptor,QObject* owner,bool automatic,
    std::function<void()> restore,std::filesystem::path sourceRoot)
    :QObject(owner),graph_(graph),gpu_(gpu),button_(button),status_(status),
     descriptor_(std::move(descriptor)),restore_(std::move(restore)),
     sourceRoot_(std::move(sourceRoot)),automatic_(automatic) {
    sourceWatch_.setParent(this);
    connect(&sourceWatch_,&QFileSystemWatcher::fileChanged,this,
            [this](QString const&) {
        if(graph_)graph_->clearNodeGpuPreviews();
        requestUpdate(true);
    });
    debounce_.setParent(this);debounce_.setSingleShot(true);
    debounce_.setInterval(320);
    deadline_.setParent(this);deadline_.setSingleShot(true);
    deadline_.setInterval(11000);
    readbackPoll_.setParent(this);
    readbackPoll_.setInterval(16);
    connect(&readbackPoll_,&QTimer::timeout,this,[this]{pollReadback();});
    connect(&debounce_,&QTimer::timeout,this,[this]{prepare();});
    connect(&deadline_,&QTimer::timeout,this,[this]{onTimeout();});
    connect(gpu_,&MaterialGpuPreview::gpuFrameRendered,this,[this]{onFrame();});
    connect(gpu_,&MaterialGpuPreview::shaderDiagnostic,this,[this](QString const&) {
        if(current_ && gpu_ && gpu_->property("gpuRequestedRevision")
                                      .toULongLong()==expectedRevision_)
            complete();
    });
    connect(button_,&QToolButton::clicked,this,[this] {
        if(active() || debounce_.isActive())cancel();
        else requestUpdate(true);
    });
    connect(graph_,&MaterialGraphEditor::graphChanged,this,[this] {
        if(graph_)graph_->clearNodeGpuPreviews();
        if(automatic_)requestUpdate();
        else cancel();
    });
    if(automatic_)requestUpdate();
}
void MaterialNodeGpuPreviewScheduler::cancel() {
    ++epoch_;debounce_.stop();deadline_.stop();readbackPoll_.stop();
    readbackPending_=false;
    pending_.clear();current_.reset();preparing_=false;
    if(button_)button_->setText("Refresh GPU Nodes");
    if(status_)status_->setText("GPU expression queue cancelled");
    if(restore_)restore_();
}
void MaterialNodeGpuPreviewScheduler::requestUpdate(bool purgeCache) {
    ++epoch_;deadline_.stop();readbackPoll_.stop();
    readbackPending_=false;current_.reset();
    pending_.clear();preparing_=false;
    if(purgeCache)cache_.clear();
    if(!graph_ || !gpu_)return;
    refreshSources();
    if(button_)button_->setText("Cancel GPU Queue");
    if(status_)status_->setText("GPU expressions: collecting changes...");
    debounce_.start();
}
void MaterialNodeGpuPreviewScheduler::refreshSources() {
    if(sourceRoot_.empty() || !graph_)return;
    auto const old=sourceWatch_.files();
    if(!old.isEmpty())sourceWatch_.removePaths(old);
    QSet<QString> watched;
    auto watch=[&](QString const& reference) -> QString {
        if(reference.isEmpty()||watched.size()>=64)return {};
        try {
            auto const resolved=material_authoring::resolve_existing(
                sourceRoot_,reference);
            auto path=QString::fromStdWString(resolved.wstring());
            if(!watched.contains(path) && QFileInfo::exists(path)) {
                watched.insert(path);
                sourceWatch_.addPath(path);
            }
            return path;
        }catch(std::exception const&) {return {};}
    };
    std::function<void(QJsonObject const&,unsigned)> visit;
    visit=[&](QJsonObject const& graph,unsigned depth) {
        if(depth>5||watched.size()>=64)return;
        for(auto const& value:graph.value("nodes").toArray()) {
            auto const node=value.toObject();
            if(node.value("op").toString()!="function")continue;
            auto const file=watch(node.value("path").toString());
            if(file.isEmpty())continue;
            QFile source(file);
            if(!source.open(QIODevice::ReadOnly)||
               source.size()>int(northstarcpp::material_graph_limits::max_source_bytes))
                continue;
            auto const doc=QJsonDocument::fromJson(source.readAll());
            if(doc.isObject())visit(doc.object(),depth+1);
        }
    };
    visit(graph_->graph(),0);
    auto const material=descriptor_();
    for(auto const* key:{"base_color_texture","normal_texture",
                         "roughness_texture","metallic_texture",
                         "emissive_texture"})
        (void)watch(material.value(key).toString());
}
QString MaterialNodeGpuPreviewScheduler::fingerprint(
    QJsonObject const& graph,QJsonObject const& descriptor) const {
    QJsonObject normalized=graph;normalized.remove("groups");
    QJsonArray nodes;
    for(auto const& raw:graph.value("nodes").toArray()) {
        auto node=raw.toObject();
        node.remove("x");node.remove("y");node.remove("editor_note");
        nodes.append(node);
    }
    normalized["nodes"]=nodes;
    QJsonObject material=descriptor;material.remove("graph");
    QByteArray bytes=QJsonDocument(normalized).toJson(QJsonDocument::Compact);
    bytes+=QJsonDocument(material).toJson(QJsonDocument::Compact);
    bytes+=qgetenv("NORTHSTARCPP_RENDER_PROVIDER");
    return QString::fromLatin1(QCryptographicHash::hash(
        bytes,QCryptographicHash::Sha256).toHex());
}
void MaterialNodeGpuPreviewScheduler::prepare() {
    if(!graph_ || !gpu_ || !graph_->enabled()) {
        finish("Enable Material Graph to preview expressions");return;
    }
    preparing_=true;
    auto const epoch=epoch_;
    auto const document=graph_->graph();
    auto const source=QJsonDocument(document).toJson(QJsonDocument::Compact)
                          .toStdString();
    QJsonObject base=descriptor_();
    pending_.clear();requested_=0;rendered_=0;hits_=0;failures_=0;
    atlas_=std::make_unique<MaterialGpuThumbnailAtlas>();
    QStringList ids;
    auto selected=graph_->previewedNodeId();
    if(!selected.isEmpty())ids.append(selected);
    for(auto const& raw:document.value("nodes").toArray()) {
        auto const id=raw.toObject().value("id").toString();
        if(!id.isEmpty() && !ids.contains(id))ids.append(id);
    }
    requested_=ids.size();
    for(auto const& id:ids) {
        try {
            auto json=northstarcpp::material_graph_node_preview_document(
                source,id.toStdString());
            auto doc=QJsonDocument::fromJson(QByteArray::fromStdString(json));
            if(!doc.isObject())
                throw std::invalid_argument("Invalid isolated preview graph");
            auto material=base;material["graph"]=doc.object();
            auto key=fingerprint(doc.object(),material);
            if(auto const* cached=cache_.object(key)) {
                if(atlas_ && atlas_->insert(id,*cached))
                    graph_->setNodeGpuAtlasPreview(id,atlas_->pixels(),
                                                   atlas_->tile(id));
                else graph_->setNodeGpuPreview(id,*cached);
                ++hits_;continue;
            }
            pending_.enqueue({id,key,std::move(material),epoch});
        }catch(std::exception const&) {
            // Unsupported expressions must never get a fake CPU thumbnail.
            ++failures_;
        }
    }
    preparing_=false;
    if(epoch!=epoch_)return;
    progress();dispatch();
}
void MaterialNodeGpuPreviewScheduler::dispatch() {
    if(current_ || !gpu_ || !graph_)return;
    if(pending_.isEmpty()) {
        finish(QString("GPU expressions: %1/%2 rendered, %3 cached, %4 skipped")
               .arg(rendered_).arg(requested_).arg(hits_).arg(failures_));
        return;
    }
    current_=pending_.dequeue();
    if(current_->epoch!=epoch_) {
        current_.reset();
        QTimer::singleShot(0,this,[this]{dispatch();});return;
    }
    gpu_->setMaterial(current_->material);
    expectedRevision_=gpu_->property("gpuRequestedRevision").toULongLong();
    deadline_.start();
    // Cache eviction must not stall a previously staged identical material.
    if(gpu_->gpuActive() && gpu_->property("gpuLastDrawnRevision")
                             .toULongLong()>=expectedRevision_) {
        QTimer::singleShot(0,this,[this]{onFrame();});
    }
    progress();
}
void MaterialNodeGpuPreviewScheduler::onFrame() {
    if(!current_ || !gpu_ || !graph_ || current_->epoch!=epoch_ ||
       readbackPending_)return;
    if(gpu_->property("gpuLastDrawnRevision").toULongLong()<expectedRevision_)
        return;
    // Request a single provider capture; native Vulkan copy uses an async
    // fence. Poll below without sleeping/blocking the Qt event loop.
    if(!gpu_->beginGpuNodeReadback()) {
        // A previous cancelled capture can still own a GPU readback heap.
        // Drain it after the fence retires, then retry this job instead of
        // discarding an otherwise valid expression thumbnail.
        readbackPoll_.start();
        return;
    }
    readbackPending_=true;
    pollReadback();
    if(readbackPending_)readbackPoll_.start();
}
void MaterialNodeGpuPreviewScheduler::pollReadback() {
    if(!current_ || !gpu_ || current_->epoch!=epoch_) {
        readbackPoll_.stop();
        readbackPending_=false;
        return;
    }
    if(!readbackPending_) {
        // Retire a superseded capture (fence-complete) without ever using
        // its pixels for a newer revision.
        (void)gpu_->pollGpuNodeReadback();
        if(!gpu_->beginGpuNodeReadback())return;
        readbackPending_=true;
    }
    auto frame=gpu_->pollGpuNodeReadback();
    if(!frame.isNull())complete(std::move(frame));
}
void MaterialNodeGpuPreviewScheduler::complete(QImage image) {
    if(!current_)return;
    deadline_.stop();readbackPoll_.stop();readbackPending_=false;
    auto job=std::move(*current_);current_.reset();
    if(job.epoch==epoch_ && !image.isNull() && graph_) {
        // Cache native GPU readback at card resolution, not viewport size.
        image=image.scaled(160,110,Qt::KeepAspectRatio,
                           Qt::SmoothTransformation);
        const auto cost=std::max(1,int(image.sizeInBytes()));
        if(cost<cache_.maxCost())
            cache_.insert(job.key,new QImage(image),cost);
        if(atlas_ && atlas_->insert(job.node,image))
            graph_->setNodeGpuAtlasPreview(job.node,atlas_->pixels(),
                                          atlas_->tile(job.node));
        else graph_->setNodeGpuPreview(job.node,std::move(image));
        ++rendered_;
    }else ++failures_;
    progress();
    // Yield to the Qt event loop after each device readback.
    QTimer::singleShot(0,this,[this]{dispatch();});
}
void MaterialNodeGpuPreviewScheduler::onTimeout() {complete();}
void MaterialNodeGpuPreviewScheduler::progress() {
    if(status_)status_->setText(
        QString("GPU expressions: %1/%2, cache %3, skipped %4")
        .arg(rendered_+hits_+failures_).arg(requested_)
        .arg(hits_).arg(failures_));
}
void MaterialNodeGpuPreviewScheduler::finish(QString const& message) {
    preparing_=false;deadline_.stop();readbackPoll_.stop();
    readbackPending_=false;current_.reset();
    if(status_)status_->setText(message);
    if(button_)button_->setText("Refresh GPU Nodes");
    if(restore_)restore_();
}
} // namespace northstarcpp::editor

