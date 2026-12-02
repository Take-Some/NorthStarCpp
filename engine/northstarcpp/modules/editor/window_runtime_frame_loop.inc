// NorthStarCpp window_runtime_frame_loop.inc -- included in class App; do not compile separately.
    // Notify gameplay scripts only after controller/physics state is committed.
    void publish_player_controller_events() {
        if(!preview)return;
        while(auto e=preview->poll_controller_event()) {
            if(!script_runtime || script_suspended)continue;
            auto name=e->kind==gameplay::PossessionEventKind::OnPossess?
                "player.OnPossess":"player.OnUnPossess";
            auto payload=std::string("{\"pawn\":")+
                script_json_quote(std::to_string(e->pawn))+
                ",\"otherPawn\":"+script_json_quote(std::to_string(e->other_pawn))+
                ",\"revision\":"+std::to_string(e->revision)+"}";
            try {script_runtime->emit_event(name,payload);}
            catch(std::exception const& ex) {
                northstarcpp::diagnostics::console::logf("[WARN] [engine.player] %s: %s\n",name,ex.what());
            }
        }
        auto const lost=preview->dropped_controller_events();
        if(lost>reported_controller_event_overruns_) {
            reported_controller_event_overruns_=lost;
            northstarcpp::diagnostics::console::logf(
                "[WARN] [engine.player] Controller events overwritten: %llu\n",
                static_cast<unsigned long long>(lost));
        }
    }

    bool character_obstacle(Vector3 position, std::size_t index, float x, float z) {
        constexpr auto pawn_channel=static_cast<std::uint32_t>(
            collision_authoring::ObjectType::Pawn);
        const bool channel_query=preview->supports_channel_queries();
        auto blocked_at=[&](float height) {
            auto const from=position+Vector3{0.f,height,0.f};
            auto const to=from+Vector3{x*.65f,0.f,z*.65f};
            auto const hit=channel_query
                ? preview->sweep_sphere_channel(from,to,.18f,pawn_channel,false,index)
                : preview->sweep_sphere(from,to,.18f,index);
            // Upward-facing support includes slopes and stair treads.
            // A downward-facing lip can block the capsule.
            if(!hit || hit->response!=2u || hit->normal.y>=.55f ||
               hit->normal.x*x+hit->normal.z*z>=-.45f)
                return false;
            if(!channel_query && hit->object_index<preview->scene().objects.size()) {
                auto const& scene=preview->scene();
                return collision_authoring::for_object(scene,scene.objects[hit->object_index])
                    .responses[pawn_channel]==collision_authoring::Response::Block;
            }
            return true;
        };
        return blocked_at(.65f) || blocked_at(.25f) || blocked_at(1.05f);
    }

    void publish_character_actions(std::vector<player_action_events::Event> const& transitions,
                                   bool player) {
        if(!script_runtime ||script_suspended)return;
        for(auto const& event:transitions) {
            auto const& m=event.motion;
            auto const action=std::string(event.name+7);
            auto payload=std::string("{\"pawn\":")+
                script_json_quote(std::to_string(m.pawn))+
                ",\"state\":"+script_json_quote(m.state)+
                ",\"previous\":"+script_json_quote(event.previous_state)+
                ",\"horizontalSpeed\":"+std::to_string(m.horizontal_speed)+
                ",\"verticalSpeed\":"+std::to_string(m.vertical_speed)+
                ",\"velocity\":{\"x\":"+std::to_string(m.velocity_x)+
                    ",\"y\":"+std::to_string(m.vertical_speed)+
                    ",\"z\":"+std::to_string(m.velocity_z)+"}"+
                ",\"fallDistance\":"+std::to_string(m.fall_distance)+
                ",\"impactSpeed\":"+std::to_string(m.impact_speed)+
                ",\"grounded\":"+(m.grounded?"true":"false")+
                ",\"moving\":"+(m.moving?"true":"false")+
                ",\"source\":"+(player?"\"player\"":"\"ai\"")+
                ",\"action\":"+script_json_quote(action)+"}";
            auto emit=[&](std::string const& name) {
                try {script_runtime->emit_event(name,payload);}
                catch(std::exception const& error) {
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.character] Event %s callback failed: %s\n",
                        name.c_str(),error.what());
                }
            };
            if(player) {
                emit(event.name);
                emit("player.action");
            }
            emit("character."+action);
            emit("character.action");
        }
    }

    void publish_player_motion_events(float dt,float intent_x,float intent_z) {
        // AI callbacks can modify NPCs. Dispatch after the physics loop releases
        // its iterators, and before acquiring the current player Pawn.
        publish_character_actions(npc_character_actions_,false);
        npc_character_actions_.clear();
        if(!preview ||dt<=0.f) {
            if(!preview)player_action_tracker_.reset();
            return;
        }
        auto const index=preview->controlled_index();
        if(!index || *index>=preview->scene().objects.size()) {
            player_action_tracker_.reset();
            return;
        }
        auto const& pos=preview->scene().objects[*index].position;
        bool grounded=false;
        if(auto const animation=preview->player_animation())
            grounded=animation->grounded;
        else {
            auto const hit=preview->sweep_sphere(
                {pos.x,pos.y+.22f,pos.z},{pos.x,pos.y-.35f,pos.z},.10f,*index);
            grounded=(hit && hit->normal.y>=.55f)||
                (pos.y>=-.10f && pos.y<=.13f);
        }
        auto transitions=player_action_tracker_.step(
            preview->controlled_entity(),pos.x,pos.y,pos.z,grounded,dt);
        if(script_runtime && !script_suspended) {
            if(auto obstacle=player_action_tracker_.obstacle(intent_x,intent_z,
                [&](float x,float z){return character_obstacle(pos,*index,x,z);}))
                transitions.push_back(*obstacle);
        }
        publish_character_actions(transitions,true);
    }

    void frame()
    {
        // The sampled frame interval is always raw. Simulation is still
        // clamped for physics stability, independently from profiling.
        // Deterministic QA stop after exactly the requested completed frames.
        // Disabled unless explicitly requested; cannot end normal gameplay.
        static bool const profile_autostop = [] {
            auto const* value = std::getenv("NORTHSTARCPP_PROFILE_AUTOSTOP");
            return value && value[0] == '1';
        }();
        if (profile_autostop && frame_profiler && !frame_profiler->active()) {
            PostQuitMessage(0);
            return;
        }
        auto const raw_seconds = frame_clock.restart_seconds();
        scene_streaming.set_render_frame_interval(static_cast<float>(raw_seconds*1000.0));
        diagnostics::FrameProfileScope frame_profile(frame_profiler.get(), raw_seconds);
        // GPU timing can synchronize the driver. Keep it OFF in production
        // and in ordinary CPU profiling runs to avoid distorting frame time.
        auto sample_gpu_frame = [&] {
            static bool const gpu_profile = [] {
                auto const* value = std::getenv("NORTHSTARCPP_PROFILE_GPU_TIMESTAMPS");
                return value && value[0] == '1';
            }();
            if (!gpu_profile || !frame_profiler || !frame_profiler->active() ||
                !graphics) return;
            if (auto const gpu = graphics->gpu_frame_timing())
                frame_profile.record_gpu_timing(*gpu);
        };
        // The scheduler owns frame clamping and the PIE single-step policy.
        auto const slice=runtime_frame::advance(runtime_state_.pie_stepper,
            static_cast<float>(raw_seconds),
            fps != nullptr || scripted_first_person,runtime_state_.pie_paused,script_paused);
        float seconds=slice.seconds;

        // Keep rendering, message dispatch and async asset streaming alive while
        // freezing simulation time. Restarting FrameClock each render prevents a
        // catch-up physics step on Resume.

        bool const simulation_paused=slice.paused;
        // Renderer consumes only a scene view committed after navigation,
        // NEF8 streaming and collision residency synchronization. Never
        // draw a new scene generation with an old World Origin/VFS epoch.
        const auto scene_frame_publishable=[this]() {
            // CityRoot/Sea of Rust uses its separate terrain residency path:
            // the draw call deliberately passes nullptr instead of SceneWorld.
            // Never reject that frame based on an unused scene snapshot.
            if(preview && terrain_config_enabled &&
               terrain_follow_entity=="CITYROOT Bastion")return true;
            if(scene_streaming.frame_ready_for_render(
                preview?preview->completed_fixed_ticks():0))return true;
            static std::uint64_t rejected=0;
            if((++rejected%120)==1)
                diagnostics::console::logf(
                    "[WARN] [engine.frame] Stale/unpublished World/Residency "
                    "frame; render skipped (reason=%u)\n",
                    static_cast<unsigned>(scene_streaming.frame_publication_status()));
            return false;
        };

        // Post-physics receipt is additive: legacy Events.on("update") keeps
        // its pre-physics input phase. New deterministic consumers receive
        // the actual completed fixed-tick range and committed physics poses.
        const auto publish_fixed_receipt=[this](
            core::SimulationStepReceipt const& receipt) {
            if(!receipt || !script_runtime || script_suspended)return;
            const auto payload=std::string("{\"firstTick\":\"")+
                std::to_string(receipt.first_tick)+
                "\",\"lastTick\":\""+std::to_string(receipt.last_tick)+
                "\",\"steps\":"+std::to_string(receipt.steps)+
                ",\"seconds\":"+std::to_string(receipt.integrated_seconds)+"}";
            try {
                script_runtime->emit_event("physics.fixed",payload);
            } catch(std::exception const& error) {
                diagnostics::console::logf(
                    "[WARN] [engine.frame] physics.fixed event: %s\n",error.what());
                script_suspended=true;
            }
        };
        auto const state = input->poll();
        script_mouse_dx=state.mouse_dx;
        script_mouse_dy=state.mouse_dy;
        script_wheel_vertical=state.focused ? state.wheel_vertical : 0;
        std::copy_n(std::begin(state.mouse_buttons),script_mouse_buttons.size(),
                    script_mouse_buttons.begin());
        std::copy_n(std::begin(state.gamepads),script_gamepads.size(),
                    script_gamepads.begin());
        // In Play In Editor the Qt Editor, not its embedded Player HWND,
        // is the foreground top-level window. Never discard valid relative
        // mouse input just because the Player is embedded.
        if (scripted_first_person && (!game_has_foreground() ||
            !state.focused || (!fps_captured && !editor))) {
            script_mouse_dx=script_mouse_dy=0.f;
        }
        if (scripted_game) {
            script_move_x=script_move_z=0.f; // no stale movement from prior frames
        }
        frame_profile.measure(diagnostics::FrameStage::scripting, [&] {
        // Drain provider events on the game thread even if no script runtime
        // exists. This is the native fallback consumer for FPS pause .nui.
        auto ui_events=graphics?graphics->take_ui_events():
            std::vector<UiInteractionEvent>{};
        if(fps && !config.packaged_game &&
           config.archive_path.empty() && !fps_ui_source_.empty() &&
           Clock::now()-fps_ui_probe_last_>=std::chrono::milliseconds(500)) {
            fps_ui_probe_last_=Clock::now();
            std::error_code io_error;
            auto next=fs::last_write_time(fps_ui_source_,io_error);
            if(!io_error && next!=fps_ui_stamp_) {
                try {
                    reload_fps_menu_asset();
                    fps_ui_stamp_=next;
                    northstarcpp::diagnostics::console::logf(
                        "[INFO] [engine.ui] Reloaded %s\\n",
                        fps_ui_source_.u8string().c_str());
                }catch(std::exception const& err) {
                    // Keep the last valid document. Never fail a running game
                    // because an in-progress authoring save was malformed.
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.ui] Invalid FPS .nui: %s\\n",err.what());
                }
            }
        }
        if(fps && fps_menu_visible) {
            for(auto const& event:ui_events) {
                if(event.kind==NORTHSTAR_UI_EVENT_CLICK &&
                   event.name=="click" && handle_fps_ui_action(event.id))
                    break;
            }
        }
        if (script_runtime) {
            // Never call into V8 from an external UI provider callback.
            // Drain the provider's bounded event batch on the game thread
            // before the regular update event.
            if(graphics && !script_suspended) try {
                auto& payload=ui_event_payload_scratch;
                for(auto const& event:ui_events) {
                    if(event.id.size()>96 || event.name.size()>64)continue;
                    payload.clear();
                    // The per-App buffer retains capacity across UI events and
                    // frames, avoiding a chain of short-lived concatenations.
                    payload.reserve(96+event.id.size()+event.name.size()+event.text.size());
                    payload.append("{\"id\":");
                    payload.append(script_json_quote(event.id));
                    payload.append(",\"name\":");
                    payload.append(script_json_quote(event.name));
                    payload.append(",\"kind\":");
                    payload.append(std::to_string(event.kind));
                    payload.append(",\"value\":");
                    switch(event.value_kind) {
                    case NORTHSTAR_UI_VALUE_BOOL:
                        payload.append(event.boolean?"true":"false");break;
                    case NORTHSTAR_UI_VALUE_NUMBER:
                        if(std::isfinite(event.number))
                            payload.append(std::to_string(event.number));
                        else payload.append("null");
                        break;
                    case NORTHSTAR_UI_VALUE_STRING:
                        payload.append(script_json_quote(event.text));
                        break;
                    default:payload.append("null");break;
                    }
                    payload.push_back('}');
                    script_runtime->emit_event("ui.event",payload);
                }
            } catch(std::exception const& error) {
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.ui] UI dispatch error: %s\n",error.what());
                script_suspended=true;
            }
            std::copy_n(std::begin(state.keys),script_keys.size(),script_keys.begin());
            auto const scan_now=Clock::now();
            if (!config.packaged_game &&
                scan_now-script_probe_last>=std::chrono::milliseconds(500)) {
                script_probe_last=scan_now;
                if (scripts_changed()) reload_project_scripts();
                refresh_player_mods(); // independent VFS reparse and mod hot reload
            }
            // UI activation is independent of physics pause. Keep it ticking
            // so a short press/release effect finishes before project callbacks
            // navigate away. Use RAW render delta: simulation delta is zero
            // whenever the player or title scene is paused.
            if (!script_suspended) try {
                auto const ui_dt=std::clamp(
                    static_cast<double>(raw_seconds),0.0,0.10);
                script_runtime->emit_event("ui.update",std::to_string(ui_dt));
            } catch(const std::exception& e) {
                northstarcpp::diagnostics::console::logf(
                    "[WARN] Project UI tick failed: %s\n",e.what());
                script_suspended=true;
            }
            if (!script_suspended && !simulation_paused) try {
                // PhysicsScene is the live transform source. Query/has only use
                // ECS component presence, so avoid O(N) ECS writes every frame.
                script_runtime->emit_event("update",std::to_string(seconds));
                notify_script_entities(*script_runtime,"entity.update",seconds);
            } catch (std::exception const& e) {
                OutputDebugStringA(e.what());
                northstarcpp::diagnostics::console::logf("Project script update failed: %s\n",e.what());
                script_suspended=true;
            }
        }
        // Player extensions execute in separate, capped V8 realms; a failed
        // extension is never allowed to suspend the primary game script.
        if(player_mod_host && !simulation_paused) {
            auto const started=Clock::now();
            try {
                auto results=player_mod_host->dispatch(
                    "northstar.player.update",std::to_string(seconds));
                for(auto const& result:results) {
                    if(result.delivered)++player_mod_events_delivered;
                    else ++player_mod_events_rejected;
                }
            }catch(std::exception const& error) {
                ++player_mod_events_rejected;
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.player.mods] phase=tick reason=%s\n",
                    error.what());
            }
            (void)started;
        }
        auto const heapNow=Clock::now();
        if(script_runtime &&
           heapNow-player_mod_heap_probe_last>=std::chrono::seconds(2)) {
            player_mod_heap_probe_last=heapNow;
            sample_player_mod_heap(); // only active with explicit QA env
        }
        });
        // Modal engine.ui document owns the cursor in both Player and PIE.
        if(!editor && graphics && (fps || scripted_first_person)) {
            const bool modal=graphics->ui_captures_gameplay_input();
            if(modal != ui_modal_input_active_) {
                ui_modal_input_active_=modal;
                // Key-up may be consumed by Chromium: clear held gameplay keys.
                if(input) {
                    if(modal)input->feed_message(WM_KILLFOCUS,0,0);
                    else if(game_has_foreground())
                        input->feed_message(WM_SETFOCUS,0,0);
                }
            }
            if(modal) {
                if(fps_captured)release_fps_cursor();
            } else if(!fps_captured && GetFocus()==window &&
                      game_has_foreground()) {
                capture_fps_cursor();
            }
        }
        // Explicit local QA gate. Request capture only after a modal HTML
        // document has been present for 120 UI frames, allowing CEF OSR
        // paint to settle. This captures the *final scene*, not CEF pixels.
        const char* qa_capture_path=(!editor && !config.packaged_game)?
            std::getenv("NORTHSTARCPP_QA_UI_GPU_CAPTURE_BMP"):nullptr;
        // Provider-owned GPU readback of the actual Player frame.
        auto const* qa_pose_path=(!editor && !config.packaged_game)?
            std::getenv("NORTHSTARCPP_QA_POSE_GPU_CAPTURE_BMP"):nullptr;
        const bool qa_pose_enabled=qa_pose_path && *qa_pose_path;
        if(qa_pose_enabled)qa_capture_path=qa_pose_path;
        static const auto qa_pose_epoch=Clock::now();
        double qa_pose_delay=9.;
        if(qa_pose_enabled)
            if(auto const* raw=std::getenv(
                    "NORTHSTARCPP_QA_POSE_CAPTURE_AFTER_S");raw && *raw) {
                char* end=nullptr;
                const double value=std::strtod(raw,&end);
                if(end && *end=='\0' && std::isfinite(value) &&
                   value>=0. && value<=90.)
                    qa_pose_delay=value;
            }
        const bool pose_due=qa_pose_enabled &&
            std::chrono::duration<double>(Clock::now()-qa_pose_epoch).count()
                >=qa_pose_delay;
        const auto* qa_lightning_path=(!editor && !config.packaged_game)?
            std::getenv("NORTHSTARCPP_QA_LIGHTNING_GPU_CAPTURE_BMP"):nullptr;
        const bool qa_lightning_enabled=qa_lightning_path && *qa_lightning_path;
        if(qa_lightning_enabled)qa_capture_path=qa_lightning_path;
        // Environment Volumes use the view/possessed-pawn position from the
        // last completed simulation frame. Only one world clock exists.
        if(sky_environment_.settings().enabled) {
            SkyWorldPoint point{};
            if(preview) {
                if(fps_camera) {
                    point={fps_pose.position.x,fps_pose.position.y,
                           fps_pose.position.z};
                } else if(auto index=preview->controlled_index();
                          index && *index<preview->scene().objects.size()) {
                    auto const& p=preview->scene().objects[*index].position;
                    point={p.x,p.y,p.z};
                }
            } else {
                auto const& p=editor_camera.pose.position;
                point={p.x,p.y,p.z};
            }
            sky_environment_.set_observer(point);
        }
        // Native local feedback for modular VFX/audio and underwater PostFX.
        sky_environment_feedback_.advance(sky_environment_,raw_seconds);
        // Use up to ten deferred physics probes at 4 Hz, with no synchronous
        // raycast from the render thread. Under roofs the precipitation VFX
        // fades while the world weather continues outside.
        const auto weather_location=sky_environment_.observer();
        weather_probes_.update(preview.get(),
            {float(weather_location.x),float(weather_location.y),
             float(weather_location.z)},
            std::clamp(float(raw_seconds),0.f,.25f),
            preview && !simulation_paused && !script_paused);
        if(script_weapon_fx)
            script_weapon_fx->world_vfx().weather_contacts(
                weather_probes_.contacts());
        if(script_runtime && !script_suspended) {
            const auto& feedback=sky_environment_feedback_.state();
            auto quantize=[](double value) {
                return std::clamp(int(std::lround(value*10.0)),0,10);
            };
            const int w=quantize(feedback.weather);
            const int i=quantize(feedback.interior);
            const int u=quantize(feedback.underwater);
            if(w!=sky_feedback_weather_bin_ ||
               i!=sky_feedback_interior_bin_ ||
               u!=sky_feedback_underwater_bin_) {
                sky_feedback_weather_bin_=w;
                sky_feedback_interior_bin_=i;
                sky_feedback_underwater_bin_=u;
                const auto payload=std::string("{\"weather\":")+
                    std::to_string(feedback.weather)+
                    ",\"interior\":"+std::to_string(feedback.interior)+
                    ",\"underwater\":"+std::to_string(feedback.underwater)+
                    ",\"isUnderwater\":"+
                    (feedback.underwater_active?"true":"false")+"}";
                try {
                    script_runtime->emit_event("environment.feedback",payload);
                }catch(std::exception const& error) {
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.environment] Feedback event: %s\n",
                        error.what());
                }
            }
        }
        // TimeCycle precipitation is authored separately from haze/fog.
        // Feed existing engine.vfx WeatherSystem, not a second particle world.
        if(preview && !simulation_paused && !script_paused) {
            auto const precip=sky_environment_.snapshot();
            auto const feedback=sky_environment_feedback_.state();
            const float shelter=std::clamp(
                1.f-float(std::max(feedback.interior,feedback.underwater)),0.f,1.f)*
                weather_probes_.exposure();
            const float rain=float(precip.rain_intensity)*shelter;
            const float snow=float(precip.snow_intensity)*shelter;
            const float fog=std::clamp(
                float(precip.settings.fog_density*8.0),0.f,1.f)*shelter;
            const bool audible_precip=(rain>.01f||snow>.01f);
            const bool authored=audible_precip||fog>.35f;
            if(authored || environment_weather_vfx_owned_) {
                if(!script_weapon_fx)
                    script_weapon_fx=std::make_unique<FpsWeaponEffects>();
                auto& vfx=script_weapon_fx->world_vfx();
                vfx.weather_fog(fog);
                // Preserve both rain and snow during weather transitions;
                // the particle system crossfades their individual rates.
                vfx.precipitation_mix(
                    std::clamp(rain,0.f,1.f),std::clamp(snow,0.f,1.f));
                environment_weather_vfx_owned_=authored;
            }
            // Weather audio is exclusively sourced from recorded NAC clips
            // through SkyWeatherAudio. Underwater DSP is mixer-owned.
            if(script_voice_audio)
                script_voice_audio->set_underwater(std::clamp(
                    float(feedback.underwater),0.f,1.f));
        }
        // Advance after zone/weather selection so rain and snow appear in
        // the current frame. Follow the actual observer, not a stale FPS
        // camera which can be (0,0,0) in scripted non-FPS scenes.
        if(script_weapon_fx) {
            auto const observer=sky_environment_.observer();
            script_weapon_fx->set_vfx_listener({
                float(observer.x),float(observer.y),float(observer.z)});
            // Keep thermal and solar conditions updating even after rain
            // has stopped. Old water dries; cold snow melts when cleared.
            if(sky_environment_.settings().enabled) {
                auto const sky=sky_environment_.snapshot();
                auto const fb=sky_environment_feedback_.state();
                auto climate=vfx::WeatherDeposition{};
                climate.exposure=std::clamp(
                    1.f-float(std::max(fb.interior,fb.underwater)),0.f,1.f)*
                    weather_probes_.exposure();
                climate.sunlight=std::clamp(
                    float(sky.sun_direction.y)*.7f+.15f,0.f,1.f);
                climate.ambient_celsius=float(sky.air_temperature_celsius);
                climate.relative_humidity=float(sky.relative_humidity);
                script_weapon_fx->world_vfx().weather_surface_conditions(climate);
            }
            script_weapon_fx->world_vfx().weather_wind(
                sky_environment_.snapshot().wind);
            // Wind direction and gusts share the GPU Sky clock.


            script_weapon_fx->advance(seconds,preview.get());
            // Only authoritative swept rain/geometry collisions may create
            // rain audio; no collision -> no sound, even during a downpour.
            auto const rain_hits=script_weapon_fx->world_vfx().take_rain_audio_impacts();
            if(preview && !simulation_paused && !script_paused &&
               !rain_hits.empty()) {
                try {
                    if(!script_voice_audio)
                        script_voice_audio=std::make_unique<AudioEngine>();
                    auto const observer=sky_environment_.observer();
                    scene_rain_audio_.update(*script_voice_audio,rain_hits,
                        {float(observer.x),float(observer.y),float(observer.z)});
                }catch(std::exception const& error) {
                    if(!scene_rain_audio_warned_) {
                        scene_rain_audio_warned_=true;
                        northstarcpp::diagnostics::console::logf(
                            "[WARN] [engine.audio.rain] %s\n",error.what());
                    }
                }
            }
        }
        // One engine-owned sky clock advances only with gameplay simulation.
        // The public state updates every frame; GPU texture reuploads are
        // rate-limited because the current native Sky ABI owns a texture.
        const auto sky_dt=std::clamp(double(seconds),0.,.25);
        if(sky_environment_.settings().enabled &&
           !simulation_paused && !script_paused) {
            sky_environment_.advance(sky_dt);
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
            }
            sky_visual_elapsed_+=sky_dt;
            if(sky_visual_elapsed_>=5.) {
                sky_visual_elapsed_=0.;
                sky_visual_dirty_=true;
            }
        }
        const auto wind_frame=sky_environment_.wind_frame();
        if(graphics)graphics->set_world_wind(wind_frame);
        // Physically sourced foliage: a 3D voice exists only while an actual,
        // visible tree asset is present in the loaded physics scene and local
        // SkyWind velocity is sufficient to move its canopy. No global
        // "leaves ambience" is generated by the weather clock.
        if(script_voice_audio && preview && !simulation_paused && !script_paused) {
            try {
                auto const position=sky_environment_.observer();
                auto const feedback=sky_environment_feedback_.state();
                float exposure=std::clamp(
                    1.f-float(std::max(feedback.interior,feedback.underwater)),
                    0.f,1.f);
                // FPS camera already supplies its oriented listener. Outside
                // FPS keep the scene observer as the sole 3D audio listener.
                if(!fps && !scripted_first_person) {
                    NorthStarAudioListener const listener{
                        sizeof(NorthStarAudioListener),
                        {float(position.x),float(position.y),float(position.z)},
                        {0.f,0.f,1.f},{0.f,1.f,0.f}};
                    script_voice_audio->set_listener(listener);
                }
                foliage_canopy_evidence_.begin_frame(2);
                scene_foliage_audio_.update(*script_voice_audio,
                    preview->scene(),wind_frame,
                    {float(position.x),float(position.y),float(position.z)},
                    exposure,[this](std::string const& asset) {
                        return foliage_canopy_evidence_.verified(
                            script_assets.get(),asset);
                    },[this,position](NorthStarAudioVector3 source,
                                     std::size_t ignore_index) {
                        auto const ear=NorthStarAudioVector3{
                            float(position.x),float(position.y),float(position.z)};
                        if(!preview || !preview->supports_channel_queries())
                            return acoustics::AcousticResult{};
                        return acoustics::propagate(source,ear,
                            [this,ignore_index](NorthStarAudioVector3 a,
                                NorthStarAudioVector3 b)
                                ->std::optional<acoustics::AcousticHit> {
                                auto const hit=preview->raycast_channel(
                                    {a.x,a.y,a.z},{b.x,b.y,b.z},2u,false,
                                    ignore_index);
                                if(!hit || hit->response!=2u)return std::nullopt;
                                return acoustics::AcousticHit{
                                    acoustics::from_physics_material(hit->material_id),
                                    hit->fraction};
                            });
                    });
            }catch(std::exception const& error) {
                if(!scene_foliage_audio_warned_) {
                    scene_foliage_audio_warned_=true;
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.audio.foliage] %s\n",error.what());
                }
                try {scene_foliage_audio_.reset(script_voice_audio.get());}
                catch(...) {}
            }
        }else if(scene_foliage_audio_.voice_count()) {
            scene_foliage_audio_.reset(script_voice_audio.get());
        }
        if(script_runtime && !script_suspended && !simulation_paused && !script_paused) {
            const auto observer=sky_environment_.observer();
            const auto wind=wind_frame.at(observer.x,observer.z);
            const auto events=wind_events_.update(wind,sky_dt);
            if(events.changed) {
                const auto payload="{"+wind_json_fields(wind)+
                    ",\"position\":{\"x\":"+std::to_string(observer.x)+
                    ",\"y\":"+std::to_string(observer.y)+
                    ",\"z\":"+std::to_string(observer.z)+"}"+
                    ",\"simulationSeconds\":"+std::to_string(wind_frame.seconds)+
                    ",\"gusting\":"+(events.gusting?"true":"false")+"}";
                try {
                    script_runtime->emit_event("environment.wind.changed",payload);
                    if(events.gust_changed)
                        script_runtime->emit_event("environment.wind.gust",payload);
                } catch(std::exception const& error) {
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.environment] Wind event: %s\n",error.what());
                }
            }
        }
        // GPU Sky providers receive a fixed-size uniform every frame;
        // CPU fallback still uses the coarse 5-second texture refresh.
        if(graphics && (sky_visual_dirty_ ||
           (sky_environment_.settings().enabled && graphics->supports_gpu_sky()))) {
            sky_visual_dirty_=false;
            try {
                graphics->set_sky_environment(sky_environment_);
            } catch(std::exception const& error) {
                northstarcpp::diagnostics::console::logf("[WARN] [engine.sky] Sky presentation: %s\n",
                    error.what());
            }
        }
        // Capture only a resolved strike from the published world snapshot.
        const auto qa_strike=sky_environment_.lightning_strike();
        const double qa_strike_age=sky_environment_.wind_frame().seconds-qa_strike.time_seconds;
        const bool lightning_due=qa_lightning_enabled && sky_environment_.settings().enabled &&
            qa_strike.id && qa_strike.resolved && qa_strike_age>=0. && qa_strike_age<.11;
        if(qa_capture_path && *qa_capture_path && graphics &&
           !qa_ui_capture_requested_ && !qa_ui_capture_finished_ &&
           (qa_lightning_enabled?lightning_due:(pose_due || (graphics->ui_captures_gameplay_input() &&
           ++qa_ui_capture_frames_>=120u)))) {
            try {
                qa_ui_capture_requested_=graphics->request_scene_frame_capture();
                if(qa_ui_capture_requested_ && qa_lightning_enabled)
                    northstarcpp::diagnostics::console::logf(
                        "[INFO] [engine.lightning.qa] capture_requested id=%llu age=%.6f\n",
                        static_cast<unsigned long long>(qa_strike.id),qa_strike_age);
                if(qa_ui_capture_requested_ && qa_pose_enabled && !qa_lightning_enabled)
                    northstarcpp::diagnostics::console::logf(
                        "[INFO] [engine.pose.qa] capture_requested unix_ms=%lld elapsed_s=%.6f delay_s=%.6f timer_due=%u ui_frames=%u\n",
                        static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count()),
                        std::chrono::duration<double>(Clock::now()-qa_pose_epoch).count(),
                        qa_pose_delay,pose_due?1u:0u,static_cast<unsigned>(qa_ui_capture_frames_));
                if(!qa_ui_capture_requested_) {
                    qa_ui_capture_finished_=true;
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.ui.qa] GPU capture API unavailable\n");
                }
            }catch(std::exception const& error) {
                qa_ui_capture_finished_=true;
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.ui.qa] Capture request rejected: %s\n",
                    error.what());
            }
        }
        frame_profile.measure(diagnostics::FrameStage::animation, [&] {
        if (script_animations && !script_suspended && !simulation_paused) {
            try { advance_scene_animations(seconds); }
            catch(std::exception const& error) {
                OutputDebugStringA(error.what());
                northstarcpp::diagnostics::console::logf("Project animation update failed: %s\n",error.what());
                script_suspended=true;
            }
        }
        });
        auto const down = [&state](unsigned code) {
            return code < NORTHSTARCPP_INPUT_MAX_KEYS && state.keys[code] != 0;
        };
        auto const action_down = [this,&state](std::string_view action) {
            return script_input_actions_.action_down(
                action,state.keys,NORTHSTARCPP_INPUT_MAX_KEYS,
                script_paused || fps_menu_visible || runtime_state_.pie_ejected);
        };
        bool const foreground = game_has_foreground() && state.focused;
        float x = 0.f, z = 0.f;
        if (fps) {
            bool const pause_key = (fps_menu_visible?action_down("Cancel"):
                action_down("Pause")) ||
                std::any_of(std::begin(state.gamepads),std::end(state.gamepads),
                    [](auto const& pad) {
                        return pad.connected && (pad.buttons & NORTHSTAR_INPUT_PAD_START);
                    });
            if (pause_key && !fps_previous_menu && foreground &&
                (!fps_menu_visible || (fps->alive() && !fps->won())))
                show_fps_menu(!fps_menu_visible);
            fps_previous_menu = pause_key;
        }

        if (preview && foreground && !scripted_game &&
            !simulation_paused && !runtime_state_.pie_ejected &&
            (!fps || !fps_menu_visible)) {
            x = float(int(action_down("MoveRight"))-
                      int(action_down("MoveLeft")));
            z = float(int(action_down("MoveForward"))-
                      int(action_down("MoveBackward")));
            float look_x = 0.f, look_y = 0.f;
            bool trigger = false, pad_jump = false, pad_reload = false;
            bool stop = !fps && down(NORTHSTAR_INPUT_KEY_ESCAPE);
            for (auto const& pad : state.gamepads) {
                if (!pad.connected) continue;
                stop = stop || (!fps && (pad.buttons & NORTHSTAR_INPUT_PAD_BACK) != 0);
                x = std::clamp(x + pad.left_x +
                    float(!!(pad.buttons & NORTHSTAR_INPUT_PAD_DPAD_RIGHT)) -
                    float(!!(pad.buttons & NORTHSTAR_INPUT_PAD_DPAD_LEFT)), -1.f, 1.f);
                z = std::clamp(z + pad.left_y +
                    float(!!(pad.buttons & NORTHSTAR_INPUT_PAD_DPAD_UP)) -
                    float(!!(pad.buttons & NORTHSTAR_INPUT_PAD_DPAD_DOWN)), -1.f, 1.f);
                look_x = pad.right_x;
                look_y = pad.right_y;
                trigger = pad.right_trigger > 0.35f;
                pad_jump = !!(pad.buttons & NORTHSTAR_INPUT_PAD_A);
                pad_reload = !!(pad.buttons & NORTHSTAR_INPUT_PAD_X);
                break;
            }
            if (stop) {
                if (editor) command(play_scene, BN_CLICKED);
                else { DestroyWindow(window); return; }
                x = z = 0.f;
            }
            if (fps && fps_captured && fps->alive()) {
                fps->look(float(state.mouse_dx),float(state.mouse_dy),
                          look_x,look_y,seconds);
                bool const jumping = action_down("Jump") || pad_jump;
                if (jumping && !fps_previous_jump)
                    preview->jump();
                fps_previous_jump = jumping;
                if (config.explore) {
                    bool const use=action_down("Interact") || pad_reload;
                    if(use && !explore_previous_use) {
                        auto const origin=fps->eye(preview->scene());
                        auto const direction=fps->direction();
                        auto const end=Vector3{origin.x+direction.x*3.6f,
                                               origin.y+direction.y*3.6f,
                                               origin.z+direction.z*3.6f};
                        auto hit=preview->sweep_sphere(origin,end,0.28f,fps->player_index());
                        if(hit && hit->object_index!=UINT32_MAX &&
                           hit->object_index < preview->scene().objects.size()) {
                            auto const& body=preview->scene().objects[hit->object_index];
                            if(body.mass>0.f && !scene_pawn::is_pawn(preview->scene(),body))
                                preview->apply_impulse(hit->object_index,
                                    {direction.x*9.f,direction.y*9.f+1.2f,direction.z*9.f});
                        }
                    }
                    explore_previous_use=use;
                }
                bool const reload = !config.explore && (down('R') || pad_reload);
                if (reload && !fps_previous_reload && fps->begin_reload())
                    play_fps_clip(fps_reload);
                fps_previous_reload = reload;
            }
        }
        if (!preview) {
            if (editor && camera_looking) {
                float const speed=std::clamp(seconds,0.f,.05f)*camera_move_speed*
                    ((GetKeyState(VK_SHIFT)&0x8000)?4.f:1.f);
                auto down_key=[](int key){return (GetAsyncKeyState(key)&0x8000)!=0;};
                float const sideways=float(down_key('D'))-float(down_key('A'));
                float const vertical=float(down_key('E'))-float(down_key('Q'));
                float const forward=float(down_key('W'))-float(down_key('S'));
                editor_camera.move(sideways*speed,vertical*speed,forward*speed);
            }
            std::optional<Scene> authored;
            if(scene_streaming.world() || !gizmo_scene)authored.emplace(document.snapshot());
            frame_profile.measure(diagnostics::FrameStage::scene_streaming,[&] {
                if(authored)update_scene_world(*authored,seconds);
                update_procedural_terrain(seconds);
            });
            auto const& active_scene=gizmo_scene?*gizmo_scene:*authored;
            auto const overlay=editor ? std::optional<ViewportGizmo>(active_gizmo(active_scene)) :
                std::optional<ViewportGizmo>{};
            frame_profile.measure(diagnostics::FrameStage::rendering, [&] {
                if(!scene_frame_publishable())return;
                graphics->draw(active_scene, selected_index(), false,
                           nullptr,nullptr,false,editor ? &editor_camera.pose : nullptr,
                           (preview && terrain_config_enabled &&
                            terrain_follow_entity=="CITYROOT Bastion"
                            ?nullptr:scene_streaming.world()),true,show_streaming_overlay,
                           overlay ? &*overlay : nullptr,nullptr,
                           procedural_terrain_render_chunks(),terrain_material,
                            terrain_authoring_asset ? terrain_authoring_asset->materials()
                                : std::array<std::string,4>{}); });
            sample_gpu_frame();
            return;
        }
        publish_player_controller_events();
        // Terrain streaming must precede Jolt stepping. Do this on the
        // simulation owner thread; renderer consumes the resulting cache.
        if(!simulation_paused && !script_paused)
            frame_profile.measure(diagnostics::FrameStage::scene_streaming,[&] {
                update_procedural_terrain(seconds);
            });
        if (scripted_first_person) {
            if (!simulation_paused && !script_suspended)
                frame_profile.measure(diagnostics::FrameStage::physics, [&] {
                    update_ai_motors(seconds);
                    auto const receipt=preview->step_tracked(
                        seconds,script_move_x,script_move_z);
                    if(receipt)
                        update_ai_animations(float(receipt.integrated_seconds));
                    publish_fixed_receipt(receipt);
                    if(receipt)publish_player_motion_events(
                        float(receipt.integrated_seconds),script_move_x,script_move_z);
                    advance_vehicles(seconds);
                    // Same-frame vehicle passenger sync: once Jolt has moved
                    // CityRoot, refresh scene parts from the *new* pose
                    // BEFORE sampling the camera and building render geometry.
                    // A zero-delta event changes no game time or input edges.
                    if(terrain_config_enabled &&
                       terrain_follow_entity=="CITYROOT Bastion" &&
                       script_runtime)
                        script_runtime->emit_event("update","0");
                });
            update_script_camera(script_paused ? 0.f : seconds);
            update_cinematic_postfx();
            auto const& visual=prepare_runtime_visual_scene(frame_profile,true);
            frame_profile.measure(diagnostics::FrameStage::scene_streaming, [&] { update_scene_world(seconds); });
            apply_script_character(visual,script_paused ? 0.f : seconds);
            frame_profile.measure(diagnostics::FrameStage::rendering, [&] {
                if(!scene_frame_publishable())return;
                graphics->draw(visual,-2,false,preview.get(),nullptr,script_paused,
                           fps_camera ? &fps_pose : nullptr,(preview && terrain_config_enabled &&
                            terrain_follow_entity=="CITYROOT Bastion"
                            ?nullptr:scene_streaming.world()),false,
                           false,nullptr,script_weapon_fx.get(),
                           procedural_terrain_render_chunks(),terrain_material,
                            terrain_authoring_asset ? terrain_authoring_asset->materials()
                                : std::array<std::string,4>{}); });
        } else if (fps) {
            if (!fps_menu_visible && !simulation_paused && !runtime_state_.pie_ejected &&
                foreground && fps->alive()) {
                fps->advance(seconds,preview->scene());
                if(fps_weapon_fx)fps_weapon_fx->advance(seconds);
                for (auto const index : fps->moving_indices())
                    preview->move_static(index, fps->moving_position(index));
                auto const m = fps->movement(x,z);
                frame_profile.measure(diagnostics::FrameStage::physics, [&] {
                    auto const receipt=preview->step_tracked(seconds,m.x,m.z);
                    publish_fixed_receipt(receipt);
                    if(receipt)publish_player_motion_events(
                        float(receipt.integrated_seconds),m.x,m.z);
                });
                if (!config.explore && (state.mouse_buttons[0] ||
                    std::any_of(std::begin(state.gamepads),std::end(state.gamepads),
                        [](auto const& p) {return p.connected && p.right_trigger > 0.35f;})))
                {
                    auto const before = fps->shots();
                    auto const shot_eye=fps->eye(preview->scene());
                    auto const shot_aim=fps->direction();
                    fps->fire(preview->scene());
                    if (fps->shots() != before) {
                        if(fps_weapon_fx) {
                            // Fire() consumes ammunition even when the ray
                            // misses a target; particles never spawn brass here.
                            fps_weapon_fx->emit_shot(
                                shot_eye,shot_aim);
                        }
                        if(fps_camera)fps_camera->shake(
                            state.mouse_buttons[1]?.012f:.022f,
                            state.mouse_buttons[1]?.11f:.16f);
                        play_fps_clip(fps_shot);
                    }
                }
                if (!fps->alive() || fps->won()) show_fps_menu(true);
            }
            update_fps_camera(fps_menu_visible ? 0.f : seconds,
                              foreground && !fps_menu_visible && state.mouse_buttons[1]);
            update_cinematic_postfx();
            Scene visual = preview->scene();
            fps->tint(visual);
            frame_profile.measure(diagnostics::FrameStage::scene_streaming, [&] { update_scene_world(seconds); });
            apply_script_character(visual,fps_menu_visible ? 0.f : seconds);
            frame_profile.measure(diagnostics::FrameStage::rendering, [&] {
                if(!scene_frame_publishable())return;
                graphics->draw(visual,-2,false,preview.get(),fps.get(),fps_menu_visible,
                           fps_camera ? &fps_pose : nullptr,(preview && terrain_config_enabled &&
                            terrain_follow_entity=="CITYROOT Bastion"
                            ?nullptr:scene_streaming.world()),
                           !config.explore,false,nullptr,
                           scripted_game ? script_weapon_fx.get() : fps_weapon_fx.get(),
                           procedural_terrain_render_chunks(),terrain_material,
                            terrain_authoring_asset ? terrain_authoring_asset->materials()
                                : std::array<std::string,4>{}); });
            update_fps_title();
        } else {
            float physics_seconds=0.f;
            if(!simulation_paused)
                frame_profile.measure(diagnostics::FrameStage::physics, [&] {
                    update_ai_motors(seconds);
                    auto const receipt=preview->step_tracked(seconds,
                        scripted_game ? script_move_x : x,
                                  scripted_game ? script_move_z : z);
                    if(receipt) {
                        physics_seconds=float(receipt.integrated_seconds);
                        update_ai_animations(physics_seconds);
                    }
                    publish_fixed_receipt(receipt);
                });
            if(physics_seconds>0.f && !script_suspended)
                publish_player_motion_events(physics_seconds,scripted_game ? script_move_x : x,
                    scripted_game ? script_move_z : z);
            if(!simulation_paused && !script_suspended)
                frame_profile.measure(diagnostics::FrameStage::physics,[&] {
                    advance_vehicles(seconds);
                });
            frame_profile.measure(diagnostics::FrameStage::scene_streaming, [&] { update_scene_world(seconds); });
            auto const& visual=prepare_runtime_visual_scene(frame_profile,false);
            apply_script_character(visual,seconds);
            frame_profile.measure(diagnostics::FrameStage::rendering, [&] {
                if(!scene_frame_publishable())return;
                graphics->draw(visual,-2,false,preview.get(),
                           nullptr,false,nullptr,(preview && terrain_config_enabled &&
                            terrain_follow_entity=="CITYROOT Bastion"
                            ?nullptr:scene_streaming.world()),
                           true,show_streaming_overlay && editor,
                           nullptr, script_weapon_fx.get(),
                           procedural_terrain_render_chunks(),terrain_material,
                            terrain_authoring_asset ? terrain_authoring_asset->materials()
                                : std::array<std::string,4>{}); });
        }
        sample_gpu_frame();
        // Poll after presentation (D3D12 usually ready immediately; Vulkan
        // may finish on a later frame). Never block the normal Player.
        if(qa_ui_capture_requested_ && !qa_ui_capture_finished_ && graphics) {
            try {
                if(auto frame=graphics->read_scene_frame_capture()) {
                    ui_gpu_capture_qa::write_bmp(
                        fs::u8path(qa_capture_path),*frame);
                    qa_ui_capture_finished_=true;
                    northstarcpp::diagnostics::console::logf(
                        "[INFO] [engine.ui.qa] final_frame_saved path=%s size=%ux%u\n",
                        qa_capture_path,frame->width,frame->height);
                }
            }catch(std::exception const& error) {
                qa_ui_capture_finished_=true;
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.ui.qa] GPU capture failed: %s\n",error.what());
            }
        }
        frame_profile.measure(diagnostics::FrameStage::asset_streaming, [&] { update_asset_zones(); });
    }
