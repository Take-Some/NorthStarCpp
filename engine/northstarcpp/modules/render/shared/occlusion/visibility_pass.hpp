#pragma once
// NorthStarCpp VisibilityPass v1: conservative CPU broad phase.
// No GPU occlusion is claimed; it is deliberately a safe fallback before Hi-Z.
// Only world-space bounding spheres are accepted. Never modifies physics.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
namespace northstarcpp::render {
struct VisibilityView {
    float x=0.f,y=0.f,z=0.f;
    float yaw=0.f,pitch=0.f;
    float vertical_fov_radians=1.83f; // conservative ~105-degree viewport
    float aspect=1.f;
    float near_clip=.05f,far_clip=2000.f;
};
struct VisibilitySphere {
    float x=0.f,y=0.f,z=0.f,radius=0.f;
};
struct VisibilityCounters {
    std::uint32_t tested=0,culled=0,accepted=0,invalid=0;
};
class VisibilityPass final {
public:
    explicit VisibilityPass(VisibilityView camera) noexcept :view_(camera) {
        // Validate and prepare the view once, before evaluating trigonometry.
        // An unusable view must not hide otherwise valid scene objects.
        valid_view_=finite(view_.x)&&finite(view_.y)&&finite(view_.z)&&
            finite(view_.yaw)&&finite(view_.pitch)&&
            finite(view_.vertical_fov_radians)&&finite(view_.aspect)&&
            finite(view_.near_clip)&&finite(view_.far_clip)&&
            view_.vertical_fov_radians>.01f&&view_.vertical_fov_radians<3.14f&&
            view_.aspect>0.f&&view_.near_clip>0.f&&
            view_.far_clip>view_.near_clip;
        if(!valid_view_)return;

        sy_=std::sin(double(view_.yaw));cy_=std::cos(double(view_.yaw));
        sp_=std::sin(double(view_.pitch));cp_=std::cos(double(view_.pitch));
        const double half_height=std::tan(double(view_.vertical_fov_radians)*.5);
        const double half_width=half_height*double(view_.aspect);
        side_x_=1.0/std::hypot(1.0,half_width);
        side_z_=half_width*side_x_;
        vertical_y_=1.0/std::hypot(1.0,half_height);
        vertical_z_=half_height*vertical_y_;
    }
    bool visible(VisibilitySphere sphere) noexcept {
        ++stats_.tested;
        if(!finite(sphere.x)||!finite(sphere.y)||!finite(sphere.z)||
           !finite(sphere.radius)||sphere.radius<0.f||!valid_view_) {
            ++stats_.invalid;++stats_.accepted;return true;
        }
        // Double intermediates avoid overflow for finite float coordinates or
        // extreme aspect ratios, and keep boundary tests conservative.
        const double dx=double(sphere.x)-double(view_.x);
        const double dy=double(sphere.y)-double(view_.y);
        const double dz=double(sphere.z)-double(view_.z);
        const double horizontal_forward=dx*sy_+dz*cy_;
        const double forward=horizontal_forward*cp_+dy*sp_;
        const double right=dx*cy_-dz*sy_;
        const double up=dy*cp_-horizontal_forward*sp_;
        const double roundoff=16.0*std::numeric_limits<double>::epsilon()*
            std::max(1.0,std::abs(dx)+std::abs(dy)+std::abs(dz));
        const double radius=double(sphere.radius)+roundoff;
        if(forward+radius<double(view_.near_clip)||
           forward-radius>double(view_.far_clip)) {
            ++stats_.culled;return false;
        }
        // Unit side-plane normals give the true sphere allowance. A fixed
        // radius multiplier is unsafe for wide FOVs and ultrawide viewports.
        if(std::abs(right)*side_x_-forward*side_z_>radius||
           std::abs(up)*vertical_y_-forward*vertical_z_>radius) {
            ++stats_.culled;return false;
        }
        ++stats_.accepted;return true;
    }
    VisibilityCounters counters() const noexcept {return stats_;}
private:
    static bool finite(float value) noexcept {return std::isfinite(value);}
    VisibilityView view_;
    bool valid_view_=false;
    double sy_=0.0,cy_=1.0,sp_=0.0,cp_=1.0;
    double side_x_=1.0,side_z_=0.0,vertical_y_=1.0,vertical_z_=0.0;
    VisibilityCounters stats_{};
};
} // namespace northstarcpp::render
