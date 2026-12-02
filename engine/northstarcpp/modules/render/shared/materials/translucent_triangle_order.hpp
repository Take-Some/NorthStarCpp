#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace northstarcpp::render {

struct TranslucentTriangle {
    TranslucentTriangle() = default;

    TranslucentTriangle(float distance, std::uint32_t draw, std::uint32_t vertex) noexcept
        : depth_key(back_to_front_key(distance)), draw_id(draw), first(vertex) {}

    std::uint32_t depth_key = 0;
    std::uint32_t draw_id = 0;
    std::uint32_t first = 0;

private:
    static std::uint32_t back_to_front_key(float distance) noexcept
    {
        static_assert(sizeof(float) == sizeof(std::uint32_t) &&
                      std::numeric_limits<float>::is_iec559);
        if (std::isnan(distance))
            distance = -std::numeric_limits<float>::infinity();
        if (distance == 0.f)
            return 0x7fffffffu;

        std::uint32_t bits = 0;
        std::memcpy(&bits, &distance, sizeof(bits));
        // Map IEEE 754 floats to ascending unsigned keys for descending depth.
        return (bits & 0x80000000u) ? bits : (bits ^ 0x7fffffffu);
    }
};

inline void sort_translucent_triangles(std::vector<TranslucentTriangle>& triangles,
                                       std::vector<TranslucentTriangle>& scratch)
{
    auto const less_depth_key = [](TranslucentTriangle const& a, TranslucentTriangle const& b) {
        return a.depth_key < b.depth_key;
    };
    auto const inversion = std::is_sorted_until(triangles.begin(), triangles.end(), less_depth_key);
    if (inversion == triangles.end())
        return;

    // Small VFX batches need neither radix histograms nor scratch storage.
    if (triangles.size() <= 32) {
        for (std::size_t i = 1; i < triangles.size(); ++i) {
            auto const triangle = triangles[i];
            auto dest = i;
            while (dest && less_depth_key(triangle, triangles[dest - 1])) {
                triangles[dest] = triangles[dest - 1];
                --dest;
            }
            triangles[dest] = triangle;
        }
        return;
    }

    // Layered effects can submit just two depths across many draws. The
    // first inversion supplies two distinct keys in known near/far order.
    auto const far_key = inversion->depth_key;
    auto const near_key = (inversion - 1)->depth_key;
    auto const other_depth = [far_key, near_key](auto const& t) {
        return t.depth_key != far_key && t.depth_key != near_key;
    };
    // Reject ordinary geometry cheaply before counting a whole batch.
    if (std::none_of(triangles.begin(), triangles.begin() + 16, other_depth)) {
        std::size_t far_count = 0, near_count = 0;
        for (auto const& t : triangles) {
            far_count += t.depth_key == far_key;
            near_count += t.depth_key == near_key;
        }
        if (far_count + near_count == triangles.size()) {
            scratch.resize(triangles.size());
            std::array<std::size_t, 2> offsets{0, far_count};
            for (auto const& triangle : triangles) {
                auto const bucket = triangle.depth_key != far_key;
                scratch[offsets[bucket]++] = triangle;
            }
            triangles.swap(scratch);
            return;
        }
    }

    // Stable byte-wise radix sort. On a depth tie the source submission
    // order survives each pass, including coplanar triangles from other draws.
    std::array<std::array<std::size_t, 256>, 4> counts{};
    for (auto const& triangle : triangles)
        for (std::size_t byte = 0; byte < counts.size(); ++byte)
            ++counts[byte][(triangle.depth_key >> (byte * 8)) & 0xffu];

    scratch.resize(triangles.size());
    for (std::size_t byte = 0; byte < counts.size(); ++byte) {
        auto& offsets = counts[byte];
        if (std::find(offsets.begin(), offsets.end(), triangles.size()) != offsets.end())
            continue;
        std::size_t offset = 0;
        for (auto& count : offsets) {
            const auto next = offset + count;
            count = offset;
            offset = next;
        }
        for (auto const& triangle : triangles)
            scratch[offsets[(triangle.depth_key >> (byte * 8)) & 0xffu]++] = triangle;
        triangles.swap(scratch);
    }
}

} // namespace northstarcpp::render
