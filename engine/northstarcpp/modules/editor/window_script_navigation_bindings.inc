// Public native navigation bindings. Included by configure_script_bindings().
// The SDK keeps IDs as decimal strings; validate the same full uint64 contract.
        const auto navigation_pawn_id=[](std::string const& value)->std::uint64_t {
            if(value.empty() || value.size()>20 || value.front()=='0' ||
               value.find_first_not_of("0123456789")!=std::string::npos ||
               (value.size()==20 && value>"18446744073709551615"))
                throw std::invalid_argument("Navigation requires a stable positive Pawn ID");
            return std::stoull(value);
        };
        runtime.bind("engine.ai.navigation","moveTo",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=4 || !preview || !preview->supports_ai_motor() || !scripted_game)
                throw std::invalid_argument("ai.moveTo(pawnId,x,y,z) requires Jolt AI motor");
            const auto pawn=navigation_pawn_id(args[0]);
            const Vector3 desired{static_cast<float>(script_number(args[1])),
                static_cast<float>(script_number(args[2])),static_cast<float>(script_number(args[3]))};
            if(!std::isfinite(desired.x) || !std::isfinite(desired.y) || !std::isfinite(desired.z))
                throw std::invalid_argument("AI destination must be finite");
            if(pawn==preview->controlled_entity() || !ai_pawn_alive(pawn))
                throw std::invalid_argument("AI target must be a live unpossessed Pawn");
            if(script_ai_controllers.size()>=256 && !script_ai_controllers.count(pawn))
                throw std::length_error("Too many active AI controllers");
            auto it=script_ai_controllers.find(pawn);
            if(it==script_ai_controllers.end())
                it=script_ai_controllers.emplace(pawn,make_ai_controller(pawn)).first;
            // A leader's own move command drives its formation. An individual
            // follower command explicitly detaches that follower first.
            if(npc_groups.slot(pawn))npc_groups.remove_member(pawn);
            synchronize_ai_groups();
            auto& npc=it->second;
            if(npc.controller.move_to(desired)) {
                stop_ai_motor(pawn,npc);
                npc.reset_route();
            }
            return std::string("true");
        });
        runtime.bind("engine.ai.navigation","setGroup",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(!preview || !preview->supports_ai_motor() || !scripted_game ||
               args.size()<3 || args.size()>3+navigation::max_formation_followers)
                throw std::invalid_argument("setGroup requires a leader and up to eight followers");
            const auto leader=navigation_pawn_id(args[0]);
            navigation::Formation shape;
            if(args[1]=="column")shape=navigation::Formation::Column;
            else if(args[1]=="pairs")shape=navigation::Formation::Pairs;
            else if(args[1]=="wedge")shape=navigation::Formation::Wedge;
            else throw std::invalid_argument("Unknown NPC formation");
            const auto spacing=static_cast<float>(script_number(args[2]));
            std::vector<std::uint64_t> followers;
            for(std::size_t i=3;i<args.size();++i) {
                const auto pawn=navigation_pawn_id(args[i]);
                if(pawn==preview->controlled_entity() || !ai_pawn_alive(pawn))
                    throw std::invalid_argument("Group followers must be live NPC Pawns");
                followers.push_back(pawn);
            }
            if(!followers.empty() && !ai_pawn_alive(leader))
                throw std::invalid_argument("Group leader must be a live Pawn");
            synchronize_ai_groups();
            // Validate membership and prepare every controller before publishing.
            // A rejected roster leaves the existing group and routes intact.
            auto replacement=npc_groups;
            replacement.set_group(leader,followers,shape,spacing);
            decltype(script_ai_controllers) added;
            for(auto pawn:followers)
                if(!script_ai_controllers.count(pawn))added.emplace(pawn,make_ai_controller(pawn));
            if(script_ai_controllers.size()+added.size()>256)
                throw std::length_error("Too many active AI controllers");
            script_ai_controllers.reserve(script_ai_controllers.size()+added.size());
            script_ai_controllers.merge(added);
            npc_groups=std::move(replacement);
            synchronize_ai_groups();
            return std::string("true");
        });
        runtime.bind("engine.ai.navigation","getGroup",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)throw std::invalid_argument("ai.getGroup(pawnId)");
            const auto pawn=navigation_pawn_id(args[0]);
            synchronize_ai_groups();
            auto const* group=npc_groups.find(pawn);
            if(!group)return std::string("null");
            auto const shape=group->shape==navigation::Formation::Pairs?"pairs":
                group->shape==navigation::Formation::Wedge?"wedge":"column";
            std::string result="{\"leader\":"+script_json_quote(std::to_string(group->leader))+
                ",\"followers\":[";
            for(std::size_t i=0;i<group->followers.size();++i) {
                if(i)result+=',';
                result+=script_json_quote(std::to_string(group->followers[i]));
            }
            return result+"],\"formation\":"+script_json_quote(shape)+
                ",\"spacing\":"+std::to_string(group->spacing)+"}";
        });
        runtime.bind("engine.ai.navigation","removeFromGroup",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)throw std::invalid_argument("ai.removeFromGroup(pawnId)");
            const auto pawn=navigation_pawn_id(args[0]);
            synchronize_ai_groups();
            const bool removed=npc_groups.remove_member(pawn);
            synchronize_ai_groups();
            return std::string(removed?"true":"false");
        });
        runtime.bind("engine.ai.navigation","disbandGroup",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)throw std::invalid_argument("ai.disbandGroup(pawnId)");
            const auto pawn=navigation_pawn_id(args[0]);
            synchronize_ai_groups();
            const bool removed=npc_groups.disband(pawn);
            synchronize_ai_groups();
            return std::string(removed?"true":"false");
        });
        runtime.bind("engine.ai.navigation","stop",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1 || !preview)throw std::invalid_argument("ai.stop(pawnId)");
            const auto pawn=navigation_pawn_id(args[0]);
            if(npc_groups.slot(pawn))npc_groups.remove_member(pawn);
            synchronize_ai_groups();
            auto it=script_ai_controllers.find(pawn);
            if(it==script_ai_controllers.end())return std::string("false");
            stop_ai_motor(pawn,it->second);
            it->second.reset_route();
            it->second.controller.stop();
            return std::string("true");
        });
        runtime.bind("engine.ai.navigation","status",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)throw std::invalid_argument("ai.status(pawnId)");
            const auto pawn=navigation_pawn_id(args[0]);
            synchronize_ai_groups();
            auto const it=script_ai_controllers.find(pawn);
            if(it==script_ai_controllers.end() || !ai_pawn_alive(pawn) ||
               pawn==preview->controlled_entity())
                return std::string("{\"state\":\"idle\",\"hasGoal\":false,\"partial\":false,"
                    "\"waypointIndex\":0,\"waypointCount\":0,\"goal\":null}");
            auto const& npc=it->second;
            const bool goal=npc.controller.has_goal();
            auto const state=script_paused || script_vehicle_occupant_seats.count(pawn)?"paused":
                !goal?(npc.arrived?"arrived":"idle"):
                npc.route_failed || npc.steering_blocked?"blocked":
                npc.motor_active && !npc.path.empty()?"moving":"waiting";
            std::string target="null";
            if(goal) {
                auto const at=npc.controller.goal();
                target="{\"x\":"+std::to_string(at.x)+",\"y\":"+std::to_string(at.y)+
                    ",\"z\":"+std::to_string(at.z)+"}";
            }
            return std::string("{\"state\":")+script_json_quote(state)+
                ",\"hasGoal\":"+(goal?"true":"false")+
                ",\"partial\":"+(npc.route_partial?"true":"false")+
                ",\"waypointIndex\":"+std::to_string(std::min(npc.path_cursor,npc.path.size()))+
                ",\"waypointCount\":"+std::to_string(npc.path.size())+",\"goal\":"+target+"}";
        });
        runtime.bind("engine.ai.navigation","isMoving",[this,navigation_pawn_id](std::string_view json) {
            auto const args=script_args(json);
            if(args.size()!=1)throw std::invalid_argument("ai.isMoving(pawnId)");
            const auto pawn=navigation_pawn_id(args[0]);
            synchronize_ai_groups();
            auto const it=script_ai_controllers.find(pawn);
            // Preserve the established query: an outstanding command includes
            // waiting/replanning. status() distinguishes actual motor movement.
            return std::string(it!=script_ai_controllers.end() && ai_pawn_alive(pawn) &&
                pawn!=preview->controlled_entity() &&
                it->second.controller.has_goal()?"true":"false");
        });
