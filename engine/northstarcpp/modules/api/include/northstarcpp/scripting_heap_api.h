// Optional provider-native JavaScript memory telemetry.
// No ABI 2 scripting changes. Sampled only on the owning V8 thread.
// Exact V8 GetHeapStatistics and d8's JS-memory estimates are distinct.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_SCRIPT_HEAP_STATS_ABI 1u
#define NORTHSTARCPP_SCRIPT_HEAP_EXACT 1u
#define NORTHSTARCPP_SCRIPT_HEAP_JS_ESTIMATE 2u

typedef struct NorthStarScriptHeapStats {
    uint32_t struct_size;
    uint32_t kind;             // EXACT or JS_ESTIMATE; never conflated
    uint64_t heap_used_bytes;  // EXACT: isolate used_heap_size()
    uint64_t heap_total_bytes; // EXACT: isolate total_heap_size()
    uint64_t heap_limit_bytes; // EXACT: isolate heap_size_limit()
    uint64_t external_bytes;   // EXACT: isolate external_memory()
    uint64_t js_estimate_bytes; // d8 performance.measureMemory().total
    uint64_t js_range_low_bytes;
    uint64_t js_range_high_bytes;
} NorthStarScriptHeapStats;

// Optional export on engine.scripting provider DLLs:
// int northstar_scripting_heap_read(void* context,NorthStarScriptHeapStats* out);
// Returns 0 if the JS context has not started or memory stats are unavailable.
typedef int (*NorthStarScriptHeapRead)(
    void* context,NorthStarScriptHeapStats* result);
#ifdef __cplusplus
}
#endif
