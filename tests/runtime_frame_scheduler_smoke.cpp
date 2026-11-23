#include "../engine/northstarcpp/modules/editor/window_runtime_frame_scheduler.hpp"
#include "../engine/northstarcpp/modules/editor/window_runtime_visual_components.hpp"
#include <cmath>
#include <stdexcept>
#define CHECK(condition) do { if(!(condition)) throw std::runtime_error(#condition); } while(false)
namespace {
void verify_animation_overrides() {
    using northstarcpp::SceneComponentBlob;
    using namespace northstarcpp::runtime_frame;
    AnimationOverrideScratch scratch;
    std::vector<SceneComponentBlob> components{
        {5, "engine.model.animation", 2, "other-version"},
        {5, "engine.model.animation", 1, "first"},
        {6, "engine.model.look_direction", 1, "other-type"},
        {5, "engine.model.animation", 1, "duplicate"},
        {9, "engine.model.animation", 1, "keep"}
    };

    scratch.apply(components, {{5, "override"}, {6, "added"}, {7, "also-added"}});
    CHECK(components.size()==7);
    CHECK(components[0].payload=="other-version");
    CHECK(components[1].payload=="override");
    CHECK(components[2].payload=="other-type");
    CHECK(components[3].payload=="duplicate");
    CHECK(components[4].payload=="keep");
    for (auto const& entry : components)
        if (entry.type=="engine.model.animation" && entry.entity_id==6)
            CHECK(entry.payload=="added" && entry.version==1);

    scratch.apply(components, {{5, "single-override"}});
    CHECK(components.size()==7 && components[1].payload=="single-override");
    components.resize(2);
    scratch.apply(components, {{6, "new-frame"}, {9, "new-index"}});
    CHECK(components.size()==4);
    CHECK(components[1].payload=="single-override");
}

void verify_seat_pose_frame() {
    using northstarcpp::SceneComponentBlob;
    using namespace northstarcpp::runtime_frame;
    std::vector<SceneComponentBlob> components{
        {12, std::string(vehicle_seat_pose_type), 1, "stale"},
        {12, "engine.model.look_direction", 1, "keep"},
        {7, std::string(vehicle_seat_pose_type), 1, "unrelated"},
        {13, std::string(vehicle_seat_pose_type), 2, "also-stale"}
    };
    VehicleSeatBindings bindings{};
    bindings[0] = {12, 0, 0};
    bindings[1] = {13, 0, 1};
    bindings[2] = {12, 1, 2};
    VehicleSeatPoseFrame frame(components, bindings.begin(), bindings.begin()+3);
    CHECK(components.size()==2);
    CHECK(components[0].payload=="keep" && components[1].payload=="unrelated");

    frame.clear_generated(12);
    frame.append(12, "earlier");
    frame.clear_generated(13);
    frame.append(13, "next");
    frame.clear_generated(12);
    CHECK(components.size()==3 && components.back().payload=="next");
    frame.append(12, "replacement");
    CHECK(components[2].entity_id==13 && components[3].entity_id==12);
    CHECK(components[3].payload=="replacement");
}
} // namespace

int main() {
    verify_animation_overrides();
    verify_seat_pose_frame();
    using northstarcpp::editor::PieFrameStepper;
    using northstarcpp::runtime_frame::advance;
    PieFrameStepper step;
    auto const regular=advance(step,0.033f,false,false,false);
    CHECK(!regular.paused && std::abs(regular.seconds-0.033f)<1e-6f);
    auto const fps=advance(step,1.0f,true,false,false);
    CHECK(!fps.paused && std::abs(fps.seconds-0.05f)<1e-6f);
    auto const freeze=advance(step,0.1f,true,true,false);
    CHECK(freeze.paused && freeze.seconds==0.f);
    CHECK(step.request(true,false));
    auto const single=advance(step,1.0f,true,true,false);
    CHECK(!single.paused && std::abs(single.seconds-1.f/120.f)<1e-6f);
    CHECK(advance(step,0.016f,true,true,false).paused);
    CHECK(step.request(true,false));
    CHECK(advance(step,0.016f,true,true,true).paused);
    CHECK(!step.pending);
}
