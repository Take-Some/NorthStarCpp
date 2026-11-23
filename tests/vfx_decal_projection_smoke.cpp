#include <northstarcpp/vfx_decal_projection.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace northstarcpp::vfx;
static void require(bool ok,char const* msg) {if(!ok)throw std::runtime_error(msg);}
int main() {
    try {
        DecalProjection floor{};
        floor.center={0,0,0};floor.normal={0,1,0};
        floor.half_width=.25f;floor.half_height=.25f;
        floor.half_depth=.03f;
        std::vector<DecalProjectedVertex> projected;
        const std::array<DecalPoint,3> tri{{
            {-1.f,0,-1.f},{1.f,0,-1.f},{0.f,0,1.f}
        }};
        const auto count=project_triangle(floor,tri,projected);
        require(count>0 && projected.size()==3*count,
            "Real floor triangle did not accept projection");
        for(auto const& p:projected) {
            require(p.u>=0&&p.u<=1&&p.v>=0&&p.v<=1,
                "Projected UV escapes material atlas");
            require(std::abs(p.point.y-.0025f)<1e-5,
                "Decal geometry lacks collision-normal depth bias");
        }
        auto wall=floor;
        wall.center={0,1,0};wall.normal={0,0,1};
        std::vector<DecalProjectedVertex> wallOut;
        const std::array<DecalPoint,3> wallTri{{
            {-1,0,0},{1,0,0},{0,2,0}
        }};
        require(project_triangle(wall,wallTri,wallOut)>0,
            "Wall surface did not project");
        for(auto const& p:wallOut)
            require(std::abs(p.point.z-.0025f)<1e-5,
                "Decal wall projection did not follow hit normal");
        auto far=tri;
        for(auto& p:far)p.y+=1.f;
        std::vector<DecalProjectedVertex> hidden;
        require(project_triangle(floor,far,hidden)==0 && hidden.empty(),
            "Geometry outside projector volume accepted");
        const std::array<DecalPoint,3> vertical{{
            {0,0,-1},{0,2,0},{0,0,1}
        }};
        require(project_triangle(floor,vertical,hidden)==0,
            "Floor impact marked adjacent perpendicular wall");
        std::vector<DecalProjectedVertex> capped(6);
        require(project_triangle(floor,tri,capped,6)==0 && capped.size()==6,
            "Decal exceeded its bounded vertex capacity");
        std::cout<<"PASS projected decals: floor, wall, clipping, normals, budget\n";
        return 0;
    } catch(std::exception const& e) {
        std::cerr<<"FAIL projected decal: "<<e.what()<<"\n";
        return 1;
    }
}
