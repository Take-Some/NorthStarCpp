// Provider-neutral input capture policy for screen UI documents.
// An HTML HUD does not steal game input; an explicitly modal menu does.
// Kept separate from Chromium/Qt so Player and PIE use identical rules.
#pragma once
#include "ui_document.hpp"

namespace northstarcpp::ui_input {
inline bool captures(const UiDocumentNode& node) noexcept {
    if(node.kind!=NORTHSTAR_UI_PANEL && node.kind!=NORTHSTAR_UI_ROOT)
        return false;
    for(const auto& [name,value]:node.properties)
        if(name=="capture_input" && value.kind==NORTHSTAR_UI_VALUE_BOOL)
            return value.boolean;
    return false;
}
inline bool captures(const UiDocument& document) noexcept {
    for(const auto& node:document.nodes)
        if(captures(node))return true;
    return false;
}
inline bool hit_testable(const UiDocumentNode& node) noexcept {
    return node.kind==NORTHSTAR_UI_BUTTON ||
           node.kind==NORTHSTAR_UI_INPUT || captures(node);
}
} // namespace northstarcpp::ui_input
