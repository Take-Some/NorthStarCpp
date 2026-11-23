#pragma once
// Player pre-game technology logo sequence. Pure C++/UI document planning:
// D3D12 and Vulkan consume the SAME engine.ui compositor and VFS shaders.
// No dedicated renderer, private swapchain, or HWND is created.
#include "../viewport/ui_document.hpp"
#include <boost/property_tree/json_parser.hpp>
#include <algorithm>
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

struct Card {
    std::string name;
    std::string subtitle;
    std::string credit;
    std::string image; // optional VFS .ytd@entry, original/trademark owned by project
    std::uint32_t duration_ms=1100;
    std::uint32_t start_ms=0; // absolute keyframe position in the timeline
    std::uint32_t fade_ms=180;
    bool hide_text=false;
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
};
inline Config defaults() {
    Config config;
    config.shader_hlsl="ui/startup/intro.hlsl";
    config.shader_spirv="ui/startup/intro.spv";
    config.background_image="boot/boot.ytd@bootbg";
    config.audio_envelope="boot/logo.envelope.json";
    config.cards={
        {"NORTHSTAR","ENGINE","KAYLA'S SYSTEMS",
         "boot/boot.ytd@bootimg",4300,0,420,true},
        {"VULKAN  /  DIRECT3D 12","RENDERING TECHNOLOGIES",
         "RENDERED BY THE ACTIVE NORTHSTAR PROVIDER",{},4000,4300,420},
        {"JOLT PHYSICS  /  FLECS  /  V8","PHYSICS  /  ECS  /  JAVASCRIPT",
         "TECHNOLOGIES USED BY NORTHSTAR",{},4000,8300,420}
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
    return asset.size()>=10 && asset.size()<=240 &&
        asset.compare(asset.size()-4,4,".nac")==0 &&
        (asset.compare(0,6,"audio/")==0 ||
         asset.compare(0,11,"ui/startup/")==0 ||
         asset.compare(0,5,"boot/")==0) &&
        asset.find("..")==std::string::npos &&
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
    if(json.empty()||json.size()>32768)
        throw std::invalid_argument("Startup logos manifest size must be 1..32768 bytes");
    boost::property_tree::ptree root;
    std::istringstream input(json);
    boost::property_tree::read_json(input,root);
    if(root.get<unsigned>("version")!=1u)
        throw std::invalid_argument("Unsupported startup logos manifest version");
    Config result;
    result.enabled=root.get<bool>("enabled",true);
    result.skippable=root.get<bool>("skippable",true);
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
    auto cards=root.get_child_optional("cards");
    if(!cards||cards->size()>8u)
        throw std::invalid_argument("Startup logos require a cards array (max 8)");
    std::uint64_t total=0;
    std::uint32_t cursor=0;
    for(auto const& node:*cards) {
        if(!node.first.empty())
            throw std::invalid_argument("Startup cards must be a JSON array");
        Card c;
        c.name=node.second.get<std::string>("name","");
        c.subtitle=node.second.get<std::string>("subtitle","");
        c.credit=node.second.get<std::string>("credit","");
        c.image=node.second.get<std::string>("image","");
        c.duration_ms=node.second.get<std::uint32_t>("duration_ms",1100);
        c.start_ms=node.second.get<std::uint32_t>("start_ms",cursor);
        c.fade_ms=node.second.get<std::uint32_t>("fade_ms",180);
        c.hide_text=node.second.get<bool>("hide_text",false);
        if((c.name.empty()&&c.image.empty())||c.name.size()>100||
           c.subtitle.size()>140||c.credit.size()>160 ||
           c.duration_ms<250||c.duration_ms>5000 ||
           c.fade_ms>std::min(1500u,c.duration_ms/2u) ||
           c.start_ms<cursor ||
           (!c.image.empty()&&!safe_image(c.image)))
            throw std::invalid_argument("Invalid or overlapping startup timeline clip");
        total=std::max(total,static_cast<std::uint64_t>(c.start_ms)+c.duration_ms);
        if(total>20000)
            throw std::invalid_argument("Startup logos sequence exceeds 20 seconds");
        cursor=c.start_ms+c.duration_ms;
        result.cards.push_back(std::move(c));
    }
    auto cues=root.get_child_optional("audio_cues");
    if(cues) {
        if(cues->size()>32)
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
        std::stable_sort(result.audio_cues.begin(),result.audio_cues.end(),
            [](AudioCue const& a,AudioCue const& b) {
                return a.at_ms<b.at_ms;
            });
    }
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
        if(error||bytes>32768)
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
inline UiDocument document(Config const& config,Card const& card,
                           float fraction) {
    if(!std::isfinite(fraction)||fraction<0.f||fraction>1.f)
        throw std::invalid_argument("Invalid startup logo timeline fraction");
    const float fade=std::max(1.f,static_cast<float>(card.fade_ms));
    const float in=std::min(1.f,fraction*card.duration_ms/fade);
    const float out=std::min(1.f,(1.f-fraction)*card.duration_ms/fade);
    const float alpha=std::clamp(std::min(in,out),0.f,1.f);
    const float smooth=alpha*alpha*(3.f-2.f*alpha);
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
        {"background",color(config.background_image.empty()?
                            0x080c13ffu:0x080c1300u)}
    });
    if(!config.background_image.empty())
        push("__intro.background","",NORTHSTAR_UI_IMAGE,{
            {"position",string("absolute")},{"x_percent",number(0)},
            {"y_percent",number(0)},{"width_percent",number(100)},
            {"height_percent",number(100)},
            {"source",string(config.background_image)},
            {"layer",string("background")},{"fit",string("cover")}
        });
    push("__intro.accent","",NORTHSTAR_UI_PANEL,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number(28)},{"x",number(-44)},{"width",number(88)},
        {"height",number(2)},
        {"background",color(fade_color(0x5cc2dfff,smooth))}
    });
    if(!card.image.empty())
        push("__intro.image","",NORTHSTAR_UI_IMAGE,{
            {"position",string("absolute")},{"x_percent",number(13)},
            {"y_percent",number(19)},{"width_percent",number(74)},
            {"height_percent",number(62)},
            {"source",string(card.image)},{"fit",string("contain")},
            {"layer",string("foreground")},{"opacity",number(smooth)}
        });
    if(!card.hide_text) {
    push("__intro.title","",NORTHSTAR_UI_TEXT,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number(card.image.empty()?43:57)},
        {"x",number(-std::clamp(int(card.name.size())*13,70,485))},
        {"width",number(1050)},{"height",number(100)},
        {"text",string(card.name)},{"text_align",string("center")},
        {"font_scale",number(5)},
        {"color",color(fade_color(0xf4f7faff,smooth))}
    });
    push("__intro.subtitle","",NORTHSTAR_UI_TEXT,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number(card.image.empty()?55:68)},
        {"x",number(-std::clamp(int(card.subtitle.size())*5,40,400))},
        {"width",number(880)},{"height",number(45)},
        {"text",string(card.subtitle)},{"text_align",string("center")},
        {"font_scale",number(2)},
        {"color",color(fade_color(0x90b2c9ff,smooth))}
    });
    push("__intro.credit","",NORTHSTAR_UI_TEXT,{
        {"position",string("absolute")},{"x_percent",number(50)},
        {"y_percent",number(82)},
        {"x",number(-std::clamp(int(card.credit.size())*3,40,330))},
        {"width",number(880)},{"height",number(35)},
        {"text",string(card.credit)},{"font_scale",number(1)},
        {"color",color(fade_color(0x7792a7ff,smooth))}
    });
    } // optional text overlay; image-only NorthStar intro has baked-in wordmark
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
    // Returns false when the intro has elapsed. No blocking waits/timers.
    bool sample(Clock::time_point now,UiDocument& result) {
        if(!playing_||skipped_)return false;
        if(!started_) {start_=now;started_=true;}
        const auto elapsed=std::chrono::duration_cast<
            std::chrono::milliseconds>(now-start_).count();
        if(elapsed<0)return false;
        elapsed_ms_=static_cast<std::uint32_t>(
            std::min<std::int64_t>(elapsed,30000));
        for(auto const& card:config_.cards) {
            if(elapsed_ms_<card.start_ms) {
                // An explicit gap on the visual track leaves the background.
                result=document(config_,Card{"","","",{},1000},.5f);
                return true;
            }
            if(elapsed_ms_<static_cast<std::uint64_t>(card.start_ms)+card.duration_ms) {
                const auto progress=std::clamp(
                    float(elapsed_ms_-card.start_ms)/float(card.duration_ms),
                    0.f,1.f);
                result=document(config_,card,progress);
                return true;
            }
        }
        return false;
    }
private:
    Config config_{};
    Clock::time_point start_{};
    bool started_=false,playing_=false,skipped_=false;
    std::size_t audio_cursor_=0;
    std::uint32_t elapsed_ms_=0;
};
} // namespace northstarcpp::startup_logos
