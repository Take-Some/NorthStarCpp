// NorthStar Audio: replaceable first-party C++ engine.audio provider.
// Implements the legacy PCM ABI 1 and optional multivoice ABI 2.
#include <northstarcpp/audio_plugin.h>
#include <northstarcpp/audio_environment_plugin.h>
#include "module_provider.hpp"
#include "native_mixer.hpp"
#include "native_device.hpp"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace {
using namespace northstarcpp::native_audio;
using namespace northstarcpp::module_provider;

struct Output {
    static bool measured_hrtf() {
        auto p=std::getenv("NORTHSTARCPP_AUDIO_HRTF");
        const bool enabled=p&&std::strcmp(p,"1")==0;
        if(enabled)std::fprintf(stderr,"[INFO] [engine.audio] HRTF=MIT_KEMAR taps=144 rate=48000\n");
        return enabled;
    }
    Mixer mixer{measured_hrtf()};
    std::mutex mutex;
    Device device{mixer,mutex}; // destroyed first; never refers to destroyed mixer
};

Output& checked(void* context) {
    if (!context) throw std::invalid_argument("Missing NorthStar audio context");
    return *static_cast<Output*>(context);
}
void* create() {
    Output* result=nullptr;
    guarded([&]{ result=new Output; });
    return result;
}
void destroy(void* p) { delete static_cast<Output*>(p); }

int play(void* p, NorthStarPcm16 const* pcm) {
    return guarded([&] {
        if(!pcm)throw std::invalid_argument("Missing PCM audio");
        auto prepared=Mixer::prepare(*pcm); // copy outside the device lock
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        NorthStarAudioVoiceOptions options{sizeof(NorthStarAudioVoiceOptions),
                                           1.0f,0,0,{0,0,0}};
        // Legacy ABI-1 callers still overlap with all other voices.
        // Only an explicit stop() may terminate an active sound.
        if(!out.mixer.play(std::move(prepared),options))
            throw std::runtime_error("NorthStar Audio voice budget exhausted");
    });
}
void stop(void* p) {
    if (!p) return;
    auto& out=*static_cast<Output*>(p);
    std::lock_guard<std::mutex> lock(out.mutex);
    out.mixer.stop_all();
}
NorthStarAudioVoiceId play_voice(void* p, NorthStarPcm16 const* pcm,
                                 NorthStarAudioVoiceOptions const* options) {
    NorthStarAudioVoiceId id=0;
    guarded([&] {
        if(!pcm || !options)throw std::invalid_argument("Missing PCM or voice options");
        auto prepared=Mixer::prepare(*pcm); // never memcpy under output lock
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        id=out.mixer.play(std::move(prepared),*options);
    });
    return id;
}
int stop_voice(void* p, NorthStarAudioVoiceId id) {
    return guarded([&] {
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        if (!id || !out.mixer.stop(id)) throw std::runtime_error("Unknown audio voice");
    });
}
int gain(void* p, NorthStarAudioVoiceId id, float value) {
    return guarded([&] {
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        if (!id || !out.mixer.gain(id,value)) throw std::runtime_error("Invalid voice gain/id");
    });
}
int position(void* p, NorthStarAudioVoiceId id, NorthStarAudioVector3 value) {
    return guarded([&] {
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        if (!id || !out.mixer.position(id,value)) throw std::runtime_error("Invalid voice position/id");
    });
}
int listener(void* p, NorthStarAudioListener const* value) {
    return guarded([&] {
        if (!value) throw std::invalid_argument("Missing audio listener");
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        if (!out.mixer.listener(*value)) throw std::runtime_error("Invalid listener orientation");
    });
}
void update(void*, float) { /* Device thread drives the audio clock independently. */ }
int set_underwater(void* p,float wet) {
    return guarded([&] {
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        if(!out.mixer.set_underwater(wet))
            throw std::invalid_argument("Audio underwater wet must be within [0,1]");
    });
}

int get_voice_clock(void* p,NorthStarAudioVoiceId id,NorthStarAudioVoiceClock* result) {
    if(!p||!result||result->struct_size<sizeof(*result))return 0;
    try {
        auto& out=checked(p);
        std::lock_guard<std::mutex> lock(out.mutex);
        std::uint64_t played=0;
        return out.device.played_frames(played)&&out.mixer.voice_clock(id,played,*result);
    } catch(...) {return 0;}
}
NorthStarAudioClockApi const clock_api{
    NORTHSTARCPP_AUDIO_CLOCK_ABI,sizeof(NorthStarAudioClockApi),get_voice_clock};
NorthStarAudioApi const api{create,destroy,play,stop};
NorthStarAudioEnvironmentApi const environment{
    NORTHSTARCPP_AUDIO_ENVIRONMENT_ABI,
    sizeof(NorthStarAudioEnvironmentApi),set_underwater};
NorthStarAudioVoicesApi const voices{
    NORTHSTARCPP_AUDIO_VOICES_ABI,sizeof(NorthStarAudioVoicesApi),
    play_voice,stop_voice,gain,position,listener,update
};
NorthStarModule const descriptors[]{
    {sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_AUDIO,
     "NorthStar Audio","0.1.0",NORTHSTARCPP_AUDIO_ABI,sizeof(api),&api,last_error},
    {sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_AUDIO,
     "NorthStar Audio","0.1.0",NORTHSTARCPP_AUDIO_VOICES_ABI,sizeof(voices),&voices,last_error},
    {sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_AUDIO,
     "NorthStar Audio","0.2.0",NORTHSTARCPP_AUDIO_ENVIRONMENT_ABI,
     sizeof(environment),&environment,last_error},
    {sizeof(NorthStarModule),NORTHSTARCPP_MODULE_ABI,NORTHSTARCPP_CAPABILITY_AUDIO,
     "NorthStar Audio","0.3.0",NORTHSTARCPP_AUDIO_CLOCK_ABI,
     sizeof(clock_api),&clock_api,last_error}
};
} // namespace

extern "C" NORTHSTARCPP_MODULE_EXPORT
NorthStarModule const* northstar_module_query(uint32_t host, char const* capability,
                                              uint32_t version) {
    for (auto const& module : descriptors)
        if (auto const* result=match(module,host,capability,version)) return result;
    return nullptr;
}
