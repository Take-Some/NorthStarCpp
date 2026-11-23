#pragma once
// Persistent, bounded scene-prefetch admission. Visited asset paths are
// generation-stamped, so a dense 16k-object scene does not allocate a fresh
// hash set (or duplicate strings) on every frame.
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <unordered_map>

namespace northstarcpp::window_detail {
class ScenePrefetchPlan final {
public:
    struct Demand {
        std::string_view path;
        bool visible=false;
    };
    static constexpr std::size_t capacity=32;

    explicit ScenePrefetchPlan(std::size_t expected_objects=0) {
        restart(expected_objects);
    }
    void restart(std::size_t expected_objects=0) {
        generation_=0;
        demanded_.clear();
        demanded_.reserve(expected_objects);
        begin_frame();
    }
    void begin_frame() {
        if(generation_==std::numeric_limits<std::uint64_t>::max()) {
            // Overflow after ~500 billion years at 60 FPS.
            demanded_.clear();
            generation_=0;
        }
        ++generation_;
        count_=0;
        deferred_=0;
    }

    template<class Indices,class GetPath,class AlreadyRequested>
    void append(Indices const& indices,bool visible,GetPath&& asset_path,
                AlreadyRequested&& already_requested) {
        for(auto const index:indices) {
            const std::string_view path=asset_path(index);
            if(path.empty())continue;
            auto [it,inserted]=demanded_.try_emplace(path,0);
            if(it->second==generation_)continue;
            it->second=generation_;
            if(already_requested(path))continue;
            if(count_<capacity)
                selected_[count_++]={path,visible};
            else
                ++deferred_;
        }
    }

    bool demanded(std::string_view path) const {
        auto const it=demanded_.find(path);
        return it!=demanded_.end() && it->second==generation_;
    }
    Demand const& operator[](std::size_t index) const {return selected_[index];}
    std::size_t size() const noexcept {return count_;}
    std::size_t deferred() const noexcept {return deferred_;}
private:
    // string_views refer exclusively to the immutable SceneWorld snapshot;
    // WindowSceneStreaming::rebuild() resets the map on every scene change.
    std::unordered_map<std::string_view,std::uint64_t> demanded_;
    std::array<Demand,capacity> selected_{};
    std::uint64_t generation_=0;
    std::size_t count_=0;
    std::size_t deferred_=0;
};
} // namespace northstarcpp::window_detail
