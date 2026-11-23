// Scene-owned procedural foliage must never play in an empty world.
#include <northstarcpp/scene_foliage_audio.hpp>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <stdexcept>
using namespace northstarcpp;
struct FakeAudio {
    struct Voice {
        NorthStarAudioVoiceOptions options;
        float gain;
    };
    std::map<NorthStarAudioVoiceId,Voice> voices;
    NorthStarAudioVoiceId next=1;
    unsigned starts=0,stops=0,moves=0;
    NorthStarAudioVoiceId play_voice(NorthStarPcm16 const& pcm,
                                    NorthStarAudioVoiceOptions const& o) {
        if(pcm.sample_rate!=48000||pcm.channels!=1||!o.spatial||!o.looping||
           !pcm.frames||!pcm.samples)throw std::runtime_error("Foliage is not native 3D PCM");
        ++starts;
        auto id=next++;
        voices.emplace(id,Voice{o,o.gain});
        return id;
    }
    void set_voice_position(NorthStarAudioVoiceId id,NorthStarAudioVector3 p) {
        voices.at(id).options.position=p;
        ++moves;
    }
    void set_voice_gain(NorthStarAudioVoiceId id,float g) {
        voices.at(id).gain=g;
    }
    void stop_voice(NorthStarAudioVoiceId id) {
        if(!voices.erase(id))throw std::runtime_error("Double voice stop");
        ++stops;
    }
};
int main() {
    Scene scene;
    SceneFoliageAudio audio;
    FakeAudio device;
    auto verified=[](std::string const&){return true;};
    SkyWindFrame wind;
    wind.cloud_speed=.08; // Mapped physical wind: 17.6 m/s before gust modulation
    wind.gustiness=.4;
    Vector3 ear{2.f,1.f,0.f};
    audio.update(device,scene,wind,ear,1.f,verified);
    if(device.starts||audio.voice_count())
        throw std::runtime_error("Ghost tree sound in an empty scene");
    SceneObject obj;
    obj.name="tree (name only)";
    obj.position={4.f,0.f,0.f};
    obj.size=4.f;
    scene.objects.push_back(obj);
    audio.update(device,scene,wind,ear,1.f,verified);
    if(device.starts)throw std::runtime_error("Name-only fake foliage sound");
    scene.objects[0].node.id=77;
    scene.objects[0].node.asset=
        "models/foliage/tree_animate/tree_animate_01.ydr";
    auto const planned=SceneFoliageAudio::sources(scene,wind,ear,1.f,24,verified);
    if(planned.size()!=1||planned.front().id!=77||
       planned.front().gain<=0.f||planned.front().position.y<=0.f)
        throw std::runtime_error("Expected canopy sound absent or not 3D");
    auto first=SceneFoliageAudio::synthesize();
    if(first.size()!=48000||first.front()!=0||first.back()!=0)
        throw std::runtime_error("Procedural leaf loop invalid");
    if(first!=SceneFoliageAudio::synthesize())
        throw std::runtime_error("Procedural source non-deterministic");
    if(first==SceneFoliageAudio::synthesize(77))
        throw std::runtime_error("Adjacent canopies use identical noise phase");
    audio.update(device,scene,wind,ear,1.f,
        [](std::string const&){return false;});
    if(device.starts)throw std::runtime_error("Missing tree mesh played a ghost voice");
    bool any=false;
    for(auto value:first)if(value!=0){any=true;break;}
    if(!any)throw std::runtime_error("Foliage signal silent");
    audio.update(device,scene,wind,ear,1.f,verified);
    if(audio.voice_count()!=1||device.starts!=1||device.voices.size()!=1 ||
       !device.voices.begin()->second.options.spatial)
        throw std::runtime_error("A real tree did not own exactly one 3D voice");
    scene.objects[0].position.x=8.f;
    audio.update(device,scene,wind,ear,1.f,verified);
    if(device.starts!=1||device.moves==0)
        throw std::runtime_error("Moving tree restarted voice instead of moving source");
    float before_occlusion=device.voices.begin()->second.gain;
    audio.update(device,scene,wind,ear,1.f,verified,
        [](NorthStarAudioVector3,std::size_t) {
            acoustics::AcousticResult r{};
            r.gain=.2f;r.high_frequency=.25f;r.obstacles=1;
            return r;
        });
    if(device.voices.begin()->second.gain>=before_occlusion*.25f)
        throw std::runtime_error("Obstruction did not attenuate tree voice");
    wind.cloud_speed=0.;wind.gustiness=0.;
    audio.update(device,scene,wind,ear,1.f,verified);
    if(audio.voice_count()||device.stops!=1)
        throw std::runtime_error("Sound survived zero wind");
    wind.cloud_speed=.08;
    scene.objects[0].node.visible=false;
    audio.update(device,scene,wind,ear,1.f,verified);
    if(audio.voice_count())throw std::runtime_error("Hidden tree emitted sound");
    scene.objects[0].node.visible=true;
    scene.layers.push_back({"Default",false});
    audio.update(device,scene,wind,ear,1.f,verified);
    if(audio.voice_count())throw std::runtime_error("Hidden layer emitted sound");
    scene.layers.front().visible=true;
    audio.update(device,scene,wind,ear,1.f,verified);
    scene.objects.clear();
    audio.update(device,scene,wind,ear,1.f,verified);
    if(device.stops!=2||audio.voice_count())
        throw std::runtime_error("Deleted or streamed-out tree retained voice");
    SceneObject distant=obj;
    distant.node.asset="models/foliage/tree_animate/tree_animate_01.ydr";
    distant.position={200.f,0.f,0.f};
    scene.objects.push_back(distant);
    audio.update(device,scene,wind,ear,1.f,verified);
    if(audio.voice_count())throw std::runtime_error("Distant tree emitted audible voice");
    std::cout<<"Scene foliage causal spatial audio: PASS\n";
}
