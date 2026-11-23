#pragma once
#include "viewport.hpp"
#include "../render/shared/occlusion/visibility_pass.hpp"
#include <optional>

namespace northstarcpp::viewport_detail {
struct VisibilityFrameState {
    bool editor_culling=false;
    std::optional<render::VisibilityPass> pass;
};
VisibilityFrameState prepare_visibility_frame(CameraPose const* camera_pose,
    ViewportGizmo const* gizmo, int selected, HWND window_handle);
} // namespace northstarcpp::viewport_detail
