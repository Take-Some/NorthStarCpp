// Persistent Play In Editor identification inside the Player's GPU UI pass.
// No Win32 sibling QLabel and no project script can hide this host-owned layer.
#pragma once
#include "ui_document.hpp"

namespace northstarcpp::viewport_detail {
inline void append_pie_badge(UiDocument& document) {
    auto num=[](double value) {
        UiPropertyValue result;
        result.kind=NORTHSTAR_UI_VALUE_NUMBER;
        result.number=value;
        return result;
    };
    auto str=[](std::string value) {
        UiPropertyValue result;
        result.kind=NORTHSTAR_UI_VALUE_STRING;
        result.text=std::move(value);
        return result;
    };
    auto color=[](std::uint32_t value) {
        UiPropertyValue result;
        result.kind=NORTHSTAR_UI_VALUE_COLOR_RGBA8;
        result.rgba=value;
        return result;
    };
    // The project layer is painted first. The badge and its children are
    // appended LAST and therefore rendered in front of arbitrary game HUDs.
    // Percentage positioning neutralizes the root's ordinary column layout.
    UiDocumentNode panel;
    panel.id="__northstar.pie.badge";
    panel.kind=NORTHSTAR_UI_PANEL;
    panel.properties={
        {"position",str("absolute")},
        {"x_percent",num(0)},{"y_percent",num(0)},
        {"x",num(16)},{"y",num(16)},
        {"width",num(233)},{"height",num(34)},
        {"background",color(0x10151df2)}
    };
    UiDocumentNode accent;
    accent.id="__northstar.pie.accent";
    accent.parent=panel.id;
    accent.kind=NORTHSTAR_UI_PANEL;
    accent.properties={
        {"position",str("absolute")},
        {"x_percent",num(0)},{"y_percent",num(0)},
        {"x",num(0)},{"y",num(0)},
        {"width",num(3)},{"height",num(34)},
        {"background",color(0xf3c54bff)}
    };
    UiDocumentNode label;
    label.id="__northstar.pie.label";
    label.parent=panel.id;
    label.kind=NORTHSTAR_UI_TEXT;
    label.properties={
        {"position",str("absolute")},
        {"x_percent",num(0)},{"y_percent",num(0)},
        {"x",num(14)},{"y",num(0)},
        {"width",num(218)},{"height",num(34)},
        {"text",str("PLAYING FROM EDITOR")},
        {"color",color(0xf4f7ffff)},
        {"font_scale",num(2)}
    };
    document.nodes.push_back(std::move(panel));
    document.nodes.push_back(std::move(accent));
    document.nodes.push_back(std::move(label));
}
} // namespace northstarcpp::viewport_detail
