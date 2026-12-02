// HLOD is an optional representation: failure must restore original draws.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace northstarcpp::viewport_detail {

// The ordinary actor pass owns visible, selected and camera/attachment draws.
// A second pass uses the same canonical actor order and only restores members
// suppressed by a failed HLOD. A byte mask deduplicates overlapping requests.
// Allocation is bounded by the validated scene, and occurs only on fallback.
class HlodOriginalFallback {
public:
    explicit HlodOriginalFallback(std::size_t actors) : actor_count_(actors) {}

    template<class Members>
    void restore(Members const& members) {
        // Validate the entire request before mutating this frame's routing.
        for(auto const index:members)
            if(index>=actor_count_)
                throw std::out_of_range("HLOD fallback member exceeds scene");
        if(members.empty())return;
        if(restored_.empty())restored_.resize(actor_count_,0);
        for(auto const index:members)
            if(!restored_[index]) {
                restored_[index]=1;
                ++restored_count_;
            }
    }

    bool contains(std::size_t index) const noexcept {
        return index<restored_.size() && restored_[index]!=0;
    }

    bool draw_in_pass(std::size_t index,bool ordinary_draw,bool fallback_pass) const noexcept {
        return fallback_pass ? contains(index)&&!ordinary_draw : ordinary_draw;
    }

    std::size_t size() const noexcept {return restored_count_;}

private:
    std::size_t actor_count_=0,restored_count_=0;
    std::vector<std::uint8_t> restored_;
};

// A static merged proxy cannot retain per-instance wind/deformation semantics.
// Masked/translucent sections also stay on their original material draw path.
inline bool hlod_needs_original_shading(std::uint32_t blend_mode,bool wind_active) noexcept {
    return blend_mode!=0u || wind_active;
}

} // namespace northstarcpp::viewport_detail
