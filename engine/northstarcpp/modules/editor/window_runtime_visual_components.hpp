#pragma once

#include <northstarcpp/scene.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace northstarcpp::runtime_frame {

using AnimationOverrides = std::unordered_map<std::uint64_t, std::string>;

class AnimationOverrideScratch {
public:
    void apply(std::vector<SceneComponentBlob>& components,
               AnimationOverrides const& overrides)
    {
        if (overrides.empty())
            return;
        if (overrides.size() == 1) {
            auto const& [id, reference] = *overrides.begin();
            auto const found = std::find_if(components.begin(), components.end(),
                [id](SceneComponentBlob const& record) {
                    return record.entity_id == id && is_animation(record);
                });
            update(components, static_cast<std::size_t>(found - components.begin()),
                   id, reference);
            return;
        }

        // Record indices because adding a missing override can reallocate components.
        matches_.clear();
        for (std::size_t index = 0; index < components.size(); ++index) {
            auto const& record = components[index];
            if (is_animation(record) && overrides.find(record.entity_id) != overrides.end())
                matches_.emplace_back(record.entity_id, index);
        }
        std::sort(matches_.begin(), matches_.end());
        for (auto const& [id, reference] : overrides) {
            auto const found = std::lower_bound(matches_.begin(), matches_.end(),
                                                std::make_pair(id, std::size_t{0}));
            auto const index = found != matches_.end() && found->first == id
                ? found->second : components.size();
            update(components, index, id, reference);
        }
    }

private:
    static constexpr std::string_view animation_type = "engine.model.animation";

    static bool is_animation(SceneComponentBlob const& record)
    {
        return record.version == 1 && record.type == animation_type;
    }

    static void update(std::vector<SceneComponentBlob>& components,
                       std::size_t index, std::uint64_t id, std::string const& reference)
    {
        if (index < components.size())
            components[index].payload = reference;
        else
            components.push_back({id, std::string(animation_type), 1, reference});
    }

    std::vector<std::pair<std::uint64_t, std::size_t>> matches_;
};

inline constexpr std::string_view vehicle_seat_binding_type = "engine.model.vehicle_seat_binding";
inline constexpr std::string_view vehicle_seat_pose_type = "engine.model.vehicle_seat_pose";

struct VehicleSeatBinding {
    std::uint64_t entity;
    std::uint32_t vehicle;
    std::uint32_t seat;
};

using VehicleSeatBindings = std::array<VehicleSeatBinding, 64>;

class VehicleSeatPoseFrame {
public:
    VehicleSeatPoseFrame(std::vector<SceneComponentBlob>& components,
                         VehicleSeatBindings::const_iterator first,
                         VehicleSeatBindings::const_iterator last)
        : components_(components)
    {
        components_.erase(std::remove_if(components_.begin(), components_.end(),
            [first, last](SceneComponentBlob const& record) {
                return record.type == vehicle_seat_pose_type &&
                    std::any_of(first, last, [&](VehicleSeatBinding const& binding) {
                        return binding.entity == record.entity_id;
                    });
            }), components_.end());
        authored_count_ = components_.size();
    }

    void clear_generated(std::uint64_t entity)
    {
        auto const first = components_.begin() + static_cast<std::ptrdiff_t>(authored_count_);
        auto const found = std::find_if(first, components_.end(),
            [entity](SceneComponentBlob const& record) { return record.entity_id == entity; });
        if (found != components_.end())
            components_.erase(found);
    }

    void append(std::uint64_t entity, std::string payload)
    {
        components_.push_back({entity, std::string(vehicle_seat_pose_type), 1, std::move(payload)});
    }

private:
    std::vector<SceneComponentBlob>& components_;
    std::size_t authored_count_ = 0;
};

} // namespace northstarcpp::runtime_frame
