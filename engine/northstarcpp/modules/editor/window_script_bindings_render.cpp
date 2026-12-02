#include "window_app_internal.hpp"
#include "window_script_bindings.hpp"
#include "window_script_domain_contracts.hpp"
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/render_shader_reload_api.h>
#include <northstarcpp/engine_api_script_bridge.hpp>
#include <cctype>
#include <cstdlib>

namespace {
// Source is always a VFS-relative shader asset. GPU providers never receive
// project file-system paths or arbitrary user-controlled source names.
bool render_shader_path_valid(std::string const& path,bool compiled=false) {
    if(path.size()<12 || path.size()>256 ||
       path.rfind("shaders/",0)!=0 ||
       path.find("..")!=std::string::npos ||
       path.find("//")!=std::string::npos ||
       path.find('\\')!=std::string::npos ||
       path.find(':')!=std::string::npos)return false;
    for(unsigned char c:path)
        if(!(std::isalnum(c)||c=='_'||c=='.'||c=='-'||c=='/'))
            return false;
    auto const ext=std::filesystem::u8path(path).extension().string();
    if(compiled)return ext==".spv"||ext==".dxil";
    return ext==".hlsl"||ext==".glsl"||ext==".vert"||
           ext==".frag"||ext==".comp"||ext==".geom"||
           ext==".tesc"||ext==".tese";
}
}
namespace northstarcpp::window_app_internal {
void App::configure_render_script_bindings(ScriptRuntime& runtime) {
        // Expose the actual build's CMake PROJECT_VERSION to game scripts.
        // Do not hardcode the engine version in project-authored menus.
        runtime.bind("engine.render.provider","engineVersion",
            [](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument(
                        "engine.rendering.engineVersion() takes no arguments");
                return script_json_quote(NORTHSTARCPP_RUNTIME_VERSION);
            });
        // Generic, engine-owned quality policy. Projects own the actual
        // settings UI and persist the selected value through engine.save.
        runtime.bind("engine.render.provider","setDetailLevel",
            [this](std::string_view json) {
                auto args=script_args(json);
                if(args.size()!=1 || (args[0]!="balanced" && args[0]!="high" &&
                    args[0]!="ultra" && args[0]!="cinematic"))
                    throw std::invalid_argument(
                        "engine.rendering.setDetailLevel: balanced/high/ultra/cinematic");
                graphics_detail_level=args[0];
                if(graphics) graphics->set_detail_level(graphics_detail_level);
                return script_json_quote(graphics_detail_level);
            });
        runtime.bind("engine.render.provider","detailLevel",
            [this](std::string_view json) {
                auto args=script_args(json);
                if(!args.empty())
                    throw std::invalid_argument("engine.rendering.detailLevel()");
                return script_json_quote(graphics_detail_level);
            });
        runtime.bind("engine.render.provider","name",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("engine.render.provider.name()");
            return graphics?script_json_quote(graphics->renderer_provider_name()):
                std::string("null");
        });
        runtime.bind("engine.render.provider","version",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("engine.render.provider.version()");
            return graphics?script_json_quote(graphics->renderer_provider_version()):
                std::string("null");
        });
        // Canonical root engine.render API: project and built-in shaders
        // are read through the mounted AssetStore, not direct provider IO.
        runtime.bind("engine.render.shaders","catalog",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("render.shaders.catalog()");
                const std::array<std::pair<char const*,char const*>,4> builtins{{
                    {"shaders/sky/atmosphere.hlsl","hlsl"},
                    {"shaders/sky/atmosphere.glsl","glsl"},
                    {"shaders/sky/sun_optics.hlsl","hlsl"},
                    {"shaders/sky/sun_optics.glsl","glsl"}
                }};
                auto result=std::string("{\"provider\":")+
                    (graphics?script_json_quote(graphics->renderer_provider_name()):
                         "null")+
                    ",\"hotReload\":"+
                    (graphics&&graphics->supports_shader_hot_reload()?"true":"false")+
                    ",\"builtin\":[";
                for(auto const& [path,language]:builtins) {
                    if(result.back()!='[')result+=',';
                    result+="{\"path\":"+script_json_quote(path)+
                            ",\"language\":"+script_json_quote(language)+
                            ",\"system\":\"sky\"}";
                }
                return result+"]}";
            });
        runtime.bind("engine.render.shaders","source",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1 || !render_shader_path_valid(args[0]))
                    throw std::invalid_argument(
                        "render.shaders.source requires shaders/*.{hlsl,glsl,frag,vert,...}");
                if(!script_assets)
                    throw std::runtime_error("Shader VFS not mounted");
                auto const size=script_assets->size(args[0]);
                if(!size || size>256u*1024u)
                    throw std::length_error("Shader source size must be 1..262144 bytes");
                auto bytes=script_assets->read(args[0]);
                if(bytes.size()!=size ||
                   std::find(bytes.begin(),bytes.end(),0)!=bytes.end())
                    throw std::invalid_argument("Shader source is truncated or binary");
                return script_json_quote(std::string(bytes.begin(),bytes.end()));
            });
        runtime.bind("engine.render.shaders","queueCompiled",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=2 ||
                   !render_shader_path_valid(args[0]) ||
                   !render_shader_path_valid(args[1],true))
                    throw std::invalid_argument(
                        "render.shaders.queueCompiled(source,compiledBinary)");
                bool const hlsl=fs::u8path(args[0]).extension()==".hlsl";
                if((hlsl && fs::u8path(args[1]).extension()!=".dxil") ||
                   (!hlsl && fs::u8path(args[1]).extension()!=".spv"))
                    throw std::invalid_argument("Shader binary language mismatch");
                if(!graphics || !graphics->supports_shader_hot_reload() ||
                   !script_assets || !config.archive_path.empty())
                    throw std::runtime_error(
                        "Compiled shader hot reload requires unpacked project and active provider");
                auto const base=script_project_root(file_path)/"assets";
                auto const source=base/fs::u8path(args[0]);
                auto walk=base;
                for(auto const& segment:fs::u8path(args[0])) {
                    walk/=segment;
                    if(fs::is_symlink(walk))
                        throw std::invalid_argument("Linked shader sources prohibited");
                }
                if(!fs::is_regular_file(source))
                    throw std::invalid_argument("Shader source is not a project asset");
                auto const size=script_assets->size(args[1]);
                if(size<24 || size>NORTHSTARCPP_SHADER_RELOAD_MAX_BINARY_BYTES)
                    throw std::length_error("Compiled shader outside allowed binary size");
                auto bytes=script_assets->read(args[1]);
                if(bytes.size()!=size)
                    throw std::runtime_error("Compiled shader binary was truncated");
                auto const matched=graphics->queue_fragment_shader_reload(
                    source,bytes);
                if(!matched)
                    throw std::invalid_argument(
                        "No active material references this shader source");
                return std::to_string(matched);
            });
        runtime.bind("engine.render.shaders","poll",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("render.shaders.poll()");
                auto report=graphics?graphics->poll_shader_reload():
                    Viewport::ShaderReloadProgress{};
                auto output=std::string("{\"pending\":")+
                    (report.pending?"true":"false")+",\"completed\":[";
                for(auto const& event:report.completed) {
                    if(output.back()!='[')output+=',';
                    output+=script_json_quote(event);
                }
                return output+"]}";
            });
        // The nested shadow namespace exposes startup configuration. A
        // render-provider runtime feature query is not yet part of the ABI:
        // report requested settings, never mistake them for GPU validation.
        auto shadow_startup_settings=[this]() {
            auto provider=graphics?graphics->renderer_provider_name():std::string{};
            auto lower=provider;
            std::transform(lower.begin(),lower.end(),lower.begin(),
                [](unsigned char c){return char(std::tolower(c));});
            bool const d3d12=lower.find("d3d12")!=std::string::npos;
            bool const vulkan=lower.find("vulkan")!=std::string::npos;
            auto flag=[](char const* name,bool fallback) {
                char value[8]{};
                DWORD size=GetEnvironmentVariableA(name,value,sizeof(value));
                if(size==0)return fallback;
                return size==1 && value[0]=='1';
            };
            // Explicit 0 overrides defaults. Vulkan CSM requires deferred.
            bool const requested=d3d12?
                flag("NORTHSTARCPP_ENABLE_SHADOWS",true):
                vulkan && flag("NORTHSTARCPP_ENABLE_VULKAN_DEFERRED",true) &&
                    flag("NORTHSTARCPP_ENABLE_VULKAN_CSM",true);
            bool const pcss=requested && d3d12 &&
                flag("NORTHSTARCPP_ENABLE_PCSS",true);
            auto out=std::string("{\"provider\":")+
                (graphics?script_json_quote(provider):"null")+
                ",\"requested\":"+(requested?"true":"false")+
                ",\"filter\":"+script_json_quote(
                    !requested?"off":pcss?"pcss":"pcf")+
                ",\"cascades\":"+std::to_string(
                    (requested && (d3d12||vulkan))?3:0)+
                ",\"verifiedOnGpu\":false,\"requiresProviderRestart\":true}";
            return out;
        };
        runtime.bind("engine.render.shadows","state",
            [shadow_startup_settings](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("engine.render.shadows.state()");
                return shadow_startup_settings();
            });
        runtime.bind("engine.render.shadows","capabilities",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("engine.render.shadows.capabilities()");
                auto provider=graphics?graphics->renderer_provider_name():std::string{};
                std::transform(provider.begin(),provider.end(),provider.begin(),
                    [](unsigned char c){return char(std::tolower(c));});
                bool const d3d12=provider.find("d3d12")!=std::string::npos;
                bool const vulkan=provider.find("vulkan")!=std::string::npos;
                return std::string("{\"csm\":")+
                    ((d3d12||vulkan)?"true":"false")+
                    ",\"pcf\":"+((d3d12||vulkan)?"true":"false")+
                    ",\"pcss\":"+(d3d12?"true":"false")+
                    ",\"runtimeToggle\":false}";
            });
        // Engine Sky is engine-owned, provider-neutral simulation state.
        // Vulkan and D3D12 consume the same authored geometry/material.
        runtime.bind("engine.render.sky","configure",[this](std::string_view json) {
            if(json.size()>8192 || json.empty() || json.front()!='[')
                throw std::invalid_argument("engine.sky.configure expects one object");
            boost::property_tree::ptree arguments;
            std::istringstream arguments_stream{std::string(json)};
            boost::property_tree::read_json(arguments_stream,arguments);
            if(arguments.size()!=1 || !arguments.front().first.empty())
                throw std::invalid_argument("engine.sky.configure accepts one object");
            boost::property_tree::ptree tree;
            auto const& parameter=arguments.front().second;
            if(!parameter.empty()) {
                // Native engine.sky.configure({ ... }) is a direct root API.
                tree=parameter;
            } else if(parameter.get_value<std::string>().empty()) {
                if(json.find('{')==std::string_view::npos)
                    throw std::invalid_argument("Sky settings must be an object");
            } else {
                // Compatibility with the public Sky/ API.sky facade.
                auto const serialized=parameter.get_value<std::string>();
                if(serialized.size()>4096||serialized.empty()||serialized.front()!='{')
                    throw std::invalid_argument("Sky settings must be a JSON object");
                std::istringstream input(serialized);
                boost::property_tree::read_json(input,tree);
            }
            SkySettings next=sky_environment_.settings();
            auto number=[&](char const* name,double& field) {
                if(auto value=tree.get_optional<double>(name))field=*value;
            };
            auto flag=[&](char const* name,bool& field) {
                if(auto value=tree.get_optional<bool>(name))field=*value;
            };
            static constexpr std::array<char const*,23> allowed{
                "enabled","paused","sun","moon","stars","clouds",
                "timeOfDay","dayLengthSeconds","latitudeDegrees",
                "dayOfYear","moonPhase","cloudCoverage","cloudSpeed",
                "windHeadingDegrees","windGustiness",
                "haze","fogDensity","sunIntensity","moonIntensity","starDensity",
                "preset","mode","drawable"};
            for(auto const& [key,node]:tree) {
                auto found=std::find_if(allowed.begin(),allowed.end(),
                    [&](char const* name){return key==name;});
                if(found==allowed.end())
                    throw std::invalid_argument("Unknown engine.sky property: "+key);
                if(!node.empty())throw std::invalid_argument(
                    "engine.sky configuration must contain scalar properties");
            }
            auto requested_mode=tree.get_optional<std::string>("mode");
            auto requested_drawable=tree.get_optional<std::string>("drawable");
            auto mode=requested_mode?*requested_mode:sky_mode_;
            auto drawable=requested_drawable?*requested_drawable:
                sky_drawable_reference_;
            if(mode!="procedural" && mode!="drawable" &&
               mode!="hybrid" && mode!="disabled")
                throw std::invalid_argument("Unknown engine.sky mode");
            if(sky_scene_disabled_)mode="disabled";
            if(mode=="disabled" || mode=="procedural")drawable.clear();
            if(mode=="drawable" && drawable.empty())
                throw std::invalid_argument(
                    "engine.sky drawable mode requires a YDD/YDR reference");
            if(!drawable.empty())
                project_sky::validate_drawable_reference(drawable);
            flag("enabled",next.enabled);
            flag("paused",next.paused);
            flag("sun",next.sun);flag("moon",next.moon);
            flag("stars",next.stars);flag("clouds",next.clouds);
            number("timeOfDay",next.time_of_day);
            number("dayLengthSeconds",next.day_length_seconds);
            number("latitudeDegrees",next.latitude_degrees);
            if(auto day=tree.get_optional<int>("dayOfYear"))
                next.day_of_year=*day;
            number("moonPhase",next.moon_phase);
            number("cloudCoverage",next.cloud_coverage);
            number("cloudSpeed",next.cloud_speed);
            number("windHeadingDegrees",next.wind_heading_degrees);
            number("windGustiness",next.wind_gustiness);
            number("haze",next.haze);
            number("fogDensity",next.fog_density);
            number("sunIntensity",next.sun_intensity);
            number("moonIntensity",next.moon_intensity);
            number("starDensity",next.star_density);
            if(auto preset=tree.get_optional<std::string>("preset"))
                next.preset=*preset;
            if(sky_scene_disabled_ || requested_mode || mode=="drawable") {
                next.enabled=mode=="procedural" || mode=="hybrid";
            } else if(mode=="disabled" && next.enabled) {
                // Existing scripts that opt in through enabled alone request
                // the default procedural presentation.
                mode="procedural";
            }
            SkyEnvironment::validate(next);
            if(graphics && drawable!=sky_drawable_reference_) {
                try {
                    graphics->set_sky_asset_reference(drawable);
                } catch(std::exception const& error) {
                    // Bad optional art never stops the simulation or editor.
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.sky] Drawable rejected: %s\n",
                        error.what());
                    graphics->set_sky_asset_reference({});
                    drawable.clear();
                    mode="procedural";
                    next.enabled=true;
                }
            }
            sky_mode_=std::move(mode);
            sky_drawable_reference_=std::move(drawable);
            sky_environment_.configure(next);
            if(preview)preview->set_world_wind(sky_environment_.wind_frame());
            sky_visual_dirty_=true;
            sky_visual_elapsed_=0;
            northstarcpp::diagnostics::console::logf(
                "[INFO] [engine.sky] configured enabled=%u time=%.2f "
                "day_length_s=%.1f clouds=%.2f sun=%u moon=%u stars=%u\n",
                next.enabled?1u:0u,next.time_of_day,next.day_length_seconds,
                next.cloud_coverage,next.sun?1u:0u,next.moon?1u:0u,
                next.stars?1u:0u);
            return std::string("true");
        });
        // Cloud profiles are portable authoring data. Decode the script string
        // once, validate a complete replacement, then publish one new revision.
        runtime.bind("engine.render.sky","configureCloudProfile",
            [this](std::string_view json) {
                // A decoded byte can occupy six characters in a JSON escape.
                if(json.size()>6u*64u*1024u+4u)
                    throw std::invalid_argument("engine.sky.configureCloudProfile: XML exceeds 64 KiB");
                auto const args=script_args(json);
                if(args.size()!=1 || args[0].empty() || args[0].size()>64u*1024u)
                    throw std::invalid_argument(
                        "engine.sky.configureCloudProfile(xml): expected <=64 KiB XML string");
                auto profile=SkyCloudProfile::parse(args[0]);
                sky_environment_.configure_cloud_profile(std::move(profile));
                sky_visual_dirty_=true;sky_visual_elapsed_=0.;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","exportCloudProfile",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("engine.sky.exportCloudProfile()");
                auto const& profile=sky_environment_.cloud_profile();
                return profile.configured()?script_json_quote(profile.serialize()):
                    std::string("null");
            });
        runtime.bind("engine.render.sky","clearCloudProfile",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("engine.sky.clearCloudProfile()");
                sky_environment_.clear_cloud_profile();
                sky_visual_dirty_=true;sky_visual_elapsed_=0.;
                return std::string("true");
            });
        // Authored day/night curves are immutable after validation. They
        // interpolate across midnight and are independent of graphics API.
        runtime.bind("engine.render.sky","configureTimeCycle",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1 || args[0].size()>16384)
                    throw std::invalid_argument(
                        "engine.sky.configureTimeCycle(keys): expected <=16 KiB array");
                boost::property_tree::ptree tree;
                std::istringstream input(args[0]);
                boost::property_tree::read_json(input,tree);
                if(!tree.data().empty() || tree.empty() || tree.size()>64)
                    throw std::invalid_argument("Timecycle needs 1..64 keys");
                std::vector<SkyTimeCycleKey> keys;
                keys.reserve(tree.size());
                for(auto const& [array_key,node]:tree) {
                    if(!array_key.empty() || node.size()!=7)
                        throw std::invalid_argument(
                            "Timecycle key requires hour and six atmospheric values");
                    for(auto const& [name,value]:node) {
                        static constexpr std::array<char const*,7> valid{{
                            "hour","sunIntensity","moonIntensity","cloudCoverage",
                            "fogDensity","haze","starDensity"}};
                        if(!value.empty() ||
                           std::find_if(valid.begin(),valid.end(),
                               [&](char const* key){return name==key;})==valid.end())
                            throw std::invalid_argument("Unknown timecycle key field");
                    }
                    SkyTimeCycleKey key;
                    key.hour=node.get<double>("hour");
                    auto& v=key.values;
                    v.sun_intensity=node.get<double>("sunIntensity");
                    v.moon_intensity=node.get<double>("moonIntensity");
                    v.cloud_coverage=node.get<double>("cloudCoverage");
                    v.fog_density=node.get<double>("fogDensity");
                    v.haze=node.get<double>("haze");
                    v.star_density=node.get<double>("starDensity");
                    keys.push_back(key);
                }
                sky_environment_.configure_timecycle(std::move(keys));
                sky_visual_dirty_=true;
                sky_visual_elapsed_=0;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","clearTimeCycle",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("engine.sky.clearTimeCycle()");
                sky_environment_.clear_timecycle();
                sky_visual_dirty_=true;
                sky_visual_elapsed_=0;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","setTimeCycleModifier",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=2 || args[0].size()>2048)
                    throw std::invalid_argument(
                        "engine.sky.setTimeCycleModifier(values,fadeSeconds)");
                boost::property_tree::ptree tree;
                std::istringstream input(args[0]);
                boost::property_tree::read_json(input,tree);
                if(!tree.data().empty() || tree.size()!=6)
                    throw std::invalid_argument("Timecycle modifier requires six values");
                SkyTimeCycleValues values;
                values.sun_intensity=tree.get<double>("sunIntensity");
                values.moon_intensity=tree.get<double>("moonIntensity");
                values.cloud_coverage=tree.get<double>("cloudCoverage");
                values.fog_density=tree.get<double>("fogDensity");
                values.haze=tree.get<double>("haze");
                values.star_density=tree.get<double>("starDensity");
                for(auto const& [name,value]:tree) {
                    static constexpr std::array<char const*,6> valid{{
                        "sunIntensity","moonIntensity","cloudCoverage",
                        "fogDensity","haze","starDensity"}};
                    if(!value.empty() ||
                       std::find_if(valid.begin(),valid.end(),
                           [&](char const* key){return name==key;})==valid.end())
                        throw std::invalid_argument("Unknown timecycle modifier field");
                }
                sky_environment_.set_timecycle_modifier(values,script_number(args[1]));
                sky_visual_dirty_=true;
                sky_visual_elapsed_=0;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","clearTimeCycleModifier",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1)
                    throw std::invalid_argument(
                        "engine.sky.clearTimeCycleModifier(fadeSeconds)");
                sky_environment_.clear_timecycle_modifier(script_number(args[0]));
                sky_visual_dirty_=true;
                sky_visual_elapsed_=0;
                return std::string("true");
            });
        // Data-only local weather catalog imported from an external RPF9
        // source. This runs entirely through the project AssetStore/VFS.
        runtime.bind("engine.render.sky","importWeatherProfiles",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1 || !script_assets)
                    throw std::invalid_argument("engine.sky.importWeatherProfiles(vfsPath)");
                auto const& path=args[0];
                if(path.empty() || path.size()>200 || path[0]=='/' ||
                   path.find(':')!=std::string::npos ||
                   path.find('\\')!=std::string::npos ||
                   path.find("..")!=std::string::npos)
                    throw std::invalid_argument("Weather profile VFS path is unsafe");
                auto const bytes=script_assets->read(path);
                if(bytes.empty() || bytes.size()>512*1024)
                    throw std::invalid_argument("Weather profile asset size invalid");
                boost::property_tree::ptree root;
                std::istringstream input(
                    std::string(bytes.begin(),bytes.end()));
                boost::property_tree::read_json(input,root);
                if(root.get<std::string>("schema","")!=
                   "northstar.rpf9.weather-reference.v1")
                    throw std::invalid_argument("Unexpected weather catalog schema");
                auto const& items=root.get_child("profiles");
                if(items.size()<1 || items.size()>128)
                    throw std::invalid_argument("Invalid weather catalog count");
                std::vector<std::pair<std::string,SkyWeatherValues>> normalized;
                normalized.reserve(items.size());
                for(auto const& [index,item]:items) {
                    if(!index.empty())
                        throw std::invalid_argument("Weather catalog must be an array");
                    const auto original=item.get<std::string>("name");
                    if(original.empty() || original.size()>60)
                        throw std::invalid_argument("Invalid authored weather name");
                    std::string id="rpf9/";
                    for(unsigned char c:original) {
                        if(!(c>='A'&&c<='Z') && !(c>='a'&&c<='z') &&
                           !(c>='0'&&c<='9') && c!='_')
                            throw std::invalid_argument("Non-ascii authored weather name");
                        id.push_back(char(c>='A'&&c<='Z'?c-'A'+'a':c));
                    }
                    auto value=[&](char const* key) {
                        const auto v=item.get<double>(std::string("fields.")+key);
                        if(!std::isfinite(v))
                            throw std::invalid_argument("Nonfinite authored weather value");
                        return v;
                    };
                    const double min_wind=value("WindMin");
                    const double max_wind=value("WindMax");
                    if(min_wind<0. || max_wind<min_wind || max_wind>200.)
                        throw std::invalid_argument("Invalid authored wind bounds");
                    const double sunlight=std::clamp(value("Sun"),0.,1.);
                    const auto convective=
                        id.find("thunder")!=std::string::npos ||
                        id.find("hurricane")!=std::string::npos;
                    // The source doesn't define NorthStar cloud coverage.
                    // Preserve original values in the JSON; this boundary
                    // provides a documented preview mapping only.
                    SkyWeatherValues preset{
                        1.-sunlight,
                        std::clamp((min_wind+max_wind)/440.,0.,40./220.),
                        std::clamp(value("Fog"),0.,.25),0.,
                        sunlight,
                        std::clamp(value("Rain"),0.,1.),
                        std::clamp(value("Snow"),0.,1.),
                        convective?1.:0.
                    };
                    normalized.emplace_back(std::move(id),preset);
                }
                const auto count=normalized.size();
                sky_environment_.configure_weather_profiles(
                    std::move(normalized));
                sky_visual_dirty_=true;
                return std::to_string(count);
            });
        runtime.bind("engine.render.sky","setWeatherPreset",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=2)
                    throw std::invalid_argument("engine.sky.setWeatherPreset(name,fade)");
                sky_environment_.set_weather_preset(
                    args[0],script_number(args[1]));
                sky_visual_dirty_=true;sky_visual_elapsed_=0.;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","clearWeatherPreset",
            [this](std::string_view json) {
                const auto args=script_args(json);
                if(args.size()!=1)
                    throw std::invalid_argument("engine.sky.clearWeatherPreset(fade)");
                sky_environment_.clear_weather_preset(script_number(args[0]));
                sky_visual_dirty_=true;sky_visual_elapsed_=0.;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","setTimeOfDay",[this](std::string_view json) {
            const auto args=script_args(json);
            if(args.size()!=1)
                throw std::invalid_argument("engine.sky.setTimeOfDay(hours)");
            sky_environment_.set_time(script_number(args[0]));
            sky_visual_dirty_=true;sky_visual_elapsed_=0;
            return std::string("true");
        });
        runtime.bind("engine.render.sky","advance",[this](std::string_view json) {
            const auto args=script_args(json);
            if(args.size()!=1)
                throw std::invalid_argument("engine.sky.advance(seconds)");
            sky_environment_.advance(script_number(args[0]));
            if(preview) {
                for(auto const& candidate:sky_environment_.lightning_strikes()) {
                    if(!candidate.id || candidate.resolved ||
                       sky_environment_.wind_frame().seconds-candidate.time_seconds>=.46)continue;
                    // Scene physics is authoritative for ground/roofs/trees.
                    // Cast from a cloud-height point down through the actual
                    // world. No fallback hit or hard-coded ground elevation.
                    const Vector3 from{
                        float(candidate.origin.x),float(candidate.origin.y),
                        float(candidate.origin.z)};
                    const Vector3 to{
                        float(candidate.origin.x),
                        float(candidate.origin.y-15000.),
                        float(candidate.origin.z)};
                    const auto hit=preview->sweep_sphere(from,to,.05f);
                    if(hit && std::isfinite(hit->fraction) &&
                       hit->fraction>=0.f && hit->fraction<=1.f) {
                        const float t=hit->fraction;
                        sky_environment_.resolve_lightning_strike(candidate.id,{
                            double(from.x)+(double(to.x)-from.x)*t,
                            double(from.y)+(double(to.y)-from.y)*t,
                            double(from.z)+(double(to.z)-from.z)*t});
                    }
                }
                preview->set_world_wind(sky_environment_.wind_frame());
            }
            sky_visual_dirty_=true;sky_visual_elapsed_=0;
            return std::string("true");
        });
        runtime.bind("engine.render.sky","reset",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("engine.sky.reset()");
            sky_environment_.reset();
            sky_mode_="disabled";
            sky_drawable_reference_.clear();
            if(graphics)graphics->set_sky_asset_reference({});
            sky_visual_dirty_=true;sky_visual_elapsed_=0;
            return std::string("true");
        });
        runtime.bind("engine.render.sky","configureAtmosphere",[this](std::string_view json) {
            const auto args=script_args(json);
            if(args.size()!=1||args[0].size()>262144)
                throw std::invalid_argument("Sky.configureAtmosphere(features)");
            boost::property_tree::ptree tree;
            std::istringstream input(args[0]);
            boost::property_tree::read_json(input,tree);
            if(!tree.data().empty()||tree.size()>256)
                throw std::invalid_argument("Invalid atmosphere array");
            std::vector<SkyAtmosphereFeature> features;
            for(auto const& [index,node]:tree) {
                if(!index.empty())throw std::invalid_argument("Expected atmosphere array");
                SkyAtmosphereFeature f;
                const auto kind=node.get<std::string>("kind");
                if(kind=="storm_cell")f.kind=SkyAtmosphereKind::storm_cell;
                else if(kind=="weather_front")f.kind=SkyAtmosphereKind::weather_front;
                else throw std::invalid_argument("Unknown atmosphere feature kind");
                f.id=node.get<std::uint32_t>("id");
                f.x=node.get<double>("x");f.z=node.get<double>("z");
                f.velocity_x=node.get<double>("velocityX",0.);
                f.velocity_z=node.get<double>("velocityZ",0.);
                f.radius_m=node.get<double>("radiusM");
                f.radius_z_m=node.get<double>("radiusZM",f.radius_m);
                f.normal_x=node.get<double>("normalX",1.);
                f.normal_z=node.get<double>("normalZ",0.);
                f.strength=node.get<double>("strength",1.);
                f.duration_seconds=node.get<double>("durationSeconds",0.);
                f.cloud_base_m=node.get<double>("cloudBaseM",2000.);
                f.temperature_offset_c=node.get<double>("temperatureOffsetC",-5.);
                f.pressure_offset_hpa=node.get<double>("pressureOffsetHpa",-8.);
                f.humidity=node.get<double>("humidity",.95);
                f.wind_mps=node.get<double>("windMps",12.);
                f.updraft_mps=node.get<double>("updraftMps",6.);
                f.downdraft_mps=node.get<double>("downdraftMps",4.);
                f.weather=SkyWeatherDirector::preset(node.get<std::string>("preset",
                    kind=="storm_cell"?"storm":"rain"));
                features.push_back(f);
            }
            sky_environment_.configure_atmosphere(std::move(features));
            sky_visual_dirty_=true;sky_visual_elapsed_=0.;
            if(preview)preview->set_world_wind(sky_environment_.wind_frame());
            return std::string("true");
        });
        runtime.bind("engine.render.sky","atmosphereAt",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=3)throw std::invalid_argument("Sky.atmosphereAt(x,y,z)");
            const SkyWorldPoint point{script_number(args[0]),script_number(args[1]),script_number(args[2])};
            if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z))
                throw std::invalid_argument("Invalid atmosphere sample position");
            const auto s=sky_environment_.snapshot_at(point);
            return std::string("{\"airTemperatureCelsius\":")+std::to_string(s.air_temperature_celsius)+
                ",\"relativeHumidity\":"+std::to_string(s.relative_humidity)+
                ",\"pressureHpa\":"+std::to_string(s.pressure_hpa)+
                ",\"dewPointCelsius\":"+std::to_string(s.dew_point_celsius)+
                ",\"influence\":"+std::to_string(s.atmosphere_influence)+
                ",\"featureId\":"+std::to_string(s.atmosphere_feature_id)+
                ",\"rainIntensity\":"+std::to_string(s.rain_intensity)+
                ",\"snowIntensity\":"+std::to_string(s.snow_intensity)+
                ",\"cloudCoverage\":"+std::to_string(s.settings.cloud_coverage)+
                ",\"wind\":{"+wind_json_fields(s.wind)+"}}";
        });
        runtime.bind("engine.render.sky","configureWindSources",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1 || args[0].size()>65536)
                    throw std::invalid_argument("engine.sky.configureWindSources(array)");
                boost::property_tree::ptree tree;
                std::istringstream input(args[0]);
                boost::property_tree::read_json(input,tree);
                if(!tree.data().empty() || tree.size()>512)
                    throw std::invalid_argument("Wind source collection must be a bounded array");
                std::vector<SkyWindSource> sources;
                sources.reserve(tree.size());
                const double time=sky_environment_.wind_frame().seconds;
                for(auto const& [index,node]:tree) {
                    if(!index.empty())
                        throw std::invalid_argument("Wind source collection must be an array");
                    static constexpr std::array<std::string_view,10> fields{{
                        "kind","x","y","z","radiusM","speedMps",
                        "directionX","directionZ","delaySeconds","durationSeconds"}};
                    for(auto const& [name,value]:node) {
                        if(!value.empty() ||
                           std::find(fields.begin(),fields.end(),name)==fields.end())
                            throw std::invalid_argument("Unknown wind source parameter");
                    }
                    SkyWindSource source;
                    auto const kind=node.get<std::string>("kind");
                    if(kind=="gust_front")source.kind=SkyWindSourceKind::gust_front;
                    else if(kind=="radial_blast")source.kind=SkyWindSourceKind::radial_blast;
                    else if(kind=="vortex")source.kind=SkyWindSourceKind::vortex;
                    else if(kind=="downwash")source.kind=SkyWindSourceKind::downwash;
                    else if(kind=="thermal")source.kind=SkyWindSourceKind::thermal;
                    else throw std::invalid_argument("Unknown wind source type");
                    source.x=node.get<double>("x");
                    source.y=node.get<double>("y");
                    source.z=node.get<double>("z");
                    source.radius_m=node.get<double>("radiusM");
                    source.speed_mps=node.get<double>("speedMps");
                    source.direction_x=node.get<double>("directionX",1.);
                    source.direction_z=node.get<double>("directionZ",0.);
                    source.start_seconds=time+node.get<double>("delaySeconds",0.);
                    source.duration_seconds=node.get<double>("durationSeconds",0.);
                    if(!valid_wind_source(source))
                        throw std::invalid_argument("Invalid wind source values");
                    sources.push_back(source);
                }
                sky_environment_.configure_wind_sources(std::move(sources));
                if(preview)preview->set_world_wind(sky_environment_.wind_frame());
                sky_visual_dirty_=true;sky_visual_elapsed_=0.;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","clearWindSources",
            [this](std::string_view json) {
                if(!script_args(json).empty())
                    throw std::invalid_argument("engine.sky.clearWindSources()");
                sky_environment_.clear_wind_sources();
                if(preview)preview->set_world_wind(sky_environment_.wind_frame());
                sky_visual_dirty_=true;sky_visual_elapsed_=0.;
                return std::string("true");
            });
        runtime.bind("engine.render.sky","windAt",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=3)
                throw std::invalid_argument("engine.sky.windAt(x,y,z)");
            const SkyWorldPoint point{script_number(args[0]),script_number(args[1]),
                script_number(args[2])};
            if(!std::isfinite(point.x)||!std::isfinite(point.y)||!std::isfinite(point.z))
                throw std::invalid_argument("Wind sample position must be finite");
            return "{"+wind_json_fields(sky_environment_.wind_at(point))+"}";
        });
        runtime.bind("engine.render.sky","requestAmbient",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=3)
                    throw std::invalid_argument("engine.sky.requestAmbient(x,y,z)");
                SkyWorldPoint const point{
                    script_number(args[0]),script_number(args[1]),
                    script_number(args[2])};
                if(!sky_ambient_queries)
                    sky_ambient_queries=std::make_unique<SkyAmbientQueries>();
                auto const ticket=sky_ambient_queries->request(sky_environment_,point);
                if(!ticket)throw std::runtime_error(
                    "Sky ambient query queue is full (64 pending, 128 completed)");
                return std::to_string(*ticket);
            });
        runtime.bind("engine.render.sky","pollAmbient",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=1)
                    throw std::invalid_argument("engine.sky.pollAmbient(ticket)");
                auto const id=script_index(args[0]);
                if(!id || !sky_ambient_queries)return std::string("null");
                auto sample=sky_ambient_queries->take(id);
                if(!sample)return std::string("null");
                auto const& s=*sample;
                return std::string("{\"ticket\":")+std::to_string(s.ticket)+
                    ",\"sourceRevision\":"+std::to_string(s.source_revision)+
                    ",\"position\":{\"x\":"+std::to_string(s.location.x)+
                    ",\"y\":"+std::to_string(s.location.y)+
                    ",\"z\":"+std::to_string(s.location.z)+"}"+
                    ",\"daylight\":"+std::to_string(s.daylight)+
                    ",\"sunIntensity\":"+std::to_string(s.sun_intensity)+
                    ",\"moonIntensity\":"+std::to_string(s.moon_intensity)+
                    ",\"cloudCoverage\":"+std::to_string(s.cloud_coverage)+
                    ",\"fogDensity\":"+std::to_string(s.fog_density)+
                    ",\"haze\":"+std::to_string(s.haze)+
                    ",\"activeVolumes\":"+std::to_string(s.active_volumes)+
                    ",\"topPriority\":"+std::to_string(s.top_priority)+"}";
            });
        runtime.bind("engine.render.sky","setObserver",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=3)
                    throw std::invalid_argument("engine.sky.setObserver(x,y,z)");
                sky_environment_.set_observer({
                    script_number(args[0]),script_number(args[1]),
                    script_number(args[2])});
                return std::string("true");
            });
        runtime.bind("engine.render.sky","registerLightningStrike",
            [this](std::string_view json) {
                auto const args=script_args(json);
                if(args.size()!=3)
                    throw std::invalid_argument("engine.sky.registerLightningStrike(x,y,z)");
                sky_environment_.register_lightning_strike({
                    script_number(args[0]),script_number(args[1]),
                    script_number(args[2])});
                sky_visual_dirty_=true;
                return std::to_string(sky_environment_.lightning_strike().id);
            });
        runtime.bind("engine.render.sky","state",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("engine.sky.state()");
            auto const s=sky_environment_.snapshot();
            auto const& cfg=s.settings;
            auto boolean=[](bool v){return v?"true":"false";};
            auto vector=[](SkyDirection v){
                return std::string("{\"x\":")+std::to_string(v.x)+
                    ",\"y\":"+std::to_string(v.y)+
                    ",\"z\":"+std::to_string(v.z)+"}";
            };
            auto strike_json=[&](SkyLightningStrike const& strike) {
                return std::string("{\"id\":")+std::to_string(strike.id)+
                    ",\"stormCellId\":"+std::to_string(strike.storm_cell_id)+
                    ",\"position\":{\"x\":"+
                    std::to_string(strike.position.x)+
                    ",\"y\":"+std::to_string(strike.position.y)+
                    ",\"z\":"+std::to_string(strike.position.z)+"}"+
                    ",\"timeSeconds\":"+
                    std::to_string(strike.time_seconds)+
                    ",\"resolved\":"+boolean(strike.resolved)+
                    ",\"origin\":{\"x\":"+
                    std::to_string(strike.origin.x)+
                    ",\"y\":"+std::to_string(strike.origin.y)+
                    ",\"z\":"+std::to_string(strike.origin.z)+"}}";
            };
            std::string strikes="[";
            for(auto const& strike:sky_environment_.lightning_strikes()) {
                if(strikes.size()>1)strikes+=",";
                strikes+=strike_json(strike);
            }
            strikes+="]";
            auto output=std::string("{\"enabled\":")+boolean(cfg.enabled)+
                ",\"paused\":"+boolean(cfg.paused)+
                ",\"sun\":"+boolean(cfg.sun)+
                ",\"moon\":"+boolean(cfg.moon)+
                ",\"stars\":"+boolean(cfg.stars)+
                ",\"clouds\":"+boolean(cfg.clouds)+
                ",\"timeOfDay\":"+std::to_string(cfg.time_of_day)+
                ",\"dayLengthSeconds\":"+std::to_string(cfg.day_length_seconds)+
                ",\"latitudeDegrees\":"+std::to_string(cfg.latitude_degrees)+
                ",\"dayOfYear\":"+std::to_string(cfg.day_of_year)+
                ",\"moonPhase\":"+std::to_string(cfg.moon_phase)+
                ",\"cloudCoverage\":"+std::to_string(cfg.cloud_coverage)+
                ",\"cloudSpeed\":"+std::to_string(cfg.cloud_speed)+
                ",\"windHeadingDegrees\":"+std::to_string(cfg.wind_heading_degrees)+
                ",\"windGustiness\":"+std::to_string(cfg.wind_gustiness)+
                ",\"haze\":"+std::to_string(cfg.haze)+
                ",\"fogDensity\":"+std::to_string(cfg.fog_density)+
                ",\"sunIntensity\":"+std::to_string(cfg.sun_intensity)+
                ",\"moonIntensity\":"+std::to_string(cfg.moon_intensity)+
                ",\"starDensity\":"+std::to_string(cfg.star_density)+
                ",\"preset\":\""+cfg.preset+"\""+
                ",\"mode\":"+script_json_quote(sky_mode_)+
                ",\"drawable\":"+script_json_quote(sky_drawable_reference_)+
                ",\"sunDirection\":"+vector(s.sun_direction)+
                ",\"moonDirection\":"+vector(s.moon_direction)+
                ",\"sunElevationDegrees\":"+std::to_string(s.sun_elevation_degrees)+
                ",\"moonElevationDegrees\":"+std::to_string(s.moon_elevation_degrees)+
                ",\"moonIllumination\":"+std::to_string(s.moon_illumination)+
                ",\"daylight\":"+std::to_string(s.daylight)+
                ",\"cloudOffset\":"+std::to_string(s.cloud_offset)+
                ",\"cloudProfileActive\":"+boolean(s.cloud_profile_active)+
                ",\"rainIntensity\":"+std::to_string(s.rain_intensity)+
                ",\"snowIntensity\":"+std::to_string(s.snow_intensity)+
                ",\"airTemperatureCelsius\":"+std::to_string(s.air_temperature_celsius)+
                ",\"relativeHumidity\":"+std::to_string(s.relative_humidity)+
                ",\"pressureHpa\":"+std::to_string(s.pressure_hpa)+
                ",\"dewPointCelsius\":"+std::to_string(s.dew_point_celsius)+
                ",\"atmosphereInfluence\":"+std::to_string(s.atmosphere_influence)+
                ",\"atmosphereFeatureId\":"+std::to_string(s.atmosphere_feature_id)+
                ",\"worldSeconds\":"+std::to_string(sky_environment_.wind_frame().seconds)+
                ",\"lightningFlash\":"+std::to_string(s.lightning_flash)+
                ",\"lightningStrike\":"+strike_json(s.lightning_strike)+
                ",\"lightningStrikes\":"+strikes+
                ",\"listenerPosition\":{\"x\":"+
                    std::to_string(sky_environment_.observer().x)+
                    ",\"y\":"+std::to_string(sky_environment_.observer().y)+
                    ",\"z\":"+std::to_string(sky_environment_.observer().z)+"}"+
                ",\"convectiveClouds\":"+std::to_string(s.convective_clouds)+
                ",\"timeCycleKeys\":"+std::to_string(sky_environment_.timecycle().key_count())+
                ",\"timeCycleModifierActive\":"+boolean(sky_environment_.timecycle().has_modifier())+
                ",\"environmentVolumeCount\":"+std::to_string(sky_environment_.volumes().size())+
                ",\"activeEnvironmentVolumes\":"+std::to_string(s.active_volume_count)+
                ",\"environmentTopPriority\":"+std::to_string(s.top_volume_priority)+
                ",\"environmentTopWeight\":"+std::to_string(s.top_volume_weight)+
                ",\"weatherInfluence\":"+std::to_string(sky_environment_feedback_.state().weather)+
                ",\"interiorInfluence\":"+std::to_string(sky_environment_feedback_.state().interior)+
                ",\"underwaterInfluence\":"+std::to_string(sky_environment_feedback_.state().underwater)+
                ",\"isUnderwater\":"+boolean(sky_environment_feedback_.state().underwater_active)+
                ",\"revision\":"+std::to_string(s.revision)+"}";
            return output;
        });
}
} // namespace northstarcpp::window_app_internal
