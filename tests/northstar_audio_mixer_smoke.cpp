#include "native_mixer.hpp"
#include <array>
#include <cstdint>
#include <vector>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <chrono>

int main() {
    using namespace northstarcpp::native_audio;
    Mixer mixer;
    std::vector<std::int16_t> tone(256,5000);
    NorthStarPcm16 pcm{tone.data(),256,48000,1};
    NorthStarAudioVoiceOptions normal{sizeof(NorthStarAudioVoiceOptions),
                                     1.f,0,0,{0,0,0}};
    auto a=mixer.play(pcm,normal);
    auto b=mixer.play(pcm,normal);
    if(!a || !b || a==b || mixer.voice_count()!=2) return 1;
    std::array<std::int16_t,block_frames*2> output{};
    mixer.mix(output.data(),block_frames);
    if(output[0]<9000 || output[0]>11000 || output[0]!=output[1] ||
       mixer.voice_count()!=0 || mixer.stop(a)) return 2;

    NorthStarAudioVoiceOptions position{sizeof(NorthStarAudioVoiceOptions),
                                       1.f,1,1,{10,0,0}};
    auto spatial=mixer.play(pcm,position);
    if(!mixer.gain(spatial,0.8f) || mixer.gain(spatial,-1.f)) return 3;
    NorthStarAudioListener listen{sizeof(NorthStarAudioListener),
        {0,0,0},{0,0,-1},{0,1,0}};
    if(!mixer.listener(listen)) return 4;
    mixer.mix(output.data(),block_frames);
    if(output[1] <= output[0] || mixer.voice_count()!=1) return 5;
    if(!mixer.position(spatial,{0,0,10}) || !mixer.stop(spatial) ||
        mixer.stop(spatial) || mixer.voice_count()!=0) return 6;

    // Linear resampling 24k->48k: a 256 frame clip lasts 512 output frames.
    NorthStarPcm16 slower{tone.data(),256,24000,1};
    auto resampled=mixer.play(slower,normal);
    mixer.mix(output.data(),block_frames);
    if(mixer.voice_count()!=1) return 7;
    mixer.mix(output.data(),block_frames);
    if(mixer.voice_count()!=0 || mixer.stop(resampled)) return 8;
    NorthStarAudioVoiceClock position_clock{};
    // The source begins after two already mixed 256-frame blocks.
    // Queued frames are NOT played frames; position is clamped to device time.
    if(!mixer.voice_clock(resampled,511,position_clock)||
       position_clock.started||position_clock.played_frames!=0)return 19;
    if(!mixer.voice_clock(resampled,768,position_clock)||
       !position_clock.started||position_clock.played_frames!=128||
       position_clock.finished)return 20;
    if(!mixer.voice_clock(resampled,1024,position_clock)||
       position_clock.played_frames!=256||!position_clock.finished)return 21;


    // Full budget must never steal a still-playing voice.
    std::uint64_t earliest=0;
    for(std::size_t i=0;i<max_voices;++i) {
        auto id=mixer.play(pcm,position);
        if(id==0) return 9;
        if(i==0)earliest=id;
    }
    if(mixer.play(pcm,position)!=0 || mixer.voice_count()!=max_voices)
        return 10;
    if(!mixer.stop(earliest) || mixer.voice_count()!=max_voices-1)
        return 11;
    if(!mixer.play(pcm,position))return 12;
    mixer.stop_all();
    std::vector<std::int16_t> soundtrack(34u*1024*1024);
    soundtrack.front()=5000;
    NorthStarPcm16 long_pcm{soundtrack.data(),
        static_cast<std::uint32_t>(soundtrack.size()/2),48000,2};
    auto const long_voice=mixer.play(long_pcm,normal);
    if(!long_voice)return 13;
    mixer.mix(output.data(),block_frames);
    if(output[0]<=0 || mixer.voice_count()!=1 || !mixer.stop(long_voice))
        return 14;
    // Native spatial audio uses per-source interaural delay and head shadow,
    // not only equal-power amplitude panning. An impulse on the right arrives
    // at the near (right) ear first and the opposite ear a few samples later.
    std::array<std::int16_t,256> impulse{};
    impulse[0]=15000;
    NorthStarPcm16 const click{impulse.data(),256,48000,1};
    NorthStarAudioVoiceOptions const right_source{
        sizeof(NorthStarAudioVoiceOptions),1.f,0,1,{1,0,0}};
    if(!mixer.play(click,right_source))return 15;
    mixer.mix(output.data(),block_frames);
    if(output[1]<=3000 || output[0]!=0 || output[58]<=0 ||
       output[1]<=output[56])return 16;
    NorthStarAudioVoiceOptions const left_source{
        sizeof(NorthStarAudioVoiceOptions),1.f,0,1,{-1,0,0}};
    if(!mixer.play(click,left_source))return 17;
    mixer.mix(output.data(),block_frames);
    if(output[0]<=3000 || output[1]!=0 || output[59]<=0)return 18;
    // Measured binaural mode: the two measured ear responses must differ
    // with elevation and front/back even at identical stereo pan.
    auto response=[&](NorthStarAudioVector3 pos) {
        Mixer measured(true);
        std::int16_t spike=16000;
        NorthStarPcm16 const source{&spike,1,48000,1};
        NorthStarAudioVoiceOptions opt{sizeof(opt),1.f,0,1,pos};
        std::array<std::int16_t,block_frames*2> result{};
        measured.listener(listen);
        measured.play(source,opt);
        measured.mix(result.data(),block_frames);
        if(measured.voice_count()!=0)throw std::runtime_error("FIR tail was not drained");
        return result;
    };
    auto rr=response({1,0,0}),ll=response({-1,0,0});
    auto front=response({0,0,-1}),back=response({0,0,1}),above=response({0,1,0});
    double energy_l=0.,energy_r=0.;
    unsigned peak_l=0,peak_r=0;
    for(unsigned i=0;i<block_frames;++i){
        energy_l+=double(rr[2*i])*rr[2*i];energy_r+=double(rr[2*i+1])*rr[2*i+1];
        if(std::abs(int(rr[2*i]))>std::abs(int(rr[2*peak_l])))peak_l=i;
        if(std::abs(int(rr[2*i+1]))>std::abs(int(rr[2*peak_r+1])))peak_r=i;
        if(std::abs(int(rr[2*i])-int(ll[2*i+1]))>1 ||
           std::abs(int(rr[2*i+1])-int(ll[2*i]))>1)return 22;
    }
    if(energy_r<energy_l*2 || peak_r>=peak_l || front==back || front==above)return 23;
    Mixer load(true);
    for(unsigned i=0;i<16;++i) {
        float angle=float(i)*.39269908f;
        NorthStarAudioVoiceOptions opt{sizeof(opt),.05f,1,1,{std::sin(angle)*2,0,std::cos(angle)*2}};
        if(!load.play(pcm,opt))return 24;
    }
    auto start=std::chrono::steady_clock::now();
    for(unsigned i=0;i<100;++i)load.mix(output.data(),block_frames);
    double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/100.;
    std::cout<<"PASS measured HRTF ears peak L/R="<<peak_l<<"/"<<peak_r
        <<" energy ratio="<<energy_r/energy_l<<" 16 voices us/block="<<us<<"\n";
    return 0;
}
