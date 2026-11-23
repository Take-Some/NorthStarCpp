#include <northstarcpp/vfx_decal_manager.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp;
using namespace northstarcpp::vfx;
static void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main() {
try {
    DecalManager d;
    d.set_budget(2);
    auto first=d.add({0,0,0},{0,1,0},.1f,.1f,5.f);
    auto next=d.add({1,0,0},{0,1,0},.1f,.1f,5.f);
    auto last=d.add({2,0,0},{0,1,0},.1f,.1f,5.f);
    check(d.decals().size()==2 && !d.erase(first) && d.erase(next),
        "Budget eviction or stable ID invalid");
    check(d.stats().evicted==1 && last>first,"Budget accounting invalid");
    d.advance(.20f);
    check(d.decals().size()==1,"Persistent world decal lost on frame");
    auto const before=d.decals()[0].position;
    d.advance(.20f);
    check(d.decals()[0].position.x==before.x,"Static decal moved");
    d.clear();
    constexpr float q=.7071067811865476f;
    DecalAnchorPose origin{{10,0,0},{{0,0,0,1}}};
    auto attached=d.add({11,0,0},{0,1,0},.2f,.2f,20.f,3u,42u,origin);
    check(attached>last,"Reset recycled stable decal handles");
    d.advance(.015f,[](std::uint64_t id)->std::optional<DecalAnchorPose>{
        if(id==42u)return DecalAnchorPose{{10,0,10},{{0,q,0,q}}};
        return std::nullopt;
    });
    check(std::abs(d.decals()[0].position.x-10.f)<.01f &&
          std::abs(d.decals()[0].position.z-9.f)<.01f,
          "Parent rotation/translation not respected");
    d.advance(.015f,[](std::uint64_t)->std::optional<DecalAnchorPose>{
        return std::nullopt;
    });
    check(d.decals().empty() && d.stats().orphaned==1,
        "Destroyed owner retained orphan decal");
    d.add({0,0,0},{0,1,0},.05f,.05f,1.f);
    for(int i=0;i<8;++i)d.advance(.25f);
    check(d.decals().empty(),"Expired decals persisted");
    bool invalid=false;
    try{d.add({0,0,0},{0,0,0});}catch(std::invalid_argument const&){invalid=true;}
    check(invalid,"Degenerate normal accepted");
    std::cout<<"PASS VFX persistent decals: budget, handles, parent pose, expiry\n";
    return 0;
}catch(std::exception const& e) {
    std::cerr<<"FAIL VFX decals "<<e.what()<<"\n";return 1;
}
}
