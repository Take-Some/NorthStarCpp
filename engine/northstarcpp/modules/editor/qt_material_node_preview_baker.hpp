// Compatibility facade: all GPU work is now executed by the unified
// MaterialNodeGpuPreviewScheduler. Kept for older external QA integrations.
#pragma once
#include "qt_material_node_preview_scheduler.hpp"
#include <functional>
namespace northstarcpp::editor {
class MaterialNodeGpuPreviewBaker final : public QObject {
public:
    MaterialNodeGpuPreviewBaker(
        MaterialGraphEditor* graph,MaterialGpuPreview* gpu,
        QToolButton* button,QLabel* status,
        std::function<QJsonObject()> descriptor,
        std::function<void()> restore,QObject* owner)
        :QObject(owner),scheduler_(graph,gpu,button,status,
             std::move(descriptor),this,false,std::move(restore)) {}
private:
    MaterialNodeGpuPreviewScheduler scheduler_;
};
} // namespace northstarcpp::editor
