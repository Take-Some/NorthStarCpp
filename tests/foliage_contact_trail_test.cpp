#include "../engine/northstarcpp/modules/render/shared/weather/foliage_contact_trail.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

using northstarcpp::render::weather::FoliageContactTrail;
int main() {
    FoliageContactTrail trail;
    NorthStarFoliageFrame frame{};
    frame.pawn_entity_id=7;frame.contact_enabled=1;frame.delta_seconds=1.f/60.f;
    frame.foot[1]=.2f;
    trail.update(frame);
    assert(trail.uniform().frame[3]==1.f);
    // Both ordinary movement and sprinting must retain nearly the entire
    // recovery window without dropping live contacts to the fixed-size limit.
    for(float speed:{1.5f,6.f}) {
        trail.reset();frame.foot[0]=0.f;frame.simulation_seconds=0.f;
        for(unsigned i=0;i<360;++i) {
            frame.foot[0]+=speed*frame.delta_seconds;
            frame.simulation_seconds+=frame.delta_seconds;trail.update(frame);
            const auto& u=trail.uniform();const auto n=static_cast<unsigned>(u.frame[3]);
            assert(n>=1&&n<=16);assert(u.trail[0][3]==0.f);
            for(unsigned k=1;k<n;++k)assert(u.trail[k][3]>=u.trail[k-1][3]);
        }
        const auto n=static_cast<unsigned>(trail.uniform().frame[3]);
        assert(trail.uniform().trail[n-1][3]>2.1f);
        // A stopped pawn remains a contact, but the path behind fully recovers.
        for(unsigned i=0;i<180;++i)trail.update(frame);
        assert(trail.uniform().frame[3]==1.f);
    }
    auto before=trail.uniform();frame.delta_seconds=0.f;
    for(unsigned i=0;i<120;++i)trail.update(frame);
    assert(trail.uniform().trail==before.trail);
    // Teleports and possession changes must not flatten a line across the map.
    frame.foot[0]+=20.f;frame.delta_seconds=.02f;trail.update(frame);
    assert(trail.uniform().frame[3]==1.f);
    frame.pawn_entity_id=8;trail.update(frame);assert(trail.uniform().frame[3]==1.f);
    frame.delta_seconds=1.f;trail.update(frame);assert(trail.uniform().frame[3]==1.f);
    frame.contact_enabled=0;trail.update(frame);assert(trail.uniform().frame[3]==0.f);
    std::puts("foliage contact trail: walking, sprint history, recovery, pause, teleport, possession, clear PASS");
}
