// CPU regression tests: the real shared history tracker and geometric reference
// checks for water reflection reprojection. This does not execute a GPU shader.
#include "engine/northstarcpp/modules/render/shared/temporal/temporal_history.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace northstarcpp::render;
using V3 = std::array<float, 3>;
using V2 = std::array<float, 2>;

void require(bool condition, char const* message) {
    if (!condition) throw std::runtime_error(message);
}
void near(float actual, float expected, float tolerance, char const* message) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance, message);
}
V3 add(V3 const& a, V3 const& b) {
    return {a[0]+b[0], a[1]+b[1], a[2]+b[2]};
}
V3 subtract(V3 const& a, V3 const& b) {
    return {a[0]-b[0], a[1]-b[1], a[2]-b[2]};
}
V3 scale(V3 const& a, float s) { return {a[0]*s, a[1]*s, a[2]*s}; }
float dot(V3 const& a, V3 const& b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
V3 normalized(V3 const& v) { return scale(v, 1.f/std::sqrt(dot(v,v))); }
V3 reflect(V3 const& incident, V3 const& normal) {
    return subtract(incident, scale(normal, 2.f*dot(incident,normal)));
}
V3 virtual_hit(V3 const& hit, V3 const& surface, V3 const& normal) {
    return subtract(hit, scale(normal, 2.f*dot(subtract(hit,surface),normal)));
}
TemporalCamera camera() {
    TemporalCamera c;
    c.position = {0.f, 4.f, -8.f};
    c.width = 1920;
    c.height = 1080;
    c.fov_y_degrees = 70.f;
    c.near_clip = .1f;
    c.far_clip = 600.f;
    return c;
}

// temporal_project deliberately permits off-screen pixels for velocity use.
// Sampling a reflection history additionally requires a viewport bounds check.
bool reference_history_pixel(TemporalCamera const& c, V3 const& point, V2& pixel) {
    return temporal_project(c,point,pixel) &&
        pixel[0] >= .5f && pixel[1] >= .5f &&
        pixel[0] <= float(c.width)-.5f && pixel[1] <= float(c.height)-.5f;
}

void history_lifecycle() {
    TemporalHistoryTracker tracker;
    auto c = camera();
    auto first = tracker.begin(c);
    require(!first.history_valid && has_reset(first.reset,TemporalReset::FirstFrame),
            "First frame must not sample uninitialized history");
    require(first.generation == 1 && first.previous.position == c.position,
            "First generation must use the current camera as its previous camera");
    auto stable = tracker.begin(c);
    require(stable.history_valid && stable.reset == TemporalReset::None && stable.generation == 1,
            "Stable camera must retain history and generation");
    c.position[0] += .4f;
    c.yaw += .02f;
    auto moved = tracker.begin(c);
    require(moved.history_valid && moved.previous.position == stable.current.position,
            "Small motion must preserve the previous rendered camera");
    tracker.invalidate();
    auto invalidated = tracker.begin(c);
    require(!invalidated.history_valid && has_reset(invalidated.reset,TemporalReset::External),
            "Explicit invalidation must reject previous reflection contents");
    require(invalidated.generation == 2 && tracker.generation() == 2,
            "Explicit reset must increment the generation once");
    require(tracker.begin(c).history_valid, "Explicit invalidation must be consumed once");
}

template<class Mutation>
void expect_reset(TemporalReset expected, Mutation mutate, char const* message) {
    TemporalHistoryTracker tracker;
    auto c = camera();
    tracker.begin(c);
    mutate(c);
    auto frame = tracker.begin(c);
    require(!frame.history_valid && has_reset(frame.reset,expected), message);
    require(frame.generation == 2, "Camera reset must advance generation exactly once");
    require(tracker.begin(c).history_valid, "Camera must recover history after one reset frame");
}

void reset_causes() {
    expect_reset(TemporalReset::Resize, [](auto& c){ c.width=1280; }, "Resize must reset history");
    expect_reset(TemporalReset::Teleport, [](auto& c){ c.position[2]+=20.01f; },
                 "Camera teleport must reset history");
    expect_reset(TemporalReset::Rotation, [](auto& c){ c.yaw+=.61f; },
                 "Large rotation must reset history");
    expect_reset(TemporalReset::Projection, [](auto& c){ c.fov_y_degrees+=3.1f; },
                 "FOV cut must reset history");
    expect_reset(TemporalReset::Projection, [](auto& c){ c.near_clip=.2f; },
                 "Near clip change must reset history");
    expect_reset(TemporalReset::Projection, [](auto& c){ c.far_clip=700.f; },
                 "Far clip change must reset history");
    expect_reset(TemporalReset::CameraMode, [](auto& c){ c.first_person=false; },
                 "First/third person mode change must reset history");
    TemporalHistoryTracker tracker;
    auto c=camera();
    c.yaw=3.13f;
    tracker.begin(c);
    c.yaw=-3.13f;
    require(tracker.begin(c).history_valid, "Yaw wrap at pi is small motion, not a camera cut");
    tracker.invalidate();
    c.width=1280;
    c.position[0]+=30.f;
    auto combined=tracker.begin(c);
    require(has_reset(combined.reset,TemporalReset::Resize) &&
            has_reset(combined.reset,TemporalReset::Teleport) &&
            has_reset(combined.reset,TemporalReset::External),
            "Simultaneous reset causes must be preserved");
    require(combined.generation==2, "Simultaneous causes must not increment generation repeatedly");
}

void invalid_camera_does_not_publish() {
    TemporalHistoryTracker tracker;
    auto c=camera();
    tracker.begin(c);
    auto check=[&](TemporalCamera invalid) {
        bool rejected=false;
        try { (void)tracker.begin(invalid); }
        catch(std::invalid_argument const&) { rejected=true; }
        require(rejected,"Invalid temporal camera must be rejected");
        require(tracker.generation()==1,"Rejected camera must not mutate generation");
        auto recovered=tracker.begin(c);
        require(recovered.history_valid && recovered.previous.position==c.position,
                "Rejected camera must not poison previous camera state");
    };
    auto invalid=c; invalid.width=0; check(invalid);
    invalid=c; invalid.near_clip=0; check(invalid);
    invalid=c; invalid.far_clip=c.near_clip; check(invalid);
    invalid=c; invalid.position[1]=std::numeric_limits<float>::quiet_NaN(); check(invalid);
    invalid=c; invalid.yaw=std::numeric_limits<float>::infinity(); check(invalid);
}

void reflection_plane_identity() {
    auto c=camera();
    V3 const surface{1.f,0.f,8.f};
    V3 const incoming=normalized(subtract(surface,c.position));
    std::array<V3,3> const normals{{{0.f,1.f,0.f},{.06f,.99f,-.10f},{-.08f,.995f,.02f}}};
    for(auto raw_normal:normals) {
        auto const normal=normalized(raw_normal);
        auto const reflected=reflect(incoming,normal);
        for(float distance:{2.f,24.f,80.f}) {
            auto const hit=add(surface,scale(reflected,distance));
            auto const mirrored=virtual_hit(hit,surface,normal);
            auto const expected=add(surface,scale(incoming,distance));
            for(unsigned axis=0;axis<3;++axis)
                near(mirrored[axis],expected[axis],3.e-5f,
                     "Mirrored reflected hit must lie on the incoming camera ray");
            V2 surface_pixel{},virtual_pixel{};
            require(reference_history_pixel(c,surface,surface_pixel) &&
                    reference_history_pixel(c,mirrored,virtual_pixel),
                    "Static reflection fixture must project inside the viewport");
            near(virtual_pixel[0],surface_pixel[0],2.e-4f,
                 "Static camera reflected hit must reproject to the water surface X");
            near(virtual_pixel[1],surface_pixel[1],2.e-4f,
                 "Static camera reflected hit must reproject to the water surface Y");
        }
    }
}

void reflected_hit_parallax() {
    auto current=camera(),previous=current;
    previous.position[0]=-2.f;
    V3 const surface{1.f,0.f,8.f},normal{0.f,1.f,0.f};
    auto const incoming=normalized(subtract(surface,current.position));
    auto const hit=add(surface,scale(reflect(incoming,normal),24.f));
    auto const mirrored=virtual_hit(hit,surface,normal);
    V2 current_pixel{},old_surface_pixel{},old_reflection_pixel{};
    require(reference_history_pixel(current,surface,current_pixel) &&
            reference_history_pixel(previous,surface,old_surface_pixel) &&
            reference_history_pixel(previous,mirrored,old_reflection_pixel),
            "Lateral movement fixture must remain on-screen");
    require(std::abs(old_surface_pixel[0]-old_reflection_pixel[0])>20.f,
            "Surface-only reprojection must differ materially from reflected-hit parallax");
    float const focal_pixels=.5f*current.height/
        std::tan(current.fov_y_degrees*3.14159265358979323846f/360.f);
    float const expected_virtual_motion=2.f*focal_pixels/(mirrored[2]-current.position[2]);
    near(old_reflection_pixel[0]-current_pixel[0],expected_virtual_motion,2.e-4f,
         "Reflection reprojection must follow virtual object depth, not water depth");
    TemporalHistoryTracker tracker;
    tracker.begin(previous);
    auto const frame=tracker.begin(current);
    V2 velocity{};
    require(temporal_pixel_velocity(frame,mirrored,velocity),
            "Shared velocity helper must support the mirrored reflection point");
    near(velocity[0],expected_virtual_motion,2.e-4f,
         "Shared reprojection velocity must use previous minus current pixels");
    near(velocity[1],0.f,2.e-4f,"Pure lateral translation must not create vertical velocity");
    tracker.invalidate();
    require(!temporal_pixel_velocity(tracker.begin(current),mirrored,velocity),
            "Invalidated history must never return a usable reflection velocity");
}

void projection_rejection() {
    auto c=camera();
    V2 pixel{};
    require(!reference_history_pixel(c,{0.f,4.f,-8.f},pixel),"Camera origin must reject projection");
    require(!reference_history_pixel(c,{0.f,4.f,-8.f+c.near_clip*.5f},pixel),
            "Near-clipped history must be rejected");
    require(!reference_history_pixel(c,{0.f,4.f,-9.f},pixel),"Behind-camera history must be rejected");
    require(!reference_history_pixel(c,{0.f,4.f,-8.f+c.far_clip+1.f},pixel),
            "Far-clipped history must be rejected");
    V3 const outside{1000.f,4.f,8.f};
    require(temporal_project(c,outside,pixel),"Shared projector intentionally permits off-screen velocity");
    require(!reference_history_pixel(c,outside,pixel),"History sampling must reject off-screen pixels");
    require(!reference_history_pixel(c,{std::numeric_limits<float>::infinity(),4.f,8.f},pixel),
            "Nonfinite history projection must be rejected");
}
} // namespace

int main() {
    try {
        history_lifecycle();
        reset_causes();
        invalid_camera_does_not_publish();
        reflection_plane_identity();
        reflected_hit_parallax();
        projection_rejection();
        std::cout << "PASS: shared temporal tracker reset semantics and reflection geometry reference (6 groups).\n"
                     "CPU only: GPU water shader, motion ghosting and Vulkan resource barriers are not tested here.\n";
        return 0;
    } catch(std::exception const& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
