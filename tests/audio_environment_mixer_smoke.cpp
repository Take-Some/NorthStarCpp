// DSP regression: real PCM16 mixer samples, never opens the audio device.
#include "../engine/northstarcpp/modules/audio/northstar/native_mixer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <vector>
using northstarcpp::native_audio::Mixer;
static float energy(std::vector<std::int16_t> const& a) {
    double sum=0;
    for(auto const x:a)sum+=double(x)*x;
    return float(sum/double(a.size()));
}
static void verify(bool ok,char const* m){if(!ok)throw std::runtime_error(m);}
int main(){
 try {
    // The obsolete synthetic weather generator was deleted. This test
    // only validates the actual mixer underwater DSP on input PCM.
    // 6000 Hz HF tone, 48000 Hz output. Submersion must attenuate it.
    constexpr std::size_t frames=48000;
    std::vector<std::int16_t> samples(frames);
    for(std::size_t i=0;i<frames;++i)
       samples[i]=std::int16_t(std::lround(8000*std::sin(2.*3.141592653589793*
           6000.*double(i)/48000.)));
    NorthStarPcm16 pcm{samples.data(),std::uint32_t(frames),48000,1};
    auto make=[](Mixer& mixer,NorthStarPcm16 const& source) {
        NorthStarAudioVoiceOptions const opt{sizeof(opt),1.f,1u,0u,{0,0,0}};
        verify(mixer.play(source,opt)!=0,"Cannot start DSP test voice");
    };
    Mixer dry,water;
    make(dry,pcm);make(water,pcm);
    verify(water.set_underwater(1.f),"Underwater wet rejected");
    verify(!water.set_underwater(-.1f)&&
           !water.set_underwater(std::nanf("")),"Invalid wet accepted");
    std::vector<std::int16_t> a,b;
    a.reserve(frames*2);b.reserve(frames*2);
    std::int16_t plain[512]{},filtered[512]{};
    for(int block=0;block<180;++block) {
        dry.mix(plain,256);water.mix(filtered,256);
        // Exclude first 40 blocks: allow ~200ms wet ramp to settle.
        if(block>=40) {
            a.insert(a.end(),plain,plain+512);
            b.insert(b.end(),filtered,filtered+512);
        }
    }
    const float dry_energy=energy(a),wet_energy=energy(b);
    verify(wet_energy<dry_energy*.20f,
           "Underwater 850Hz low-pass failed to attenuate 6kHz PCM");
    verify(wet_energy>0.001f,"Underwater filter muted voice completely");
    verify(water.set_underwater(0.f),"Cannot recover dry audio");
    // Give the wet ramp enough time to recover.
    for(int k=0;k<230;++k)water.mix(filtered,256);
    float e=0;
    for(auto x:filtered)e+=float(x)*float(x);
    e/=512.f;
    verify(e>dry_energy*.6f,"Dry audio did not recover after surfacing");
    std::printf("PASS audio.environment: dry=%.1f submerged=%.1f recovered=%.1f\n",
                dry_energy,wet_energy,e);
    return 0;
 }catch(std::exception const& e){
    std::fprintf(stderr,"FAIL audio.environment: %s\n",e.what());return 1;
 }
}
