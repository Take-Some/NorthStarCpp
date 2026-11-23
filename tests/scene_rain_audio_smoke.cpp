#include <northstarcpp/scene_rain_audio.hpp>
#include <northstarcpp/physics_surface.hpp>
#include <iostream>
#include <map>
#include <stdexcept>
using namespace northstarcpp;
struct FakeRainMixer {
    unsigned played=0;
    NorthStarAudioVoiceId play_voice(NorthStarPcm16 const& pcm,
                                    NorthStarAudioVoiceOptions const& options) {
        if(!options.spatial||options.looping||pcm.channels!=1||
           pcm.frames==0||pcm.sample_rate!=48000)
            throw std::runtime_error("Rain impact not one-shot spatial PCM");
        ++played;return played;
    }
};
int main() {
    vfx::EngineVfxSystem system;
    vfx::Particle rain{};
    rain.kind=vfx::ParticleKind::rain;
    rain.position={0,2,0};
    rain.velocity={0,-20,0};
    rain.damping=0;
    if(!system.pool().spawn(rain))return 1;
    system.advance(.1f,{0,0,0},[](Vector3,Vector3,float)
        ->std::optional<vfx::ParticleSweepHit> {
        return vfx::ParticleSweepHit{.5f,{0,1,0},
                                    physics_surface::metal,7};
    });
    auto hits=system.take_rain_audio_impacts();
    if(hits.size()!=1 || hits.front().kind!=vfx::ParticleKind::rain ||
       hits.front().material_id!=physics_surface::metal ||
       hits.front().object_index!=7u)return 2;
    if(!system.take_rain_audio_impacts().empty())return 3;
    FakeRainMixer output;
    SceneRainAudio audio;
    if(audio.update(output,{}, {0,0,0})||output.played)return 4;
    if(audio.update(output,hits,{0,0,0})!=1||output.played!=1)return 5;
    if(audio.update(output,{}, {0,0,0})||output.played!=1)return 6;
    hits.front().material_id=physics_surface::unknown;
    if(audio.update(output,hits,{0,0,0})||output.played!=1)return 7;
    hits.front().material_id=physics_surface::wood;
    if(audio.update(output,hits,{500,0,0})||output.played!=1)return 8;
    auto const s=SceneRainAudio::hit_pcm(acoustics::Surface::Metal);
    if(s.size()!=2880||s.front()!=0||
       SceneRainAudio::hit_pcm(acoustics::Surface::Unknown).size())return 9;
    // Rain-like particles that miss physical geometry must NOT create sound.
    vfx::EngineVfxSystem no_contacts;
    rain.position={0,4,0};
    no_contacts.pool().spawn(rain);
    no_contacts.advance(.1f,{0,0,0});
    if(!no_contacts.take_rain_audio_impacts().empty())return 10;
    std::cout<<"Rain sound follows actual Jolt swept contacts only: PASS\n";
}
