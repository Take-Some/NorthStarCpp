#pragma once
#include "tiled_lights.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

namespace northstarcpp::render {
struct TileLightUploads {
    bool indices;
    bool light_records;
};

class TileLightCache final {
public:
    // The shader consumes two independent buffers. A camera move changes
    // the tile indices. A color edit changes only the packed light records.
    TileLightUploads update(std::uint32_t width, std::uint32_t height,
                            std::array<float,16> const& inverse,
                            std::array<float,3> const& eye,
                            NorthStarRenderLight const* lights, std::uint32_t count) {
        if (count && !lights)
            throw std::invalid_argument("Missing tiled light records");
        bool const same_count = valid_ && lights_.size() == count;
        bool const records_changed = !same_count ||
            (count && std::memcmp(lights_.data(), lights, lights_.size() * sizeof(*lights)) != 0);
        bool const rebuild = !same_count || width_ != width || height_ != height ||
            (count && (inverse_ != inverse || eye_ != eye)) ||
            (records_changed && !std::equal(lights_.begin(), lights_.end(), lights, same_bounds));

        // Finish all potentially throwing work before committing the new key.
        TileLightGrid built;
        if (rebuild)
            built = build_tile_lights(width, height, inverse, eye, lights, count);
        if (records_changed) {
            if (count)
                lights_.assign(lights, lights + count);
            else
                lights_.clear();
        }
        if (rebuild) {
            grid_ = std::move(built);
            ++misses_;
        } else {
            ++hits_;
        }
        width_ = width;
        height_ = height;
        eye_ = eye;
        inverse_ = inverse;
        valid_ = true;
        return {rebuild, records_changed};
    }

    void invalidate() noexcept { valid_ = false; }
    TileLightGrid const& grid() const noexcept { return grid_; }
    std::uint64_t hits() const noexcept { return hits_; }
    std::uint64_t misses() const noexcept { return misses_; }

private:
    static bool same_bounds(NorthStarRenderLight const& a, NorthStarRenderLight const& b) {
        bool const a_global = tile_light_is_global(a);
        bool const b_global = tile_light_is_global(b);
        if (a_global || b_global)
            return a_global == b_global;
        return std::equal(std::begin(a.position_range), std::end(a.position_range),
                          std::begin(b.position_range));
    }

    bool valid_ = false;
    std::uint32_t width_ = 0, height_ = 0;
    std::array<float,16> inverse_{};
    std::array<float,3> eye_{};
    std::vector<NorthStarRenderLight> lights_;
    TileLightGrid grid_;
    std::uint64_t hits_ = 0, misses_ = 0;
};
} // namespace northstarcpp::render
