// Provider-neutral Flecs service adapter for an exclusive rebase barrier.
// Does not move Jolt bodies or publish a WorldOrigin revision on its own.
#pragma once
#include <northstarcpp/ecs.hpp>
#include <northstarcpp/core/world_rebase.hpp>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace northstarcpp::core {
inline math::RebaseParticipant make_ecs_rebase_participant(EcsWorld& ecs) {
    struct Saved {
        NsEntity entity{};
        SceneObject authored{};
    };
    auto saved=std::make_shared<std::vector<Saved>>();
    for(auto entity:ecs.entities())saved->push_back({entity,ecs.object(entity)});
    return {"ECS",
        [&ecs,saved](math::RebasePlan const& p) {
            if(!math::finite(p.local_shift) || ecs.size()!=saved->size())
                return false;
            constexpr double limit=1000000.0;
            for(auto const& item:*saved) {
                if(!ecs.alive(item.entity))return false;
                const auto current=ecs.object(item.entity).position;
                const auto old=item.authored.position;
                if(current.x!=old.x||current.y!=old.y||current.z!=old.z)
                    return false; // no concurrent transform mutations
                for(auto const value:{
                    double(old.x)+p.local_shift.x,
                    double(old.y)+p.local_shift.y,
                    double(old.z)+p.local_shift.z})
                    if(!std::isfinite(value)||std::abs(value)>limit)
                        return false;
            }
            return true;
        },
        [&ecs,saved](math::RebasePlan const& p) {
            for(auto const& item:*saved) {
                auto updated=item.authored;
                updated.position.x=float(double(updated.position.x)+p.local_shift.x);
                updated.position.y=float(double(updated.position.y)+p.local_shift.y);
                updated.position.z=float(double(updated.position.z)+p.local_shift.z);
                ecs.update(item.entity,updated);
            }
            return true;
        },
        [&ecs,saved](math::RebasePlan const&) {
            for(auto const& item:*saved)
                if(ecs.alive(item.entity))ecs.update(item.entity,item.authored);
        }
    };
}
} // namespace northstarcpp::core
