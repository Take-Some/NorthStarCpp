#include "viewport_visibility_stage.hpp"
#include "viewport_internal.hpp"
#include <northstarcpp/player_camera_rig.hpp>

namespace northstarcpp::viewport_detail {
VisibilityFrameState prepare_visibility_frame(CameraPose const* camera_pose,
    ViewportGizmo const* gizmo, int selected, HWND window_handle) {
    VisibilityFrameState result{};
    auto& visibility_pass=result.pass;
    const bool editorCulling=camera_pose && gizmo &&
        !gizmo->show_collisions;
    // This broad phase models yaw/pitch; native D3D views also apply roll.
    // Skip it for rolled or nonfinite poses to retain renderer-visible geometry.
    if(camera_pose && camera_pose->roll==0.f &&
       (editorCulling || (!gizmo && selected==-2))) {
        render::VisibilityView view{};
        view.x=camera_pose->position.x;view.y=camera_pose->position.y;
        view.z=camera_pose->position.z;
        view.yaw=camera_pose->yaw;view.pitch=camera_pose->pitch;
        // Broaden the actual runtime FOV rather than assuming a fixed lens.
        view.vertical_fov_radians=editorCulling?2.85f:
            // A 20-degree vertical safety margin around the actual raster
            // lens is more conservative than the GPU frustum, but avoids
            // preparing a 135-degree cone for every 60-90 degree shot.
            std::min(3.10f,std::max(1.60f,
                camera_pose->fov_y_degrees*0.01745329252f+.35f));
        view.aspect=1.25f;
        if(camera_pose) {
            RECT clientRect{};
            if(GetClientRect(window_handle,&clientRect) &&
               clientRect.bottom>clientRect.top)
                view.aspect=std::max(editorCulling?.1f:1.25f,
                    float(clientRect.right-clientRect.left)/
                    float(clientRect.bottom-clientRect.top));
        }
        // Match the resolved camera sent to the native projection. Sphere
        // tests already retain intersections with the near plane; zero would
        // invalidate the view and disable all conservative culling.
        view.near_clip=camera_pose->near_plane;
        view.far_clip=100000.f;
        visibility_pass.emplace(view);
    }
    result.editor_culling=editorCulling;
    return result;
}
} // namespace northstarcpp::viewport_detail
