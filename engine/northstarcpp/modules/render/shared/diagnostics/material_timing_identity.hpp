// Stable Material ID / PSO variant keys for hardware timestamp reports.
// Never hash a native pointer (ASLR changes it between runs).
#pragma once
#include <cstdint>
#include <string_view>
namespace northstarcpp::render::material_profiling {
inline std::uint64_t material_timing_hash(std::string_view text) noexcept {
    if(text.empty())return 0;
    std::uint64_t hash=14695981039346656037ull;
    for(unsigned char c:text) {
        hash^=c;
        hash*=1099511628211ull;
    }
    return hash;
}
inline std::uint64_t material_pso_key(std::string_view program,
                                      std::uint32_t blend,
                                      std::uint32_t pass) noexcept {
    std::uint64_t hash=14695981039346656037ull;
    for(unsigned char c:program) {
        hash^=c;
        hash*=1099511628211ull;
    }
    for(auto part:{blend,pass}) {
        for(unsigned shift=0;shift<32;shift+=8) {
            hash^=(part>>shift)&255u;
            hash*=1099511628211ull;
        }
    }
    return hash;
}
} // namespace northstarcpp::render::material_profiling
