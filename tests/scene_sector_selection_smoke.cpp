#include <northstarcpp/scene_world.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace northstarcpp;
float d2(Vector3 p,SceneCell const& c) {
    auto axis=[](float x,float l,float h){return x<l?l-x:x>h?x-h:0.f;};
    auto x=axis(p.x,c.minimum.x,c.maximum.x);
    auto y=axis(p.y,c.minimum.y,c.maximum.y);
    auto z=axis(p.z,c.minimum.z,c.maximum.z);
    return x*x+y*y+z*z;
}
int main() {
    try {
        Scene s;s.version=3;s.name="BVH reference";
        s.streaming={15.f,35.f,0.f,4096,4096};
        SceneObject root;root.node.id=1;s.objects.push_back(root);
        for(unsigned z=0;z<32;++z)for(unsigned x=0;x<32;++x){
            float px=x*100.f,pz=z*100.f;
            s.cells.push_back({"c"+std::to_string(x)+"_"+std::to_string(z),
                {px,-5,pz},{px+38,10,pz+38},x==31&&z==31});
        }
        validate_scene(s);
        SceneWorld world(s);
        std::vector<unsigned char> expected(s.cells.size(),0);
        std::string pinned;
        for(unsigned frame=0;frame<220;++frame) {
            if(frame%27==0) {
                if(!pinned.empty())world.pin_cell(pinned,false);
                pinned="c"+std::to_string((frame/27*3)%32)+"_0";
                world.pin_cell(pinned,true);
            }
            Vector3 camera{float((frame*107)%3800)-300.f,0.f,
                           float((frame*181)%3800)-300.f};
            for(std::size_t i=0;i<s.cells.size();++i){
                auto const& cell=s.cells[i];
                float r=expected[i]?s.streaming.unload_radius:
                                     s.streaming.load_radius;
                expected[i]=cell.always_loaded||cell.name==pinned||d2(camera,cell)<=r*r;
            }
            world.update(camera);
            for(std::size_t i=0;i<s.cells.size();++i)
                if(world.cell_loaded(s.cells[i].name)!=bool(expected[i]))
                    throw std::runtime_error("BVH/reference mismatch");
            if(world.streaming_diagnostics().cell_bounds_candidates>=256)
                throw std::runtime_error("Sparse query scanned too many cells");
        }
        std::cout<<"PASS 1024 cells / 220 camera-pinning updates\n";
        return 0;
    }catch(std::exception const& e){
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
