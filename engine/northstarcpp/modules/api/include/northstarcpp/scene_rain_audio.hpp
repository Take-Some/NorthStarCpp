// Sound from a VERIFIED particle/physics collision, never weather intensity.
#pragma once
#include <northstarcpp/audio.hpp>
#include <northstarcpp/audio_emitter_component.hpp>
#include <northstarcpp/vfx_domain_systems.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>
namespace northstarcpp {
class SceneRainAudio final {
public:
    static std::vector<std::int16_t> hit_pcm(acoustics::Surface surface) {
        using S=acoustics::Surface;
        float hz=900.f,damping=150.f;
        switch(surface) {
        case S::Soil:case S::Grass:hz=410.f;damping=205.f;break;
        case S::Stone:case S::Concrete:hz=1260.f;damping=165.f;break;
        case S::Metal:hz=2300.f;damping=95.f;break;
        case S::Wood:hz=870.f;damping=150.f;break;
        case S::Glass:hz=2200.f;damping=110.f;break;
        case S::Water:hz=680.f;damping=110.f;break;
        case S::Foliage:hz=590.f;damping=210.f;break;
        default:return {};
        }
        std::vector<std::int16_t> samples(2880);
        for(std::size_t i=0;i<samples.size();++i) {
            const float t=float(i)/48000.f;
            const float phase=6.2831853f*hz*(t+2.7f*t*t);
            const float env=std::min(1.f,t*1800.f)*std::exp(-damping*t);
            samples[i]=std::int16_t(std::lround(
                std::clamp(std::sin(phase)*env*.27f,-.8f,.8f)*32767.f));
        }
        return samples;
    }
    template<class Audio>
    std::size_t update(Audio& audio,std::vector<vfx::ParticleImpact> const& impacts,
                       Vector3 listener,std::size_t budget=12) {
        registry_.reset();
        if(!budget||!std::isfinite(listener.x)||!std::isfinite(listener.y)||
           !std::isfinite(listener.z))return 0;
        struct Candidate {
            float dist;
            vfx::ParticleImpact const* hit;
            acoustics::Surface surface;
        };
        std::vector<Candidate> selected;
        for(auto const& hit:impacts) {
            if(hit.kind!=vfx::ParticleKind::rain||
               !std::isfinite(hit.position.x)||
               !std::isfinite(hit.position.y)||
               !std::isfinite(hit.position.z))continue;
            auto surface=acoustics::from_physics_material(hit.material_id);
            if(surface==acoustics::Surface::Unknown)continue;
            float d=std::hypot(std::hypot(hit.position.x-listener.x,
                                        hit.position.y-listener.y),
                                        hit.position.z-listener.z);
            if(!std::isfinite(d)||d>36.f)continue;
            selected.push_back({d,&hit,surface});
        }
        std::stable_sort(selected.begin(),selected.end(),[](auto const& a,auto const& b){
            return a.dist<b.dist;
        });
        std::size_t emitted=0;
        for(auto const& candidate:selected) {
            if(emitted>=budget)break;
            auto const& p=*candidate.hit;
            acoustics::AudioEmitterComponent e{};
            e.event=++sequence_;
            if(e.event==0)e.event=++sequence_;
            e.cause=acoustics::AudioCause::RainSurfaceImpact;
            e.evidence=acoustics::Evidence::RainCollision;
            e.surface=candidate.surface;
            e.world_position={p.position.x,p.position.y,p.position.z};
            e.excitation=.2f;e.source_resident=true;
            e.radius_metres=36.f;e.looping=false;
            if(!registry_.upsert(e))continue;
            int const material=int(candidate.surface);
            auto it=pcm_.find(material);
            if(it==pcm_.end())
                it=pcm_.emplace(material,hit_pcm(candidate.surface)).first;
            auto const& bytes=it->second;
            if(bytes.empty())continue;
            NorthStarPcm16 const pcm{bytes.data(),std::uint32_t(bytes.size()),48000,1};
            NorthStarAudioVoiceOptions const opts{
                sizeof(NorthStarAudioVoiceOptions),.11f,0u,1u,e.world_position};
            if(audio.play_voice(pcm,opts))++emitted;
        }
        return emitted;
    }
    void reset() {registry_.reset();}
private:
    std::uint64_t sequence_=0;
    acoustics::AudioEmitterRegistry registry_;
    std::map<int,std::vector<std::int16_t>> pcm_;
};
}
