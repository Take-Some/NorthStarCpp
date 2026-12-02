#ifdef NDEBUG
#undef NDEBUG
#endif
#include <northstarcpp/character_secondary_motion.hpp>
#include <northstarcpp/skeleton.hpp>
#include <cassert>
#include <algorithm>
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

static Vector3 delta(Vector3 a,Vector3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
static Vector3 cross_test(Vector3 a,Vector3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static float dot_test(Vector3 a,Vector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static void orientation_guard_regression(){
    auto rest=grid(12,14,"UpperBody_jacket_orientation");
    CharacterSecondaryMotionConfig cfg;
    cfg.gravity=0.f;cfg.wind=10.f;cfg.follow=0.f;cfg.damping=1.f;
    cfg.stiffness=.01f;cfg.max_displacement=.95f;cfg.iterations=1;
    cfg.self_collision=false;
    CharacterSecondaryMotion solver;solver.initialize(rest,cfg);
    std::size_t repairs=0,fallbacks=0;
    float min_ratio=1.f;
    for(int frame=0;frame<240;++frame){
        auto source=rest;
        float theta=.7f*std::sin(frame*.04f);
        for(auto& v:source.vertices){
            auto x=v.position.x,y=v.position.y-1.4f;
            v.position.x=x*std::cos(theta)-y*std::sin(theta);
            v.position.y=1.4f+x*std::sin(theta)+y*std::cos(theta);
        }
        auto posed=source;
        solver.step(posed,1.f/30.f,{.025f*std::sin(frame*.2f),-.30f,0});
        repairs+=solver.stats().orientation_corrections;
        fallbacks+=solver.stats().orientation_fallbacks;
        for(std::size_t i=0;i<source.indices.size();i+=3){
            auto a=source.indices[i],b=source.indices[i+1],c=source.indices[i+2];
            auto n=cross_test(delta(source.vertices[b].position,source.vertices[a].position),delta(source.vertices[c].position,source.vertices[a].position));
            auto m=cross_test(delta(posed.vertices[b].position,posed.vertices[a].position),delta(posed.vertices[c].position,posed.vertices[a].position));
            auto ratio=dot_test(n,m)/dot_test(n,n);
            assert(std::isfinite(ratio)&&ratio>=.19999f);
            min_ratio=std::min(min_ratio,ratio);
        }
    }
    assert(repairs>0);
    std::cout<<"SECONDARY_ORIENTATION_PASS frames=240 min_ratio="<<min_ratio<<" repairs="<<repairs<<" fallbacks="<<fallbacks<<"\n";
}
static void xpbd_regression(){
    auto const rest=grid(12,14,"UpperBody_jacket_xpbd");
    auto run=[&](bool xpbd,bool bends){
        CharacterSecondaryMotionConfig cfg;
        cfg.xpbd=xpbd;cfg.bend_distances=bends;
        cfg.gravity=0.f;cfg.wind=10.f;cfg.follow=0.f;cfg.damping=1.f;
        cfg.stiffness=.01f;cfg.max_displacement=.95f;cfg.iterations=1;
        cfg.self_collision=false;
        CharacterSecondaryMotion solver;solver.initialize(rest,cfg);
        std::size_t repairs=0,fallbacks=0,projections=0;
        float min_ratio=1.f,max_error=0.f;
        assert(solver.stats().bending_edges>0);
        for(int frame=0;frame<240;++frame){
            auto source=rest;
            float theta=.7f*std::sin(frame*.04f);
            for(auto& v:source.vertices){
                auto x=v.position.x,y=v.position.y-1.4f;
                v.position.x=x*std::cos(theta)-y*std::sin(theta);
                v.position.y=1.4f+x*std::sin(theta)+y*std::cos(theta);
            }
            auto posed=source;
            solver.step(posed,1.f/30.f,{.025f*std::sin(frame*.2f),-.30f,0});
            auto stat=solver.stats();
            repairs+=stat.orientation_corrections;fallbacks+=stat.orientation_fallbacks;
            projections+=stat.xpbd_projections;
            if(xpbd)assert(stat.max_relative_edge_error<=cfg.max_relative_stretch_error+1.e-5f);
            for(std::size_t i=0;i<source.indices.size();i+=3){
                auto a=source.indices[i],b=source.indices[i+1],c=source.indices[i+2];
                auto n=cross_test(delta(source.vertices[b].position,source.vertices[a].position),delta(source.vertices[c].position,source.vertices[a].position));
                auto m=cross_test(delta(posed.vertices[b].position,posed.vertices[a].position),delta(posed.vertices[c].position,posed.vertices[a].position));
                auto ratio=dot_test(n,m)/dot_test(n,n);
                assert(std::isfinite(ratio)&&ratio>=.19999f);
                min_ratio=std::min(min_ratio,ratio);
                for(auto pair:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}){
                    auto d=delta(source.vertices[pair.first].position,source.vertices[pair.second].position);
                    auto e=delta(posed.vertices[pair.first].position,posed.vertices[pair.second].position);
                    max_error=std::max(max_error,std::abs(std::sqrt(dot_test(e,e)/dot_test(d,d))-1.f));
                }
            }
        }
        if(xpbd){
            assert(projections>0&&max_error<=.35001f);
            auto paused=rest;solver.step(paused,0.f);
            assert(solver.stats().max_offset==0.f&&solver.stats().xpbd_projections==0);
            for(int frame=0;frame<60;++frame){
                auto source=rest;
                solver.step(source,frame%2?1.f/30.f:1.f/120.f);
                assert(std::isfinite(solver.stats().max_offset));
            }
            auto teleported=rest;solver.step(teleported,.3f,{2,0,0});
            assert(solver.stats().max_offset==0.f);
        }
        std::cout<<"CLOTH_XPBD_AB mode="<<(xpbd?(bends?"xpbd_bend":"xpbd_stretch"):"legacy")
                 <<" frames=240 min_area="<<min_ratio<<" repairs="<<repairs<<" fallbacks="<<fallbacks
                 <<" max_edge_error="<<max_error<<" projections="<<projections<<"\n";
        return fallbacks;
    };
    auto legacy=run(false,false);auto stretch=run(true,false);auto bend=run(true,true);
    // Safety is the gate; fallback counts are measured, not promised to improve.
    (void)legacy;(void)stretch;(void)bend;
    CharacterSecondaryMotion solver;CharacterSecondaryMotionConfig bad;
    bad.xpbd=true;bad.stretch_compliance=-1.f;
    bool rejected=false;try{solver.initialize(rest,bad);}catch(std::invalid_argument const&){rejected=true;}
    assert(rejected);
    std::cout<<"XPBD_REGRESSION_PASS\n";
}
static void shared_colored_regression(){
    auto mesh=grid(80,80,"UpperBody_jacket_graph");
    CharacterSecondaryMotionConfig cfg;
    cfg.xpbd=true;cfg.colored_constraints=true;cfg.profile=true;
    cfg.self_collision=false;cfg.body_collision=false;
    CharacterSecondaryMotion a,b,other;
    a.initialize(mesh,cfg);
    cfg.parallel_constraints=true;b.initialize(mesh,cfg);
    assert(a.shares_archetype(b)&&b.stats().archetype_reused);
    assert(a.stats().stretch_colors>1&&a.stats().bend_colors>1);
    auto changed=mesh;std::swap(changed.indices[0],changed.indices[1]);
    other.initialize(changed,cfg);assert(!other.shares_archetype(a));
    std::size_t batches=0,projections=0;
    float position_error=0.f,normal_error=0.f;
    for(int frame=0;frame<30;++frame){
        auto x=mesh,y=mesh;
        for(size_t i=0;i<x.vertices.size();++i){
            x.vertices[i].position.x+=.02f*std::sin(frame*.1f+x.vertices[i].position.y);
            y.vertices[i].position=x.vertices[i].position;
        }
        a.step(x,1.f/60.f);b.step(y,1.f/60.f);
        for(size_t i=0;i<x.vertices.size();++i){
            auto const& p=x.vertices[i];auto const& q=y.vertices[i];
            float pe=std::sqrt(dot_test(delta(p.position,q.position),delta(p.position,q.position)));
            float ne=std::sqrt(dot_test(delta(p.normal,q.normal),delta(p.normal,q.normal)));
            assert(std::isfinite(pe)&&std::isfinite(ne));
            position_error=std::max(position_error,pe);normal_error=std::max(normal_error,ne);

        }
        if(position_error>1.e-6f||normal_error>1.e-5f){std::cerr<<"Parity error frame="<<frame<<" pos="<<position_error<<" norm="<<normal_error<<" batches="<<b.stats().parallel_batches<<"\n";throw std::runtime_error("Colored execution parity");}
        assert(a.stats().xpbd_projections==b.stats().xpbd_projections);
        assert(a.stats().orientation_fallbacks==b.stats().orientation_fallbacks);
        batches+=b.stats().parallel_batches;projections+=b.stats().xpbd_projections;
    }
    assert(batches>0&&projections>0);
    auto colors=b.stats().stretch_colors;
    a.reset();assert(b.active()); // shared topology outlives any one NPC
    std::cout<<"CLOTH_SHARED_GRAPH_PASS colors="<<colors<<" parallel_batches="<<batches<<" projections="<<projections<<" frames=30 position_error="<<position_error<<" normal_error="<<normal_error<<"\n";
}
static void reduced_mesh_regression(){
    auto rest=grid(80,80,"UpperBody_jacket_reduced");
    for(auto& v:rest.vertices){v.position.x*=.1f;v.position.y=1.f+(v.position.y-1.f)*.1f;}
    CharacterSecondaryMotionConfig cfg;
    cfg.xpbd=true;cfg.colored_constraints=true;cfg.simulation_cell_size=.025f;
    cfg.body_collision=false;cfg.self_collision=false;
    CharacterSecondaryMotion solver;solver.initialize(rest,cfg);
    auto st=solver.stats();
    assert(st.simulation_vertices<st.vertices&&st.simulation_edges<st.edges);
    float max_offset=0.f;
    size_t projections=0;
    for(int frame=0;frame<60;++frame){
        auto source=rest;
        for(auto& v:source.vertices)v.position.x+=.02f*std::sin(frame*.1f+v.position.y);
        auto posed=source;solver.step(posed,1.f/60.f);
        assert(posed.indices==source.indices&&posed.vertices.size()==source.vertices.size());
        st=solver.stats();projections+=st.xpbd_projections;max_offset=std::max(max_offset,st.max_offset);
        assert(st.max_relative_edge_error<=.35001f);
        for(size_t i=0;i<posed.vertices.size();++i){
            auto const& a=posed.vertices[i];auto const& b=source.vertices[i];
            assert(a.u==b.u&&a.v==b.v);
        }
        for(size_t i=0;i<source.indices.size();i+=3){
            auto a=source.indices[i],b=source.indices[i+1],c=source.indices[i+2];
            auto n=cross_test(delta(source.vertices[b].position,source.vertices[a].position),delta(source.vertices[c].position,source.vertices[a].position));
            auto m=cross_test(delta(posed.vertices[b].position,posed.vertices[a].position),delta(posed.vertices[c].position,posed.vertices[a].position));
            if(dot_test(n,n)>1.e-18f)assert(dot_test(n,m)/dot_test(n,n)>=.1999f);
        }
    }
    assert(projections>0&&max_offset>1.e-5f);
    auto paused=rest;solver.step(paused,0.f);assert(solver.stats().max_offset==0.f);
    std::cout<<"REDUCED_CLOTH_PASS source="<<st.vertices<<" simulation="<<st.simulation_vertices<<" source_edges="<<st.edges<<" simulation_edges="<<st.simulation_edges<<" frames=60 projections="<<projections<<" max_offset="<<max_offset<<"\n";
}
static void fitted_legwear_regression(){
    for(auto name:{"pants_punk_0_skinned","LowerBody_pants_street_0_skinned","LowerBody_jeans_skinned","LowerBody_leggings_skinned"}){
        auto mesh=grid(18,22,name);
        CharacterSecondaryMotion solver;solver.initialize(mesh);
        assert(!solver.active()&&!character_secondary_motion_candidate(mesh));
        for(unsigned frame=0;frame<120;++frame){
            for(auto& v:mesh.vertices)v.position.x+=.005f*std::sin(float(frame)*.1f+v.position.y);
            auto source=mesh;
            solver.step(mesh,1.f/60.f,{0,0,.02f});
            for(size_t i=0;i<mesh.vertices.size();++i){
                auto const& a=source.vertices[i];auto const& b=mesh.vertices[i];
                assert(a.position.x==b.position.x&&a.position.y==b.position.y&&a.position.z==b.position.z);
                assert(a.normal.x==b.normal.x&&a.normal.y==b.normal.y&&a.normal.z==b.normal.z);
            }
        }
    }
    std::cout<<"FITTED_LEGWEAR_PASS variants=4 frames=480\n";
}
static CharacterSecondaryMotionConfig authored_hair_profile(){
    CharacterSecondaryMotionConfig cfg;
    cfg.cloth=false;cfg.hair=true;cfg.hair_card_roots=true;
    cfg.gravity=9.81f;cfg.damping=.94f;cfg.follow=.10f;cfg.wind=0.f;
    cfg.max_displacement=.18f;cfg.iterations=5;
    cfg.xpbd=true;cfg.bend_distances=true;
    cfg.self_collision=false;cfg.body_collision=true;
    return cfg;
}
static MeshAsset hair_ribbon(float root_y=1.7f,bool upward=false){
    auto mesh=grid(2,12,"hair_kayla_regression_skinned");
    for(std::size_t i=0;i<mesh.vertices.size();++i){
        auto& v=mesh.vertices[i];float const t=float(i/2)/11.f;
        v.position={i%2?.01f:-.01f,root_y+(upward?.4f:-.4f)*t,.105f};
        // Real source cards have unequal V on opposite sides and sometimes
        // only one maximum-V tip. Only the root cap has equal minimum V.
        v.v=t*(i%2?.97f:1.f);v.normal={0,0,1};
    }
    return mesh;
}
static void assert_hair_roots(MeshAsset const& source,MeshAsset const& result,
                              CharacterSecondaryMotionStats const& st){
    assert(st.hair_root_max_error<=1.e-7f);
    for(auto i:{std::size_t{0},std::size_t{1}})
        assert(dot_test(delta(source.vertices[i].position,result.vertices[i].position),
                        delta(source.vertices[i].position,result.vertices[i].position))<=1.e-14f);
    assert(std::isfinite(st.hair_tip_max_relative_speed));
    assert(st.hair_max_offset<=.1801f);
    assert(st.hair_max_capsule_penetration<=1.e-5f);
    assert(source.indices==result.indices&&source.vertices.size()==result.vertices.size());
    for(std::size_t i=0;i<source.vertices.size();++i){
        assert(source.vertices[i].u==result.vertices[i].u&&source.vertices[i].v==result.vertices[i].v);
        auto const& v=result.vertices[i];
        assert(std::isfinite(v.position.x)&&std::isfinite(v.position.y)&&std::isfinite(v.position.z));
        assert(std::isfinite(v.normal.x)&&std::isfinite(v.normal.y)&&std::isfinite(v.normal.z));
    }
}
static void hair_root_topology_regression(){
    auto cfg=authored_hair_profile();
    for(auto const& source:{hair_ribbon(1.3f,false),hair_ribbon(1.5f,true)}){
        CharacterSecondaryMotion solver;solver.initialize(source,cfg);
        auto st=solver.stats();
        assert(st.hair_cards==1&&st.hair_root_vertices==2&&st.hair_tip_vertices==2);
        assert(st.hair_fallback_vertices==0&&st.anchored==2);
        for(unsigned frame=0;frame<80;++frame){
            auto posed=source;
            for(auto& v:posed.vertices)v.position.x+=.025f*std::sin(frame*.12f);
            auto fresh=posed;solver.step(posed,1.f/60.f);
            assert_hair_roots(fresh,posed,solver.stats());
        }
    }
    // An ambiguous root edge must not invent attachments on another groom.
    auto ambiguous=hair_ribbon();ambiguous.vertices[1].v=.01f;
    CharacterSecondaryMotion fallback;fallback.initialize(ambiguous,cfg);
    assert(fallback.stats().hair_cards==0&&fallback.stats().hair_fallback_vertices==ambiguous.vertices.size());
    auto legacy=hair_ribbon();cfg.hair_card_roots=false;
    fallback.initialize(legacy,cfg);
    assert(fallback.stats().hair_cards==0&&fallback.stats().hair_fallback_vertices==legacy.vertices.size());
    std::cout<<"HAIR_CARD_ROOTS_PASS low_roots=2 upward_roots=2 ambiguous_fallback=1\n";
}
static void hair_inertia_stop_regression(){
    auto const source=hair_ribbon();auto cfg=authored_hair_profile();
    CharacterSecondaryMotion solver;solver.initialize(source,cfg);
    for(unsigned frame=0;frame<60;++frame){auto posed=source;solver.step(posed,1.f/60.f);}
    float lag=0.f,response=0.f,settled=0.f;
    for(unsigned frame=0;frame<300;++frame){
        float const travel=frame<40?.0003f*float(frame+1):0.f;
        auto frame_map=math::create_translation({-travel,0,0});
        auto posed=source;
        solver.step(posed,1.f/60.f,{travel,0,0},{},&frame_map);
        auto st=solver.stats();assert_hair_roots(source,posed,st);
        auto const tip=posed.vertices.back().position.x-source.vertices.back().position.x;
        if(frame<40)lag=std::max(lag,-tip);
        if(frame>=40&&frame<100)response=std::max(response,st.hair_tip_max_relative_speed);
        if(frame>=280)settled=std::max(settled,std::abs(tip));
    }
    assert(lag>.001f&&response>.005f&&settled<lag*.25f+1.e-4f);
    std::cout<<"HAIR_INERTIA_STOP_PASS wind=0 lag="<<lag<<" stop_relative_speed="<<response
             <<" settled_horizontal_offset="<<settled<<"\n";
}
static MeshAsset rotated_hair(MeshAsset const& source,math::float4x4 const& rotation){
    auto result=source;
    for(auto& v:result.vertices){
        auto p=rotation.transform_position({v.position.x,v.position.y,v.position.z});
        auto n=rotation.transform_direction({v.normal.x,v.normal.y,v.normal.z});
        v.position={p.x,p.y,p.z};v.normal={n.x,n.y,n.z};
    }
    return result;
}
static void hair_frame_turn_regression(){
    auto const source=hair_ribbon();auto cfg=authored_hair_profile();cfg.gravity=0.f;
    CharacterSecondaryMotion actor,head;actor.initialize(source,cfg);head.initialize(source,cfg);
    {auto a=source,b=source;actor.step(a,1.f/60.f);head.step(b,1.f/60.f);}
    float max_world_error=0.f,max_tip_offset=0.f;
    constexpr float increment=1.57079632679f/60.f;
    auto const prior_to_current=math::create_rotation_y(-increment);
    for(unsigned frame=1;frame<=60;++frame){
        auto const current_world=math::create_rotation_y(float(frame)*increment);
        auto const fresh_world=rotated_hair(source,current_world);
        auto a=source,b=fresh_world;
        actor.step(a,1.f/60.f,{0,0,0},{},&prior_to_current);
        head.step(b,1.f/60.f);
        assert_hair_roots(source,a,actor.stats());assert_hair_roots(fresh_world,b,head.stats());
        auto const world_a=rotated_hair(a,current_world);
        for(std::size_t i=0;i<a.vertices.size();++i){
            auto d=delta(world_a.vertices[i].position,b.vertices[i].position);
            max_world_error=std::max(max_world_error,std::sqrt(dot_test(d,d)));
        }
        max_tip_offset=std::max(max_tip_offset,head.stats().hair_tip_max_offset);
    }
    // Rotating the actor frame and rotating its head pose describe the same
    // physical world motion. This detects wrong matrix order or double impulse.
    assert(max_world_error<.0005f&&max_tip_offset>.001f);
    auto teleport=source;actor.step(teleport,.35f,{3,0,0});
    assert(actor.stats().max_offset==0.f&&actor.stats().hair_tip_max_relative_speed==0.f);
    std::cout<<"HAIR_FRAME_TURN_PASS degrees=90 world_error="<<max_world_error
             <<" tip_offset="<<max_tip_offset<<" teleport_reset=1\n";
}
static void hair_capsule_contact_regression(){
    auto const source=hair_ribbon();auto cfg=authored_hair_profile();
    CharacterSecondaryMotion solver;solver.initialize(source,cfg);
    std::vector<CharacterBodyCapsule> body{{{0,1.28f,0},{0,1.72f,0},.105f}};
    std::size_t contacts=0;float max_penetration=0.f;
    for(unsigned frame=0;frame<120;++frame){
        auto posed=source;
        auto frame_map=math::create_translation({0,0,-.008f});
        solver.step(posed,1.f/60.f,{0,0,.008f},body,&frame_map);
        auto st=solver.stats();assert_hair_roots(source,posed,st);
        contacts+=st.hair_body_contacts;
        max_penetration=std::max(max_penetration,st.hair_max_capsule_penetration);
    }
    assert(contacts>0);
    std::cout<<"HAIR_CAPSULE_CONTACT_PASS contacts="<<contacts<<" max_penetration="<<max_penetration<<"\n";
}
static void hair_skull_proxy_regression(){
    Skeleton rig;
    std::array<char const*,5> names{"Neck","Neck1","Head","LeftEye","RightEye"};
    // Deliberately offset and rotate the rig basis: no model-world coordinates
    // or default bone axes may leak into the derived anatomical proxy.
    std::array<math::float3,5> points{{{.4f,1.509f,-.076f},{.4f,1.568f,-.054f},
        {.4f,1.640f,-.040f},{.428f,1.692f,.046f},{.372f,1.692f,.046f}}};
    auto const basis=math::create_rotation_y(.7f)*math::create_translation({.2f,.3f,-.2f});
    std::vector<math::float4x4> palette;
    for(std::size_t i=0;i<names.size();++i){
        SkeletonJoint joint;joint.name=names[i];rig.joints.push_back(joint);
        auto p=basis.transform_position(points[i]);
        rig.inverse_bind.push_back(math::create_translation({-p.x,-p.y,-p.z}));
        math::float4x4 identity;identity.identity();palette.push_back(identity);
    }
    auto legacy=character_animated_body_capsules(rig,palette,basis);
    auto full=character_animated_body_capsules(rig,palette,basis,true);
    assert(legacy.size()==1&&full.size()==2);
    auto const skull=full.back();
    assert(std::abs(skull.radius-.084f)<1.e-5f);
    float const top=skull.end.y+skull.radius+.006f;
    assert(top>1.79f&&top<1.83f);
    auto const head=points[2];
    palette[2]=math::create_translation({-head.x,-head.y,-head.z})*
        math::create_rotation_z(.8f)*math::create_translation(head);
    auto turned=character_animated_body_capsules(rig,palette,basis,true).back();
    auto expected=palette[2].transform_position({skull.end.x,skull.end.y,skull.end.z});
    Vector3 const error{turned.end.x-expected.x,turned.end.y-expected.y,turned.end.z-expected.z};
    assert(dot_test(error,error)<1.e-12f);
    assert(std::abs(turned.end.x-skull.end.x)>.02f);
    rig.joints[3].name="MissingEye";
    assert(character_animated_body_capsules(rig,palette,basis,true).size()==legacy.size());
    std::cout<<"HAIR_SKULL_PROXY_PASS radius="<<skull.radius<<" top_with_margin="<<top
             <<" head_rotation=1 missing_landmark_fallback=1\n";
}
static void hair_card_fallback_isolation_regression(){
    auto const healthy=hair_ribbon();auto combined=healthy;
    auto unstable=hair_ribbon(1.5f,true);
    auto const base=static_cast<std::uint32_t>(combined.vertices.size());
    for(auto v:unstable.vertices){v.position.x+=.25f;combined.vertices.push_back(v);}
    for(auto i:unstable.indices)combined.indices.push_back(base+i);
    combined.sections[0].index_count=combined.indices.size();
    auto cfg=authored_hair_profile();
    // Deliberate safety stress: gravity compresses the upward card against an
    // exact area guard. The separate hanging card remains physically valid.
    cfg.xpbd=false;cfg.bend_distances=false;cfg.gravity=30.f;
    cfg.min_projected_area_ratio=1.f;cfg.follow=0.f;cfg.damping=1.f;
    cfg.stiffness=.01f;cfg.iterations=1;
    CharacterSecondaryMotion solo,together;solo.initialize(healthy,cfg);together.initialize(combined,cfg);
    std::size_t fallback_cards=0;float max_error=0.f,healthy_motion=0.f;
    for(unsigned frame=0;frame<10;++frame){
        auto a=healthy,b=combined;solo.step(a,1.f/30.f);together.step(b,1.f/30.f);
        auto const st=together.stats();fallback_cards+=st.hair_card_fallbacks;
        assert(st.hair_reset_vertices<=unstable.vertices.size());
        assert(st.hair_root_max_error<=1.e-7f);
        for(std::size_t i=0;i<a.vertices.size();++i){
            auto d=delta(a.vertices[i].position,b.vertices[i].position);
            max_error=std::max(max_error,std::sqrt(dot_test(d,d)));
        }
        healthy_motion=std::max(healthy_motion,solo.stats().hair_max_offset);
    }
    assert(fallback_cards>0&&healthy_motion>.001f&&max_error<1.e-6f);
    std::cout<<"HAIR_CARD_FALLBACK_ISOLATION_PASS fallback_cards="<<fallback_cards
             <<" healthy_motion="<<healthy_motion<<" unrelated_error="<<max_error<<"\n";
}
int main() {
    hair_card_fallback_isolation_regression();
    hair_skull_proxy_regression();
    hair_root_topology_regression();
    hair_inertia_stop_regression();
    hair_frame_turn_regression();
    hair_capsule_contact_regression();
    fitted_legwear_regression();
    reduced_mesh_regression();
    shared_colored_regression();
    xpbd_regression();
    orientation_guard_regression();
    capsule_collision_regression();
    nonadjacent_cloth_contact_regression();
    skinned_pose_follow_regression();
    verify("hair_pixie_0_skinned",true);
    verify("jacket_business_0_skinned",false);
    verify("shirt_casual_0_skinned",false);
    verify("accessory_scarf_rogue_0_skinned",false);
    verify("UpperBody_jacket_business_0_skinned",false);
    verify("LowerBody_pants_loose_test_skinned",false);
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
