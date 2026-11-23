#pragma once
// NorthStarCpp FrameQoS v1: bounded per-frame source metrics, not a second frame clock.
// Data is owned by FrameProfileScope; no global scheduler or provider ABI change.
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace northstarcpp::diagnostics {
struct FrameQosSnapshot {
    std::uint32_t streaming_requests=0;
    std::uint32_t streaming_ready=0;
    std::uint32_t streaming_pending_chunks=0;
    std::uint32_t streaming_resident_cells=0;
    std::uint32_t streaming_prefetch_started=0;
    std::uint32_t streaming_prefetch_deferred=0;
    std::uint32_t streaming_chunk_decode_started=0;
    std::uint32_t streaming_chunk_decode_deferred=0;
    std::uint32_t hlod_preload_started=0,hlod_preload_deferred=0;
    std::uint32_t visibility_candidates=0;
    std::uint32_t visibility_rejected=0;
    std::uint64_t streaming_pending_bytes=0;
    std::uint64_t streaming_resident_bytes=0;
};
struct FrameQosTotals {
    std::uint64_t streaming_prefetch_started=0;
    std::uint64_t streaming_prefetch_deferred=0;
    std::uint64_t streaming_chunk_decode_started=0;
    std::uint64_t streaming_chunk_decode_deferred=0;
    std::uint64_t hlod_preload_started=0,hlod_preload_deferred=0;
    std::uint64_t visibility_candidates=0;
    std::uint64_t visibility_rejected=0;
    std::uint32_t streaming_queue_peak=0;
    std::uint32_t streaming_cells_peak=0;
    std::uint64_t streaming_pending_bytes_peak=0;
    std::uint64_t streaming_resident_bytes_peak=0;
    void record(FrameQosSnapshot const& sample) noexcept {
        streaming_prefetch_started+=sample.streaming_prefetch_started;
        streaming_prefetch_deferred+=sample.streaming_prefetch_deferred;
        streaming_chunk_decode_started+=sample.streaming_chunk_decode_started;
        streaming_chunk_decode_deferred+=sample.streaming_chunk_decode_deferred;
        hlod_preload_started+=sample.hlod_preload_started;
        hlod_preload_deferred+=sample.hlod_preload_deferred;
        visibility_candidates+=sample.visibility_candidates;
        visibility_rejected+=sample.visibility_rejected;
        streaming_queue_peak=std::max(streaming_queue_peak,sample.streaming_requests);
        streaming_cells_peak=std::max(streaming_cells_peak,sample.streaming_resident_cells);
        streaming_pending_bytes_peak=std::max(streaming_pending_bytes_peak,sample.streaming_pending_bytes);
        streaming_resident_bytes_peak=std::max(streaming_resident_bytes_peak,sample.streaming_resident_bytes);
    }
};
} // namespace northstarcpp::diagnostics
