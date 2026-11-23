// Causal spatial audio: a tree in the loaded Scene is the only emitter.
#pragma once
#include <northstarcpp/audio.hpp>
#include <northstarcpp/audio_emitter_component.hpp>
#include <northstarcpp/scene.hpp>
#include <northstarcpp/sky_wind.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>
namespace northstarcpp {
struct FoliageAudibleSource {
    std::uint64_t id;
    NorthStarAudioVector3 position;
    float gain,distance;
    std::size_t scene_index=0;
};
class SceneFoliageAudio final {
public:
    static bool is_tree(SceneObject const& o) {
        if(!o.node.visible||!std::isfinite(o.size)||o.size<=0.f)return false;
        std::string p=o.node.asset;
        if(p.find("..")!=std::string::npos)return false;
        for(auto& c:p)if(c>='A'&&c<='Z')c=char(c+('a'-'A'));
        return p.rfind("models/foliage/tree",0)==0||
               p.rfind("models/trees/",0)==0||
               p.rfind("models/vegetation/trees/",0)==0||
               p.rfind("prefabs/foliage/tree",0)==0;
    }
    static std::vector<FoliageAudibleSource> sources(
        Scene const& scene,SkyWindFrame const& wind,Vector3 ear,
        float exposure=1.f,std::size_t budget=24,
        std::function<bool(std::string const&)> asset_available={}) {
        std::vector<FoliageAudibleSource> result;
        // No verified leaf geometry/material callback -> no source.
        if(!asset_available)return result;
        if(!std::isfinite(exposure)||exposure<=0||!budget||
           !std::isfinite(ear.x)||!std::isfinite(ear.y)||
           !std::isfinite(ear.z))return result;
        std::map<std::string,bool> verified_assets;
        for(std::size_t i=0;i<scene.objects.size();++i) {
            auto const& o=scene.objects[i];
            if(!is_tree(o)||!std::isfinite(o.position.x)||
               !std::isfinite(o.position.y)||!std::isfinite(o.position.z))
                continue;
            bool layer_visible=true;
            for(auto const& layer:scene.layers)
                if(layer.name==o.node.layer && !layer.visible)
                    {layer_visible=false;break;}
            if(!layer_visible)continue;
            if(asset_available) {
                auto const [it,inserted]=verified_assets.emplace(o.node.asset,false);
                if(inserted)it->second=asset_available(o.node.asset);
                if(!it->second)continue; // Broken model ref never produces sound.
            }
            float scale=std::max({std::abs(o.node.scale.x),
                                  std::abs(o.node.scale.y),
                                  std::abs(o.node.scale.z)});
            if(!std::isfinite(scale)||scale<=0.f)continue;
            float y=o.position.y+std::clamp(o.size*scale*.8f,.4f,16.f);
            float dx=o.position.x-ear.x,dy=y-ear.y,dz=o.position.z-ear.z;
            float distance=std::sqrt(dx*dx+dy*dy+dz*dz);
            if(!std::isfinite(distance)||distance>42.f)continue;
            auto velocity=wind.at(o.position.x,y,o.position.z);
            if(!std::isfinite(velocity.speed_mps)||
               velocity.speed_mps<.9)continue;
            double drive=std::clamp((velocity.speed_mps-.9)/13.,0.,1.);
            float gain=float(std::clamp(drive*drive*.35*
                std::clamp(double(exposure),0.,1.),0.,.6));
            if(gain<.0015f)continue;
            std::uint64_t id=o.node.id?o.node.id:
                (std::uint64_t(1)<<63)|std::uint64_t(i);
            result.push_back({id,{o.position.x,y,o.position.z},
                              gain,distance,i});
        }
        std::stable_sort(result.begin(),result.end(),[](auto const& a,auto const& b){
            return a.distance<b.distance;
        });
        if(result.size()>budget)result.resize(budget);
        return result;
    }
    static std::vector<std::int16_t> synthesize(std::uint64_t entity=0) {
        std::vector<std::int16_t> pcm(48000);
        std::uint32_t state=0x7a51e3c9u ^ std::uint32_t(entity) ^
                            std::uint32_t(entity>>32);
        if(state==0)state=0x9e3779b9u;
        float slow=0.f,mid=0.f,fast=0.f;
        for(std::size_t i=0;i<pcm.size();++i) {
            state^=state<<13;state^=state>>17;state^=state<<5;
            float n=float(state&65535u)/32767.5f-1.f;
            slow=slow*.965f+n*.035f;
            mid=mid*.79f+n*.21f;fast=fast*.28f+n*.72f;
            float seam=std::clamp(
                float(std::min(i,pcm.size()-1-i))/480.f,0.f,1.f);
            float wave=(slow*.9f+mid*.28f+fast*.10f)*
                (.72f+.28f*std::sin(float(i)*.00077f))*.48f*seam;
            pcm[i]=std::int16_t(std::lround(
                std::clamp(wave,-.88f,.88f)*32767.f));
        }
        return pcm;
    }
    template<class Audio>
    void update(Audio& audio,Scene const& scene,SkyWindFrame const& wind,
                Vector3 listener,float exposure=1.f,
                std::function<bool(std::string const&)> asset_available={},
                std::function<acoustics::AcousticResult(
                    NorthStarAudioVector3,std::size_t)> propagation={}) {
        auto const plan=sources(scene,wind,listener,exposure,24,
                                std::move(asset_available));
        std::map<std::uint64_t,bool> keep;
        for(auto const& source:plan) {
            // Provider-neutral geometric occlusion, cached at ~8 Hz. Physics
            // callbacks must be read-only and invoked on the game thread.
            auto& acoustics_state=propagation_cache_[source.id];
            if(propagation && (acoustics_state.last_second<0. ||
                wind.seconds-acoustics_state.last_second>.125 ||
                wind.seconds<acoustics_state.last_second)) {
                acoustics_state.value=propagation(source.position,
                                                  source.scene_index);
                acoustics_state.last_second=wind.seconds;
            }
            float const gain=source.gain*
                std::clamp(acoustics_state.value.gain,0.f,1.f);
            // Only sources with verified canopy mesh + material reach here.
            acoustics::AudioEmitterComponent component{};
            component.entity=source.id;
            component.cause=acoustics::AudioCause::FoliageMotion;
            component.evidence=acoustics::Evidence::CanopyMeshMaterial;
            component.surface=acoustics::Surface::Foliage;
            component.world_position=source.position;
            component.excitation=std::max(gain,0.00001f);
            component.radius_metres=42.f;
            component.looping=true;
            component.source_resident=true;
            if(!registry_.upsert(component))continue;
            keep[source.id]=true;
            auto it=voices_.find(source.id);
            if(it==voices_.end()) {
                // Each actual tree has a stable acoustic micro-texture;
                // no two adjacent canopies produce phase-identical loops.
                auto pcm_bytes=synthesize(source.id);
                NorthStarPcm16 const pcm{pcm_bytes.data(),
                    std::uint32_t(pcm_bytes.size()),48000,1};
                NorthStarAudioVoiceOptions const opts{
                    sizeof(NorthStarAudioVoiceOptions),gain,1u,1u,
                    source.position};
                auto id=audio.play_voice(pcm,opts);
                if(id)voices_[source.id]=id;
            } else {
                audio.set_voice_position(it->second,source.position);
                audio.set_voice_gain(it->second,gain);
            }
        }
        for(auto it=voices_.begin();it!=voices_.end();) {
            if(!keep.count(it->first)) {
                audio.stop_voice(it->second);
                registry_.erase({it->first,acoustics::AudioCause::FoliageMotion,0});
                propagation_cache_.erase(it->first);
                it=voices_.erase(it);
            }else ++it;
        }
    }
    template<class Audio>
    void reset(Audio* audio) {
        if(audio)for(auto const& v:voices_)audio->stop_voice(v.second);
        voices_.clear();
        registry_.reset();
        propagation_cache_.clear();
    }
    std::size_t voice_count() const noexcept{return voices_.size();}
private:
    std::map<std::uint64_t,NorthStarAudioVoiceId> voices_;
    acoustics::AudioEmitterRegistry registry_;
    struct AcousticState {
        double last_second=-1.;
        acoustics::AcousticResult value{};
    };
    std::map<std::uint64_t,AcousticState> propagation_cache_;
    // ABI-2 provider copies temporary per-tree PCM in play_voice().
};
}
