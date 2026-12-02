#include <northstarcpp/navigation_agent.hpp>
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
bool near(float a,float b) {return std::abs(a-b)<.0001f;}

void check_authored_capsule() {
    Scene scene;
    SceneObject pawn;
    pawn.node.id=7;
    pawn.size=1.8f;
    auto collider=collision_authoring::defaults(pawn.size);
    collider.shape=collision_authoring::Shape::Capsule;
    collider.dimensions={.65f,1.8f,.65f};
    collider.object_type=collision_authoring::ObjectType::Pawn;
    collision_authoring::assign(scene,pawn.node.id,collider);
    auto agent=navigation_agent(scene,pawn);
    require(agent.supported && !agent.conservative_box && agent.probe_count==3,
        "Authored humanoid capsule did not produce bounded vertical probes");
    require(near(agent.radius,.325f) && near(agent.crowd_radius,.325f),
        "NPC clearance did not match its authored capsule diameter");
    require(agent.radius>.30f,"A 0.60m passage incorrectly admits the 0.65m Pawn");
    require(near(agent.probe_offsets[0].y,.55f) &&
            near(agent.probe_offsets[1].y,1.0225f) &&
            near(agent.probe_offsets[2].y,1.495f),
        "Capsule probe heights were not measured from its foot origin");

    collider.offset={.3f,.1f,.4f};
    collision_authoring::assign(scene,pawn.node.id,collider);
    agent=navigation_agent(scene,pawn);
    require(near(agent.radius,.325f) && near(agent.crowd_radius,.825f),
        "Translated collider did not enlarge the origin-centered crowd envelope");
    require(near(agent.probe_offsets[0].x,.3f) &&
            near(agent.probe_offsets[0].y,.65f) &&
            near(agent.probe_offsets[0].z,.4f),
        "Collider offsets were lost from sweep origins");
}

void check_sphere_and_box() {
    auto sphere=collision_authoring::defaults(1.f);
    sphere.shape=collision_authoring::Shape::Sphere;
    sphere.dimensions={.8f,2.f,1.2f};
    auto agent=navigation_agent(sphere);
    require(agent.supported && agent.probe_count==1 && near(agent.radius,.4f) &&
            near(agent.height,.8f) && near(agent.probe_offsets[0].y,.42f),
        "Sphere sizing disagrees with the native width-based shape");

    Scene scene;
    SceneObject body;
    body.node.id=8;
    body.size=1.8f;
    agent=navigation_agent(scene,body);
    require(agent.supported && agent.conservative_box && agent.probe_count==1 &&
            near(agent.radius,std::hypot(.9f,.9f)),
        "Unprofiled box did not use the actual default body footprint");
    for(std::size_t i=0;i<agent.probe_count;++i)
        require(near(agent.probe_offsets[i].y-agent.radius,NavigationAgent::floor_skin),
            "Conservative box probe intersects its supporting floor");

    auto box=collision_authoring::defaults(1.f);
    box.dimensions={.4f,3.f,.8f};
    agent=navigation_agent(box);
    require(agent.supported && agent.probe_count<=NavigationAgent::max_probes &&
            near(agent.crowd_radius,std::hypot(.2f,.4f)),
        "Rectangular body corners were excluded from the crowd footprint");
    require(agent.probe_offsets[0].y-agent.radius>0.f &&
            near(agent.probe_offsets[agent.probe_count-1].y+agent.radius,
                 box.dimensions.y+NavigationAgent::floor_skin),
        "Tall box probes have invalid floor/head heights");
}

void check_invalid_and_unknown_shapes() {
    auto collider=collision_authoring::defaults(1.f);
    collider.dimensions.x=std::numeric_limits<float>::quiet_NaN();
    require(!navigation_agent(collider).supported,"Nonfinite collider enabled navigation probes");
    collider=collision_authoring::defaults(1.f);
    collider.shape=collision_authoring::Shape::Capsule;
    collider.dimensions={2.f,1.f,2.f};
    require(!navigation_agent(collider).supported,"Invalid capsule dimensions were accepted");
    for(auto shape:{collision_authoring::Shape::ComplexMesh,collision_authoring::Shape::AutoConvex}) {
        collider=collision_authoring::defaults(1.f);
        collider.shape=shape;
        auto agent=navigation_agent(collider);
        require(!agent.supported && agent.probe_count==0,
            "Cooked geometry was assigned an unproven primitive clearance");
    }
}
}

int main() {
    check_authored_capsule();
    check_sphere_and_box();
    check_invalid_and_unknown_shapes();
    std::cout<<"NPC authored collider radius, offsets and bounded probes: PASS\n";
}
