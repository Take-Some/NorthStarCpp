#pragma once
// VFS-owned frame markers for plain Scene.playAnimation(YCD) clips.
// Timeline decoding is performed only on cold clip load, not per frame.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/skeleton.hpp>
#include <boost/property_tree/xml_parser.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace northstarcpp::viewport_detail {
inline void load_foot_contact_sidecar(AssetStore const& assets,
    std::string_view reference,SkeletalClip& clip) {
    auto const at=reference.rfind('@');
    if(at==std::string_view::npos ||clip.frames==0 ||
       clip.sample_rate<=0.f || !std::isfinite(clip.sample_rate))
        return;
    auto const sidecar=std::string(reference.substr(0,at))+".contacts.xml";
    auto const bytes=assets.size(sidecar);
    if(!bytes)return;
    if(bytes>65536)
        throw std::runtime_error("YCD foot contact sidecar exceeds 64 KiB");
    auto raw=assets.read(sidecar);
    if(raw.size()!=bytes)
        throw std::runtime_error("YCD contact sidecar VFS read truncated");
    auto const source=std::string(raw.begin(),raw.end());
    if(source.find("<!DOCTYPE")!=std::string::npos ||
       source.find("<!ENTITY")!=std::string::npos)
        throw std::runtime_error("YCD contact sidecar forbids DTD/entities");
    boost::property_tree::ptree xml;
    std::istringstream stream(source);
    boost::property_tree::read_xml(stream,xml,
        boost::property_tree::xml_parser::no_comments);
    auto const& library=xml.get_child("FootContacts");
    if(library.get<int>("<xmlattr>.version",-1)!=1)
        throw std::runtime_error("Unsupported foot contact schema version");
    unsigned clip_count=0;
    for(auto const& item:library) {
        if(item.first=="<xmlattr>" || item.first=="<xmlcomment>")continue;
        if(item.first!="Clip" || ++clip_count>512)
            throw std::runtime_error("Invalid foot contact sidecar clip list");
        if(item.second.get<std::string>("<xmlattr>.name","")!=clip.name)
            continue;
        std::vector<SkeletalFootPhase> phases;
        for(auto const& event:item.second) {
            if(event.first=="<xmlattr>")continue;
            if(event.first!="Event" || phases.size()>=128)
                throw std::runtime_error("Invalid foot contact marker count");
            SkeletalFootPhase marker;
            marker.frame=event.second.get<std::uint32_t>("<xmlattr>.frame");
            marker.chain=event.second.get<std::string>("<xmlattr>.chain");
            const auto phase=event.second.get<std::string>("<xmlattr>.phase");
            if(marker.frame>=clip.frames ||marker.chain.empty() ||
               marker.chain.size()>64 ||
               !std::all_of(marker.chain.begin(),marker.chain.end(),
                 [](unsigned char c){return std::isalnum(c)||c=='_';}) ||
               (phase!="plant" && phase!="lift"))
                throw std::runtime_error("Invalid foot marker frame/chain/phase");
            marker.planted=phase=="plant";
            phases.push_back(std::move(marker));
        }
        if(!std::is_sorted(phases.begin(),phases.end(),
           [](auto const& lhs,auto const& rhs){return lhs.frame<rhs.frame;}))
            throw std::runtime_error("Foot contact events must be frame-sorted");
        clip.foot_phases=std::move(phases);
        return;
    }
}
template<class Setter>
inline void dispatch_foot_contact_timeline(SkeletalClip const& clip,
    float previous_seconds,float current_seconds,bool restarted,
    Setter&& apply) {
    if(clip.foot_phases.empty() ||clip.frames==0 ||clip.sample_rate<=0.f ||
       !std::isfinite(current_seconds) || !std::isfinite(previous_seconds))
        return;
    auto frame=[&](float s)->std::uint32_t{
        if(clip.loop) {
            // The sampler wraps after frames-1 intervals: the final keyed
            // sample is the duplicated end of a seamless animation cycle.
            // Using frames here drifted authored foot plants by one frame
            // every loop, eventually unlocking the wrong sole.
            const float duration=float(clip.frames-1)/clip.sample_rate;
            if(duration>.001f)s=std::fmod(std::max(0.f,s),duration);
        }
        return static_cast<std::uint32_t>(std::clamp(
            std::floor(std::max(0.f,s)*clip.sample_rate),0.f,
            float(clip.frames-1)));
    };
    const auto current=frame(current_seconds),previous=frame(previous_seconds);
    if(restarted) {
        for(auto const& marker:clip.foot_phases)
            if(marker.frame<=current)apply(marker.chain,marker.planted);
        return;
    }
    if(current<previous && clip.loop) {
        for(auto const& marker:clip.foot_phases)
            if(marker.frame>previous || marker.frame<=current)
                apply(marker.chain,marker.planted);
    } else if(current>previous) {
        for(auto const& marker:clip.foot_phases)
            if(marker.frame>previous && marker.frame<=current)
                apply(marker.chain,marker.planted);
    }
}
} // namespace northstarcpp::viewport_detail
