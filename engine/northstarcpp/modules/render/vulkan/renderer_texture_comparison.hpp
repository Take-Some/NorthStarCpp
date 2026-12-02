#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace northstarcpp::render::vulkan {

enum class MaterialTextureSubmission : unsigned { ordinary,rigid,skin,count };
struct MaterialTextureComparisonStats {
    std::uint64_t calls=0,spans=0,span_bytes=0;
    std::uint64_t unique_spans=0,unique_span_bytes=0;
    std::uint64_t repeated_spans=0,repeated_span_bytes=0;
    std::uint64_t untracked_spans=0,untracked_span_bytes=0;
    std::uint64_t full_compares=0,full_compare_bytes=0;
    std::uint64_t cache_hits=0,cache_hit_bytes=0,different_hits=0;
    std::uint64_t unknown_previous=0,pair_overflow=0,id_exhaustion=0;
};

// One synchronous API invocation only. External addresses never certify content
// across calls. Nonzero IDs identify renderer-owned byte copies proven equal by
// copying/checking the same input span during one successfully committed call.
class MaterialTextureComparisons {
public:
    static constexpr std::size_t capacity=128;
    struct Observation {
        std::size_t slot=capacity;
        std::uint64_t content_id=0;
        std::uint32_t bytes=0;
    };
private:
    struct Span {
        const void* data=nullptr;
        std::uint32_t width=0,height=0,bytes=0;
        std::uint64_t content_id=0;
    };
    struct Comparison {
        std::uint64_t previous_id=0;
        std::size_t span_plus_one=0;
        bool equal=false;
    };
    std::array<Span,capacity> spans_{};
    std::array<Comparison,capacity> comparisons_{};
    std::uint64_t& committed_next_id_;
    std::uint64_t next_id_;
    MaterialTextureComparisonStats* stats_;

    static std::uint64_t mixed(std::uint64_t value) noexcept {
        value^=value>>30u;value*=0xbf58476d1ce4e5b9ull;
        value^=value>>27u;value*=0x94d049bb133111ebull;
        return value^(value>>31u);
    }
    static std::size_t comparison_start(Observation input,std::uint64_t previous) noexcept {
        return static_cast<std::size_t>(mixed(previous^(input.slot+1u)))%capacity;
    }
    std::uint64_t allocate_id() noexcept {
        // Zero permanently disables new identity allocation on exhaustion. Never
        // wrap/reuse an ID while a retained source might still carry the old ID.
        const auto result=next_id_;
        if(next_id_==std::numeric_limits<std::uint64_t>::max())next_id_=0;
        else if(next_id_)++next_id_;
        if(!result && stats_)++stats_->id_exhaustion;
        return result;
    }
public:
    explicit MaterialTextureComparisons(std::uint64_t& next_id,
        MaterialTextureComparisonStats* stats=nullptr) noexcept
        :committed_next_id_(next_id),next_id_(next_id),stats_(stats) {
        if(stats_)++stats_->calls;
    }
    MaterialTextureComparisons(const MaterialTextureComparisons&)=delete;
    MaterialTextureComparisons& operator=(const MaterialTextureComparisons&)=delete;

    Observation observe(const void* data,std::uint32_t width,
                        std::uint32_t height,std::uint32_t bytes) noexcept {
        if(stats_) {++stats_->spans;stats_->span_bytes+=bytes;}
        const auto hash=mixed(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(data))^
            (std::uint64_t(width)<<32u)^height^mixed(bytes));
        const auto start=static_cast<std::size_t>(hash)%capacity;
        for(std::size_t offset=0;offset<capacity;++offset) {
            const auto index=(start+offset)%capacity;
            auto& span=spans_[index];
            if(!span.data) {
                span={data,width,height,bytes,allocate_id()};
                if(stats_) {++stats_->unique_spans;stats_->unique_span_bytes+=bytes;}
                return {index,span.content_id,bytes};
            }
            if(span.data==data && span.width==width && span.height==height && span.bytes==bytes) {
                if(stats_) {++stats_->repeated_spans;stats_->repeated_span_bytes+=bytes;}
                return {index,span.content_id,bytes};
            }
        }
        if(stats_) {++stats_->untracked_spans;stats_->untracked_span_bytes+=bytes;}
        return {capacity,0,bytes}; // Bounded storage; caller still validates all bytes.
    }
    bool find(Observation input,std::uint64_t previous_id,bool& equal) noexcept {
        if(!previous_id || input.slot>=capacity)return false;
        const auto start=comparison_start(input,previous_id);
        for(std::size_t offset=0;offset<capacity;++offset) {
            const auto& item=comparisons_[(start+offset)%capacity];
            if(!item.span_plus_one)return false;
            if(item.previous_id==previous_id && item.span_plus_one==input.slot+1u) {
                equal=item.equal;
                if(stats_) {
                    ++stats_->cache_hits;stats_->cache_hit_bytes+=input.bytes;
                    stats_->different_hits+=!equal;
                }
                return true;
            }
        }
        return false;
    }
    void remember(Observation input,std::uint64_t previous_id,bool equal) noexcept {
        if(stats_) {++stats_->full_compares;stats_->full_compare_bytes+=input.bytes;}
        if(!previous_id) {
            if(stats_)++stats_->unknown_previous;
            return;
        }
        if(input.slot>=capacity)return;
        const auto start=comparison_start(input,previous_id);
        for(std::size_t offset=0;offset<capacity;++offset) {
            auto& item=comparisons_[(start+offset)%capacity];
            if(!item.span_plus_one) {
                item={previous_id,input.slot+1u,equal};
                return;
            }
        }
        if(stats_)++stats_->pair_overflow;
    }
    // Called alongside source ownership commit, after every batch validates.
    // A thrown submission neither publishes staged IDs nor advances this counter.
    void commit() noexcept {committed_next_id_=next_id_;}
};

} // namespace northstarcpp::render::vulkan
