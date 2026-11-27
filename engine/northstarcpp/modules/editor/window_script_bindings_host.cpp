#include "window_app_internal.hpp"
#include "window_script_bindings.hpp"
#include "window_script_domain_contracts.hpp"
#include <northstarcpp/collision_authoring.hpp>
#include <northstarcpp/render_shader_reload_api.h>
#include <northstarcpp/engine_api_script_bridge.hpp>
#include <cctype>
#include <cstdlib>

namespace northstarcpp::window_app_internal {

void App::configure_script_bindings(ScriptRuntime& runtime) {
    // Route real V8/ScriptRuntime calls through the public Engine API registry.
    // Player scope publishes discovery only: editor-only interfaces are never
    // bound into untrusted project scripts or surfaced through reflection.
    if(!runtime_engine_api_registry)
        runtime_engine_api_registry=std::make_shared<api::EngineApiRegistry>();
    runtime_engine_api_lease=runtime_engine_api_registry->
        publishOwned<api::RuntimeApiDiscoveryTag>(
            {"engine.registry","northstar.runtime",1,0,api::ApiContext::runtime},
            std::make_shared<api::RuntimeApiDiscoveryTag>());
    if(!runtime_engine_api_lease)
        throw std::runtime_error("Could not register engine.registry discovery");
    api::ScriptBridgeScope bridge_scope;
    auto const* trace=std::getenv("NORTHSTARCPP_SCRIPT_API_TRACE");
    bridge_scope.trace_success=trace && std::string_view(trace)=="1";
    bridge_scope.diagnostics=[this](api::ScriptBridgeEvent const& event) {
        if(!script_logger)return;
        // No argument values, response contents, file paths or exceptions.
        auto const level=event.outcome=="ERROR"?LogLevel::warn:
            event.outcome=="SLOW"?LogLevel::info:LogLevel::debug;
        script_logger->write(level,"engine.script.bridge",
            "namespace="+event.capability+
            " method="+event.method+
            " status="+event.outcome+
            " elapsed_us="+std::to_string(event.elapsed_us)+
            " args_bytes="+std::to_string(event.args_bytes)+
            " result_bytes="+std::to_string(event.result_bytes)+
            " result_kind="+event.result_kind+
            " result_count="+std::to_string(event.result_count));
    };
    api::bind_engine_api_registry(
        runtime,runtime_engine_api_registry,std::move(bridge_scope));
    if(script_logger)
        script_logger->info("engine.script.bridge",
            "phase=bindings.register status=PASS scope=runtime "+
            std::string("editor_granted=false discovery=engine.registry"));
    // Public, read-only World Origin epoch. Never expose provider pointers or
    // allow scripts to publish/rebase coordinates outside the fixed tick.
    runtime.bind("engine.world","originSnapshot",
        [this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("engine.world.originSnapshot()");
            auto const* world=scene_streaming.world();
            if(!world)return std::string("null");
            auto const frame=world->origin_snapshot();
            if(!math::finite(frame.position))
                throw std::runtime_error("Invalid world-origin authority");
            std::ostringstream number;
            number.imbue(std::locale::classic());
            number<<std::setprecision(17);
            number<<"{\"position\":{\"x\":"<<frame.position.x
                <<",\"y\":"<<frame.position.y
                <<",\"z\":"<<frame.position.z
                <<"},\"revision\":"
                <<script_json_quote(std::to_string(frame.revision))<<"}";
            return number.str();
        });
    ScriptDomainBindings domains;
        auto const script_owner=++script_context_epoch;
        auto lease=std::make_shared<ScriptBindingLease>();
        script_binding_leases.emplace(script_owner,lease);
        domains.set_lifetime(lease);
        configure_vehicle_bindings(runtime);
        for (auto const& entry : std::array<std::pair<char const*,LogLevel>,4>{{
                {"debug",LogLevel::debug},{"info",LogLevel::info},
                {"warn",LogLevel::warn},{"error",LogLevel::error}}}) {
            runtime.bind("engine.logger",entry.first,
                [this,level=entry.second](std::string_view json) {
                    auto args=script_args(json);
                    if (args.size()!=1 || args[0].size()>8192)
                        throw std::invalid_argument("engine.logger expects one message <= 8192 bytes");
                    if (script_logger) script_logger->write(level,"project.script",args[0]);
                    // Script start failures must be observable even when the
                    // structured log sink writes to a separate file.
                    if (level==LogLevel::warn || level==LogLevel::error)
                        northstarcpp::diagnostics::console::logf("[project.script][%s] %s\n",
                            level==LogLevel::error?"error":"warn",args[0].c_str());
                    else if (script_logging_allowed)
                        northstarcpp::diagnostics::console::logf("[project.script] %s\n",args[0].c_str());
                    return std::string("null");
                });
        }
    configure_render_script_bindings(runtime);
        // App exposes only the current project store capability to this
        // stateless ScriptRuntime registrar; save-as changes remain observable.
        bind_project_save_api(runtime, ScriptSaveBindingsContext{
            [this] { return project_save_store(config,file_path); }
        });
        runtime.bind("engine.math.noise","sample2",
            [this](std::string_view json) {
                auto args=script_args(json);
                if (args.size()!=2) throw std::invalid_argument("sample2 expects x,y");
                if (!script_noise) script_noise=std::make_unique<PerlinNoise>();
                return std::to_string(script_noise->sample2(
                    script_number(args[0]),script_number(args[1])));
            });
        collect_scene_runtime_script_bindings(domains.scene,
            SceneDomainCapabilities{
                &preview,&script_ecs,&script_assets,&graphics,&fps_camera,
                &fps_pose,&script_entity_indices,&script_handle_ids,
                &script_spawn_handles,&script_spawn_owners,&next_script_spawn_id,
                &script_object_colors,&script_model_animations,
                 &script_model_animation_rates,
                &script_model_visual_modes,&script_model_bone_attachments,
                script_owner,&script_scene_generation,script_scene_generation,
                [this](std::uint64_t id,std::uint64_t owner) {
                    destroy_script_spawn(id,owner);
                },
                [this] {return scene_streaming.world()!=nullptr;},
                [this](std::string const& name,bool visible) {
                    if(auto* world=scene_streaming.world())
                        world->set_layer_visible(name,visible);
                    else
                        throw std::out_of_range("Script world is unavailable");
                }
            });
        #include "window_script_appearance_bindings.inc"
        runtime.bind("engine.scene.animation","setLookDirection",
            [this,script_owner,generation=script_scene_generation](std::string_view json) {
                auto const args=script_args(json);
                if((args.size()!=1 && args.size()!=5) || !preview ||
                   generation!=script_scene_generation)
                    throw std::invalid_argument("scene.setLookDirection(index[,x,y,z,weight])");
                auto const index=runtime_script_contracts::script_index(args[0]);
                auto const& objects=preview->scene().objects;
                if(index>=objects.size() ||
                   (index>=preview->authored_object_count() && !preview->runtime_alive(index)))
                    throw std::out_of_range("Invalid look direction actor");
                auto const& actor=objects[index];
                if(index>=preview->authored_object_count()) {
                    auto const owner=script_spawn_owners.find(actor.node.id);
                    if(owner==script_spawn_owners.end() || owner->second!=script_owner)
                        throw std::invalid_argument("Look direction requires a script-owned runtime actor");
                }
                auto const& asset=actor.node.asset;
                if(!actor.node.id || asset.size()<4 || asset.compare(asset.size()-4,4,".ydd")!=0)
                    throw std::invalid_argument("Look direction requires a scene YDD");
                if(args.size()==1) {
                    script_model_look_directions.erase(actor.node.id);
                    return std::string("true");
                }
                double const x=script_number(args[1]),y=script_number(args[2]),
                    z=script_number(args[3]),weight=script_number(args[4]);
                const double length=std::hypot(x,y,z);
                if(!std::isfinite(length) || length<.000001 || !std::isfinite(weight) ||
                   weight<0. || weight>1.)
                    throw std::invalid_argument("Invalid look direction or weight");
                std::ostringstream payload;
                payload.imbue(std::locale::classic());
                payload << x/length << ' ' << y/length << ' ' << z/length << ' ' << weight;
                script_model_look_directions.insert_or_assign(actor.node.id,payload.str());
                return std::string("true");
            });
        runtime.bind("engine.scene.prefabs","read",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()!=1 || !script_assets)
                throw std::invalid_argument("prefab.read(path)");
            auto const& path=args[0];
            if (path.size()>256 || path.size()<17 || path.front()=='/' ||
                path.compare(0,8,"prefabs/")!=0 ||
                path.substr(path.size()-8)!=".nprefab" ||
                path.find("..")!=std::string::npos ||
                path.find('\\')!=std::string::npos ||
                path.find(':')!=std::string::npos ||
                path.find("//")!=std::string::npos)
                throw std::invalid_argument("Prefab path must be under prefabs/*.nprefab");
            if (script_assets->size(path)>1024*1024u)
                throw std::length_error("Runtime prefab exceeds 1 MiB");
            auto const bytes=script_assets->read(path);
            Scene const prefab=parse_scene_data(
                std::string(bytes.begin(),bytes.end()));
            validate_scene(prefab);
            if (prefab.version!=3 || prefab.objects.empty() ||
                prefab.objects.size()>128 || !prefab.volumes.empty() ||
                !prefab.portals.empty() || !prefab.opaque_records.empty())
                throw std::invalid_argument(
                    "Runtime prefab requires 1..128 Scene V3 entities without external records");
            // An animation is authored as a generic prefab component,
            // independent of Pawn/Player and any equipped weapon.
            std::unordered_map<std::uint64_t,std::string> default_clips;
            for(auto const& component:prefab.components) {
                if((component.type!="northstar.animation.default" &&
                   component.type!="engine.model.animation") ||
                   component.version!=1 || component.payload.empty() ||
                   component.payload.size()>512)
                    throw std::invalid_argument(
                        "Runtime prefab supports only animation.default component v1");
                auto const& ref=component.payload;
                auto const sep=ref.rfind('@');
                if(sep==std::string::npos || sep<4 ||
                   sep+1>=ref.size() || ref.substr(sep-4,4)!=".ycd" ||
                   ref.find("..")!=std::string::npos ||
                   ref.find('\\')!=std::string::npos ||
                   ref.find(':')!=std::string::npos ||
                   ref.find('\0')!=std::string::npos ||
                   (!default_clips.emplace(component.entity_id,ref).second &&
                   default_clips.at(component.entity_id)!=ref))
                    throw std::invalid_argument("Invalid prefab animation reference");
                auto const owner=std::find_if(prefab.objects.begin(),
                    prefab.objects.end(),[&](auto const& object){
                        return object.node.id==component.entity_id;
                    });
                if(owner==prefab.objects.end() ||
                   (owner->node.asset.find(".ydd")==std::string::npos &&
                    owner->node.asset.find(".ydr")==std::string::npos))
                    throw std::invalid_argument(
                        "Prefab animation requires an authored YDD/YDR entity");
            }
            std::uint64_t root_id=0;
            std::string result="{\"objects\":[";
            for (std::size_t i=0;i<prefab.objects.size();++i) {
                auto const& obj=prefab.objects[i];
                if (scene_pawn::is_pawn(prefab,obj) || !obj.node.script.empty() ||
                    !obj.node.cell.empty() || !obj.node.room.empty() ||
                    !obj.node.visible ||
                    obj.node.rotation.x!=0.f || obj.node.rotation.y!=0.f ||
                    obj.node.rotation.z!=0.f ||
                    !obj.node.scale.valid() ||
                    obj.node.scale.x<=0.f || obj.node.scale.y<=0.f ||
                    obj.node.scale.z<=0.f || obj.node.scale.x>100.f ||
                    obj.node.scale.y>100.f ||
                    obj.node.scale.z>100.f)
                    throw std::invalid_argument(
                        "Runtime prefab requires an unrotated transform and no scene cell");
                if (!obj.node.parent) {
                    if (root_id)
                        throw std::invalid_argument("Runtime prefab has multiple roots");
                    root_id=obj.node.id;
                }
                if (i) result+=',';
                result+="{\"id\":"+script_json_quote(std::to_string(obj.node.id))+
                    ",\"parent\":"+script_json_quote(std::to_string(obj.node.parent))+
                    ",\"name\":"+script_json_quote(obj.name)+
                    ",\"position\":{\"x\":"+std::to_string(obj.position.x)+
                    ",\"y\":"+std::to_string(obj.position.y)+
                    ",\"z\":"+std::to_string(obj.position.z)+"}"+
                    ",\"size\":"+std::to_string(obj.size)+
                    ",\"mass\":"+std::to_string(obj.mass)+
                    ",\"color\":"+std::to_string(obj.color)+
                    ",\"asset\":"+script_json_quote(obj.node.asset)+
                    ",\"layer\":"+script_json_quote(obj.node.layer)+
                    ",\"scale\":{\"x\":"+std::to_string(obj.node.scale.x)+
                    ",\"y\":"+std::to_string(obj.node.scale.y)+
                    ",\"z\":"+std::to_string(obj.node.scale.z)+"}"+
                    ",\"collision\":"+(obj.node.collision?"true":"false")+"}";
            }
            if (!root_id)
                throw std::invalid_argument("Runtime prefab must have one root");
            result+="],\"animations\":[";
            bool first_animation=true;
            for(auto const& obj:prefab.objects) {
                auto it=default_clips.find(obj.node.id);
                if(it==default_clips.end())continue;
                if(!first_animation)result+=',';
                first_animation=false;
                result+="{\"entity\":"+script_json_quote(std::to_string(obj.node.id))+
                    ",\"clip\":"+script_json_quote(it->second)+"}";
            }
            return result+"]}";
        });
        collect_scene_count_script_binding(domains.scene, SceneCountStateView{
            [this] { return preview ? preview->scene().objects.size() : std::size_t{0}; }
        });
        configure_effects_physics_script_bindings(runtime);
        collect_input_script_bindings(domains.input, InputBindingStateView{
            &script_input_actions_,[this]{save_project_input_actions();},
            &script_paused,&fps_menu_visible,
            script_keys.data(), script_keys.size(),
            script_mouse_buttons.data(), script_mouse_buttons.size(),
            &script_mouse_dx, &script_mouse_dy, &script_wheel_vertical,
            script_gamepads.data(), script_gamepads.size()
        });
        collect_camera_available_script_binding(domains.camera, CameraAvailableStateView{
            [this] { return fps_camera!=nullptr; }
        });
        collect_camera_runtime_script_bindings(domains.camera,
            CameraDomainCapabilities{&fps_camera,&script_assets,
                &scripted_first_person,&script_yaw,&script_pitch});
        runtime.bind("engine.character.visual","load",[this](std::string_view json) {
            if(!script_assets || !scripted_game)
                throw std::runtime_error("character.load requires an active scripted project");
            auto spec=parse_script_character(json);
            script_character=std::move(spec);
            script_character_pose.reset();
            script_character_renderable=false;
            script_character_dirty=true;
            return std::string("null");
        });
        runtime.bind("engine.character.visual","pose",[this](std::string_view json) {
            auto const args=script_args(json);
            if((args.size()!=3 && args.size()!=4) || !script_character || !preview)
                throw std::invalid_argument("character.pose(sceneIndex,heading,animation,arms?)");
            if(args.size()==4 && args[3]!="true" && args[3]!="false")
                throw std::invalid_argument("character.pose arms must be boolean");
            auto const index=script_index(args[0]);
            if(index>=preview->scene().objects.size())
                throw std::out_of_range("Character scene index is invalid");
            auto const yaw=script_number(args[1]);
            if(std::abs(yaw)>1000000)
                throw std::invalid_argument("Character heading out of range");
            auto const& name=args[2];
            auto const& clips=script_character->animations;
            if(std::none_of(clips.begin(),clips.end(),
               [&](auto const& clip){return clip.name==name;}))
                throw std::invalid_argument("Character animation is not defined by project");
            script_character_pose=CharacterPoseRequest{index,static_cast<float>(yaw),name,
                args.size()==4 && args[3]=="true"};
            return std::string("null");
        });
        runtime.bind("engine.character.visual","hide",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("character.hide()");
            script_character_pose.reset();
            return std::string("null");
        });
        runtime.bind("engine.character.visual","clear",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("character.clear()");
            script_character.reset();
            script_character_pose.reset();
            script_character_renderable=false;
            script_character_dirty=true;
            return std::string("null");
        });
        collect_player_runtime_script_bindings(domains.player,
            PlayerDomainCapabilities{&preview,&fps_camera,&scripted_game,
                &fps_camera_settings,&script_eye_height,&script_move_x,
                &script_move_z,&player_action_tracker_,
                &script_scene_generation,script_scene_generation});
        runtime.bind("engine.ai.navigation","moveTo",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=4 || !preview || !preview->supports_ai_motor() ||
               !scripted_game || args[0].empty() ||
               !std::all_of(args[0].begin(),args[0].end(),
                 [](unsigned char c){return c>='0' && c<='9';}))
                throw std::invalid_argument("ai.moveTo(pawnId,x,y,z) requires Jolt AI motor");
            const Vector3 desired{
                static_cast<float>(script_number(args[1])),
                static_cast<float>(script_number(args[2])),
                static_cast<float>(script_number(args[3]))};
            if(!std::isfinite(desired.x) || !std::isfinite(desired.y) ||
               !std::isfinite(desired.z))
                throw std::invalid_argument("AI destination must be finite");
            const auto pawn=std::stoull(args[0]);
            if(pawn==preview->controlled_entity() ||
               !gameplay::valid_controller_pawn(preview->scene(),pawn))
                throw std::invalid_argument("AI target must be an unpossessed Pawn");
            if(script_ai_controllers.size()>=256 &&
               !script_ai_controllers.count(pawn))
                throw std::length_error("Too many active AI controllers");
            auto it=script_ai_controllers.find(pawn);
            if(it==script_ai_controllers.end())
                it=script_ai_controllers.emplace(pawn,make_ai_controller(pawn)).first;
            auto& npc=it->second;
            npc.follow.reset();
            if(npc.controller.move_to(desired))npc.reset_route();
            return std::string("true");
        });
        runtime.bind("engine.ai.navigation","setGroup",[this](std::string_view json) {
            auto const args=script_args(json);
            if(!preview || !preview->supports_ai_motor() || !scripted_game ||
               args.size()<3 || args.size()>3+navigation::max_formation_followers)
                throw std::invalid_argument("setGroup requires a leader and up to eight followers");
            const auto id=[](std::string const& text)->std::uint64_t {
                if(text.empty() || text.front()=='0' ||
                   text.find_first_not_of("0123456789")!=std::string::npos)
                    throw std::invalid_argument("Invalid group Pawn ID");
                return std::stoull(text);
            };
            const auto leader=id(args[0]);
            navigation::Formation shape;
            if(args[1]=="column")shape=navigation::Formation::Column;
            else if(args[1]=="pairs")shape=navigation::Formation::Pairs;
            else if(args[1]=="wedge")shape=navigation::Formation::Wedge;
            else throw std::invalid_argument("Unknown NPC formation");
            const auto spacing=static_cast<float>(script_number(args[2]));
            if(!std::isfinite(spacing) || spacing<1.f || spacing>8.f)
                throw std::invalid_argument("Formation spacing must be 1..8 metres");
            auto const& scene=preview->scene();
            const auto leader_index=gameplay::entity_index(scene,leader);
            if(args.size()>3 && (!leader_index || !gameplay::valid_controller_pawn(scene,leader)))
                throw std::invalid_argument("Group leader must be a live Pawn");

            std::vector<std::uint64_t> members;
            for(std::size_t i=3;i<args.size();++i) {
                const auto pawn=id(args[i]);
                if(pawn==leader || pawn==preview->controlled_entity() ||
                   std::find(members.begin(),members.end(),pawn)!=members.end() ||
                   !gameplay::valid_controller_pawn(scene,pawn))
                    throw std::invalid_argument("Group followers must be distinct NPC Pawns");
                members.push_back(pawn);
            }
            auto member=[&](std::uint64_t pawn) {
                return std::find(members.begin(),members.end(),pawn)!=members.end();
            };
            for(auto const& [pawn,npc]:script_ai_controllers) {
                if(members.empty() || !npc.follow || npc.follow->leader==leader)continue;
                if(pawn==leader || member(pawn) || member(npc.follow->leader))
                    throw std::invalid_argument("Pawn already belongs to another group");
            }
            // Prepare every controller before publishing a replacement roster.
            decltype(script_ai_controllers) added;
            for(auto pawn:members)
                if(!script_ai_controllers.count(pawn))added.emplace(pawn,make_ai_controller(pawn));
            if(script_ai_controllers.size()+added.size()>256)
                throw std::length_error("Too many active AI controllers");
            script_ai_controllers.reserve(script_ai_controllers.size()+added.size());
            script_ai_controllers.merge(added);
            for(auto& [pawn,npc]:script_ai_controllers) {
                if(npc.follow && npc.follow->leader==leader && !member(pawn)) {
                    npc.follow.reset();
                    npc.controller.stop();
                    npc.reset_route();
                }
            }
            for(std::size_t i=0;i<members.size();++i) {
                auto& npc=script_ai_controllers.at(members[i]);
                if(npc.follow && npc.follow->leader==leader && npc.follow->index==i &&
                   npc.follow->shape==shape && npc.follow->spacing==spacing)continue;
                npc.follow=navigation::FormationSlot{leader,*leader_index,shape,i,spacing};
                npc.controller.stop();
                npc.reset_route();
            }
            return std::string("true");
        });
        runtime.bind("engine.ai.navigation","stop",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1 || !preview || args[0].empty() ||
               !std::all_of(args[0].begin(),args[0].end(),
                 [](unsigned char c){return c>='0' && c<='9';}))
                throw std::invalid_argument("ai.stop(pawnId)");
            auto const pawn=std::stoull(args[0]);
            auto it=script_ai_controllers.find(pawn);
            if(it==script_ai_controllers.end())return std::string("false");
            if(it->second.motor_active)preview->clear_ai_move_intent(pawn);
            it->second.follow.reset();
            it->second.reset_route();
            it->second.controller.stop();
            it->second.motor_active=false;
            return std::string("true");
        });
        runtime.bind("engine.ai.navigation","isMoving",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1 || args[0].empty() ||
               !std::all_of(args[0].begin(),args[0].end(),
                 [](unsigned char c){return c>='0' && c<='9';}))
                throw std::invalid_argument("ai.isMoving(pawnId)");
            auto const pawn=std::stoull(args[0]);
            auto const it=script_ai_controllers.find(pawn);
            return it!=script_ai_controllers.end() &&
                   it->second.controller.has_goal()?
                   std::string("true"):std::string("false");
        });
        runtime.bind("engine.physics.queries","raycast",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=7 || !preview)
                throw std::invalid_argument("physics.raycast(x,y,z,toX,toY,toZ,ignore)");
            const auto point=[&](std::size_t offset) {
                const auto coordinate=[&](std::size_t i) {
                    const auto value=script_number(args[i]);
                    if(std::abs(value)>1000000.)
                        throw std::out_of_range("Raycast coordinate outside world bounds");
                    return static_cast<float>(value);
                };
                return Vector3{coordinate(offset),coordinate(offset+1),coordinate(offset+2)};
            };
            const auto from=point(0),to=point(3);
            if(from.x==to.x && from.y==to.y && from.z==to.z)
                return std::string("null");
            const auto ignore=args[6]=="-1"?std::size_t(-1):script_index(args[6]);
            constexpr auto pawn_channel=static_cast<std::uint32_t>(
                collision_authoring::ObjectType::Pawn);
            auto const hit=preview->supports_collision_response_matrix()
                ? preview->raycast_channel(from,to,pawn_channel,false,ignore)
                : preview->sweep_sphere(from,to,.01f,ignore);
            if(!hit)return std::string("null");
            const auto index=hit->object_index==UINT32_MAX? -1LL:
                static_cast<long long>(hit->object_index);
            return std::string("{\"index\":")+std::to_string(index)+
                ",\"fraction\":"+std::to_string(hit->fraction)+
                ",\"materialId\":"+std::to_string(hit->material_id)+
                ",\"triangleIndex\":"+std::to_string(hit->triangle_index)+"}";
        });
        runtime.bind("engine.physics.queries","sweepSphere",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()!=8 || !preview)
                throw std::invalid_argument("physics.sweepSphere(x,y,z,toX,toY,toZ,radius,ignore)");
            Vector3 begin{static_cast<float>(script_number(args[0])),
                          static_cast<float>(script_number(args[1])),
                          static_cast<float>(script_number(args[2]))};
            Vector3 end{static_cast<float>(script_number(args[3])),
                        static_cast<float>(script_number(args[4])),
                        static_cast<float>(script_number(args[5]))};
            auto radius=script_number(args[6]);
            if (radius<=0 || radius>100) throw std::invalid_argument("Invalid sweep radius");
            auto const ignore=args[7]=="-1"
                ? static_cast<std::size_t>(-1) : script_index(args[7]);
            auto hit=preview->sweep_sphere(begin,end,static_cast<float>(radius),
                                           ignore);
            if (!hit || hit->object_index==UINT32_MAX) return std::string("null");
            return std::string("{\"index\":")+std::to_string(hit->object_index)+
                ",\"fraction\":"+std::to_string(hit->fraction)+
                ",\"materialId\":"+std::to_string(hit->material_id)+
                ",\"triangleIndex\":"+std::to_string(hit->triangle_index)+
                ",\"normal\":{\"x\":"+std::to_string(hit->normal.x)+
                ",\"y\":"+std::to_string(hit->normal.y)+
                ",\"z\":"+std::to_string(hit->normal.z)+"}}";
        });
        runtime.bind("engine.ui.viewport","setTitle",[this](std::string_view json) {
            auto args=script_args(json);
            if(args.size()!=1 || args[0].size()>240)
                throw std::invalid_argument("ui.setTitle(text)");
            auto title=to_wide(args[0]);
            script_window_title=title;
            if(window) SetWindowTextW(window,title.c_str());
            return std::string("null");
        });
        runtime.bind("engine.ui.viewport","viewportSize",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("ui.viewportSize() takes no arguments");
            RECT area{};
            if(window)GetClientRect(window,&area);
            auto const width=std::max<LONG>(0,area.right-area.left);
            auto const height=std::max<LONG>(0,area.bottom-area.top);
            return std::string("{\"width\":")+std::to_string(width)+
                ",\"height\":"+std::to_string(height)+"}";
        });
        runtime.bind("engine.ui.documents","hotReloadEnabled",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("ui.hotReloadEnabled() takes no arguments");
            return config.packaged_game || !config.archive_path.empty()?"false":"true";
        });
        runtime.bind("engine.assets.animations","readManifest",[this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1 || !script_assets)
                throw std::invalid_argument("animations.readManifest(path)");
            auto const& path=args.front();
            const bool character=path.rfind("characters/",0)==0 &&
                (path.find("/animations/")!=std::string::npos ||
                 (path.find("/character.xml")!=std::string::npos &&
                  path.find("/character.xml")==path.size()-14));
            const bool common=path.rfind("animations/",0)==0;
            if(path.size()<16 || path.size()>240 ||
               path.compare(path.size()-4,4,".xml")!=0 ||
               (!character && !common) ||
               path.find("..")!=std::string::npos ||
               path.find('\\')!=std::string::npos ||
               path.find(':')!=std::string::npos ||
               path.find("//")!=std::string::npos)
                throw std::invalid_argument("Invalid animation manifest VFS path");
            for(auto const& part:fs::u8path(path))
                if(part.empty() || part=="." || part=="..")
                    throw std::invalid_argument("Invalid animation manifest segment");
            auto const size=script_assets->size(path);
            if(size==0 || size>262144)
                throw std::length_error("Animation manifest size must be 1..262144");
            auto const bytes=script_assets->read(path);
            if(bytes.size()!=size)
                throw std::runtime_error("Animation manifest truncated");
            return script_json_quote(std::string_view(
                reinterpret_cast<char const*>(bytes.data()),bytes.size()));
        });
        runtime.bind("engine.ui.documents","readAsset",[this](std::string_view json) {
            auto args=script_args(json);
            if(args.size()!=1 || !script_assets)
                throw std::invalid_argument("ui.readAsset(relativeNuiPath)");
            auto const& path=args.front();
            if(path.size()<7 || path.size()>240 ||
               path.compare(0,3,"ui/")!=0 ||
               path.compare(path.size()-4,4,".nui")!=0 ||
               path.find("..")!=std::string::npos ||
               path.find('\\')!=std::string::npos ||
               path.find(':')!=std::string::npos ||
               path.find("//")!=std::string::npos)
                throw std::invalid_argument("UI assets must use safe ui/*.nui VFS paths");
            for(auto const& part:fs::u8path(path))
                if(part.empty() || part=="." || part=="..")
                    throw std::invalid_argument("Invalid UI asset path");
            auto const size=script_assets->size(path);
            if(size==0 || size>262144)
                throw std::length_error("UI asset size must be 1..262144 bytes");
            auto bytes=script_assets->read(path);
            if(bytes.size()!=size)
                throw std::runtime_error("UI asset was truncated");
            // Reuse the same JSON escaping helper as other host API returns.
            try {
                auto compiled=nui_xml::compile(std::string_view(
                    reinterpret_cast<char const*>(bytes.data()),bytes.size()));
                return script_json_quote(compiled);
            } catch(std::exception const& error) {
                throw std::invalid_argument(
                    "Malformed UI XML asset '"+path+"': "+error.what());
            }
        });
        // Raw HTML/CSS are source assets, not compiled NUI XML documents.
        // Only read trusted VFS paths; never navigate Chromium to file:// or
        // arbitrary remote URLs from game scripts.
        runtime.bind("engine.ui.documents","readTextAsset",
            [this](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1 || !script_assets)
                throw std::invalid_argument("ui.readTextAsset(uiRelativePath)");
            auto const& path=args.front();
            bool const html=path.size()>=5 &&
                (path.compare(path.size()-5,5,".html")==0 ||
                 path.compare(path.size()-4,4,".htm")==0);
            bool const css=path.size()>=4 &&
                path.compare(path.size()-4,4,".css")==0;
            if(path.size()<7 || path.size()>240 ||
               path.compare(0,3,"ui/")!=0 || (!html&&!css) ||
               path.find("..")!=std::string::npos ||
               path.find('\\')!=std::string::npos ||
               path.find(':')!=std::string::npos ||
               path.find("//")!=std::string::npos)
                throw std::invalid_argument("HTML/CSS must use safe ui/* VFS paths");
            for(auto const& segment:fs::u8path(path))
                if(segment.empty()||segment=="."||segment=="..")
                    throw std::invalid_argument("Invalid HTML/CSS path segment");
            auto const size=script_assets->size(path);
            if(size==0 || size>(css?131072u:65536u))
                throw std::length_error("HTML/CSS asset exceeds runtime size limit");
            auto bytes=script_assets->read(path);
            if(bytes.size()!=size)
                throw std::runtime_error("HTML/CSS VFS file truncated");
            return script_json_quote(std::string_view(
                reinterpret_cast<char const*>(bytes.data()),bytes.size()));
        });
        runtime.bind("engine.ui.documents","apply",[this](std::string_view json) {
            // Script presents a complete, generic UI document.
            // Rendering is deferred until the GPU viewport is ready.
            auto next=parse_script_ui_document(json);
            if(next.target=="world") {
                auto const id=next.entity_id;
                if(next.nodes.empty())script_world_ui_documents_.erase(id);
                else script_world_ui_documents_[id]=next;
            }else script_ui_document_=next;
            if(graphics)graphics->set_ui_document(std::move(next));
            return std::string("null");
        });
        runtime.bind("engine.session.lifecycle","quit",[this](std::string_view json) {
            if(!script_args(json).empty()) throw std::invalid_argument("session.quit()");
            if(window) PostMessageW(window,WM_CLOSE,0,0);
            return std::string("null");
        });
        runtime.bind("engine.session.lifecycle","pause",[this](std::string_view json) {
            auto args=script_args(json);
            if(args.size()!=1 || (args[0]!="true" && args[0]!="false"))
                throw std::invalid_argument("session.pause(boolean)");
            script_paused=args[0]=="true";
            if(script_paused) release_fps_cursor();
            else restore_gameplay_input_focus();
            return std::string("null");
        });
        runtime.bind("engine.session.scenes","scene",[this](std::string_view json) {
            if(!script_args(json).empty())
                throw std::invalid_argument("session.scene()");
            auto path=config.archive_path.empty()
                ? fs::relative(file_path,script_project_root(file_path))
                : file_path;
            return script_json_quote(path.generic_u8string());
        });
        runtime.bind("engine.session.scenes","loadScene",[this](std::string_view json) {
            auto args=script_args(json);
            if(args.size()!=1 || args[0].empty() || args[0].size()>240 ||
               editor || !scripted_game || !window ||
               !requested_project_scene_.empty())
                throw std::invalid_argument("session.loadScene(projectRelativeNscn)");
            auto next=fs::u8path(args[0]);
            if(next.is_absolute() || next.has_root_name() ||
               next.extension()!=L".nscn")
                throw std::invalid_argument("Scene must be a relative .nscn path");
            for(auto const& part:next)
                if(part=="." || part==".." || part.empty())
                    throw std::invalid_argument("Scene traversal is prohibited");
            requested_project_scene_=std::move(next);
            if(!PostMessageW(window,WM_APP+28,0,0)) {
                requested_project_scene_.clear();
                throw std::runtime_error("Cannot queue scene transition");
            }
            return std::string("true");
        });
        runtime.bind("engine.session.lifecycle","restart",[this](std::string_view json) {
            if(!script_args(json).empty()) throw std::invalid_argument("session.restart()");
            if(window) PostMessageW(window,WM_APP+27,0,0);
            return std::string("null");
        });
        collect_audio_runtime_script_bindings(domains.audio,
            AudioDomainCapabilities{&script_assets,&fps_assets,
                &script_nac_cache,&script_audio_cache,&script_voice_audio,
                &audio,&script_scene_generation,script_scene_generation});
        // Optional voice controls; the audio provider remains authoritative.
        collect_audio_voices_script_binding(domains.audio, AudioVoicesStateView{
            &script_voice_audio
        });
        runtime.bind("engine.animation.clips","play",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()<2 || args.size()>4 || !preview ||
                !script_assets || !script_animations)
                throw std::invalid_argument(
                    "animation.play(entityId,virtualPath,loop=false,speed=1)");
            auto const id=static_cast<std::uint64_t>(script_index(args[0]));
            auto const& path=args[1];
            if (path.rfind("animations/",0)!=0 || path.size()<=16 ||
                path.compare(path.size()-10,10,".anim.json")!=0 ||
                path.find('\\')!=std::string::npos ||
                path.size()>256)
                throw std::invalid_argument("Animation must be animations/*.anim.json");
            auto rel=fs::u8path(path);
            for (auto const& part:rel)
                if (part.empty() || part=="." || part==".." || part.is_absolute())
                    throw std::invalid_argument("Animation path traversal is forbidden");
            if (!script_source_root.empty()) {
                // Source-project files must not redirect through intermediate
                // directory links, including after hot reload.
                auto cursor=script_source_root;
                for (auto const& part:rel) {
                    cursor/=part;
                    if (fs::is_symlink(cursor))
                        throw std::invalid_argument("Redirected animation asset");
                }
                if (!fs::is_regular_file(cursor))
                    throw std::invalid_argument("Missing animation asset");
            }
            bool loop=false;
            if (args.size()>=3) {
                if (args[2]!="true" && args[2]!="false")
                    throw std::invalid_argument("Animation loop must be boolean");
                loop=args[2]=="true";
            }
            float speed=1.f;
            if (args.size()>=4) speed=static_cast<float>(script_number(args[3]));
            auto clip=load_scene_animation_clip(*script_assets,path);
            script_animations->play(preview->scene(),id,std::move(clip),loop,speed);
            return std::string("null");
        });
        runtime.bind("engine.animation.clips","stop",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()!=1 || !script_animations)
                throw std::invalid_argument("animation.stop(entityId)");
            auto const id=static_cast<std::uint64_t>(script_index(args[0]));
            for (auto const& sample:script_animation_samples)
                if (sample.entity_id==id)
                    script_animation_visuals.erase(sample.scene_index);
            script_animations->stop(id);
            return std::string("null");
        });
        runtime.bind("engine.animation.clips","pause",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()!=2 || !script_animations ||
                (args[1]!="true" && args[1]!="false"))
                throw std::invalid_argument("animation.pause(entityId,boolean)");
            script_animations->pause(script_index(args[0]),args[1]=="true");
            return std::string("null");
        });
        runtime.bind("engine.animation.clips","seek",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()!=2 || !script_animations)
                throw std::invalid_argument("animation.seek(entityId,time)");
            script_animations->seek(script_index(args[0]),
                                    static_cast<float>(script_number(args[1])));
            return std::string("null");
        });
        runtime.bind("engine.animation.clips","state",[this](std::string_view json) {
            auto args=script_args(json);
            if (args.size()!=1 || !script_animations)
                throw std::invalid_argument("animation.state(entityId)");
            auto id=static_cast<std::uint64_t>(script_index(args[0]));
            if (!script_animations->active(id)) return std::string("null");
            auto state=script_animations->status(id);
            return std::string("{\"time\":")+std::to_string(state.time)+
                ",\"duration\":"+std::to_string(state.duration)+
                ",\"speed\":"+std::to_string(state.speed)+
                ",\"loop\":"+(state.loop?"true":"false")+
                ",\"paused\":"+(state.paused?"true":"false")+
                ",\"finished\":"+(state.finished?"true":"false")+"}";
        });
        collect_ecs_entities_script_binding(domains.ecs, EcsEntitiesStateView{
            [this]() -> Scene const* { return preview ? &preview->scene() : nullptr; },
            [this](std::size_t index) {
                return preview && index<preview->scene().objects.size() &&
                    (index<preview->authored_object_count() ||
                     preview->runtime_alive(index));
            }
        });
        collect_ecs_runtime_script_bindings(domains.ecs,
            EcsDomainCapabilities{&preview,&script_ecs,
                &script_entity_indices,&script_handle_ids,
                &script_scene_generation,script_scene_generation});
        // Bind scoped capabilities after their App-owned callbacks exist.
        // The registry and domain TUs do not include the App definition.
        bind_script_domains(runtime, std::move(domains));
    }

} // namespace northstarcpp::window_app_internal
