#pragma once
// NorthStarCpp VisibilityPass v1: conservative CPU broad phase.
// No GPU occlusion is claimed; it is deliberately a safe fallback before Hi-Z.
// Only world-space bounding spheres are accepted. Never modifies physics.
#include <algorithm>
#include <cmath>
#include <cstdint>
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
        // Camera basis is frame-invariant. Large scenes previously paid four
        // trigonometric evaluations AND tan(FOV/2) for each tested actor.
        sy_=std::sin(view_.yaw);cy_=std::cos(view_.yaw);
        sp_=std::sin(view_.pitch);cp_=std::cos(view_.pitch);
        half_height_=std::tan(view_.vertical_fov_radians*.5f);
    }
    bool visible(VisibilitySphere sphere) noexcept {
        ++stats_.tested;
        if(!finite(sphere.x)||!finite(sphere.y)||!finite(sphere.z)||
           !finite(sphere.radius)||sphere.radius<0.f ||
           !finite(view_.yaw)||!finite(view_.pitch)||
           !finite(view_.vertical_fov_radians)||!finite(view_.aspect)||
           view_.vertical_fov_radians<=.01f||view_.vertical_fov_radians>=3.14f||
           view_.aspect<=0.f) {
            ++stats_.invalid;++stats_.accepted;return true;
        }
        float const dx=sphere.x-view_.x,dy=sphere.y-view_.y,dz=sphere.z-view_.z;
        const float forward=(dx*sy_+dz*cy_)*cp_+dy*sp_;
        const float right=dx*cy_-dz*sy_;
        const float up=dy*cp_-(dx*sy_+dz*cy_)*sp_;
        // Near and far planes with safe sphere allowance.
        if(forward+sphere.radius<view_.near_clip ||
           forward-sphere.radius>view_.far_clip) {
            ++stats_.culled;return false;
        }
        const float half_height=half_height_;
        const float safe_radius=sphere.radius*2.f; // intentionally conservative
        const bool outside=std::abs(right)>forward*half_height*view_.aspect+safe_radius ||
                           std::abs(up)>forward*half_height+safe_radius;
        if(outside && forward>0.f) {
            ++stats_.culled;return false;
        }
        ++stats_.accepted;return true;
    }
    VisibilityCounters counters() const noexcept {return stats_;}
private:
    static bool finite(float value) noexcept {return std::isfinite(value);}
    VisibilityView view_;
    float sy_=0.f,cy_=1.f,sp_=0.f,cp_=1.f,half_height_=1.f;
    VisibilityCounters stats_{};
};
} // namespace northstarcpp::render
