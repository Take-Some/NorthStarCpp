#include <northstarcpp/navigation_navmesh.hpp>
#include <northstarcpp/navigation_waypoints.hpp>
#include <northstarcpp/navigation_formation.hpp>
#include <northstarcpp/navigation_work_budget.hpp>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace northstarcpp;
using namespace northstarcpp::navigation;
namespace {
void require(bool okay,char const* message) {
    if(!okay)throw std::runtime_error(message);
}

NavSettings unit_settings() {
    NavSettings settings;
    settings.cell_size=1.f;
    settings.padding=2.f;
    settings.max_side=16;
    return settings;
}

std::optional<NavSurface> flat_floor(float,float,float) {
    return NavSurface{0.f,{0.f,1.f,0.f}};
}

void check_build_lifecycle() {
    RuntimeNavMesh mesh(unit_settings());
    const Vector3 start{0.f,0.f,0.f},goal{4.f,0.f,0.f};
    require(mesh.begin_build(start,goal),"Build lifecycle setup failed");
    require(!mesh.advance_build(flat_floor,0) && !mesh.ready() && mesh.node_count()==0,
        "Zero raster budget falsely reported completion");
    require(!mesh.advance_build({},4) && !mesh.ready(),
        "Missing surface sampler falsely reported completion");
    require(!mesh.advance_build(flat_floor,mesh.grid_width()*3),
        "Partial raster unexpectedly finished");
    require(mesh.node_count()>0 && mesh.route(start,goal).status==NavRoute::Status::Invalid,
        "A* used an unfinished raster");
    require(mesh.advance_build(flat_floor,std::numeric_limits<std::size_t>::max()) &&
            mesh.ready(),"Large raster budget overflowed instead of finishing");
    require(mesh.route(start,goal).reached_goal(),"Finished raster could not route");
    require(!mesh.build(start,goal,{}) && !mesh.ready() &&
            mesh.route(start,goal).status==NavRoute::Status::Invalid,
        "Failed rebuild left an old navigation graph active");
}

void check_endpoint_connections() {
    RuntimeNavMesh mesh(unit_settings());
    require(mesh.build({0.f,0.f,0.f},{4.f,0.f,0.f},flat_floor),
        "Endpoint connection build failed");
    const Vector3 start{.2f,0.f,.2f},goal{4.f,0.f,0.f};
    auto at_start=[&](Vector3 point) {
        return std::abs(point.x-start.x)<.0001f &&
               std::abs(point.z-start.z)<.0001f;
    };
    auto no_start_exit=[&](Vector3 a,Vector3){return at_start(a);};
    const auto trapped=mesh.route(start,goal,no_start_exit);
    require(trapped.status==NavRoute::Status::Blocked && !trapped.can_advance(),
        "Route skipped the physical Pawn's blocked connection to the grid");

    // Only one nearby graph entry is reachable from the Pawn. The route
    // must retain that connection, including after waypoint simplification.
    auto start_exit=[&](Vector3 a,Vector3 b) {
        return at_start(a) && !(std::abs(b.x)<.0001f && std::abs(b.z-1.f)<.0001f);
    };
    const auto connected=mesh.route(start,goal,start_exit);
    require(connected.reached_goal(),"Reachable alternate graph entry was ignored");
    auto previous=start;
    for(auto const& step:connected.waypoints) {
        require(!start_exit(previous,step),"Route cut across an unchecked start connector");
        previous=step;
    }

    const Vector3 endpoint{3.8f,0.f,.2f};
    const auto final_blocked=mesh.route({0.f,0.f,0.f},endpoint,
        [&](Vector3,Vector3 b) {
            return std::abs(b.x-endpoint.x)<.0001f && std::abs(b.z-endpoint.z)<.0001f;
        });
    require(final_blocked.status==NavRoute::Status::Blocked &&
            !final_blocked.can_advance(),
        "Blocked final connector was mislabeled as a reusable partial tile");

    RuntimeNavMesh island(unit_settings());
    require(island.build({0.f,0.f,0.f},{1.2f,0.f,0.f},
        [](float x,float z,float)->std::optional<NavSurface> {
            if(std::abs(x)>.001f || std::abs(z)>.001f)return std::nullopt;
            return NavSurface{0.f,{0.f,1.f,0.f}};
        }),"Endpoint projection build failed");
    require(island.route({0.f,0.f,0.f},{1.2f,0.f,0.f}).status==NavRoute::Status::Blocked,
        "Goal outside the navigation projection tolerance was accepted");
}

void check_corner_clearance_and_shortcuts() {
    RuntimeNavMesh corner(unit_settings());
    auto four_cells=[](float x,float z,float)->std::optional<NavSurface> {
        if(x<-.001f || x>1.001f || z<-.001f || z>1.001f)return std::nullopt;
        return NavSurface{0.f,{0.f,1.f,0.f}};
    };
    require(corner.build({0.f,0.f,0.f},{1.f,0.f,1.f},four_cells),
        "Corner clearance build failed");
    auto closed_cardinals=[](Vector3 a,Vector3 b) {
        return std::abs(a.x)<.001f && std::abs(a.z)<.001f &&
               ((std::abs(b.x-1.f)<.001f && std::abs(b.z)<.001f) ||
                (std::abs(b.x)<.001f && std::abs(b.z-1.f)<.001f));
    };
    require(corner.route({0.f,0.f,0.f},{1.f,0.f,1.f},closed_cardinals).status==
            NavRoute::Status::Blocked,
        "Diagonal slipped between two physics-blocked cardinal edges");

    RuntimeNavMesh layered_corner(unit_settings());
    require(layered_corner.build({0.f,0.f,0.f},{1.f,.4f,1.f},
        [&](float x,float z,float probe)->std::optional<NavSurface> {
            auto surface=four_cells(x,z,probe);
            if(surface)surface->height=(x>.5f && z>.5f)?.4f:
                ((x>.5f || z>.5f)?-.4f:0.f);
            return surface;
        }),"Layered corner build failed");
    require(layered_corner.route({0.f,0.f,0.f},{1.f,.4f,1.f}).status==NavRoute::Status::Blocked,
        "Diagonal connected incompatible intermediate floor layers");

    RuntimeNavMesh corridor(unit_settings());
    require(corridor.build({0.f,0.f,0.f},{4.f,0.f,0.f},
        [](float,float z,float)->std::optional<NavSurface> {
            if(std::abs(z)>.001f)return std::nullopt;
            return NavSurface{0.f,{0.f,1.f,0.f}};
        }),"Shortcut validation build failed");
    auto long_segment_blocked=[](Vector3 a,Vector3 b) {
        return std::hypot(a.x-b.x,a.z-b.z)>1.1f;
    };
    const auto route=corridor.route({0.f,0.f,0.f},{4.f,0.f,0.f},long_segment_blocked);
    require(route.reached_goal(),"Individually traversable corridor edges were rejected");
    Vector3 previous{0.f,0.f,0.f};
    for(auto const& step:route.waypoints) {
        require(!long_segment_blocked(previous,step),
            "Waypoint simplification introduced an unvalidated physics segment");
        previous=step;
    }
}

void check_invalid_settings_and_input() {
    for(float tolerance:{-1.f,5.f,std::numeric_limits<float>::infinity(),
                         std::numeric_limits<float>::quiet_NaN()}) {
        auto settings=unit_settings();settings.goal_tolerance=tolerance;
        bool rejected=false;
        try {RuntimeNavMesh invalid(settings);}
        catch(std::invalid_argument const&) {rejected=true;}
        require(rejected,"Invalid endpoint tolerance was accepted");
    }
    RuntimeNavMesh mesh(unit_settings());
    require(mesh.build({0.f,0.f,0.f},{4.f,0.f,0.f},flat_floor),"Input validation build failed");
    const auto invalid=std::numeric_limits<float>::quiet_NaN();
    require(mesh.route({invalid,0.f,0.f},{4.f,0.f,0.f}).status==NavRoute::Status::Invalid,
        "Nonfinite start produced a path");
    require(!mesh.begin_build({0.f,0.f,0.f},{invalid,0.f,0.f}) && !mesh.ready(),
        "Nonfinite rebuild retained old raster state");
}

// Exact segment entry into a rectangle expanded by the test agent radius.
// The corner-following fixture stays outside its square corners too, so it
// is also clear of a physical capsule's rounded Minkowski boundary.
std::optional<float> rectangle_hit(Vector3 from,Vector3 to,
    float min_x,float max_x,float min_z,float max_z) {
    float enter=0.f,leave=1.f;
    auto slab=[&](float origin,float delta,float low,float high) {
        if(std::abs(delta)<.000001f)return origin>=low && origin<=high;
        float first=(low-origin)/delta,last=(high-origin)/delta;
        if(first>last)std::swap(first,last);
        enter=std::max(enter,first);
        leave=std::min(leave,last);
        return enter<=leave;
    };
    if(!slab(from.x,to.x-from.x,min_x,max_x) ||
       !slab(from.z,to.z-from.z,min_z,max_z))return std::nullopt;
    return enter;
}

void check_waypoint_following() {
    constexpr float radius=.325f;
    auto east_barrier=[&](Vector3 from,Vector3 to) {
        auto const hit=rectangle_hit(from,to,7.f-radius,9.f+radius,
                                      -2.f-radius,2.f+radius);
        return hit && navigation_sweep_blocked(*hit);
    };
    const std::vector<Vector3> path{{9.4f,0.f,-2.45f},
                                  {9.4f,0.f,2.75f},{8.f,0.f,6.f}};
    // This is the observed stalled Pawn position with an illustrative safe
    // detour. It is close enough to skip the first corner but cannot yet see
    // the second one with the actual .325m capsule clearance.
    Vector3 position{9.205009f,0.f,-2.983063f};
    require(std::hypot(path[0].x-position.x,path[0].z-position.z)<.6f &&
            !east_barrier(position,path[0]) && east_barrier(position,path[1]),
        "Corner fixture does not distinguish proximity from safe reachability");
    require(advance_waypoint_cursor(position,path,0,false,east_barrier)==0,
        "Waypoint advancement cut inside the east barrier's capsule clearance");

    // Exercise retained corners with the same 120Hz first-order velocity
    // response as the native motor. Every actual movement segment must remain
    // clear, and the Pawn must finish rather than stall at a safe waypoint.
    std::size_t cursor=0;
    Vector3 velocity{};
    constexpr float seconds=1.f/120.f;
    bool reached=false;
    for(int tick=0;tick<1800;++tick) {
        cursor=advance_waypoint_cursor(position,path,cursor,false,east_barrier);
        require(cursor<path.size(),"Complete route advanced beyond its goal");
        const auto target=path[cursor];
        const float dx=target.x-position.x,dz=target.z-position.z;
        const float remaining=std::hypot(dx,dz);
        if(cursor+1==path.size() && remaining<.4f) {reached=true;break;}
        require(remaining>.000001f,"Retained corner became a zero-distance trap");
        const float speed=arrival_speed(2.95f,remaining,seconds);
        const float probe=waypoint_lookahead(remaining,speed);
        const Vector3 look{position.x+dx/remaining*probe,0.f,
                           position.z+dz/remaining*probe};
        const float allowed=east_barrier(position,look)?0.f:speed;
        velocity.x+=(dx/remaining*allowed-velocity.x)*18.f*seconds;
        velocity.z+=(dz/remaining*allowed-velocity.z)*18.f*seconds;
        const Vector3 next{position.x+velocity.x*seconds,0.f,
                           position.z+velocity.z*seconds};
        require(!east_barrier(position,next),
            "Corner following carried the physical Pawn into the barrier");
        position=next;
    }
    require(reached,"Corner following stalled before the goal");

    auto wall=[&](Vector3 from,Vector3 to) {
        auto const hit=rectangle_hit(from,to,-radius,2.f+radius,
                                      -2.f-radius,2.f+radius);
        return hit && navigation_sweep_blocked(*hit);
    };
    const Vector3 approaching{- .8f,0.f,0.f},corner{-.45f,0.f,0.f};
    const float remaining=corner.x-approaching.x;
    const float bounded=waypoint_lookahead(remaining,2.95f);
    require(!wall(approaching,{approaching.x+bounded,0.f,0.f}) &&
             wall(approaching,{approaching.x+2.95f*.35f,0.f,0.f}),
        "Steering probe extended an incoming segment beyond its safe corner");

    // The old .92 hit cutoff accepted a point .075m inside this clearance:
    // contact occurs at .92105 of the segment, not at its endpoint.
    auto const late_hit=rectangle_hit({-1.2f,0.f,0.f},{-.25f,0.f,0.f},
        -radius,2.f+radius,-2.f-radius,2.f+radius);
    require(late_hit && *late_hit>.92f && *late_hit<.99f &&
            navigation_sweep_blocked(*late_hit),
        "A late sphere hit accepted an overlapping waypoint endpoint");

    const std::vector<Vector3> endpoint{{1.f,0.f,0.f}};
    auto clear=[](Vector3,Vector3){return false;};
    require(advance_waypoint_cursor({1.f,0.f,0.f},endpoint,0,false,clear)==0 &&
            advance_waypoint_cursor({1.f,0.f,0.f},endpoint,0,true,clear)==1,
        "Waypoint following lost final-goal or partial-tile completion semantics");
}

void check_work_budget() {
    NavigationWorkBudget work;
    std::array<std::size_t,10> visits{};
    auto add_rasters=[&] {
        work.begin_tick();
        for(std::uint64_t id=visits.size();id>0;--id)
            work.add({id,static_cast<std::size_t>(id-1),false});
    };
    auto raster=[&](NavigationWorkBudget::Job const& job,std::size_t cells) {
        require(cells==NavigationWorkBudget::cells_per_pawn,"Wrong raster slice");
        visits.at(job.object_index)++;
        return false;
    };
    auto no_route=[](NavigationWorkBudget::Job const&) {
        require(false,"Unfinished raster scheduled for A*");
    };
    add_rasters();
    work.run(raster,no_route);
    require(visits==std::array<std::size_t,10>{1,1,1},
        "First tick exceeded the shared raster budget or used insertion order");
    for(int tick=0;tick<3;++tick) {
        add_rasters();
        work.run(raster,no_route);
    }
    require(visits==std::array<std::size_t,10>{2,2,1,1,1,1,1,1,1,1},
        "Over-subscribed raster queue did not rotate across all Pawns");

    std::vector<std::uint64_t> routed;
    for(int tick=0;tick<3;++tick) {
        work.begin_tick();
        work.add({24,0,true});
        work.add({21,0,true});
        work.add({22,0,true});
        work.run([&](auto const&,std::size_t){
            require(false,"Ready routes consumed raster budget");
            return false;
        },[&](auto const& job){routed.push_back(job.pawn);});
    }
    require(routed==std::vector<std::uint64_t>{21,22,24},
        "Ready routes did not receive one independent A* slot per tick");
}
}
int main() {
    RuntimeNavMesh nav;
    auto floor=[](float x,float z,float)->std::optional<NavSurface> {
        // 2 metre thick barrier bisects the direct line. A* MUST find
        // a route through the walkable northern/southern passage.
        if(std::abs(x)<1.f && std::abs(z)<2.5f)return std::nullopt;
        return NavSurface{0.f,{0.f,1.f,0.f}};
    };
    require(nav.begin_build({-4.f,0.f,0.f},{4.f,0.f,0.f}),
        "Failed to begin NavMesh tile rasterization");
    std::size_t slices=0;
    while(!nav.advance_build(floor,12)) {
        if(++slices>1000)throw std::runtime_error("Incremental nav build hung");
        require(!nav.ready(),"NavMesh marked ready with remaining cells");
    }
    require(nav.ready() && nav.node_count()>100 && slices>1,
        "NavMesh incremental rasterization failed");
    auto result=nav.route({-4.f,0.f,0.f},{4.f,0.f,0.f});
    require(result.reached_goal() && result.waypoints.size()>=2,
        "A* failed to route around the static barrier");
    bool detoured=false;
    for(auto const& step:result.waypoints) {
        if(std::abs(step.z)>2.f)detoured=true;
        require(!(std::abs(step.x)<.9f && std::abs(step.z)<2.4f),
            "Path cut through obstacle");
    }
    require(detoured,"NavMesh returned a direct wall-crossing path");

    // Another barrier: sampled centers look walkable, but the capsule
    // sweep forbids crossing a narrow fence between those centers.
    RuntimeNavMesh thin;
    require(thin.build({-3.f,0.f,0.f},{3.f,0.f,0.f},
        [](float,float,float)->std::optional<NavSurface> {
            return NavSurface{0.f,{0.f,1.f,0.f}};
        }),"Flat-floor NavMesh build failed");
    auto blockedEdge=[](Vector3 a,Vector3 b) {
        return a.x<.6f && b.x>=.6f && std::abs(a.z)<1.5f &&
            std::abs(b.z)<1.5f;
    };
    auto fence=thin.route({-3.f,0.f,0.f},{3.f,0.f,0.f},blockedEdge);
    require(fence.reached_goal(),"Sweep-constrained A* did not find passage");

    // The projected start and target can be the same raster cell. Preserve
    // the final movement and check the short segment against physics.
    NavSettings short_settings;
    short_settings.cell_size=1.f;
    RuntimeNavMesh sameCell(short_settings);
    std::size_t floor_probes=0;
    const Vector3 short_start{.17f,0.f,.17f},short_goal{.60f,0.f,.17f};
    require(sameCell.build(short_start,short_goal,
        [&](float,float,float)->std::optional<NavSurface> {
            ++floor_probes;
            return NavSurface{0.f,{0.f,1.f,0.f}};
        }),"Short route raster failed");
    require(floor_probes==3*sameCell.grid_width()*sameCell.grid_height(),
            "Flat-floor raster repeated an identical height probe");
    auto shortRoute=sameCell.route(short_start,short_goal);
    require(shortRoute.reached_goal() && shortRoute.waypoints.size()==1 &&
            shortRoute.waypoints.back().x==short_goal.x,
        "Same-cell navigation dropped the requested endpoint");
    auto shortBlocked=sameCell.route(short_start,short_goal,
        [](Vector3 a,Vector3 b){return a.x<.4f && b.x>.4f;});
    require(shortBlocked.status==NavRoute::Status::Blocked && !shortBlocked.can_advance(),
        "Same-cell route skipped the final physics sweep");

    // Two floors are vertically coincident but disconnected; do not
    // silently teleport between them without a walkable ramp/link.
    RuntimeNavMesh stacked;
    require(stacked.build({-2.f,0.f,0.f},{2.f,3.5f,0.f},
        [](float,float,float probe)->std::optional<NavSurface> {
            return NavSurface{probe>1.75f?3.5f:0.f,{0.f,1.f,0.f}};
        }),"Multilevel NavMesh build failed");
    require(stacked.route({-2.f,0.f,0.f},{2.f,3.5f,0.f}).status==
            NavRoute::Status::Blocked,
        "Multilevel floors were accidentally connected through air");

    // A climbable graded staircase/ramp with per-cell height changes
    // below max_step must connect both ends.
    RuntimeNavMesh ramp;
    auto climbing=[](float x,float,float)->std::optional<NavSurface> {
        return NavSurface{std::clamp((x+3.f)*.25f,0.f,1.5f),
                          {0.f,.9701425f,-.2425356f}};
    };
    require(ramp.build({-3.f,0.f,0.f},{3.f,1.5f,0.f},climbing),
            "Ramp build failed");
    require(ramp.route({-3.f,0.f,0.f},{3.f,1.5f,0.f}).reached_goal(),
            "Ramp failed graded height route");

    // Far goals are addressed in bounded partial tiles. Never claim
    // completion until the actor physically reaches the final tile.
    RuntimeNavMesh distant;
    require(distant.build({0.f,0.f,0.f},{120.f,0.f,0.f},
        [](float,float,float)->std::optional<NavSurface> {
            return NavSurface{0.f,{0.f,1.f,0.f}};
        }),"Partial tile build failed");
    auto partial=distant.route({0.f,0.f,0.f},{120.f,0.f,0.f});
    require(partial.status==NavRoute::Status::Partial &&
            partial.can_advance() && distant.partial_coverage(),
            "Far target should have produced a bounded partial path");
    check_work_budget();
    check_build_lifecycle();
    check_endpoint_connections();
    check_corner_clearance_and_shortcuts();
    check_waypoint_following();
    check_invalid_settings_and_input();
    std::cout<<"NavMesh incremental raster, short paths, multilevel floors and "
             <<"fair work budgets, checked endpoints and corner following: PASS\n";
}
