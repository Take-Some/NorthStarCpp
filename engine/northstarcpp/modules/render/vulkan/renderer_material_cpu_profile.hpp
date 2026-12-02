#pragma once
#include "renderer_texture_comparison.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace northstarcpp::render::vulkan {
enum class MaterialCpuPhase : unsigned {
    texture_compare,texture_assign,geometry_compare,geometry_validate,geometry_assign,
    opaque_project,alpha_project,alpha_sort,alpha_reorder,count
};
struct MaterialCpuProfile {
    bool enabled=[] {
        const char* qa=std::getenv("NORTHSTARCPP_QA_RENDER_BREAKDOWN");
        return qa && qa[0]=='1';
    }();
    std::array<double,static_cast<unsigned>(MaterialCpuPhase::count)> milliseconds{};
    std::uint64_t frames=0,texture_compares=0,texture_compare_bytes=0;
    std::uint64_t geometry_compare_bytes=0,alpha_project_vertices=0,alpha_reused_vertices=0;
    std::array<MaterialTextureComparisonStats,static_cast<unsigned>(MaterialTextureSubmission::count)> texture_submissions{};
};
inline MaterialCpuProfile& material_cpu_profile() {
    static MaterialCpuProfile value;
    return value;
}
inline MaterialTextureComparisonStats* material_texture_comparison_stats(MaterialTextureSubmission route) {
    auto& p=material_cpu_profile();
    return p.enabled?&p.texture_submissions[static_cast<unsigned>(route)]:nullptr;
}
class MaterialCpuTimer {
    using Clock=std::chrono::steady_clock;
    MaterialCpuProfile* profile_=nullptr;
    MaterialCpuPhase phase_;
    Clock::time_point begin_{};
public:
    explicit MaterialCpuTimer(MaterialCpuPhase phase,std::uint64_t bytes=0,std::uint64_t vertices=0)
        :phase_(phase) {
        auto& p=material_cpu_profile();
        if(!p.enabled)return; // No clock call in production frames.
        profile_=&p;
        if(phase==MaterialCpuPhase::texture_compare) {++p.texture_compares;p.texture_compare_bytes+=bytes;}
        if(phase==MaterialCpuPhase::geometry_compare)p.geometry_compare_bytes+=bytes;
        if(phase==MaterialCpuPhase::alpha_project)p.alpha_project_vertices+=vertices;
        begin_=Clock::now();
    }
    ~MaterialCpuTimer() {
        if(profile_)
            profile_->milliseconds[static_cast<unsigned>(phase_)]+=
                std::chrono::duration<double,std::milli>(Clock::now()-begin_).count();
    }
    MaterialCpuTimer(const MaterialCpuTimer&)=delete;
    MaterialCpuTimer& operator=(const MaterialCpuTimer&)=delete;
};
inline void material_cpu_profile_end_frame() {
    auto& p=material_cpu_profile();
    if(!p.enabled)return;
    if(++p.frames<30u)return;
    const auto value=[&](MaterialCpuPhase phase) {
        return p.milliseconds[static_cast<unsigned>(phase)]/static_cast<double>(p.frames);
    };
    // Bytes are the requested memcmp spans, not a physical memory-bus estimate.
    std::fprintf(stderr,
        "[INFO] [render.material_cpu] frames=%llu units=ms_per_frame "
        "texture_compare=%.6f texture_assign=%.6f geometry_compare=%.6f "
        "geometry_validate=%.6f geometry_assign=%.6f opaque_project=%.6f "
        "alpha_project=%.6f alpha_sort=%.6f alpha_reorder=%.6f "
        "texture_compares_total=%llu texture_compare_bytes_total=%llu "
        "geometry_compare_bytes_total=%llu alpha_project_vertices_total=%llu "
        "alpha_reused_vertices_total=%llu\n",
        static_cast<unsigned long long>(p.frames),value(MaterialCpuPhase::texture_compare),
        value(MaterialCpuPhase::texture_assign),value(MaterialCpuPhase::geometry_compare),
        value(MaterialCpuPhase::geometry_validate),value(MaterialCpuPhase::geometry_assign),
        value(MaterialCpuPhase::opaque_project),value(MaterialCpuPhase::alpha_project),
        value(MaterialCpuPhase::alpha_sort),value(MaterialCpuPhase::alpha_reorder),
        static_cast<unsigned long long>(p.texture_compares),
        static_cast<unsigned long long>(p.texture_compare_bytes),
        static_cast<unsigned long long>(p.geometry_compare_bytes),
        static_cast<unsigned long long>(p.alpha_project_vertices),
        static_cast<unsigned long long>(p.alpha_reused_vertices));
    static constexpr const char* names[]{"ordinary","rigid","skin"};
    for(unsigned route=0;route<static_cast<unsigned>(MaterialTextureSubmission::count);++route) {
        const auto& s=p.texture_submissions[route];
        if(!s.calls)continue;
        // Unique-span totals are exact when untracked_spans=0. All byte counts
        // describe requested spans; they are not physical memory-bus estimates.
        std::fprintf(stderr,
            "[INFO] [render.texture_compare] route=%s frames=%llu calls=%llu "
            "spans=%llu span_bytes=%llu unique_spans=%llu unique_span_bytes=%llu "
            "repeated_spans=%llu repeated_span_bytes=%llu untracked_spans=%llu untracked_span_bytes=%llu "
            "full_compares=%llu full_compare_bytes=%llu cache_hits=%llu cache_hit_bytes=%llu "
            "different_hits=%llu unknown_previous=%llu pair_overflow=%llu id_exhaustion=%llu\n",
            names[route],static_cast<unsigned long long>(p.frames),static_cast<unsigned long long>(s.calls),
            static_cast<unsigned long long>(s.spans),static_cast<unsigned long long>(s.span_bytes),
            static_cast<unsigned long long>(s.unique_spans),static_cast<unsigned long long>(s.unique_span_bytes),
            static_cast<unsigned long long>(s.repeated_spans),static_cast<unsigned long long>(s.repeated_span_bytes),
            static_cast<unsigned long long>(s.untracked_spans),static_cast<unsigned long long>(s.untracked_span_bytes),
            static_cast<unsigned long long>(s.full_compares),static_cast<unsigned long long>(s.full_compare_bytes),
            static_cast<unsigned long long>(s.cache_hits),static_cast<unsigned long long>(s.cache_hit_bytes),
            static_cast<unsigned long long>(s.different_hits),static_cast<unsigned long long>(s.unknown_previous),
            static_cast<unsigned long long>(s.pair_overflow),static_cast<unsigned long long>(s.id_exhaustion));
    }
    p.texture_submissions={};
    p.milliseconds.fill(0.);p.frames=0;p.texture_compares=0;p.texture_compare_bytes=0;
    p.geometry_compare_bytes=0;p.alpha_project_vertices=0;p.alpha_reused_vertices=0;
}
} // namespace northstarcpp::render::vulkan
