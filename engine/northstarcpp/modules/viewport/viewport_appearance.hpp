#pragma once

#include <northstarcpp/character_appearance.hpp>
#include <northstarcpp/scene.hpp>

#include <cstdint>
#include <exception>
#include <string>
#include <unordered_map>

namespace northstarcpp::viewport_detail {

class ViewportAppearance {
public:
    template<class Warn>
    void reconcile(Scene const& scene, CharacterAppearanceRegistry& registry, Warn&& warn)
    {
        if (++frame_ == 0) {
            for (auto& entry : authored_)
                entry.second.seen_frame = 0;
            ++frame_;
        }

        for (auto const& component : scene.components) {
            if (component.type != character_appearance_component_type ||
                component.version != 1 || !component.entity_id)
                continue;

            auto const id = component.entity_id;
            auto const existing = authored_.find(id);
            if (existing != authored_.end()) {
                existing->second.seen_frame = frame_;
                if (existing->second.payload == component.payload)
                    continue;
            }

            // Preserve a runtime equip when first observing an authored default.
            try {
                if (existing != authored_.end() || registry.path(id).empty())
                    registry.restore(id, component.payload);
            } catch (std::exception const& error) {
                warn(id, error);
            }
            if (existing == authored_.end())
                authored_.emplace(id, AppliedComponent{component.payload, frame_});
            else
                existing->second.payload = component.payload;
        }

        for (auto it = authored_.begin(); it != authored_.end();) {
            if (it->second.seen_frame == frame_) {
                ++it;
            } else {
                registry.erase(it->first);
                it = authored_.erase(it);
            }
        }
    }

    void reset() {
        authored_.clear();
        frame_ = 0;
    }

private:
    struct AppliedComponent {
        std::string payload;
        std::uint64_t seen_frame;
    };
    std::unordered_map<std::uint64_t, AppliedComponent> authored_;
    std::uint64_t frame_ = 0;
};

} // namespace northstarcpp::viewport_detail
