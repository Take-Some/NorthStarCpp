#pragma once
// Render-only original GTA V traffic lamp selection driven by the same
// JunctionController that gates vehicle lane transitions.
#include "vehicle_junction_control.hpp"
#include <northstarcpp/scene.hpp>
#include <cstdint>
#include <cmath>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>

namespace northstarcpp::vehicle_traffic::visual {
inline constexpr char const* component_type="northstar.vehicle.signal_lens";
inline constexpr char const* controller_component_type="northstar.vehicle.signal_controller";
struct Stats {std::uint32_t bindings=0,lit=0,invalid=0,missing=0;};
struct PrefabSignal {std::uint32_t id=0; SignalTiming timing{};};

// Shared prefab root v1: "auto 18 3 16 0" (independent instance) or
// "17 18 3 16 0" to bind an existing road graph signal=17.
inline std::optional<PrefabSignal> prefab_signal(SceneComponentBlob const& c) {
    if(c.type!=controller_component_type||c.version!=1)return std::nullopt;
    std::istringstream in(c.payload);
    std::string key,extra;
    PrefabSignal x;
    if(!(in>>key>>x.timing.green_s>>x.timing.yellow_s>>
         x.timing.red_s>>x.timing.offset_s)||(in>>extra))return std::nullopt;
    if(key=="auto") {
        if(!c.entity_id||c.entity_id>UINT32_MAX)return std::nullopt;
        x.id=static_cast<std::uint32_t>(c.entity_id);
    } else {
        if(key.empty()||key.size()>10||
           key.find_first_not_of("0123456789")!=std::string::npos)
            return std::nullopt;
        try {
            auto n=std::stoull(key);
            if(!n||n>UINT32_MAX)return std::nullopt;
            x.id=static_cast<std::uint32_t>(n);
        }catch(std::exception const&){return std::nullopt;}
    }
    auto const& t=x.timing;
    if(!std::isfinite(t.green_s)||!std::isfinite(t.yellow_s)||
       !std::isfinite(t.red_s)||!std::isfinite(t.offset_s)||
       t.green_s<1.f||t.green_s>300.f||
       t.yellow_s<1.f||t.yellow_s>30.f||
       t.red_s<1.f||t.red_s>300.f||std::abs(t.offset_s)>1.e5f)
        return std::nullopt;
    return x;
}
inline std::size_t ensure_signals(Scene const& s,JunctionController& lights) {
    std::size_t count=0;
    for(auto const& c:s.components)
        if(c.type==controller_component_type)
            if(auto p=prefab_signal(c);p&&!lights.contains(p->id)) {
                lights.configure(p->id,p->timing);
                ++count;
            }
    return count;
}
inline std::optional<std::uint32_t> signal_id_for_entity(
    Scene const& s,std::uint64_t id) {
    for(std::size_t n=0;id && n<=s.objects.size();++n) {
        for(auto const& c:s.components)
            if(c.entity_id==id&&c.type==controller_component_type) {
                auto p=prefab_signal(c);
                return p?std::optional<std::uint32_t>(p->id):std::nullopt;
            }
        auto it=std::find_if(s.objects.begin(),s.objects.end(),
            [id](auto const& object){return object.node.id==id;});
        if(it==s.objects.end())break;
        id=it->node.parent;
    }
    return std::nullopt;
}
inline Stats apply(Scene& render,JunctionController const& controller) {
    Stats stats{};
    std::unordered_map<std::uint64_t,std::size_t> indices;
    indices.reserve(render.objects.size());
    for(std::size_t i=0;i<render.objects.size();++i)
        if(render.objects[i].node.id)indices.emplace(render.objects[i].node.id,i);
    std::unordered_map<std::uint64_t,std::uint32_t> roots;
    for(auto const& c:render.components)
        if(c.type==controller_component_type) {
            if(auto p=prefab_signal(c))roots.emplace(c.entity_id,p->id);
            else ++stats.invalid;
        }
    for(auto const& c:render.components) {
        if(c.type!=component_type)continue;
        ++stats.bindings;
        if(c.version!=1) {++stats.invalid;continue;}
        std::istringstream in(c.payload);
        std::string token,second,extra;
        if(!(in>>token)){++stats.invalid;continue;}
        std::uint32_t id=0;
        if(in>>second) {
            // Backwards-compatible project-local component: "1 red".
            if(in>>extra||token.empty()||token.size()>10||
               token.find_first_not_of("0123456789")!=std::string::npos){
                ++stats.invalid;continue;
            }
            try{
                auto number=std::stoull(token);
                if(!number||number>UINT32_MAX){++stats.invalid;continue;}
                id=static_cast<std::uint32_t>(number);
            }catch(std::exception const&){++stats.invalid;continue;}
            token=second;
        }else {
            // Shared prefab component: "red". Find root after editor remapping.
            auto cursor=c.entity_id;
            for(std::size_t depth=0;cursor && depth<=render.objects.size();++depth){
                if(auto found=roots.find(cursor);found!=roots.end()){
                    id=found->second;break;
                }
                auto at=indices.find(cursor);
                if(at==indices.end())break;
                cursor=render.objects[at->second].node.parent;
            }
        }
        if(!id||(token!="red"&&token!="yellow"&&token!="green")){
            ++stats.invalid;continue;
        }
        auto at=indices.find(c.entity_id);
        if(at==indices.end()){++stats.missing;continue;}
        auto color=token=="red"?SignalColor::red:
                   token=="yellow"?SignalColor::yellow:SignalColor::green;
        auto& obj=render.objects[at->second];
        obj.node.visible=controller.state(id)==color;
        if(obj.node.visible)++stats.lit;
    }
    return stats;
}
} // namespace northstarcpp::vehicle_traffic::visual
