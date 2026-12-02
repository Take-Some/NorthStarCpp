#pragma once
// Player pre-game technology logo sequence. Pure C++/UI document planning:
// D3D12 and Vulkan consume the SAME engine.ui compositor and VFS shaders.
// No dedicated renderer, private swapchain, or HWND is created.
#include "../viewport/ui_document.hpp"
#include <boost/property_tree/json_parser.hpp>
#include <algorithm>
#include <array>
#include <optional>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace northstarcpp::startup_logos {
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;

struct Keyframe {
    std::uint32_t time_ms=0;
    float opacity=1.f;
    float scale=1.f;
    float offset_x=0.f; // UI pixels, relative to default centered placement
    float offset_y=0.f;
    std::string easing="smoothstep"; // interpolation TO this keyframe
};
struct Card {
    std::string name;
    std::string subtitle;
    std::string credit;
    std::string image; // optional VFS .ytd@entry, original/trademark owned by project
    std::uint32_t duration_ms=1100;
    std::uint32_t start_ms=0; // absolute keyframe position in the timeline
    std::uint32_t fade_ms=180;
    bool hide_text=false;
    // Authored per logo. Other credits are drawn normally by engine.ui.
    std::string effect="fade"; // "fade" | "audio_ripple"
    std::string transition="cut"; // entry transition: cut | crossfade
    std::uint32_t transition_ms=0; // overlap WITH preceding logo
    std::vector<Keyframe> keyframes; // local clip visual animation track
};
struct AudioCue {
    std::string asset; // VFS .nac, from project/assets or sharedAssets
    std::uint32_t at_ms=0;
    std::uint32_t track_id=0;
    std::uint32_t duration_ms=1200; // stop at this timeline position
    std::uint32_t fade_in_ms=0;
    std::uint32_t fade_out_ms=120;
    float gain=.35f; // per-voice gain, independent of master music volume
};
struct Config {
    bool enabled=true;
    bool skippable=true;
    std::string shader_hlsl; // VFS UI shader with vs/ps, D3D12
    std::string shader_spirv; // VFS ui/*.spv, Vulkan
    std::string audio_envelope; // optional VFS loudness analysis of the same NAC
    std::string background_image; // VFS RGBA8 .ytd@entry; full-screen underlay
    std::vector<Card> cards;
    std::vector<AudioCue> audio_cues; // independent absolute-time audio track
    bool cinematic=false;
    bool volumetric_background=false;
};
inline Config defaults() {
    Config config;
    config.shader_hlsl="ui/startup/intro.hlsl";
    config.shader_spirv="ui/startup/intro.spv";
    config.background_image="boot/boot.ytd@bootbg";
    config.audio_envelope="boot/logo.envelope.json";
    // Conservative fallback for when no logos.json is bundled. The full
    // arbitrary-length logo sequence is authored exclusively in JSON.
    config.cards={
        {"NORTHSTAR","ENGINE","KAYLA'S SYSTEMS",
         "boot/boot.ytd@bootimg",12300,0,420,true,"audio_ripple"}
    };
    // User-provided boot/logo.mp3 is the *only* soundtrack. It is decoded
    // offline into the boot/logo.nac one-track VFS dictionary.
    config.audio_cues={
        {"boot/logo.nac",0,3942835354u,12100,100,320,.8f}
    };
    return config;
}
inline bool safe_shader(std::string const& path,std::string_view suffix,
                        std::string_view prefix="ui/") {
    return !path.empty() && path.size()<=240 &&
        path.size()>=suffix.size()+prefix.size()+1 &&
        path.compare(0,prefix.size(),prefix)==0 &&
        path.compare(path.size()-suffix.size(),suffix.size(),suffix)==0 &&
        path.find("..")==std::string::npos &&
        path.find_first_of(":\\\r\n\t<>") ==std::string::npos;
}
inline bool safe_image(std::string const& ref) {
    const auto at=ref.rfind('@');
    return !ref.empty() && ref.size()<=250 &&
        at!=std::string::npos && at+1<ref.size() && at>=4 &&
        ref.compare(at-4,4,".ytd")==0 && ref.front()!='/' &&
        ref.find("..")==std::string::npos &&
        ref.find_first_of(":\\\r\n\t<>") ==std::string::npos;
}
inline bool safe_audio(std::string const& asset) {
    // Any safe project-relative .nac VFS reference is authorable.
    // Content Browser also exposes audio dictionaries in root/custom folders.
    return asset.size()>=5 && asset.size()<=240 &&
        asset.compare(asset.size()-4,4,".nac")==0 &&
        asset.front()!='/' && asset.front()!='.' &&
        asset.find("..")==std::string::npos &&
        asset.find("//")==std::string::npos &&
        asset.find_first_of(":\\\r\n\t<>")==std::string::npos;
}
inline bool safe_envelope(std::string const& path) {
    return path.size()>=12 && path.size()<=240 &&
        (path.compare(0,5,"boot/")==0 ||
         path.compare(0,11,"ui/startup/")==0) &&
        path.size()>=14 &&
        path.compare(path.size()-14,14,".envelope.json")==0 &&
        path.find("..")==std::string::npos &&
        path.find_first_of(":\\\r\n\t<>")==std::string::npos;
}
inline Config parse_json(std::string const& json) {
    if(json.empty()||json.size()>262144)
        throw std::invalid_argument("Startup logos manifest size must be 1..262144 bytes");
    boost::property_tree::ptree root;
    std::istringstream input(json);
    boost::property_tree::read_json(input,root);
    if(root.get<unsigned>("version")!=1u)
        throw std::invalid_argument("Unsupported startup logos manifest version");
    Config result;
    result.enabled=root.get<bool>("enabled",true);
    result.skippable=root.get<bool>("skippable",true);
    result.cinematic=root.get<bool>("cinematic",false);
    result.volumetric_background=result.cinematic && root.get<bool>("volumetric_background",false);
    result.shader_hlsl=root.get<std::string>("shader_hlsl","");
    result.shader_spirv=root.get<std::string>("shader_spirv","");
    result.background_image=root.get<std::string>("background_image","");
    result.audio_envelope=root.get<std::string>("audio_envelope","");
    if(!result.shader_hlsl.empty() &&
       !safe_shader(result.shader_hlsl,".hlsl"))
        throw std::invalid_argument("Invalid D3D12 UI shader VFS reference");
    if(!result.shader_spirv.empty() &&
       !safe_shader(result.shader_spirv,".spv"))
        throw std::invalid_argument("Invalid Vulkan SPIR-V VFS reference");
    if(!result.audio_envelope.empty()&&!safe_envelope(result.audio_envelope))
        throw std::invalid_argument("Invalid startup audio envelope VFS reference");
    if(!result.background_image.empty()&&!safe_image(result.background_image))
        throw std::invalid_argument("Invalid startup timeline background YTD reference");
    // Public JSON schema: "logos" is the ordered array and its length
    // IS the logo count. No separate count field and no compile-time list.
    // "cards" remains readable for older project manifests.
    const auto logos=root.get_child_optional("logos");
    const auto legacy_cards=root.get_child_optional("cards");
    if(logos && legacy_cards)
        throw std::invalid_argument("Use either logos or legacy cards, not both");
    if(root.get_optional<unsigned>("logo_count") ||
       root.get_optional<unsigned>("count"))
        throw std::invalid_argument(
            "Logo count is determined by the logos JSON array; remove count");
    const auto entries=logos?logos:legacy_cards;
    if(!entries || entries->size()>64u)
        throw std::invalid_argument("Startup logos requires an array (max 64)");
    std::uint64_t total=0;
    std::uint32_t cursor=0;
    for(auto const& node:*entries) {
        if(!node.first.empty())
            throw std::invalid_argument("Startup logos must be a JSON array");
        Card c;
        c.name=node.second.get<std::string>("name","");
        c.subtitle=node.second.get<std::string>("subtitle","");
        c.credit=node.second.get<std::string>("credit","");
        // "path" is the canonical asset reference; "image" remains
        // compatible with previous JSON manifests.
        const auto path=node.second.get_optional<std::string>("path");
        const auto image=node.second.get_optional<std::string>("image");
        if(path && image && *path!=*image)
            throw std::invalid_argument("Conflicting logo path/image references");
        c.image=path?*path:(image?*image:std::string{});
        c.effect=node.second.get<std::string>("effect","fade");
        c.duration_ms=node.second.get<std::uint32_t>("duration_ms",1100);
        c.transition=node.second.get<std::string>("transition","cut");
        c.transition_ms=node.second.get<std::uint32_t>("transition_ms",0);
        // Omitted start_ms auto-places the next logo after the current one;
        // crossfade overlaps the preceding logo by transition_ms.
        const auto explicit_start=node.second.get_optional<std::uint32_t>("start_ms");
        c.start_ms=explicit_start?*explicit_start:
            (cursor>=c.transition_ms?cursor-c.transition_ms:0u);
        c.fade_ms=node.second.get<std::uint32_t>("fade_ms",180);
        c.hide_text=node.second.get<bool>("hide_text",false);
        if(auto keys=node.second.get_child_optional("keyframes")) {
            if(keys->empty() || keys->size()>32u)
                throw std::invalid_argument("Visual track needs 1..32 keyframes");
            for(auto const& point:*keys) {
                if(!point.first.empty())
                    throw std::invalid_argument("Keyframes must be a JSON array");
                Keyframe k;
                k.time_ms=point.second.get<std::uint32_t>("time_ms");
                k.opacity=point.second.get<float>("opacity",1.f);
                k.scale=point.second.get<float>("scale",1.f);
                k.offset_x=point.second.get<float>("offset_x",0.f);
                k.offset_y=point.second.get<float>("offset_y",0.f);
                k.easing=point.second.get<std::string>("easing","smoothstep");
                if(k.time_ms>c.duration_ms ||
                   (!c.keyframes.empty()&&k.time_ms<=c.keyframes.back().time_ms) ||
                   !std::isfinite(k.opacity)||k.opacity<0.f||k.opacity>1.f ||
                   !std::isfinite(k.scale)||k.scale<.5f||k.scale>2.f ||
                   !std::isfinite(k.offset_x)||std::abs(k.offset_x)>500.f ||
                   !std::isfinite(k.offset_y)||std::abs(k.offset_y)>500.f ||
                   (k.easing!="linear"&&k.easing!="smoothstep"&&
                    k.easing!="ease_out_cubic"&&k.easing!="hold"))
                    throw std::invalid_argument("Invalid visual timeline keyframe");
                c.keyframes.push_back(std::move(k));
            }
        }
        if((c.name.empty()&&c.image.empty())||c.name.size()>100||
           c.subtitle.size()>140||c.credit.size()>160 ||
           c.duration_ms<250||c.duration_ms>20000 ||
           c.fade_ms>std::min(3000u,c.duration_ms/2u) ||
           (c.effect!="fade" && c.effect!="audio_ripple") ||
           (c.effect=="audio_ripple" && c.image.empty()) ||
           (c.transition!="cut"&&c.transition!="crossfade") ||
           (c.transition=="cut" && c.transition_ms!=0) ||
           (c.transition=="crossfade" &&
             (result.cards.empty()||c.transition_ms<16 ||
              c.transition_ms>std::min({3000u,c.duration_ms/2u,
                                        result.cards.back().duration_ms/2u}) ||
              c.start_ms+c.transition_ms!=cursor ||
              (result.cards.size()>=2 &&
                 c.start_ms<
                 result.cards[result.cards.size()-2].start_ms+
                 result.cards[result.cards.size()-2].duration_ms))) ||
           (c.transition=="cut" && c.start_ms<cursor) ||
           (!c.image.empty()&&!safe_image(c.image)))
            throw std::invalid_argument("Invalid visual clip transition/timing");
        total=std::max(total,static_cast<std::uint64_t>(c.start_ms)+c.duration_ms);
        if(total>180000)
            throw std::invalid_argument("Startup logos timeline exceeds 180 seconds");
        cursor=c.start_ms+c.duration_ms;
        result.cards.push_back(std::move(c));
        // An optional audio track is LOCAL to its logo's time origin.
        // Multiple logo clips can therefore own independent NAC cues;
        // the engine mixes their voices while images crossfade.
        if(auto local=node.second.get_child_optional("audio_cues")) {
            if(local->size()+result.audio_cues.size()>32)
                throw std::invalid_argument("Too many startup audio cues");
            for(auto const& item:*local) {
                if(!item.first.empty())
                    throw std::invalid_argument("Clip audio_cues must be an array");
                AudioCue cue;
                cue.asset=item.second.get<std::string>("asset","");
                cue.track_id=item.second.get<std::uint32_t>("track_id",0);
                auto const offset=item.second.get<std::uint32_t>("at_ms",0);
                cue.at_ms=result.cards.back().start_ms+offset;
                cue.duration_ms=item.second.get<std::uint32_t>("duration_ms",1200);
                cue.fade_in_ms=item.second.get<std::uint32_t>("fade_in_ms",0);
                cue.fade_out_ms=item.second.get<std::uint32_t>("fade_out_ms",120);
                cue.gain=item.second.get<float>("gain",.35f);
                if(!safe_audio(cue.asset) ||
                   offset>=result.cards.back().duration_ms ||
                   cue.duration_ms<50 || cue.duration_ms>20000 ||
                   static_cast<std::uint64_t>(offset)+cue.duration_ms>
                       result.cards.back().duration_ms ||
                   cue.fade_in_ms>cue.duration_ms ||
                   cue.fade_out_ms>cue.duration_ms ||
                   !std::isfinite(cue.gain)||cue.gain<0.f||cue.gain>1.f)
                    throw std::invalid_argument("Invalid clip-local NAC audio cue");
                result.audio_cues.push_back(std::move(cue));
            }
        }
    }
    auto cues=root.get_child_optional("audio_cues");
    if(cues) {
        if(cues->size()+result.audio_cues.size()>32)
            throw std::invalid_argument("Startup audio timeline exceeds 32 cues");
        for(auto const& node:*cues) {
            if(!node.first.empty())
                throw std::invalid_argument("Startup audio_cues must be an array");
            AudioCue cue;
            cue.asset=node.second.get<std::string>("asset","");
            cue.at_ms=node.second.get<std::uint32_t>("at_ms",0);
            cue.track_id=node.second.get<std::uint32_t>("track_id",0);
            cue.duration_ms=node.second.get<std::uint32_t>("duration_ms",1200);
            cue.fade_in_ms=node.second.get<std::uint32_t>("fade_in_ms",0);
            cue.fade_out_ms=node.second.get<std::uint32_t>("fade_out_ms",120);
            cue.gain=node.second.get<float>("gain",.35f);
            if(!safe_audio(cue.asset) || cue.at_ms>=total ||
               cue.duration_ms<50 || cue.duration_ms>20000 ||
               static_cast<std::uint64_t>(cue.duration_ms)+cue.at_ms>total ||
               cue.fade_in_ms>cue.duration_ms ||
               cue.fade_out_ms>cue.duration_ms ||
               !std::isfinite(cue.gain)||cue.gain<0.f||cue.gain>1.f)
                throw std::invalid_argument("Invalid startup audio timeline cue");
            result.audio_cues.push_back(std::move(cue));
        }
    }
    // Merge global and clip-local NAC tracks by absolute playhead even if
    // the root-level audio_cues array is absent.
    std::stable_sort(result.audio_cues.begin(),result.audio_cues.end(),
        [](AudioCue const& a,AudioCue const& b) {
            return a.at_ms<b.at_ms;
        });
    return result;
}
inline Config load(fs::path const& project,fs::path const& shared) {
    // Project-specific attribution takes precedence over engine defaults.
    // Scripts are not allowed to execute arbitrary paths here.
    for(auto const& path:{
            project/"assets/ui/startup/logos.json",
            shared/"ui/startup/logos.json"}) {
        std::error_code error;
        if(path.empty()||!fs::is_regular_file(path,error))continue;
        const auto bytes=fs::file_size(path,error);
        if(error||bytes>262144)
            throw std::invalid_argument("Startup logo manifest too large");
        std::ifstream stream(path,std::ios::binary);
        if(!stream)throw std::runtime_error("Cannot read startup logo manifest");
        std::ostringstream buffer;
        buffer<<stream.rdbuf();
        return parse_json(buffer.str());
    }
    return defaults();
}

inline UiPropertyValue number(double value) {
    UiPropertyValue r;
    r.kind=NORTHSTAR_UI_VALUE_NUMBER;r.number=value;
    return r;
}
inline UiPropertyValue string(std::string text) {
    UiPropertyValue r;
    r.kind=NORTHSTAR_UI_VALUE_STRING;r.text=std::move(text);
    return r;
}
inline UiPropertyValue color(std::uint32_t rgba) {
    UiPropertyValue r;
    r.kind=NORTHSTAR_UI_VALUE_COLOR_RGBA8;r.rgba=rgba;
    return r;
}
inline std::uint32_t fade_color(std::uint32_t rgb,float opacity) {
    auto alpha=static_cast<std::uint32_t>(std::clamp(
        std::lround(std::clamp(opacity,0.f,1.f)*255.f),0l,255l));
    return (rgb&0xffffff00u)|alpha;
}
// Declarative animation curve evaluated on the clip's local timeline.
// The segment's target key controls easing into that key.
inline Keyframe evaluate_keyframes(Card const& clip,std::uint32_t time_ms) {
    if(clip.keyframes.empty())return {};
    if(time_ms<=clip.keyframes.front().time_ms)return clip.keyframes.front();
    if(time_ms>=clip.keyframes.back().time_ms)return clip.keyframes.back();
    auto next=std::upper_bound(clip.keyframes.begin(),clip.keyframes.end(),
        time_ms,[](std::uint32_t t,Keyframe const& k){return t<k.time_ms;});
    auto const& a=*(next-1);
    auto const& b=*next;
    float t=std::clamp(float(time_ms-a.time_ms)/
        float(b.time_ms-a.time_ms),0.f,1.f);
    if(b.easing=="hold")t=0.f;
    else if(b.easing=="smoothstep")t=t*t*(3.f-2.f*t);
    else if(b.easing=="ease_out_cubic")t=1.f-std::pow(1.f-t,3.f);
    Keyframe result;
    result.time_ms=time_ms;
    result.opacity=a.opacity+(b.opacity-a.opacity)*t;
    result.scale=a.scale+(b.scale-a.scale)*t;
    result.offset_x=a.offset_x+(b.offset_x-a.offset_x)*t;
    result.offset_y=a.offset_y+(b.offset_y-a.offset_y)*t;
    return result;
}
inline float smoothstep01(float value) noexcept {
    value=std::clamp(value,0.f,1.f);
    return value*value*(3.f-2.f*value);
}
// Single-shot logo uses a stationary atlas; authored pose is applied in
// floating-point UV space. Multi-clip/custom offset projects retain layout.
inline bool gpu_logo_motion(Config const& config) noexcept {
    if(!config.cinematic||!config.volumetric_background||config.cards.size()!=1)
        return false;
    auto const& c=config.cards.front();
    return c.start_ms==0&&c.hide_text&&!c.image.empty()&&c.effect=="audio_ripple"&&
        std::all_of(c.keyframes.begin(),c.keyframes.end(),[](auto const& k){
            return k.offset_x==0.f&&k.offset_y==0.f;});
}
inline std::optional<std::array<float,2>> gpu_logo_pose(
        Config const& config,std::uint32_t ms) {
    if(!gpu_logo_motion(config))return std::nullopt;
    auto const& c=config.cards.front();
    auto const pose=evaluate_keyframes(c,ms);
    float fade=float(std::max(1u,c.fade_ms));
    float alpha=std::min(smoothstep01(float(ms)/fade),
        smoothstep01(float(c.duration_ms>ms?c.duration_ms-ms:0u)/fade));
    return std::array<float,2>{pose.scale,smoothstep01(alpha*pose.opacity)};
}
inline UiDocument document(Config const& config,Card const& card,
                           float fraction,float explicit_alpha=-1.f,
                           Keyframe const& pose={}) {
    if(!std::isfinite(fraction)||fraction<0.f||fraction>1.f)
        throw std::invalid_argument("Invalid startup logo timeline fraction");
    const float fade=std::max(1.f,static_cast<float>(card.fade_ms));
    const float in=std::min(1.f,fraction*card.duration_ms/fade);
    const float out=std::min(1.f,(1.f-fraction)*card.duration_ms/fade);
    const float alpha=std::clamp(
        (explicit_alpha>=0.f?explicit_alpha:std::min(in,out))*pose.opacity,
        0.f,1.f);
    const float smooth=smoothstep01(alpha);
    const float dx_percent=pose.offset_x/12.80f;
    const float dy_percent=pose.offset_y/7.20f;
    UiDocument result;
    result.target="screen";
    result.width=1280;result.height=720;
    auto push=[&](std::string id,std::string parent,std::uint32_t kind,
                  std::vector<std::pair<std::string,UiPropertyValue>> props) {
        result.nodes.push_back({std::move(id),std::move(parent),
            kind,std::move(props)});
    };
    push("__intro.back","",NORTHSTAR_UI_PANEL,{
        {"position",string("absolute")},{"x_percent",number(0)},
        {"y_percent",number(0)},{"width_percent",number(100)},
        {"height_percent",number(100)},
        {"background",color(config.background_image.empty()&&!config.volumetric_background?
                            0x080c13ffu:0x080c1300u)}
    });
    if(!config.background_image.empty()&&!config.volumetric_background)
        push("__intro.background","",NORTHSTAR_UI_IMAGE,{
            {"position",string("absolute")},{"x_percent",number(0)},
            {"y_percent",number(0)},{"width_percent",number(100)},
            {"height_percent",number(100)},
            {"source",string(config.background_image)},
            {"layer",string("background")},{"fit",string("cover")}
        });
    if(!config.cinematic)push("__intro.accent","",NORTHSTAR_UI_PANEL,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number(28)},{"x",number(-44)},{"width",number(88)},
        {"height",number(2)},
        {"background",color(fade_color(0x5cc2dfff,smooth))}
    });
    const bool stationary=gpu_logo_motion(config);
    const float atlas_scale=stationary?1.f:pose.scale;
    if(!card.image.empty())
        push("__intro.image","",NORTHSTAR_UI_IMAGE,{
            {"position",string("absolute")},
            {"x_percent",number(50.-37.*atlas_scale+dx_percent)},
            {"y_percent",number(50.-31.*atlas_scale+dy_percent)},
            {"width_percent",number(74.*atlas_scale)},
            {"height_percent",number(62.*atlas_scale)},
            {"source",string(card.image)},{"fit",string("contain")},
            {"layer",string("foreground")},{"opacity",number(stationary?1.f:smooth)}
        });
    if(!card.hide_text) {
    push("__intro.title","",NORTHSTAR_UI_TEXT,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number((card.image.empty()?43:57)+dy_percent)},
        {"x",number((config.cinematic?-525:-std::clamp(int(card.name.size())*13,70,485))+pose.offset_x)},
        {"width",number(1050)},{"height",number(100)},
        {"text",string(card.name)},{"text_align",string("center")},
        {"font_scale",number(5)},
        {"color",color(fade_color(0xf4f7faff,smooth))}
    });
    push("__intro.subtitle","",NORTHSTAR_UI_TEXT,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number((card.image.empty()?55:68)+dy_percent)},
        {"x",number((config.cinematic?-440:-std::clamp(int(card.subtitle.size())*5,40,400))+pose.offset_x)},
        {"width",number(880)},{"height",number(45)},
        {"text",string(card.subtitle)},{"text_align",string("center")},
        {"font_scale",number(2)},
        {"color",color(fade_color(0x90b2c9ff,smooth))}
    });
    push("__intro.credit","",NORTHSTAR_UI_TEXT,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number(82+dy_percent)},
        {"x",number((config.cinematic?-440:-std::clamp(int(card.credit.size())*3,40,330))+pose.offset_x)},
        {"width",number(880)},{"height",number(35)},
        {"text",string(card.credit)},{"font_scale",number(1)},
        {"text_align",string(config.cinematic?"center":"left")},
        {"color",color(fade_color(0x7792a7ff,smooth))}
    });
    if(config.cinematic) {
        for(auto& node:result.nodes) {
            double y=0,h=0,font=0;
            if(node.id=="__intro.title"){y=40;h=12;font=5.0;}
            else if(node.id=="__intro.subtitle"){y=55;h=7;font=2.4;}
            else if(node.id=="__intro.credit"){y=77;h=5;font=1.55;}
            else continue;
            if(!card.image.empty())y+=10;
            for(auto& prop:node.properties) {
                if(prop.first=="x_percent")prop.second=number(5.+dx_percent);
                else if(prop.first=="y_percent")prop.second=number(y+dy_percent);
                else if(prop.first=="x")prop.second=number(0);
            }
            node.properties.push_back({"width_percent",number(90)});
            node.properties.push_back({"height_percent",number(h)});
            node.properties.push_back({"font_size_percent",number(font)});
        }
    }
    } // optional text overlay; image-only NorthStar intro has baked-in wordmark
    if(!config.cinematic) {
    push("__intro.progress.background","",NORTHSTAR_UI_PANEL,{
        {"position",string("absolute")},{"x_percent",number(40)},
        {"y_percent",number(93)},{"width_percent",number(20)},
        {"height",number(2)},{"background",color(0x2b3a47ff)}
    });
    push("__intro.progress","",NORTHSTAR_UI_PANEL,{
        {"position",string("absolute")},{"x_percent",number(40)},
        {"y_percent",number(93)},
        {"width_percent",number(std::max(0.1f,fraction*20.f))},
        {"height",number(2)},{"background",color(0x8bd9e9ff)}
    });
    if(config.skippable)
        push("__intro.skip","",NORTHSTAR_UI_TEXT,{
            {"position",string("absolute")},{"x_percent",number(50)},
            {"y_percent",number(95)},{"x",number(-270)},
            {"width",number(540)},{"height",number(30)},
            {"text",string("SPACE / ESC  TO SKIP")},{"font_scale",number(1)},
            {"text_align",string("center")},{"color",color(0x61768aff)}
        });
    } // cinematic: skip input remains enabled, HUD is hidden
    // Shader source references use the existing provider plugin:
    // D3D12 reads HLSL vs/ps; Vulkan consumes compiled UI fragment SPIR-V.
    if(!config.shader_hlsl.empty())
        result.nodes.front().properties.push_back(
            {"ui_shader_hlsl",string(config.shader_hlsl)});
    if(!config.shader_spirv.empty())
        result.nodes.front().properties.push_back(
            {"ui_shader_spirv",string(config.shader_spirv)});
    return result;
}

inline float volume_visibility(std::uint32_t elapsed,std::uint32_t total) {
    return smoothstep01(float(elapsed)/950.f)*
           smoothstep01(float(total>elapsed?total-elapsed:0u)/1450.f);
}

class Sequence {
public:
    void configure(Config config) {
        config_=std::move(config);
        started_=false;skipped_=false;audio_cursor_=0;elapsed_ms_=0;
        playing_=config_.enabled&&!config_.cards.empty();
    }
    bool playing() const noexcept{return playing_;}
    bool skippable() const noexcept{return config_.skippable;}
    void skip() noexcept{if(config_.skippable)skipped_=true;}
    void finish() noexcept{playing_=false;}
    Config const& config()const noexcept{return config_;}
    std::uint32_t elapsed_ms()const noexcept{return elapsed_ms_;}
    // Audio track scheduler: emits each cue exactly once, regardless of
    // variable frame timing, including when the first tick is delayed.
    std::vector<AudioCue> due_audio() {
        std::vector<AudioCue> result;
        if(!playing_||skipped_)return result;
        while(audio_cursor_<config_.audio_cues.size() &&
              config_.audio_cues[audio_cursor_].at_ms<=elapsed_ms_)
            result.push_back(config_.audio_cues[audio_cursor_++]);
        return result;
    }
    std::uint32_t total_duration_ms() const noexcept {
        return config_.cards.empty()?0u:
            config_.cards.back().start_ms+config_.cards.back().duration_ms;
    }
    std::vector<std::size_t> active_logos() const {
        std::vector<std::size_t> active;
        for(std::size_t i=0;i<config_.cards.size();++i) {
            auto const& card=config_.cards[i];
            if(elapsed_ms_>=card.start_ms &&
               elapsed_ms_<static_cast<std::uint64_t>(card.start_ms)+card.duration_ms)
                active.push_back(i);
        }
        return active;
    }
    // Deterministic non-blocking sequencer: crossfades render two independent
    // clip layers into the SAME provider-neutral engine.ui document.
    bool sample(Clock::time_point now,UiDocument& result) {
        if(!playing_||skipped_)return false;
        if(!started_){start_=now;started_=true;}
        const auto elapsed=std::chrono::duration_cast<
            std::chrono::milliseconds>(now-start_).count();
        if(elapsed<0)return false;
        return sample_at(static_cast<std::uint32_t>(
            std::min<std::int64_t>(elapsed,180000)),result);
    }
    // External clock (audio device in Player; authored time in QA/editor).
    bool sample_at(std::uint32_t elapsed,UiDocument& result) {
        if(!playing_||skipped_)return false;
        elapsed_ms_=std::min(elapsed,180000u);
        if(elapsed_ms_>=total_duration_ms())return false;
        auto active=active_logos();
        if(active.empty()) {
            result=document(config_,Card{"","","",{},1000},.5f);
        } else {
            // GPU ripple requires the named primary __intro.image atlas slice.
            // Keep a reactive logo primary while the other logo fades.
            auto reactive=std::find_if(active.begin(),active.end(),
                [&](std::size_t i){return config_.cards[i].effect=="audio_ripple";});
            if(reactive!=active.end()&&reactive!=active.begin())
                std::iter_swap(active.begin(),reactive);
            auto render=[&](std::size_t i)->UiDocument {
                auto const& card=config_.cards[i];
                auto const local=elapsed_ms_-card.start_ms;
                float const progress=float(local)/float(card.duration_ms);
                bool const entering=card.transition=="crossfade";
                bool const exiting=i+1<config_.cards.size() &&
                    config_.cards[i+1].transition=="crossfade";
                float const fade_in=entering?
                    smoothstep01(float(local)/float(card.transition_ms)):
                    smoothstep01(float(local)/float(std::max(1u,card.fade_ms)));
                float const remaining=float(card.duration_ms-local);
                float const fade_out=exiting?
                    1.f-smoothstep01(float(elapsed_ms_>=config_.cards[i+1].start_ms?
                        elapsed_ms_-config_.cards[i+1].start_ms:0u)/
                        float(config_.cards[i+1].transition_ms)):
                    smoothstep01(remaining/float(std::max(1u,card.fade_ms)));
                return document(config_,card,progress,std::min(fade_in,fade_out),
                                evaluate_keyframes(card,local));
            };
            result=render(active.front());
            for(std::size_t layer=1;layer<active.size();++layer) {
                auto overlay=render(active[layer]);
                for(auto& node:overlay.nodes) {
                    if(node.id=="__intro.back" ||
                       node.id=="__intro.background" ||
                       node.id=="__intro.progress.background" ||
                       node.id=="__intro.progress" ||
                       node.id=="__intro.skip")continue;
                    // Distinct node identities prevent UI handles/pixel-cache
                    // collisions while two companies' logos overlap.
                    node.id+=".clip"+std::to_string(active[layer]);
                    result.nodes.push_back(std::move(node));
                }
            }
        }
        if(config_.cinematic) {
            const float head=smoothstep01(float(elapsed_ms_)/950.f);
            const float tail=smoothstep01(float(total_duration_ms()-elapsed_ms_)/1450.f);
            // Fade to opaque black, not a transparent background which
            // reveals the underlying 3D sky when UI opacity approaches zero.
            const float blackout=1.f-head*tail;
            if(blackout>0.001f && !config_.volumetric_background)
                result.nodes.push_back({"__intro.cinema.blackout","",NORTHSTAR_UI_PANEL,{
                    {"position",string("absolute")},{"x_percent",number(0)},
                    {"y_percent",number(0)},{"width_percent",number(100)},
                    {"height_percent",number(100)},
                    {"background",color(fade_color(0x000000ffu,blackout))}
                }});

        }
        // One global progress indicator for the WHOLE logo sequence.
        for(auto& node:result.nodes) {
            if(node.id!="__intro.progress")continue;
            for(auto& prop:node.properties) {
                if(prop.first=="width_percent") {
                    prop.second=number(std::max(.1f,
                        20.f*float(elapsed_ms_)/
                        float(std::max(1u,total_duration_ms()))));
                }
            }
        }
        return true;
    }
private:
    Config config_{};
    Clock::time_point start_{};
    bool started_=false,playing_=false,skipped_=false;
    std::size_t audio_cursor_=0;
    std::uint32_t elapsed_ms_=0;
};
} // namespace northstarcpp::startup_logos
