#include <northstarcpp/navigation_crowd.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace northstarcpp;
using namespace northstarcpp::navigation;
void require(bool condition,char const* what) {
    if(!condition)throw std::runtime_error(what);
}
int main() {
    auto empty=steer_crowd(1,{0,0,0},{1,0,0},1.5f,.42f,{});
    require(std::abs(empty.direction.x-1)<.001f &&
            empty.velocity_scale==1.f,"Crowd free movement must be exact");
    auto headOn=steer_crowd(1,{-2,0,0},{1,0,0},2.f,.42f,
        {{ {2,0,0},{-2,0,0},.42f,true,2 }});
    require(headOn.close_neighbors==1 && headOn.slowed,
        "Crowd solver did not react to oncoming pedestrian");
    auto headOnOther=steer_crowd(2,{2,0,0},{-1,0,0},2.f,.42f,
        {{ {-2,0,0},{2,0,0},.42f,true,1 }});
    require(headOnOther.slowed,"Other pedestrian ignored reciprocal encounter");
    require(headOn.direction.z*headOnOther.direction.z<0.f,
        "Head-on pedestrians must select opposite world-space passing sides");
    auto parked=steer_crowd(22,{-1.5f,0,0},{1,0,0},2.f,.45f,
        {{{0,0,0},{0,0,0},.8f,false,90}});
    require(parked.slowed,"Stationary car obstacle did not affect route");
    auto movingCar=steer_crowd(12,{0,0,0},{0,0,1},1.6f,.45f,
        {{{2,0,3},{-3,0,0},1.2f,false,99}});
    require(movingCar.slowed,"Crossing vehicle did not affect route");
    auto invalid=steer_crowd(12,{0,0,0},{0,0,1},-3.f,.45f,{});
    require(invalid.velocity_scale==0.f,
        "Invalid crowd speed was not handled safely");
    std::vector<CrowdObstacle> obstacles{
        {{0,3.5f,1},{0,0,0},1.f,false,9},
        {{2,0,3},{-3,0,0},1.2f,false,99},
    };
    for(std::uint64_t id=100;id<160;++id)
        obstacles.push_back({{float(id),0,0},{0,0,0},.4f,false,id});
    CrowdNeighborhood neighborhood;
    for(auto const& obstacle:obstacles)neighborhood.add(obstacle);
    neighborhood.index();
    auto indexed=neighborhood.steer(12,{0,0,0},{0,0,1},1.6f,.45f);
    require(indexed.close_neighbors==1 && indexed.slowed &&
            indexed.direction.x==movingCar.direction.x &&
            indexed.direction.z==movingCar.direction.z &&
            indexed.velocity_scale==movingCar.velocity_scale,
        "Spatial query changed avoidance or included an obstacle on another floor");
    neighborhood.clear();
    require(neighborhood.steer(12,{0,0,0},{0,0,1},1.6f,.45f).close_neighbors==0,
        "Spatial snapshot retained stale obstacles");
    for(std::uint64_t id=100;id<160;++id)
        neighborhood.add({{2,0,1},{0,0,0},.4f,false,id});
    require(neighborhood.steer(12,{0,0,0},{0,0,1},1.6f,.45f).close_neighbors==12,
        "Dense neighborhoods must keep the fixed nearest-neighbor cap");
    std::cout<<"Crowd steering: head-on, moving vehicles, indexed neighborhoods, "
             <<"dense crowd and invalid input PASS\n";
}
