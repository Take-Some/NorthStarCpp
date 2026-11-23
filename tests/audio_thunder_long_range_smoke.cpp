#include "../engine/northstarcpp/modules/audio/northstar/native_mixer.hpp"
#include <array>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
using namespace northstarcpp::native_audio;
static double energy(unsigned mode,float distance) {
    Mixer mixer;
    std::array<std::int16_t,256> samples{};
    samples.fill(12000);
    const NorthStarPcm16 pcm{samples.data(),256,48000,1};
    const NorthStarAudioVoiceOptions options{
        sizeof(NorthStarAudioVoiceOptions),1.f,0u,mode,{distance,0.f,0.f}};
    if(!mixer.play(pcm,options))
        throw std::runtime_error("Mixer did not create a voice");
    std::array<std::int16_t,512> mixed{};
    mixer.mix(mixed.data(),256);
    double total=0.;
    for(auto x:mixed)total+=std::abs(int(x));
    return total/double(mixed.size());
}
int main() {
    try {
        const double thunder=energy(2u,3000.f);
        const double ordinary=energy(1u,3000.f);
        const double nearby=energy(1u,3.f);
        if(thunder<100. || ordinary>thunder*.001 || nearby<thunder)
            throw std::runtime_error("Atmospheric distance model is incorrect");
        std::cout<<"PASS long-range thunder mixer: 3 km="<<thunder
                 <<", near-field at 3 km="<<ordinary
                 <<", ordinary near source="<<nearby<<"\n";
        return 0;
    }catch(std::exception const& e){
        std::cerr<<"FAIL audio long-range: "<<e.what()<<"\n";return 1;
    }
}
