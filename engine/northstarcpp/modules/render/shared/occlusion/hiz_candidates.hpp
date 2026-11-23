#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace northstarcpp::render {

// Shared storage ABI for the Vulkan and D3D12 Hi-Z compute shaders.
struct alignas(16) HiZCullCandidate {
    float bounds_uv[4]{};
    float depth_info[4]{};
    std::uint32_t draw[4]{};
};
static_assert(sizeof(HiZCullCandidate) == 48);
static_assert(offsetof(HiZCullCandidate, draw) == 32);

struct HiZClipPosition {
    float x, y, z, w;
};

template<class ClipAt>
HiZCullCandidate make_hiz_candidate(
    std::uint32_t first, std::uint32_t count, std::size_t vertex_count,
    bool eligible, float margin_x, float margin_y, ClipAt clip_at)
{
    HiZCullCandidate candidate{};
    candidate.draw[0] = count;
    candidate.draw[1] = 1u;
    candidate.draw[2] = first;
    if (!eligible || !count || first > vertex_count || count > vertex_count - first)
        return candidate;

    float min_x = 2.f, min_y = 2.f, max_x = -1.f, max_y = -1.f;
    float nearest = std::numeric_limits<float>::infinity();
    for (std::size_t i = first; i < std::size_t(first) + count; ++i) {
        const auto clip = clip_at(i);
        if (!std::isfinite(clip.w) || clip.w <= .1f)
            return candidate;
        const float u = (clip.x / clip.w + 1.f) * .5f;
        const float v = (clip.y / clip.w + 1.f) * .5f;
        const float depth = clip.z / clip.w;
        if (!std::isfinite(u) || !std::isfinite(v) ||
            !std::isfinite(depth) || depth < 0.f || depth > 1.f)
            return candidate;
        min_x = std::min(min_x, u);
        min_y = std::min(min_y, v);
        max_x = std::max(max_x, u);
        max_y = std::max(max_y, v);
        nearest = std::min(nearest, depth);
    }

    min_x -= margin_x;
    min_y -= margin_y;
    max_x += margin_x;
    max_y += margin_y;
    if (min_x > 0.f && min_y > 0.f && max_x < 1.f && max_y < 1.f &&
        min_x < max_x && min_y < max_y && nearest > 0.f && nearest < 1.f) {
        candidate.bounds_uv[0] = min_x;
        candidate.bounds_uv[1] = min_y;
        candidate.bounds_uv[2] = max_x;
        candidate.bounds_uv[3] = max_y;
        candidate.depth_info[0] = nearest;
        candidate.depth_info[1] = 1.f;
    }
    return candidate;
}

class HiZFingerprint {
public:
    void append_bytes(void const* data, std::size_t size) noexcept
    {
        append(size);
        mix(data, size);
    }

    template<class T>
    void append(T const& value) noexcept
    {
        static_assert(std::is_trivially_copyable_v<T>);
        mix(&value, sizeof(value));
    }

    template<class Pipeline>
    void append_draw(std::uint32_t first, std::uint32_t count,
                     std::uint32_t blend_mode, Pipeline pipeline, bool sky = false) noexcept
    {
        append(first);
        append(count);
        append(blend_mode);
        append(pipeline);
        append(sky);
    }

    std::uint64_t value() const noexcept { return value_; }

private:
    void mix(void const* data, std::size_t size) noexcept
    {
        const auto* bytes = static_cast<unsigned char const*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            value_ ^= bytes[i];
            value_ *= 1099511628211ull;
        }
    }

    std::uint64_t value_ = 14695981039346656037ull;
};

struct HiZCandidateKey {
    std::uint64_t fingerprint;
    std::uint32_t width, height;

    bool operator==(HiZCandidateKey other) const noexcept
    {
        return fingerprint == other.fingerprint && width == other.width && height == other.height;
    }
};

} // namespace northstarcpp::render
