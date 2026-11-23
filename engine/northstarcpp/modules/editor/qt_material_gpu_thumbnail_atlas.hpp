// CPU-side packing atlas for images already evaluated by engine.render GPU.
// It is NOT a GPU-side shader/render-target atlas: the latter requires a new
// provider extension and remains a separate rendering optimization.
#pragma once
#include <QImage>
#include <QPainter>
#include <QRect>
#include <QHash>
#include <QString>
#include <memory>
#include <stdexcept>
#include <algorithm>

namespace northstarcpp::editor {
class MaterialGpuThumbnailAtlas {
public:
    static constexpr int columns=16,rows=16;
    static constexpr int tileWidth=160,tileHeight=110;
    MaterialGpuThumbnailAtlas():
        image_(std::make_shared<QImage>(columns*tileWidth,rows*tileHeight,
                                       QImage::Format_ARGB32_Premultiplied)) {
        image_->fill(Qt::transparent);
    }
    bool insert(QString const& id,QImage const& pixels) {
        if(id.isEmpty()||pixels.isNull())return false;
        auto slot=slots_.value(id,-1);
        if(slot<0) {
            if(slots_.size()>=columns*rows)return false;
            slot=slots_.size();
            slots_.insert(id,slot);
        }
        auto const region=QRect((slot%columns)*tileWidth,
                                (slot/columns)*tileHeight,
                                tileWidth,tileHeight);
        QPainter painter(image_.get());
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(region,Qt::transparent);
        auto const scaled=pixels.scaled(region.size(),Qt::KeepAspectRatio,
                                        Qt::SmoothTransformation);
        painter.drawImage(QPoint(region.x()+(region.width()-scaled.width())/2,
                                 region.y()+(region.height()-scaled.height())/2),
                          scaled);
        return true;
    }
    QRect tile(QString const& id) const {
        auto const slot=slots_.value(id,-1);
        return slot<0?QRect{}:QRect((slot%columns)*tileWidth,
                                   (slot/columns)*tileHeight,
                                   tileWidth,tileHeight);
    }
    std::shared_ptr<QImage> pixels() const {return image_;}
    int tileCount() const {return slots_.size();}
    qint64 storageBytes() const {return image_->sizeInBytes();}
private:
    std::shared_ptr<QImage> image_;
    QHash<QString,int> slots_;
};
} // namespace northstarcpp::editor
