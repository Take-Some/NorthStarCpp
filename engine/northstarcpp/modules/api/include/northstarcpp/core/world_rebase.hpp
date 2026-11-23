// NorthStarCpp — fixed-tick world-origin transaction coordinator.
// A scene owns WorldOrigin. ECS/Physics/Animation/Render adapters register
// participants; this coordinator does not access provider internals.
// Calls are allowed ONLY at the simulation barrier with readers stopped.
// Existing frame snapshots must be retired before publishing a new revision.
#pragma once
#include <northstarcpp/core/world_origin.hpp>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace northstarcpp::math {

struct RebasePlan final {
    WorldOriginSnapshot before{};
    WorldPosition after{};
    // Local-space translation for all participants: old_origin - new_origin.
    WorldPosition local_shift{};
};

enum class RebaseStatus {
    committed, unchanged, invalid_target, stale_revision, no_participants,
    missing_required_participant,
    prepare_rejected, apply_rejected, rollback_failed, transaction_in_progress
};

struct RebaseResult final {
    RebaseStatus status = RebaseStatus::invalid_target;
    WorldOriginSnapshot snapshot{};
    std::size_t participants_applied = 0;
    std::string participant;
    explicit operator bool() const noexcept {
        return status == RebaseStatus::committed || status == RebaseStatus::unchanged;
    }
};

struct RebaseParticipant final {
    std::string name;
    // Prepare is side-effect free and checks whether rebase is possible.
    std::function<bool(RebasePlan const&)> prepare;
    // Apply MUST be rollback-safe, including when returning false/throwing.
    std::function<bool(RebasePlan const&)> apply;
    // Called for every attempted apply (including the failing participant)
    // in reverse order. MUST restore the previous frame on failure.
    std::function<void(RebasePlan const&)> rollback;
};

class WorldRebaseCoordinator final {
public:
    explicit WorldRebaseCoordinator(WorldOrigin& authority) noexcept
        : authority_(authority) {}
    // Production mode: all required domains participate in one fixed tick.
    WorldRebaseCoordinator(WorldOrigin& authority,
                           std::vector<std::string> required)
        : authority_(authority),required_(std::move(required)) {
        std::unordered_set<std::string> unique;
        for(auto const& domain:required_)
            if(domain.empty() || !unique.insert(domain).second)
                throw std::invalid_argument("Invalid required rebase domain");
    }

    // Caller guarantees a fixed-step exclusive barrier for ALL registered
    // participants. Do not call from a render, V8 or IO worker thread.
    // This enforces all-or-rollback for registered subsystems only.
    RebaseResult commit_at_barrier(WorldPosition next,
                                  core::u64 expected_revision,
                                  std::vector<RebaseParticipant> const& participants) {
        WorldOrigin::WriteScope write(authority_);
        const auto old=authority_.snapshot();
        if(!write.acquired())return {RebaseStatus::transaction_in_progress,old};
        RebaseResult result{RebaseStatus::invalid_target,old};
        if (!finite(next)) return result;
        if (old.revision != expected_revision) {
            result.status=RebaseStatus::stale_revision;
            return result;
        }
        if (old.position.x==next.x && old.position.y==next.y &&
            old.position.z==next.z) {
            result.status=RebaseStatus::unchanged;
            return result;
        }
        if (participants.empty()) {
            result.status=RebaseStatus::no_participants;
            return result;
        }
        RebasePlan const plan{
            old,next,{old.position.x-next.x,old.position.y-next.y,
                      old.position.z-next.z}
        };
        if(!finite(plan.local_shift))return result;
        std::unordered_set<std::string> names;
        for (auto const& p:participants) {
            // Incomplete / duplicate participants are unsafe for a rebase.
            if(p.name.empty()||!names.insert(p.name).second ||
               !p.prepare||!p.apply||!p.rollback) {
                result.status=RebaseStatus::prepare_rejected;
                result.participant=p.name;
                return result;
            }
        }
        for(auto const& expected:required_) {
            if(!names.count(expected)) {
                result.status=RebaseStatus::missing_required_participant;
                result.participant=expected;
                return result;
            }
        }
        for(auto const& p:participants) {
            bool ready=false;
            try {ready=p.prepare(plan);}catch(...) {}
            if(!ready) {
                result.status=RebaseStatus::prepare_rejected;
                result.participant=p.name;
                return result;
            }
        }
        std::size_t attempted=0;
        bool applied_all=true;
        for (auto const& p:participants) {
            ++attempted; // failed callback may have partially mutated state
            try {
                if (!p.apply(plan)) {applied_all=false;break;}
            } catch(...) {applied_all=false;break;}
        }
        if(applied_all) {
            try {
                if(auto next_snapshot=authority_.publish(next,old.revision)) {
                    result.snapshot=*next_snapshot;
                    result.status=RebaseStatus::committed;
                    result.participants_applied=participants.size();
                    return result;
                }
            } catch(...) {
                // Restore every attempted participant if publication fails.
            }
        }
        result.status=applied_all?RebaseStatus::stale_revision:
                                  RebaseStatus::apply_rejected;
        result.participants_applied=attempted;
        bool rollback_ok=true;
        while(attempted>0) {
            auto const& p=participants[--attempted];
            try {p.rollback(plan);}catch(...) {rollback_ok=false;}
        }
        if(!rollback_ok)result.status=RebaseStatus::rollback_failed;
        if(result.participants_applied>0)
            result.participant=participants[result.participants_applied-1].name;
        return result;
    }
private:
    WorldOrigin& authority_;
    std::vector<std::string> required_;
};
} // namespace northstarcpp::math
