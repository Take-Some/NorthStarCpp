// NPC group membership is independent of navigation routes and physics motors.
// IDs are scene-stable Pawn IDs; the owner clears the registry on scene teardown.
#pragma once

#include <northstarcpp/navigation_formation.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace northstarcpp::navigation {

class NpcGroups final {
public:
    struct Group {
        std::uint64_t leader=0;
        std::vector<std::uint64_t> followers;
        Formation shape=Formation::Column;
        float spacing=1.6f;
    };
    static constexpr std::size_t max_groups=256;

    // Replaces this leader's complete roster. Membership in another group is
    // rejected before anything changes: callers must explicitly remove first.
    // Repeating an identical command is a no-op, preserving active NPC routes.
    bool set_group(std::uint64_t leader,
                   std::vector<std::uint64_t> const& followers,
                   Formation shape=Formation::Column,float spacing=1.6f) {
        if(!leader || !valid_shape(shape) || !std::isfinite(spacing) ||
           spacing<1.f || spacing>8.f)
            throw std::invalid_argument("Invalid NPC group leader or formation");
        if(followers.size()>max_formation_followers)
            throw std::length_error("A group supports up to eight followers");
        for(std::size_t i=0;i<followers.size();++i) {
            if(!followers[i] || followers[i]==leader ||
               std::find(followers.begin(),followers.begin()+i,followers[i])!=
                   followers.begin()+i)
                throw std::invalid_argument("Group leader and followers must be distinct");
        }
        auto existing=std::find_if(groups_.begin(),groups_.end(),
            [leader](Group const& group){return group.leader==leader;});
        // An empty roster only disbands a group led by this ID. A follower
        // cannot accidentally disband somebody else's group through setGroup.
        if(followers.empty()) {
            if(existing==groups_.end())return false;
            groups_.erase(existing);
            return true;
        }
        for(auto const& group:groups_) {
            if(group.leader==leader)continue;
            if(contains(group,leader))
                throw std::invalid_argument("Pawn already belongs to another group");
            for(auto follower:followers)
                if(contains(group,follower))
                    throw std::invalid_argument("Pawn already belongs to another group");
        }
        if(existing!=groups_.end() && existing->followers==followers &&
           existing->shape==shape && existing->spacing==spacing)
            return false;
        if(existing==groups_.end() && groups_.size()>=max_groups)
            throw std::length_error("Too many NPC groups");
        // Allocate before publishing. This also permits a caller to pass an
        // existing group's followers by reference without aliasing a mutation.
        Group replacement{leader,followers,shape,spacing};
        if(existing==groups_.end())groups_.push_back(std::move(replacement));
        else *existing=std::move(replacement);
        return true;
    }

    // Removing a leader promotes the first remaining follower in roster order.
    // A singleton has no formation to manage and is dissolved immediately.
    bool remove_member(std::uint64_t entity) {
        auto group=std::find_if(groups_.begin(),groups_.end(),
            [entity](Group const& value){return contains(value,entity);});
        if(group==groups_.end())return false;
        if(group->leader==entity) {
            group->leader=group->followers.front();
            group->followers.erase(group->followers.begin());
        } else {
            auto member=std::find(group->followers.begin(),group->followers.end(),entity);
            group->followers.erase(member);
        }
        if(group->followers.empty())groups_.erase(group);
        return true;
    }

    // Explicit disband accepts any member and is safe to repeat.
    bool disband(std::uint64_t member_or_leader) {
        auto group=std::find_if(groups_.begin(),groups_.end(),
            [member_or_leader](Group const& value) {
                return contains(value,member_or_leader);
            });
        if(group==groups_.end())return false;
        groups_.erase(group);
        return true;
    }

    void clear() noexcept {groups_.clear();}

    // Returned pointers/references remain valid only until the next mutation.
    Group const* find(std::uint64_t entity) const noexcept {
        if(!entity)return nullptr;
        for(auto const& group:groups_)
            if(contains(group,entity))return &group;
        return nullptr;
    }

    std::optional<FormationSlot> slot(std::uint64_t follower) const noexcept {
        auto const* group=find(follower);
        if(!group || group->leader==follower)return std::nullopt;
        const auto member=std::find(group->followers.begin(),group->followers.end(),follower);
        return FormationSlot{group->leader,std::numeric_limits<std::size_t>::max(),
            group->shape,static_cast<std::size_t>(member-group->followers.begin()),
            group->spacing};
    }

    std::vector<Group> const& groups() const noexcept {return groups_;}

    // The scene owner defines eligibility (live Pawn, active controller, etc.).
    // Prune before calculating slots, keeping the surviving roster's order.
    // Build a replacement snapshot so a throwing predicate cannot half-prune.
    template<class IsValid>
    bool reconcile(IsValid valid) {
        if(groups_.empty())return false;
        // Most ticks do not change membership. Check into a bounded stack
        // snapshot and avoid heap allocations for that common case.
        std::array<std::array<bool,max_formation_followers+1>,max_groups> eligible;
        bool changed=false;
        for(std::size_t i=0;i<groups_.size();++i) {
            auto const& group=groups_[i];
            eligible[i][0]=valid(group.leader);
            changed=changed || !eligible[i][0];
            for(std::size_t j=0;j<group.followers.size();++j) {
                eligible[i][j+1]=valid(group.followers[j]);
                changed=changed || !eligible[i][j+1];
            }
        }
        if(!changed)return false;
        std::vector<Group> replacement;
        replacement.reserve(groups_.size());
        for(std::size_t i=0;i<groups_.size();++i) {
            auto const& group=groups_[i];
            Group next{group.leader,{},group.shape,group.spacing};
            next.followers.reserve(group.followers.size());
            for(std::size_t j=0;j<group.followers.size();++j)
                if(eligible[i][j+1])next.followers.push_back(group.followers[j]);
            if(!eligible[i][0] && !next.followers.empty()) {
                next.leader=next.followers.front();
                next.followers.erase(next.followers.begin());
            }
            if(!next.followers.empty())replacement.push_back(std::move(next));
        }
        groups_.swap(replacement);
        return true;
    }

private:
    static bool valid_shape(Formation shape) noexcept {
        return shape==Formation::Column || shape==Formation::Pairs ||
               shape==Formation::Wedge;
    }
    static bool contains(Group const& group,std::uint64_t entity) noexcept {
        return group.leader==entity ||
            std::find(group.followers.begin(),group.followers.end(),entity)!=
                group.followers.end();
    }
    std::vector<Group> groups_;
};

} // namespace northstarcpp::navigation
