#ifdef NDEBUG
#undef NDEBUG
#endif
#include <northstarcpp/character_secondary_motion.hpp>
#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace northstarcpp;

static MeshAsset grid(int columns,int rows,std::string name) {
    MeshAsset mesh;
    for(int j=0;j<rows;++j)
        for(int i=0;i<columns;++i) {
            MeshVertex v;
            v.position={.06f*(i-columns/2),1.f+.075f*(rows-1-j),.03f};
            v.normal={0,0,1};
            v.u=float(i)/float(columns-1);
            v.v=float(j)/float(rows-1);
            mesh.vertices.push_back(v);
        }
    for(int j=0;j+1<rows;++j)for(int i=0;i+1<columns;++i) {
        auto a=std::uint32_t(j*columns+i);
        auto b=a+1u,c=a+std::uint32_t(columns),d=c+1u;
        mesh.indices.insert(mesh.indices.end(),{a,c,b,b,c,d});
    }
    MeshSection section;
    section.name=std::move(name);
    section.first_index=0;
    section.index_count=mesh.indices.size();
    section.material_reference="characters/test/materials/cloth.ymat@cloth";
    mesh.sections.push_back(std::move(section));
    return mesh;
}
static void verify(std::string section,bool is_hair) {
    auto mesh=grid(10,12,section);
    auto const rest=mesh;
    CharacterSecondaryMotion simulation;
    simulation.initialize(mesh);
    auto init=simulation.stats();
    assert(init.vertices==120 && init.edges>150 && init.anchored>0);
    assert(is_hair?init.hair_vertices==120:init.cloth_vertices==120);
    bool moved=false;
    for(int frame=0;frame<90;++frame) {
        mesh=rest; // YCD CPU skin supplies a FRESH mesh every frame.
        for(auto& v:mesh.vertices) v.position.x+=
            .015f*std::sin(float(frame)*.16f+v.position.y);
        simulation.step(mesh,1.f/60.f,{.003f,0,0});
        assert(std::isfinite(simulation.stats().max_offset));
        assert(simulation.stats().max_offset<=.181f);
        if(frame>25 && simulation.stats().max_offset>.006f)moved=true;
        for(std::size_t i=0;i<mesh.vertices.size();++i) {
            assert(mesh.vertices[i].u==rest.vertices[i].u);
            assert(mesh.vertices[i].v==rest.vertices[i].v);
            assert(std::isfinite(mesh.vertices[i].normal.x));
        }
    }
    assert(moved);
    // Changing appearance or teleporting must never keep old dynamics.
    mesh=rest;simulation.step(mesh,.35f,{9,0,0});
    assert(simulation.stats().max_offset<.00001f);
    auto stat=simulation.stats();
    std::cout<<"SECONDARY_MOTION_PASS "<<section<<" vertices="<<stat.vertices
             <<" anchors="<<stat.anchored<<" edges="<<stat.edges<<"\n";
}
static void skinned_pose_follow_regression() {
    auto const source=grid(10,12,"UpperBody_jacket_source_0_skinned");
    CharacterSecondaryMotionConfig cfg;
    cfg.gravity=0.f;cfg.wind=0.f;cfg.follow=.1f;
    CharacterSecondaryMotion solver;
    solver.initialize(source,cfg);
    for(int frame=0;frame<160;++frame) {
        auto sample=source;
        const float dx=.35f*std::sin(frame*.19f);
        const float dy=.22f*std::sin(frame*.13f);
        for(auto& v:sample.vertices) {v.position.x+=dx;v.position.y+=dy;}
        solver.step(sample,1.f/60.f);
        for(std::size_t i=0;i<sample.vertices.size();++i) {
            assert(std::abs(sample.vertices[i].position.x-
                (source.vertices[i].position.x+dx))<.001f);
            assert(std::abs(sample.vertices[i].position.y-
                (source.vertices[i].position.y+dy))<.001f);
        }
    }
    cfg.wind=4.f;cfg.gravity=12.f;
    solver.initialize(source,cfg);
    for(int frame=0;frame<100;++frame) {
        auto sample=source;
        solver.step(sample,1.f/60.f);
        for(std::size_t i=0;i<sample.vertices.size();++i)
            assert(sample.vertices[i].position.z>=source.vertices[i].position.z-.0031f);
    }
    std::cout<<"SECONDARY_MOTION_YCD_POSE_FOLLOW_PASS 160 frames 100 contacts\n";
}
static void capsule_collision_regression() {
    auto original=grid(10,12,"UpperBody_jacket_body_0_skinned");
    CharacterSecondaryMotionConfig cfg;
    cfg.gravity=12.f;cfg.wind=0.f;cfg.max_displacement=.5f;
    cfg.self_collision=false;
    CharacterSecondaryMotion solver;
    solver.initialize(original,cfg);
    std::vector<CharacterBodyCapsule> capsule{
        {{0.f,1.02f,.03f},{0.f,1.75f,.03f},.14f}
    };
    std::size_t contacts=0;
    for(int frame=0;frame<40;++frame) {
        auto fresh=original;
        // The skinned animated body and cloth translate together.
        float const dx=.07f*std::sin(float(frame)*.3f);
        for(auto& v:fresh.vertices)v.position.x+=dx;
        capsule[0].start.x=dx;capsule[0].end.x=dx;
        solver.step(fresh,1.f/60.f,{0.f,0.f,0.f},capsule);
        contacts+=solver.stats().body_contacts;
    }
    assert(contacts>0);
    std::cout<<"SECONDARY_ANIMATED_BODY_CONTACT_PASS contacts="<<contacts<<"\n";
}
static void nonadjacent_cloth_contact_regression() {
    auto original=grid(8,8,"UpperBody_jacket_a_skinned");
    auto other=grid(8,8,"UpperBody_jacket_b_skinned");
    auto count=static_cast<std::uint32_t>(original.vertices.size());
    for(auto& vertex:other.vertices)vertex.position.z+=.12f;
    auto start=original.indices.size();
    original.vertices.insert(original.vertices.end(),
        other.vertices.begin(),other.vertices.end());
    for(auto index:other.indices)original.indices.push_back(index+count);
    other.sections[0].first_index=start;
    original.sections.push_back(other.sections[0]);
    CharacterSecondaryMotionConfig cfg;
    cfg.gravity=0.f;cfg.wind=0.f;cfg.follow=0.f;
    cfg.body_collision=false;
    cfg.self_collision_distance=.025f;
    cfg.self_collision_budget=1000;
    CharacterSecondaryMotion solver;
    solver.initialize(original,cfg);
    auto fresh=original;
    solver.step(fresh,1.f/60.f); // Bootstrap skin pose.
    fresh=original;
    for(std::size_t i=count;i<fresh.vertices.size();++i)
        fresh.vertices[i].position.z-=.115f;
    solver.step(fresh,1.f/60.f);
    assert(solver.stats().self_contacts>0);
    // Collapse the two independently authored layers onto the same skinned
    // positions. Their rest separation supplies the missing contact normal.
    CharacterSecondaryMotion coincident;
    coincident.initialize(original,cfg);
    fresh=original;
    coincident.step(fresh,1.f/60.f);
    fresh=original;
    for(std::size_t i=0;i<count;++i) {
        fresh.vertices[i+count].position=fresh.vertices[i].position;
        fresh.vertices[i].normal={0,0,-1};
    }
    coincident.step(fresh,1.f/60.f);
    assert(coincident.stats().self_contacts>0);
    auto const hem=count-1;
    float const gap=fresh.vertices[hem+count].position.z-fresh.vertices[hem].position.z;
    assert(gap >= cfg.self_collision_distance * .95f);
    std::cout<<"SECONDARY_CLOTH_SELF_CONTACT_PASS contacts="
             <<solver.stats().self_contacts<<"\n";
}

int main() {
    capsule_collision_regression();
    nonadjacent_cloth_contact_regression();
    skinned_pose_follow_regression();
    verify("hair_pixie_0_skinned",true);
    verify("jacket_business_0_skinned",false);
    verify("shirt_casual_0_skinned",false);
    verify("accessory_scarf_rogue_0_skinned",false);
    verify("UpperBody_jacket_business_0_skinned",false);
    verify("LowerBody_pants_street_0_skinned",false);
    verify("Accessories_accessory_scarf_rogue_0_skinned",false);
    auto rig=grid(6,10,"face_skinned");
    CharacterSecondaryMotion physics;
    physics.initialize(rig);
    assert(!physics.active()); // Face must never be treated as cloth.
    auto hands=grid(6,10,"UpperBody_hands_skinned");
    physics.initialize(hands);
    assert(!physics.active()); // Hands must not flap as cloth.
    bool caught=false;
    try {CharacterSecondaryMotionConfig bad;bad.iterations=0;
         physics.initialize(rig,bad);}
    catch(std::invalid_argument const&) {caught=true;}
    assert(caught);
    std::cout<<"CHARACTER_SECONDARY_MOTION_PASS\n";
}
