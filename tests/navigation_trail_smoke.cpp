#include <northstarcpp/navigation_trail.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace northstarcpp;
using namespace northstarcpp::navigation;

namespace {
void require(bool condition,char const* message) {
    if(!condition)throw std::runtime_error(message);
}
bool close(Vector3 a,Vector3 b) {
    return std::hypot(a.x-b.x,a.y-b.y,a.z-b.z)<.001f;
}
void check_turns() {
    FormationTrail trail;
    trail.sample(1,{0.f,0.f,0.f},0.f);
    trail.sample(1,{0.f,0.f,4.f},0.f);
    trail.sample(1,{4.f,0.f,4.f},1.570796327f);
    require(close(trail.destination(1.f),{3.f,0.f,4.f}),"Follower missed the current segment");
    require(close(trail.destination(4.f),{0.f,0.f,4.f}),"Follower cut the recorded corner");
    require(close(trail.destination(5.f),{0.f,0.f,3.f}),"Follower did not turn along the leader history");
    trail.sample(1,{4.f,0.f,4.f},0.f);
    require(close(trail.destination(5.f),{0.f,0.f,3.f}),"Stationary yaw change rotated the old route");

    trail.reset();
    trail.sample(1,{0.f,0.f,0.f},0.f);
    trail.sample(1,{0.f,0.f,.1f},0.f);
    trail.sample(1,{.1f,0.f,.1f},1.570796327f);
    trail.sample(1,{.2f,0.f,.1f},1.570796327f);
    require(close(trail.destination(.25f),{0.f,0.f,.05f}),"Sub-spacing turn was replaced with a diagonal");
    trail.sample(1,{.23f,0.f,.1f},1.570796327f);
    require(close(trail.destination(.25f),{0.f,0.f,.08f}),"Sub-spacing leader movement was quantized");

    trail.reset();
    trail.sample(1,{0.f,0.f,0.f},0.f);
    trail.sample(1,{0.f,2.f,0.f},0.f);
    trail.sample(1,{3.f,2.f,0.f},1.570796327f);
    require(close(trail.destination(4.f),{0.f,1.f,0.f}),"Trail dropped an elevation change");
}
void check_reset_and_fallback() {
    FormationTrail trail;
    require(close(trail.destination(3.f),{0.f,0.f,0.f}),"Empty trail returned invalid coordinates");
    trail.sample(1,{0.f,0.f,0.f},0.f);
    require(close(trail.destination(3.f),{0.f,0.f,-3.f}),"New group heading fallback failed");
    trail.sample(1,{0.f,0.f,1.f},1.570796327f);
    require(close(trail.destination(3.f),{0.f,0.f,-2.f}),"Short trail did not extend its oldest heading");
    trail.sample(1,{100.f,0.f,100.f},0.f);
    require(trail.sample_count()==1 && trail.history_distance()==0.f &&
            close(trail.destination(2.f),{100.f,0.f,98.f}),"Teleport did not discard obsolete history");
    trail.sample(2,{5.f,0.f,5.f},1.570796327f);
    require(trail.leader()==2 && trail.sample_count()==1 &&
            close(trail.destination(2.f),{3.f,0.f,5.f}),"Leader replacement retained another NPC's history");
    trail.reset();
    require(trail.leader()==0 && trail.sample_count()==0 && trail.history_distance()==0.f,
        "Reset did not release the trail state");
}
void check_bounds() {
    FormationTrail trail;
    for(int i=0;i<=2000;++i)
        trail.sample(1,{0.f,0.f,float(i)*.1f},0.f);
    require(trail.sample_count()<=3,"Straight-line sampling wasted the bounded point buffer");
    require(std::abs(trail.history_distance()-FormationTrail::max_history_distance)<.001f,
        "History exceeded or lost its distance budget");
    require(close(trail.destination(64.f),{0.f,0.f,136.f}),"Long column lost valid leader history");
    require(close(trail.destination(1000.f),{0.f,0.f,120.f}),"Unbounded destination exceeded the trail budget");

    trail.reset();
    Vector3 position{0.f,0.f,0.f};
    trail.sample(1,position,0.f);
    for(int i=0;i<1000;++i) {
        if(i%2)position.x+=.3f;
        else position.z+=.3f;
        trail.sample(1,position,0.f);
        require(trail.sample_count()<=FormationTrail::max_samples,
            "Turning history exceeded its fixed point capacity");
        require(trail.history_distance()<=FormationTrail::max_history_distance+.001f,
            "Turning history exceeded its distance capacity");
    }
    require(close(trail.destination(.15f),{position.x-.15f,position.y,position.z}),
        "Ring-buffer wrapping corrupted the newest segment");
}
void check_invalid_input() {
    FormationTrail trail;
    trail.sample(1,{1.f,2.f,3.f},0.f);
    const auto destination=trail.destination(2.f);
    const float nan=std::numeric_limits<float>::quiet_NaN();
    const float infinity=std::numeric_limits<float>::infinity();
    trail.sample(1,{nan,0.f,0.f},0.f);
    trail.sample(1,{0.f,infinity,0.f},0.f);
    trail.sample(1,{0.f,0.f,0.f},nan);
    trail.sample(0,{0.f,0.f,0.f},0.f);
    require(trail.leader()==1 && trail.sample_count()==1 &&
            close(trail.destination(2.f),destination),"Invalid observation damaged a usable trail");
    for(float distance:{nan,infinity,-1.f,0.f})
        require(close(trail.destination(distance),{1.f,2.f,3.f}),"Invalid distance returned invalid movement");
}
}

int main() {
    check_turns();
    check_reset_and_fallback();
    check_bounds();
    check_invalid_input();
    std::cout<<"Column trail corners, interpolation, bounded history and lifecycle: PASS\n";
}
