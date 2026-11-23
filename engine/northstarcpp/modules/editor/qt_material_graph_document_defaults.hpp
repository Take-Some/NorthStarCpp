#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
// Canonical graph defaults shared by editing and state translation units.
namespace northstarcpp::editor::material_graph_defaults {
inline QStringList const materialOutputs{
    "base_color","roughness","metallic","emissive","opacity",
    "ambient_occlusion","clearcoat","sheen","normal","material_attributes"};
inline QJsonObject starter() {
    return QJsonObject{
        {"nodes",QJsonArray{
            QJsonObject{{"id","base"},{"op","parameter"},
                        {"parameter","base_color"},{"x",-140.0},{"y",100.0}}}},
        {"outputs",QJsonObject{{"base_color","base"}}}};
}
} // namespace northstarcpp::editor::material_graph_defaults
