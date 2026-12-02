    void load_script_files(ScriptRuntime& runtime) {
        if(!script_assets || !preview)
            throw std::runtime_error("Script asset VFS is not mounted");
        script_bootstrap::Options options;
        options.project_root=script_source_root;
        options.archive_index=config.archive_path;
        options.archive_data=config.archive_data;
        options.load_project_entry=script_entry_exists;
        options.validate_project_path=[this](fs::path const& relative) {
            if(config.archive_path.empty())
                (void)validated_script_file(script_source_root,relative);
            else
                validate_script_virtual_path(relative);
        };
        auto const report=script_bootstrap::load(
            runtime,*script_assets,options,script_logger.get());
        auto const entity_start=Clock::now();
        std::unordered_set<std::string> unique;
        // Scenes may contain thousands of actors but only a few unique
        // script paths; avoid reserving the whole scene size.
        unique.reserve(std::min<std::size_t>(128,preview->scene().objects.size()));
        std::uint64_t entity_bytes=0;
        auto log_entity=[this](LogLevel level,std::string const& message) noexcept {
            if(!script_logger)return;
            try {script_logger->write(level,"engine.scripting.bootstrap",message);}
            catch(...) {}
        };
        for(auto const& object:preview->scene().objects) {
            if(object.node.script.empty() ||
               !unique.insert(object.node.script).second)
                continue;
            auto const started=Clock::now();
            try {
                auto const relative=fs::u8path(object.node.script);
                if(config.archive_path.empty())
                    (void)validated_script_file(script_source_root,relative);
                else
                    validate_script_virtual_path(relative);
                auto const bytes=script_assets->read(object.node.script);
                if(bytes.size()>NORTHSTAR_SCRIPTING_MAX_SOURCE_BYTES)
                    throw std::length_error("Entity script source exceeds 1 MiB");
                // One allocation instead of copying bytes to a temporary
                // string and allocating again during JS scope wrapping.
                std::string wrapped;
                wrapped.reserve(bytes.size()+20);
                wrapped.append("(function(){\n");
                if(!bytes.empty())
                    wrapped.append(reinterpret_cast<char const*>(bytes.data()),bytes.size());
                wrapped.append("\n})();");
                runtime.evaluate(wrapped,object.node.script);
                entity_bytes+=bytes.size();
                log_entity(LogLevel::debug,
                    "phase=entity status=pass path="+object.node.script+
                    " bytes="+std::to_string(bytes.size())+
                    " duration_us="+std::to_string(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            Clock::now()-started).count()));
            }catch(std::exception const& error) {
                log_entity(LogLevel::error,
                    "phase=entity status=fail path="+object.node.script+
                    " reason="+error.what());
                throw;
            }
        }
        log_entity(LogLevel::info,
            "phase=ready status=pass embedded="+std::to_string(report.embedded)+
            " overrides="+std::to_string(report.project_overrides)+
            " entity_scripts="+std::to_string(unique.size())+
            " entity_bytes="+std::to_string(entity_bytes)+
            " total_source_bytes="+std::to_string(report.source_bytes+entity_bytes)+
            " entity_duration_us="+std::to_string(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    Clock::now()-entity_start).count()));
    }

    // The Player mod V8 realms are independent of scripts/main.js.
    // Reconcile on this same gameplay thread. Mod exceptions never stop
    // simulation, main-game JavaScript or the graphics backend.
    void sample_player_mod_heap() noexcept {
        static bool const enabled=[] {
            auto const* flag=std::getenv("NORTHSTARCPP_PROFILE_V8_HEAP");
            return flag && flag[0]=='1';
        }();
        if(!enabled)return;
        auto report=[&](std::string const& id,
                        NorthStarScriptHeapStats const& stats) {
            if(stats.kind==NORTHSTARCPP_SCRIPT_HEAP_EXACT)
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.scripting.heap] id=%s kind=exact "
                    "used_bytes=%llu total_bytes=%llu limit_bytes=%llu external_bytes=%llu\n",
                    id.c_str(),
                    static_cast<unsigned long long>(stats.heap_used_bytes),
                    static_cast<unsigned long long>(stats.heap_total_bytes),
                    static_cast<unsigned long long>(stats.heap_limit_bytes),
                    static_cast<unsigned long long>(stats.external_bytes));
            else if(stats.kind==NORTHSTARCPP_SCRIPT_HEAP_JS_ESTIMATE)
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.scripting.heap] id=%s kind=js_estimate "
                    "estimate_bytes=%llu lower_bytes=%llu upper_bytes=%llu\n",
                    id.c_str(),
                    static_cast<unsigned long long>(stats.js_estimate_bytes),
                    static_cast<unsigned long long>(stats.js_range_low_bytes),
                    static_cast<unsigned long long>(stats.js_range_high_bytes));
        };
        try {
            if(script_runtime)
                if(auto const stats=script_runtime->heap_statistics())
                    report("project",*stats);
            if(player_mod_host)
                for(auto const& sample:player_mod_host->heap_samples())
                    report(sample.id,sample.metrics);
        }catch(std::exception const& error) {
            northstarcpp::diagnostics::console::logf(
                "[WARN] [engine.scripting.heap] phase=sample reason=%s\n",
                error.what());
        }
    }

    void refresh_player_mods() noexcept {
        if(!script_assets || !runtime_engine_api_registry)return;
        try {
            auto manifests=player_mods::load_index(*script_assets);
            if(!player_mod_host && manifests.empty())return;
            if(!player_mod_host) {
                player_mods::PlayerModHost::GameBinder binder=
                    [this](ScriptRuntime& runtime,
                           script_extensions::Manifest const&,
                           player_mods::Permissions const& permissions) {
                        if(permissions.scene_read)
                            runtime.bind("engine.game","getControlledActor",
                                [this](std::string_view args)->std::string {
                                    if(args!="[]")
                                        throw std::invalid_argument(
                                            "getControlledActor takes no arguments");
                                    if(!preview)return "null";
                                    auto const index=preview->controlled_index();
                                    if(!index || *index>=preview->scene().objects.size())
                                        return "null";
                                    auto const& actor=preview->scene().objects[*index];
                                    return std::string("{\"id\":\"")+
                                        std::to_string(actor.node.id)+
                                        "\",\"x\":"+std::to_string(actor.position.x)+
                                        ",\"y\":"+std::to_string(actor.position.y)+
                                        ",\"z\":"+std::to_string(actor.position.z)+"}";
                                });
                        if(permissions.input_read)
                            runtime.bind("engine.game","getMoveAxes",
                                [this](std::string_view args)->std::string {
                                    if(args!="[]")
                                        throw std::invalid_argument(
                                            "getMoveAxes takes no arguments");
                                    return std::string("{\"x\":")+
                                        std::to_string(script_move_x)+
                                        ",\"z\":"+std::to_string(script_move_z)+"}";
                                });
                    };
                player_mod_host=std::make_unique<player_mods::PlayerModHost>(
                    runtime_engine_api_registry,std::move(binder));
            }
            auto const identity=file_path.empty()?
                std::string("packaged-runtime"):
                file_path.lexically_normal().generic_string();
            player_mod_host->mount(identity,"gameplay-readonly.v1",
                [this](std::string const& virtual_path)->std::string {
                    if(!script_assets)
                        throw std::runtime_error("Player mod VFS unmounted");
                    auto const size=script_assets->size(virtual_path);
                    if(!size || size>512u*1024u)
                        throw std::length_error("Player mod source is absent or too large");
                    auto const bytes=script_assets->read(virtual_path);
                    if(bytes.size()!=size)
                        throw std::runtime_error("Incomplete Player mod source");
                    return std::string(reinterpret_cast<char const*>(bytes.data()),
                                       bytes.size());
                });
            auto const reloadStarted=Clock::now();
            auto report=player_mod_host->reconcile(manifests);
            auto const reloadMs=std::chrono::duration<double,std::milli>(
                Clock::now()-reloadStarted).count();
            if(report.scripts.updated)
                northstarcpp::diagnostics::console::logf(
                    "[INFO] [engine.player.mods] phase=reconcile updated=%zu installed=%zu rejected=%zu duration_ms=%.3f\n",
                    report.scripts.updated,report.scripts.installed.size(),
                    report.scripts.rejected.size(),reloadMs);
            if(!report.scripts.rejected.empty()) {
                auto const error=report.scripts.rejected.front().error;
                if(error!=player_mod_last_error)
                    northstarcpp::diagnostics::console::logf(
                        "[WARN] [engine.player.mods] phase=reconcile status=partial failures=%zu reason=%s\n",
                        report.scripts.rejected.size(),error.c_str());
                player_mod_last_error=error;
            }else player_mod_last_error.clear();
            if(report.scripts.updated)sample_player_mod_heap();
        }catch(std::exception const& error) {
            if(player_mod_host)player_mod_host->shutdown();
            if(player_mod_last_error!=error.what()) {
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.player.mods] phase=reconcile status=reject reason=%s\n",
                    error.what());
                player_mod_last_error=error.what();
            }
        }
    }

        void notify_script_entities(ScriptRuntime& runtime,char const* event,float dt=-1.f) {
        if (!preview) return;
        auto const& scene=preview->scene();
        // Batch JavaScript event dispatch rather than recompiling an individual
        // V8 script for every resident entity every frame. Each batch is
        // bounded independently of scene size and still uses the neutral ABI.
        std::string batch="[";
        std::size_t count=0;
        auto flush=[&] {
            if (!count) return;
            batch+="]";
            // Keep payload bounded and execute callbacks inside the JS realm,
            // but avoid one new Realm.eval compilation for every entity batch.
            runtime.emit_event("northstar._entityBatch",
                "{\"event\":"+script_json_quote(event)+",\"items\":"+batch+"}");
            batch="[";
            count=0;
        };
        for (std::size_t i=0;i<scene.objects.size();++i) {
            auto const& object=scene.objects[i];
            if (object.node.script.empty() ||
                (dt>=0.f && scene_streaming.world() && !scene_streaming.world()->object_resident(i))) continue;
            if (count) batch+=',';
            batch+=script_object_payload(object,i,dt);
            ++count;
            if (count==256 || batch.size()>=65536) flush();
        }
        flush();
    }

    // Watch only source projects; packaged game scripts are immutable runtime
    // assets, while editor/project source scripts are hot-reloadable.
    bool scripts_changed() {
        if (config.packaged_game || config.archive_path.empty()==false ||
            script_source_root.empty()) return false;
        bool changed=false;
        for (auto& [relative,stamp]:script_file_stamps) {
            std::error_code ec;
            auto next=fs::last_write_time(script_source_root/relative,ec);
            if (ec) next=fs::file_time_type::min();
            if (next!=stamp) { stamp=next; changed=true; }
        }
        return changed;
    }

    void reload_project_scripts() {
        if (!script_runtime) return;
        auto const reload_started=Clock::now();
        // Loading a candidate JS context may invoke engine.animation.play().
        // Preserve the previous animation state so failed hot reload cannot
        // destroy the active gameplay simulation.
        auto old_animations=script_animations
            ? std::make_unique<SceneAnimationPlayer>(*script_animations)
            : nullptr;
        auto old_visuals=script_animation_visuals;
        auto const old_character=script_character;
        auto const old_character_pose=script_character_pose;
        auto const old_character_dirty=script_character_dirty;
        auto const old_character_renderable=script_character_renderable;
        // Candidate start callbacks can issue navigation/group commands before
        // the new JS context is accepted. Keep the prior value-owned state.
        auto old_ai_controllers=script_ai_controllers;
        auto old_npc_groups=npc_groups;
        auto old_npc_group_trails=npc_group_trails;
        // Clearing candidate controllers also removes their mesh overrides.
        // Preserve those maps so rejecting reload cannot lose an existing clip.
        auto old_model_animations=script_model_animations;
        auto old_model_animation_rates=script_model_animation_rates;
        auto const previous_context_epoch=script_context_epoch;
        try {
            script_entry_exists=fs::is_regular_file(script_source_root/"scripts"/"main.js");
            ScriptingOptions scriptOptions;
            if(auto const* timeout=std::getenv("NORTHSTARCPP_QA_SCRIPT_TIMEOUT_MS")) {
                auto const value=std::strtoul(timeout,nullptr,10);
                if(value>=1000ul && value<=60000ul)
                    scriptOptions.timeout_ms=static_cast<std::uint32_t>(value);
            }
            auto fresh=std::make_unique<ScriptRuntime>(scriptOptions);
            configure_script_bindings(*fresh);
            load_script_files(*fresh);
            fresh->emit_event("start");
            notify_script_entities(*fresh,"entity.start");
            auto new_animations=script_animations
                ? std::make_unique<SceneAnimationPlayer>(*script_animations)
                : nullptr;
            // The old context's stop callback can clear native character state.
            // Capture the candidate's resources and pose before stopping the old
            // context, then restore them for the next render frame.
            auto new_character=script_character;
            auto new_character_pose=script_character_pose;
            try {
                notify_script_entities(*script_runtime,"entity.stop");
                script_runtime->emit_event("stop");
            } catch (...) { /* old scripts cannot veto a successful reload */ }
            cleanup_script_spawns(active_script_context_epoch);
            if(auto it=script_binding_leases.find(active_script_context_epoch);
               it!=script_binding_leases.end()) {
                it->second->revoke();
                script_binding_leases.erase(it);
            }
            active_script_context_epoch=script_context_epoch;
            script_character=std::move(new_character);
            script_character_pose=std::move(new_character_pose);
            script_character_renderable=false;
            script_character_dirty=true;
            if (new_animations) *script_animations=std::move(*new_animations);
            script_animation_samples.clear();
            script_animation_visuals.clear();
            script_runtime.swap(fresh);
            script_suspended=false;
            if (script_logger)
                script_logger->info("project.script",
                    "phase=hot_reload status=pass duration_us="+std::to_string(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            Clock::now()-reload_started).count()));
        } catch (std::exception const& e) {
            // Clear live candidate intents before candidate-owned bodies become
            // tombstones. Restored goals are applied again by the next AI tick.
            clear_ai_navigation_runtime();
            script_ai_controllers=std::move(old_ai_controllers);
            npc_groups=std::move(old_npc_groups);
            npc_group_trails=std::move(old_npc_group_trails);
            for(auto& [pawn,npc]:script_ai_controllers) {
                (void)pawn;
                npc.motor_active=false;
                npc.travel_intent={0.f,0.f,0.f};
            }
            script_model_animations=std::move(old_model_animations);
            script_model_animation_rates=std::move(old_model_animation_rates);
            // Provider construction can fail before a new script epoch exists.
            // Preserve the previous active context on that failure path.
            if(script_context_epoch!=previous_context_epoch) {
                cleanup_script_spawns(script_context_epoch);
                if(auto it=script_binding_leases.find(script_context_epoch);
                   it!=script_binding_leases.end()) {
                    it->second->revoke();
                    script_binding_leases.erase(it);
                }
            }
            if (old_animations && script_animations)
                *script_animations=std::move(*old_animations);
            script_animation_visuals=std::move(old_visuals);
            script_character=old_character;
            script_character_pose=old_character_pose;
            script_character_dirty=old_character_dirty;
            script_character_renderable=old_character_renderable;
            // A failed edit must not destroy the currently running context.
            if(script_logger) {
                try {script_logger->error("project.script",
                    "phase=hot_reload status=reject duration_us="+std::to_string(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            Clock::now()-reload_started).count())+
                    " reason="+e.what());}catch(...){}
            }
            OutputDebugStringA(e.what());
            northstarcpp::diagnostics::console::logf("Project script reload rejected: %s\n",e.what());
        }
    }

    void stop_project_scripts() {
        if(player_mod_host) {
            try {player_mod_host->dispatch("northstar.player.stop","null");}
            catch(std::exception const&) {}
            northstarcpp::diagnostics::console::logf(
                "[INFO] [engine.player.mods] phase=shutdown delivered=%llu rejected=%llu\n",
                static_cast<unsigned long long>(player_mod_events_delivered),
                static_cast<unsigned long long>(player_mod_events_rejected));
            player_mod_host->shutdown();
            player_mod_host.reset();
        }
        player_mod_last_error.clear();
        player_mod_events_delivered=player_mod_events_rejected=0;
        clear_ai_navigation_runtime();
        script_audio_cache.clear();
        script_nac_cache.clear();
        try {scene_foliage_audio_.reset(script_voice_audio.get());}
        catch(...) {}
        scene_foliage_audio_warned_=false;
        foliage_canopy_evidence_.reset();
        scene_rain_audio_.reset();
        scene_rain_audio_warned_=false;
        script_voice_audio.reset();
        script_object_colors.clear();
        script_character.reset();
        script_character_pose.reset();
        script_character_renderable=false;
        script_character_dirty=false;
        if(graphics) {
            try { graphics->clear_character(); }
            catch(std::exception const& error) {
                northstarcpp::diagnostics::console::logf("Character cleanup failed: %s\n",error.what());
            }
        }
        script_paused=false;
        script_move_x=script_move_z=0.f;
        if (script_runtime) {
            try {
                notify_script_entities(*script_runtime,"entity.stop");
                script_runtime->emit_event("stop");
            } catch (std::exception const&) {}
        }
        try {cleanup_script_spawns(0);}
        catch(...) {
            clear_ai_navigation_runtime();
            throw;
        }
        // Stop callbacks can still issue native navigation commands. Release
        // their motors and groups too before this scene's bindings are revoked.
        clear_ai_navigation_runtime();
        // Stop event has already completed; all callbacks now become stale.
        for(auto& [epoch,lease]:script_binding_leases) {
            (void)epoch;
            lease->revoke();
        }
        script_binding_leases.clear();
        ++script_scene_generation;
        character_appearance_state->clear();
        active_script_context_epoch=0;
        script_runtime.reset();
        player_action_tracker_.reset(); // No stale airborne state across Play sessions.
        script_animations.reset();
        script_vehicle_rigs.clear();
        script_vehicle_damage.clear();
        script_vehicle_occupant_seats.clear();
        seat_camera_tracking=SeatCameraTracking{};
        script_vehicle_visual_indices.clear();
        script_vehicle_door_visual_indices.clear();
        script_vehicle_visual_followers.clear();
        script_vehicle_targets.clear();
        script_vehicle_road_routes.clear();
        script_road_graph.reset();
        script_vehicle_junctions.clear();
        script_vehicle_ai_lod.clear();
        script_vehicle_native.clear();
        script_vehicle.reset();
        vehicle_before_scratch.clear();
        vehicle_after_scratch.clear();
        vehicle_draw_states_scratch.clear();
        vehicle_audio_evidence_.reset();
        vehicle_visual_scene_scratch=Scene{};
        script_animation_samples.clear();
        script_animation_visuals.clear();
        script_ecs.reset();
        script_assets.reset();
        script_entity_indices.clear();
        script_handle_ids.clear();
        script_file_stamps.clear();
        script_source_root.clear();
        script_entry_exists=false;
        script_suspended=false;
    }

    void load_project_input_actions() {
        script_input_actions_=gameplay::InputActionMap{};
        if(!script_assets)return;
        try {
            auto const bytes=script_assets->size("input/actions.xml");
            if(!bytes)return; // no authored map; use defaults
            if(bytes>65536)throw std::length_error("InputActions asset exceeds 64 KiB");
            auto const raw=script_assets->read("input/actions.xml");
            if(raw.size()!=bytes)throw std::runtime_error("Incomplete input binding asset");
            script_input_actions_=gameplay::parse_input_actions(std::string(
                reinterpret_cast<char const*>(raw.data()),raw.size()));
            northstarcpp::diagnostics::console::logf("[INFO] [engine.input] loaded input/actions.xml\n");
        } catch(std::runtime_error const& error) {
            // Absent input/actions.xml is normal for older projects.
            if(std::string(error.what()).find("Asset not found: input/actions.xml")!=
               std::string::npos)return;
            northstarcpp::diagnostics::console::logf("[WARN] [engine.input] Using default bindings: %s\n",
                error.what());
        } catch(std::exception const& error) {
            northstarcpp::diagnostics::console::logf("[WARN] [engine.input] Ignoring invalid bindings: %s\n",
                error.what());
        }
    }

    void save_project_input_actions() {
        if(config.packaged_game || !config.archive_path.empty() || file_path.empty())
            throw std::runtime_error("Input rebinding persistence requires a writable project");
        auto const root=script_project_root(file_path);
        const auto folder=root/"assets"/"input";
        const auto target=folder/"actions.xml";
        const auto tmp=folder/"actions.xml.tmp";
        if(fs::is_symlink(folder) || fs::is_symlink(target) || fs::is_symlink(tmp))
            throw std::runtime_error("Input action bindings cannot use symbolic links");
        fs::create_directories(folder);
        const auto data=gameplay::serialize_input_actions(script_input_actions_);
        if(data.size()>65536)throw std::length_error("InputActions XML exceeds 64 KiB");
        try {
            std::ofstream output(tmp,std::ios::binary|std::ios::trunc);
            if(!output)throw std::runtime_error("Cannot open InputActions temp file");
            output.write(data.data(),std::streamsize(data.size()));
            output.flush();
            if(!output)throw std::runtime_error("InputActions temp write failed");
            output.close();
#ifdef _WIN32
            if(!MoveFileExW(tmp.c_str(),target.c_str(),
                MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("Cannot atomically replace project input actions");
#else
            fs::rename(tmp,target);
#endif
        } catch(...) {
            std::error_code ignored;
            fs::remove(tmp,ignored);
            throw;
        }
    }

    void initialize_project_scripts() {
        // Initialization may follow a scene replacement without an explicit
        // stop, including a scene that returns early without any scripts.
        clear_ai_navigation_runtime();
        if (!preview || file_path.empty()) return;
        // A new scene invalidates every previous ScriptRuntime lease, even if
        // initialization was requested without an explicit stop message.
        for(auto& [epoch,lease]:script_binding_leases) {
            (void)epoch;
            lease->revoke();
        }
        script_binding_leases.clear();
        bool const archived=!config.archive_path.empty();
        auto const base=archived ? fs::path{} : script_project_root(file_path);
        // The virtual path scripts/... belongs to assets/scripts/... on disk.
        // Older project/scripts directories remain loadable until migration.
        auto const canonical_scripts=base/"assets"/"scripts";
        auto const scripts_source=fs::is_directory(canonical_scripts)?
            base/"assets":base;
        script_assets=std::make_unique<AssetStore>();
        auto const common=discover_shared_assets(config,base);
        // Embedded engine API is available even when no external sharedAssets
        // directory is mounted (standalone exported games).
        if (archived) {
            script_assets->mount_runtime_archives();
            if(!common.empty())script_assets->mount_shared_assets(common);
            script_assets->mount_archive("",config.archive_path,
                config.archive_data.empty() ? config.archive_path : config.archive_data);
            // Missing optional main.js is not a failure; attached entity scripts
            // are still allowed to start without a global entrypoint.
            try {
                auto const bytes=script_assets->size("scripts/main.js");
                if (bytes>NORTHSTAR_SCRIPTING_MAX_SOURCE_BYTES)
                    throw std::length_error("Archived main.js exceeds 1 MiB");
                script_entry_exists=true;
            } catch (std::runtime_error const&) {
                script_entry_exists=false;
            }
        } else {
            auto const entry=scripts_source/"scripts"/"main.js";
            script_entry_exists=fs::is_regular_file(entry);
            if (fs::is_symlink(scripts_source/"scripts") ||
                (script_entry_exists && fs::is_symlink(entry)))
                throw std::runtime_error("Project script paths may not be symbolic links");
            script_assets->mount_project_assets(base,common);
            if (!fps_assets && fs::is_directory(base/"assets")) {
                fps_assets=std::make_unique<AssetManager>();
                fps_assets->mount_project_assets(base,common);
            }
        }
        load_project_input_actions();
        auto const& scene=preview->scene();
        bool attached=false;
        for (auto const& object:scene.objects)
            if (!object.node.script.empty()) attached=true;
        if (!script_entry_exists && !attached && !fps_camera) {
            // A scene without any game camera or attached scripts does not
            // need a persistent V8 instance. All camera-enabled games still
            // receive the engine default root script.
            script_assets.reset();
            return;
        }
        script_animations=std::make_unique<SceneAnimationPlayer>();
        script_vehicle=std::make_unique<VehicleService>();
        northstarcpp::diagnostics::console::logf("[INFO] [engine.vehicle] selected=%s source=%s\n",
            script_vehicle->provider_name().c_str(),script_vehicle->provider_source().c_str());
        // Even if initialize is called without an explicit stop, a new
        // scene cannot inherit stale ECS IDs from the previous scene.
        ++script_scene_generation;
        character_appearance_state->clear();
        script_entity_indices.clear();
        script_handle_ids.clear();
        script_ecs=std::make_unique<EcsWorld>();
        script_ecs->load(scene);
        next_script_spawn_id=0;
        script_spawn_handles.clear();
        script_spawn_owners.clear();
        script_model_visual_modes.clear();
        script_model_look_directions.clear();
        for (std::size_t i=0;i<scene.objects.size();++i)
            if (scene.objects[i].node.id) {
                auto stable=scene.objects[i].node.id;
                script_entity_indices.emplace(stable,i);
                script_handle_ids.emplace(script_ecs->at(i),stable);
            }
        if (!archived) {
            script_source_root=scripts_source;
            auto const entry=scripts_source/"scripts"/"main.js";
            script_file_stamps.emplace(fs::path("scripts/main.js"),
                script_entry_exists ? fs::last_write_time(entry) : fs::file_time_type::min());
            // Track ALL project root script overrides, including file creation
            // and deletion. The hot-reload swap keeps the current context when
            // a malformed author script fails to initialize.
            static constexpr std::array<std::string_view,26> roots={{
                "input/Keys.js", "input/GamepadButtons.js",
                "scene/Entity.js", "scene/Prefab.js",
                "ui/UI.js", "UI.js",
                "character/Character.js", "Character.js",
                "player/playerConfig.js", "playerConfig.js",
                "player/playerActor.js", "playerActor.js",
                "player/playerSession.js", "playerSession.js",
                "camera/playerCamera.js", "playerCamera.js",
                "camera/playerLook.js", "playerLook.js",
                "player/playerMovement.js", "playerMovement.js",
                "character/footsteps.js", "playerFootsteps.js",
                "character/playerCharacter.js", "playerCharacter.js",
                "player/playerInteraction.js", "playerInteraction.js"
            }};
            for(auto name:roots) {
                auto const path=fs::path("scripts")/fs::u8path(name);
                auto const absolute=scripts_source/path;
                if(fs::is_symlink(absolute))
                    throw std::runtime_error("Project root script override cannot be a symbolic link");
                script_file_stamps.emplace(path,fs::is_regular_file(absolute) ?
                    fs::last_write_time(absolute):fs::file_time_type::min());
            }
        }
        for (auto const& object:scene.objects)
            if (!object.node.script.empty()) {
                auto const rel=fs::u8path(object.node.script);
                validate_script_virtual_path(rel);
                if (archived) {
                    auto const bytes=script_assets->size(object.node.script);
                    if (bytes>NORTHSTAR_SCRIPTING_MAX_SOURCE_BYTES)
                        throw std::length_error("Archived entity script exceeds 1 MiB");
                } else {
                    auto const actual=validated_script_file(scripts_source,rel);
                    script_file_stamps.emplace(rel,fs::last_write_time(actual));
                }
            }
        try {
            auto const logging=application_logger_configuration("NorthStarCpp-ProjectScripts");
            script_logging_allowed=logging.enabled;
            if (logging.enabled)
                script_logger=std::make_unique<Logger>(logging.options);
        } catch(std::exception const& e) { OutputDebugStringA(e.what()); }
        ScriptingOptions scriptOptions;
        if(auto const* timeout=std::getenv("NORTHSTARCPP_QA_SCRIPT_TIMEOUT_MS")) {
            auto const value=std::strtoul(timeout,nullptr,10);
            if(value>=1000ul && value<=60000ul)
                scriptOptions.timeout_ms=static_cast<std::uint32_t>(value);
        }
        auto fresh=std::make_unique<ScriptRuntime>(scriptOptions);
        configure_script_bindings(*fresh);
        load_script_files(*fresh);
        fresh->emit_event("start");
        notify_script_entities(*fresh,"entity.start");
        script_runtime=std::move(fresh);
        active_script_context_epoch=script_context_epoch;
        refresh_player_mods();
        sample_player_mod_heap();
        player_mod_heap_probe_last=Clock::now();
    }

    void advance_scene_animations(float dt) {
        if (!script_animations || !preview) return;
        if (!script_paused && !script_suspended) {
            auto const delta=std::clamp(dt,0.f,0.25f);
            script_animations->advance_into(delta,script_animation_samples);
            for (auto const& sample:script_animation_samples) {
                if (sample.scene_index>=preview->scene().objects.size())
                    throw std::runtime_error("Animation references stale scene object");
                // Timeline continues offscreen, but no physical relocation or
                // render override is submitted for a partition-unloaded cell.
                if (scene_streaming.world() && !scene_streaming.world()->object_resident(sample.scene_index))
                    continue;
                auto const& obj=preview->scene().objects[sample.scene_index];
                if (obj.node.id!=sample.entity_id || obj.mass!=0.f || scene_pawn::is_pawn(preview->scene(),obj))
                    throw std::runtime_error("Animated scene object topology changed");
                if (std::abs(obj.position.x-sample.position.x)>0.00001f ||
                    std::abs(obj.position.y-sample.position.y)>0.00001f ||
                    std::abs(obj.position.z-sample.position.z)>0.00001f) {
                    preview->move_static(sample.scene_index,sample.position);
                    if (script_ecs && sample.scene_index<script_ecs->size()) {
                        NsPosition next{sample.position.x,sample.position.y,sample.position.z};
                        script_ecs->set_component(script_ecs->at(sample.scene_index),
                                                  NS_COMPONENT_POSITION,&next,sizeof(next));
                    }
                }
                // Visual rotation and scale do not change collision shapes until
                // the physics-provider transform/shape ABI is extended.
                script_animation_visuals.insert_or_assign(sample.scene_index,sample);
            }
        }
    }

    void apply_scene_animation_visuals(Scene& visual) const {
        for (auto const& entry:script_animation_visuals) {
            auto const index=entry.first;
            if (index>=visual.objects.size()) continue;
            auto& object=visual.objects[index];
            object.node.rotation=entry.second.rotation;
            object.node.scale=entry.second.scale;
        }
    }
