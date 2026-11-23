#pragma once
// A staging-memory window, NOT a limit on total scene textures or GPU residency.
// Large scenes are uploaded across multiple fence-retired D3D12 copy batches.
#include <cstdint>
namespace northstarcpp::render::d3d12::detail::layer_upload {
inline constexpr std::uint64_t max_transient_staging_bytes=64ull*1024ull*1024ull;
constexpr bool must_flush(std::uint64_t current,
                          std::uint64_t next) noexcept {
    // Any single subresource is allowed, even when it exceeds the window.
    // The caller flushes a nonempty batch before submitting another one.
    return current!=0 && (next>max_transient_staging_bytes ||
        current>max_transient_staging_bytes-next);
}
} // namespace northstarcpp::render::d3d12::detail::layer_upload
