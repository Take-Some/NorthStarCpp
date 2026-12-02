// NPC Controller to Jolt Motor integration.
    // Explicit game-AI movement runs on the physics owner thread. NPCs are
    // separate Jolt dynamic bodies; no extra ECS entity is created or teleported.
    bool ai_pawn_alive(std::uint64_t pawn) const {
        if(!preview || !gameplay::valid_controller_pawn(preview->scene(),pawn))
            return false;
        auto const index=gameplay::entity_index(preview->scene(),pawn);
        return index && (*index<preview->authored_object_count() ||
                         preview->runtime_alive(*index));
    }

    void stop_ai_motor(std::uint64_t pawn,NpcRuntime& npc) {
        if(npc.motor_active && ai_pawn_alive(pawn) &&
           pawn!=preview->controlled_entity())
            preview->clear_ai_move_intent(pawn);
        npc.motor_active=false;
        npc.travel_intent={0.f,0.f,0.f};
        npc.steering_blocked=false;
    }

    bool ai_navigation_segment_blocked(Vector3 from,Vector3 to,
        navigation::NavigationAgent const& agent,std::size_t object_index) const {
        for(std::size_t probe=0;probe<agent.probe_count;++probe) {
            const auto offset=agent.probe_offsets[probe];
            auto const hit=preview->sweep_sphere(
                {from.x+offset.x,from.y+offset.y,from.z+offset.z},
                {to.x+offset.x,to.y+offset.y,to.z+offset.z},
                agent.radius,object_index);
            if(hit && hit->response==2u &&
               navigation::navigation_sweep_blocked(hit->fraction))return true;
        }
        return false;
    }

    void clear_ai_navigation_runtime() {
        for(auto& [pawn,npc]:script_ai_controllers) {
            try {stop_ai_motor(pawn,npc);}
            catch(std::exception const& error) {
                northstarcpp::diagnostics::console::logf(
                    "[WARN] [engine.ai] Motor cleanup: %s\n",error.what());
            }
            if(npc.mesh_id)script_model_animations.erase(npc.mesh_id);
        }
        script_ai_controllers.clear();
        npc_groups.clear();
        npc_group_trails.clear();
        npc_navigation_work.reset();
        npc_crowd_neighborhood.clear();
        npc_controller_event_scratch.clear();
    }

    // Membership is the authority; cached per-Pawn slots are derived from it.
    // Reconcile before walking or answering a query so despawns, possession
    // changes and leader replacement cannot leave stale follower commands.
    void synchronize_ai_groups() {
        if(!preview) {
            npc_groups.clear();
            npc_group_trails.clear();
            return;
        }
        const auto player=preview->controlled_entity();
        if(npc_groups.slot(player))npc_groups.remove_member(player);
        npc_groups.reconcile([&](std::uint64_t pawn){return ai_pawn_alive(pawn);});
        for(auto& [pawn,npc]:script_ai_controllers) {
            auto next=npc_groups.slot(pawn);
            const bool unchanged=next && npc.follow &&
                next->leader==npc.follow->leader && next->index==npc.follow->index &&
                next->shape==npc.follow->shape && next->spacing==npc.follow->spacing;
            if(unchanged || (!next && !npc.follow))continue;
            stop_ai_motor(pawn,npc);
            npc.follow=next;
            npc.controller.stop();
            npc.reset_route();
        }
        for(auto it=npc_group_trails.begin();it!=npc_group_trails.end();) {
            auto const* group=npc_groups.find(it->first);
            if(!group || group->leader!=it->first || group->shape!=navigation::Formation::Column)
                it=npc_group_trails.erase(it);
            else ++it;
        }
    }

    float ai_leader_yaw(SceneObject const& leader) const {
        if(leader.node.id==preview->controlled_entity())return script_yaw;
        auto const it=script_ai_controllers.find(leader.node.id);
        return it!=script_ai_controllers.end() && it->second.have_visual_yaw?
            it->second.visual_yaw:leader.node.rotation.y*.017453292519943295f;
    }

    void sample_ai_group_trails(Scene const& scene) {
        for(auto const& group:npc_groups.groups()) {
            if(group.shape!=navigation::Formation::Column)continue;
            auto const index=gameplay::entity_index(scene,group.leader);
            if(!index)continue;
            auto const& leader=scene.objects[*index];
            npc_group_trails[group.leader].sample(
                group.leader,leader.position,ai_leader_yaw(leader));
        }
    }

    NpcRuntime make_ai_controller(std::uint64_t pawn) {
        NpcRuntime npc;
        auto const& scene=preview->scene();
        npc.controller.possess(scene,pawn);
        if(auto const layout=player_blueprint::layout(scene,pawn);layout && layout->mesh) {
            npc.mesh_id=layout->mesh;
            npc.animation.emplace(player_blueprint::animation(scene,layout->mesh));
        }
        return npc;
    }

    void update_follower(NpcRuntime& npc,Scene const& scene,Vector3 position,float seconds) {
        auto& follow=*npc.follow;
        auto index=follow.leader_index;
        if(index>=scene.objects.size() || scene.objects[index].node.id!=follow.leader) {
            index=gameplay::entity_index(scene,follow.leader).value_or(scene.objects.size());
            follow.leader_index=index;
        }
        if(index==scene.objects.size() || !player_character::has_pawn(scene,follow.leader)) {
            npc.follow.reset();
            npc.controller.stop();
            npc.reset_route();
            return;
        }
        auto const& leader=scene.objects[index];
        const float yaw=ai_leader_yaw(leader);
        Vector3 slot=follow.destination(leader.position,yaw);
        if(follow.shape==navigation::Formation::Column) {
            auto const trail=npc_group_trails.find(follow.leader);
            if(trail!=npc_group_trails.end())
                slot=trail->second.destination(float(follow.index+1)*follow.spacing);
        }
        // Count time spent on a usable path, not time spent waiting for a
        // NavMesh budget. A moving leader cannot starve the follower's route.
        if(!npc.path.empty())
            npc.follow_travel_seconds=std::min(1.f,npc.follow_travel_seconds+seconds);
        const bool idle_route=npc.path.empty() && !npc.navmesh && npc.replanning_delay<=0.f;
        if(navigation::refresh_formation_goal(slot,position,npc.controller.goal(),
                npc.controller.has_goal(),npc.navmesh.has_value(),
                idle_route?1.f:npc.follow_travel_seconds) &&
           npc.controller.move_to(slot,.4f))
            npc.reset_route();
    }

    void snapshot_ai_crowd(Scene const& scene) {
        npc_crowd_neighborhood.clear();
        for(std::size_t i=0;i<scene.objects.size();++i) {
            if(i>=preview->authored_object_count() && !preview->runtime_alive(i))continue;
            auto const& body=scene.objects[i];
            const bool vehicle=script_vehicle_native.count(
                static_cast<std::uint32_t>(i))!=0;
            if((body.mass<=0.f && !vehicle)||!body.node.id)continue;
            navigation::CrowdObstacle entry;
            entry.id=body.node.id;
            entry.position=body.position;
            entry.radius=std::clamp(body.size*.44f,.35f,vehicle?3.2f:1.1f);
            if(!vehicle) {
                const auto agent=navigation::navigation_agent(scene,body);
                if(agent.supported)entry.radius=agent.crowd_radius;
            }
            const auto other=script_ai_controllers.find(body.node.id);
            entry.cooperative=other!=script_ai_controllers.end();
            if(vehicle) {
                try {
                    auto const pose=preview->native_vehicle_pose(i);
                    entry.position={pose.x,pose.y,pose.z};
                    entry.velocity={pose.linear_velocity[0],0.f,
                                    pose.linear_velocity[2]};
                } catch(std::exception const&) {continue;}
            } else if(entry.cooperative) {
                entry.velocity=other->second.measured_velocity;
            }
            const auto measured=std::hypot(
                entry.velocity.x,entry.velocity.z);
            if(!std::isfinite(measured))continue;
            if(measured>45.f) {
                entry.velocity.x*=45.f/measured;
                entry.velocity.z*=45.f/measured;
            }
            npc_crowd_neighborhood.add(entry);
        }
        if(script_ai_controllers.size()>1)npc_crowd_neighborhood.index();
    }

    void update_ai_motors(float seconds) {
        if(!preview || !std::isfinite(seconds) || seconds<=0.f ||
           !preview->supports_ai_motor())return;
        synchronize_ai_groups();
        if(script_ai_controllers.empty())return;
        auto const& scene=preview->scene();
        sample_ai_group_trails(scene);
        npc_navigation_work.begin_tick();
        bool crowd_snapshotted=false;
        auto& possession_events=npc_controller_event_scratch;
        possession_events.clear();
        auto collect_events=[&](std::uint64_t id,gameplay::AIController& controller) {
            while(auto e=controller.poll_possession_event())
                possession_events.emplace_back(id,*e);
        };
        for(auto it=script_ai_controllers.begin();it!=script_ai_controllers.end();) {
            auto const pawn=it->first;
            auto& npc=it->second;
            npc.controller.reconcile(scene);
            if(!ai_pawn_alive(pawn))npc.controller.unpossess();
            // Player takeover ends the NPC controller lifetime, not the Pawn.
            if(pawn==preview->controlled_entity() && npc.controller.possessed())
                npc.controller.unpossess();
            collect_events(pawn,npc.controller);
            if(!npc.controller.possessed() || pawn==preview->controlled_entity()) {
                if(npc.motor_active && pawn!=preview->controlled_entity() &&
                   gameplay::entity_index(scene,pawn)) {
                    try {preview->clear_ai_move_intent(pawn);}
                    catch(std::exception const& error) {
                        northstarcpp::diagnostics::console::logf("[WARN] [engine.ai] Stale motor: %s\n",error.what());
                    }
                }
                it=script_ai_controllers.erase(it);
                continue;
            }
            auto const index=gameplay::entity_index(scene,pawn);
            // Seated NPCs have no independent world-space walking command.
            // Keep the AI controller alive for resumption after release.
            if(script_vehicle_occupant_seats.count(pawn)) {
                stop_ai_motor(pawn,npc);
                npc.reset_route();
                ++it;
                continue;
            }
            if(index && npc.follow)update_follower(npc,scene,scene.objects[*index].position,seconds);
            const bool pursuing=npc.controller.has_goal();
            auto intent=npc.controller.next_intent(scene);
            if(!index || intent.arrived) {
                stop_ai_motor(pawn,npc);
                npc.arrived=index && (pursuing || npc.arrived);
                npc.navmesh.reset();
                npc.path.clear();
                npc.path_cursor=0;
                npc.route_partial=false;
                ++it;
                continue;
            }
            const auto& position=scene.objects[*index].position;
            const auto agent=navigation::navigation_agent(scene,scene.objects[*index]);
            if(!agent.supported) {
                stop_ai_motor(pawn,npc);
                npc.path.clear();
                npc.path_cursor=0;
                npc.navmesh.reset();
                npc.route_partial=false;
                npc.route_failed=true;
                npc.replanning_delay=6.f;
                ++it;
                continue;
            }
            // External teleports invalidate the old route before it can pull
            // the Pawn back toward waypoints from its previous location.
            if(npc.have_previous && std::hypot(position.x-npc.previous_position.x,
                    position.y-npc.previous_position.y,position.z-npc.previous_position.z)>8.f) {
                stop_ai_motor(pawn,npc);
                npc.reset_route();
                npc.have_previous=false;
            }
            npc.replanning_delay=std::max(0.f,npc.replanning_delay-seconds);
            if(npc.path.empty() && npc.replanning_delay<=0.f && !npc.route_failed)
                npc_navigation_work.add({pawn,*index,npc.navmesh && npc.navmesh->ready()});
            // A missing/unwalkable floor is a safe stop, not a fallback to
            // blind forward movement or per-frame Pawn teleports.
            if(npc.path.empty()) {
                stop_ai_motor(pawn,npc);
                if(npc.route_failed && npc.replanning_delay<=0.f)
                    npc.route_failed=false;
                ++it;
                continue;
            }
            npc.path_cursor=navigation::advance_waypoint_cursor(position,npc.path,
                npc.path_cursor,npc.route_partial,[&](Vector3 from,Vector3 to) {
                    return ai_navigation_segment_blocked(from,to,agent,*index);
                });
            if(npc.path_cursor>=npc.path.size()) {
                npc.path.clear();
                npc.path_cursor=0;
                npc.navmesh.reset();
                npc.route_partial=false;
                stop_ai_motor(pawn,npc);
                ++it;
                continue;
            }
            auto const& waypoint=npc.path[npc.path_cursor];
            const float remaining=std::hypot(waypoint.x-position.x,
                                             waypoint.z-position.z);
            if(remaining>.001f) {
                intent.direction.x=(waypoint.x-position.x)/remaining;
                intent.direction.z=(waypoint.z-position.z)/remaining;
            } else intent.direction={0.f,0.f,0.f};
            const auto motor=gameplay::motor_settings(scene,pawn);
            const float pace=npc.follow?navigation::formation_speed(motor.walk_speed,
                motor.run_speed,intent.distance,npc.follow->spacing):motor.walk_speed;
            const float cruise=std::clamp(pace,.1f,12.f);
            // Slow for a retained corner as well as the final goal, so the
            // native motor's inertia cannot carry the Pawn past its safe turn.
            const float speed=navigation::arrival_speed(cruise,remaining,seconds);
            if(!crowd_snapshotted) {
                snapshot_ai_crowd(scene);
                crowd_snapshotted=true;
            }
            // Check immediate geometry before forwarding the steering intent to Jolt.
            const float distance=navigation::waypoint_lookahead(remaining,speed);
            auto const blocked=[&](float x,float z) {
                for(std::size_t probe=0;probe<agent.probe_count;++probe) {
                    auto offset=agent.probe_offsets[probe];
                    // Keep the immediate steering probe's existing step
                    // clearance while using the Pawn's actual collider radius.
                    offset.y=std::max(offset.y,.70f);
                    const Vector3 eye{position.x+offset.x,position.y+offset.y,
                                      position.z+offset.z};
                    auto const hit=preview->sweep_sphere(eye,
                        {eye.x+x*distance,eye.y,eye.z+z*distance},agent.radius,*index);
                    if(hit && hit->response==2u &&
                       navigation::navigation_sweep_blocked(hit->fraction) &&
                       (navigation::blocks_horizontal_steering(hit->normal,x,z) ||
                        hit->normal.y<-.55f))return true;
                }
                return false;
            };
            auto const crowd=npc_crowd_neighborhood.steer(
                pawn,position,intent.direction,speed,agent.crowd_radius);
            auto x=crowd.direction.x,z=crowd.direction.z;
            const float motor_speed=speed*crowd.velocity_scale;
            if(motor_speed>0.f && blocked(x,z)) {
                if(crowd.close_neighbors==0 && !blocked(-z,x)) {
                    const float previous_x=x;
                    x=-z;
                    z=previous_x;
                } else if(crowd.close_neighbors==0 && !blocked(z,-x)) {
                    const float previous_x=x;
                    x=z;
                    z=-previous_x;
                } else {
                    x=z=0.f;
                }
            }
            npc.steering_blocked=motor_speed<=.001f || std::hypot(x,z)<.001f;
            npc.travel_intent={x*crowd.velocity_scale,0.f,z*crowd.velocity_scale};
            preview->set_ai_move_intent(pawn,x,z,motor_speed);
            npc.motor_active=true;
            ++it;
        }
        advance_ai_navigation(scene);
        // Emit only after iterators are released: callbacks may create NPCs.
        if(script_runtime && !script_suspended) {
            for(auto const& [owner,e]:possession_events) {
                auto name=e.kind==gameplay::PossessionEventKind::OnPossess?
                    "ai.OnPossess":"ai.OnUnPossess";
                auto payload=std::string("{\"controllerPawn\":")+
                    script_json_quote(std::to_string(owner))+
                    ",\"pawn\":"+script_json_quote(std::to_string(e.pawn))+
                    ",\"otherPawn\":"+script_json_quote(std::to_string(e.other_pawn))+
                    ",\"revision\":"+std::to_string(e.revision)+"}";
                try {script_runtime->emit_event(name,payload);}
                catch(std::exception const& error) {
                    northstarcpp::diagnostics::console::logf("[WARN] [engine.ai] %s: %s\n",
                        name,error.what());
                }
            }
        }
    }
    void advance_ai_navigation(Scene const& scene) {
        auto fail=[](NpcRuntime& npc) {
            npc.navmesh.reset();
            npc.path.clear();
            npc.path_cursor=0;
            npc.route_partial=false;
            npc.route_failed=true;
            npc.route_failures=std::min(4u,npc.route_failures+1);
            npc.replanning_delay=1.5f*float(npc.route_failures);
        };
        npc_navigation_work.run(
            [&](navigation::NavigationWorkBudget::Job const& job,std::size_t cells) {
                auto& npc=script_ai_controllers.at(job.pawn);
                auto const index=job.object_index;
                try {
                    if(!npc.navmesh) {
                        navigation::NavSettings settings;
                        settings.cell_size=.95f;
                        settings.padding=4.f;
                        settings.max_side=44;
                        npc.navmesh.emplace(settings);
                        if(!npc.navmesh->begin_build(scene.objects[index].position,
                                                     npc.controller.goal())) {
                            fail(npc);
                            return false;
                        }
                    }
                    return npc.navmesh->advance_build(
                        [&](float px,float pz,float probe)->std::optional<navigation::NavSurface> {
                            constexpr float up=1.3f,down=2.f;
                            auto hit=preview->raycast_channel(
                                {px,probe+up,pz},{px,probe-down,pz},2u,false,index);
                            if(!hit || hit->response!=2u || hit->normal.y<.70f ||
                               !std::isfinite(hit->fraction))
                                return std::nullopt;
                            if(hit->object_index<scene.objects.size() &&
                               scene.objects[hit->object_index].mass>0.f)
                                return std::nullopt;
                            return navigation::NavSurface{
                                probe+up-(up+down)*hit->fraction,hit->normal};
                        },cells);
                } catch(std::exception const& error) {
                    northstarcpp::diagnostics::console::logf("[WARN] [engine.ai] NavMesh raster failed: %s\n",error.what());
                    fail(npc);
                    return false;
                }
            },
            [&](navigation::NavigationWorkBudget::Job const& job) {
                auto& npc=script_ai_controllers.at(job.pawn);
                auto const index=job.object_index;
                try {
                    const auto agent=navigation::navigation_agent(scene,scene.objects[index]);
                    if(!agent.supported) {
                        fail(npc);
                        return;
                    }
                    auto route=npc.navmesh->route(scene.objects[index].position,
                        npc.controller.goal(),[&](Vector3 from,Vector3 to) {
                            // RuntimeNavMesh supplies floor positions raised
                            // by .55m. Restore feet for the same clearance
                            // query used when advancing between waypoints.
                            from.y-=.55f;
                            to.y-=.55f;
                            return ai_navigation_segment_blocked(from,to,agent,index);
                        });
                    if(!route.can_advance()) {
                        fail(npc);
                        return;
                    }
                    npc.path=std::move(route.waypoints);
                    npc.path_cursor=0;
                    npc.route_partial=route.status==navigation::NavRoute::Status::Partial;
                    npc.route_failed=false;
                    npc.route_failures=0;
                    npc.steering_blocked=false;
                    npc.navmesh.reset();
                } catch(std::exception const& error) {
                    northstarcpp::diagnostics::console::logf("[WARN] [engine.ai] NavMesh route failed: %s\n",error.what());
                    fail(npc);
                }
            });
    }
    // Temporary render-only yaw. Jolt retains the upright capsule's
    // original physical orientation and authoritative collision response.
    void apply_ai_visual_facing(Scene& visual) const {
        for(auto const& [pawn,npc]:script_ai_controllers) {
            if(!ai_pawn_alive(pawn))continue;
            if(script_vehicle_occupant_seats.count(pawn))continue;
            if(npc.have_visual_yaw && std::isfinite(npc.visual_yaw)) {
                gameplay::apply_npc_visual_yaw(preview->scene(),visual,
                    pawn,npc.mesh_id,npc.visual_yaw);
            }
            if(npc.mesh_id && !npc.locomotion_clip.empty()) {
                auto override_clip=script_model_animations.find(npc.mesh_id);
                visual.components.push_back({npc.mesh_id,"engine.model.animation",1,
                    override_clip==script_model_animations.end()
                        ? npc.locomotion_clip : override_clip->second});
            }
        }
    }
    void update_ai_animations(float seconds) {
        if(!preview || !std::isfinite(seconds) || seconds<=0.f)return;
        auto const& scene=preview->scene();
        for(auto& [pawn,npc]:script_ai_controllers) {
            // Possession-event callbacks can despawn a Pawn after the motor
            // loop has released its iterators and before this animation pass.
            if(!ai_pawn_alive(pawn))continue;
            auto index=gameplay::entity_index(scene,pawn);
            if(!index)continue;
            if(script_vehicle_occupant_seats.count(pawn)) {
                npc.have_previous=false;
                npc.motion.reset();
                continue;
            }
            auto const& at=scene.objects[*index].position;
            // Capture displacement after Jolt advances. The next steering tick
            // reads this velocity snapshot before the following physics step.
            npc.measured_velocity={0.f,0.f,0.f};
            if(npc.have_previous)
                npc.measured_velocity={(at.x-npc.previous_position.x)/seconds,0.f,
                                       (at.z-npc.previous_position.z)/seconds};
            float speed=std::hypot(npc.measured_velocity.x,npc.measured_velocity.z);
            if(!std::isfinite(speed)) {
                npc.measured_velocity={0.f,0.f,0.f};
                speed=0.f;
            }
            if(npc.motor_active && npc.have_previous && speed<.09f)
                npc.stall_seconds+=std::min(seconds,.10f);
            else if(speed>.18f || !npc.motor_active)
                npc.stall_seconds=0.f;
            if(npc.stall_seconds>1.4f) {
                stop_ai_motor(pawn,npc);
                npc.path.clear(); // dynamic obstacle or changed scenery: replan
                npc.path_cursor=0;
                npc.navmesh.reset();
                npc.route_partial=false;
                npc.route_failed=false;
                npc.replanning_delay=.20f;
                npc.stall_seconds=0.f;
            }
            if(npc.have_previous && speed>.12f && speed<20.f) {
                const float desired=std::atan2(npc.measured_velocity.x,
                                               npc.measured_velocity.z);
                if(!npc.have_visual_yaw) {
                    npc.visual_yaw=desired;
                    npc.have_visual_yaw=true;
                } else {
                    constexpr float two_pi=6.2831853071795864769f;
                    const float delta=std::remainder(
                        desired-npc.visual_yaw,two_pi);
                    const float weight=1.f-std::exp(
                        -std::min(seconds,.12f)*9.f);
                    constexpr float max_lag=two_pi/8.f;
                    npc.visual_yaw=std::remainder(desired-
                        std::clamp(delta*(1.f-weight),-max_lag,max_lag),two_pi);
                }
            }
            npc.previous_position=at;
            npc.have_previous=true;
            bool grounded=at.y>=-.1f && at.y<.14f;
            auto ground=preview->sweep_sphere(
                {at.x,at.y+.25f,at.z},{at.x,at.y-.35f,at.z},.12f,*index);
            grounded|=ground && ground->normal.y>.55f;
            auto transitions=npc.motion.step(pawn,at.x,at.y,at.z,grounded,seconds);
            if(npc.motor_active && script_runtime && !script_suspended) {
                if(auto obstacle=npc.motion.obstacle(npc.travel_intent.x,npc.travel_intent.z,
                    [&](float x,float z){return character_obstacle(at,*index,x,z);}))
                    transitions.push_back(*obstacle);
            }
            npc_character_actions_.insert(npc_character_actions_.end(),
                transitions.begin(),transitions.end());
            if(!npc.animation)continue;
            npc.animation->advance(std::min(seconds,.25f),speed,grounded,
                std::string_view(npc.motion.motion().state)=="jumping");
            if(npc.mesh_id) {
                auto const& clip=npc.animation->sample().clip;
                npc.locomotion_clip=clip;
            }
        }
    }
