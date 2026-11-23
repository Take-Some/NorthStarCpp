// Thread-safe, project-scoped single-flight native YMAT decode cache.
// Original RED4 layer arrays are preserved byte-for-byte; no baking.
#pragma once
#include <northstarcpp/material.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace northstarcpp {
class NativeMaterialCache final {
public:
    struct Snapshot {
        std::uint64_t hits=0,misses=0,shared_waits=0;
        std::size_t retained_bytes=0,entries=0;
    };
    static constexpr std::size_t max_retained_bytes=
        512ull*1024ull*1024ull;
    explicit NativeMaterialCache(std::size_t capacity=max_retained_bytes)
        :capacity_(capacity?capacity:max_retained_bytes) {}
    NativeMaterialCache(NativeMaterialCache const&)=delete;
    NativeMaterialCache& operator=(NativeMaterialCache const&)=delete;
    Snapshot stats() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return {hits_,misses_,waits_,retained_bytes_,entries_.size()};
    }
    template<class Loader>
    MaterialDefinition load(std::string const& reference,Loader&& loader) {
        using Value=std::shared_ptr<MaterialDefinition>;
        std::shared_future<Value> shared;
        std::shared_ptr<std::promise<Value>> writer;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            auto found=entries_.find(reference);
            if(found!=entries_.end()) {
                shared=found->second.future;
                found->second.last_used=++epoch_;
                ++hits_;
                if(found->second.loading)++waits_;
            } else {
                writer=std::make_shared<std::promise<Value>>();
                shared=writer->get_future().share();
                entries_.emplace(reference,Entry{shared,0,++epoch_,true});
                ++misses_;
            }
        }
        if(writer) {
            try {
                auto material=std::make_shared<MaterialDefinition>(loader());
                writer->set_value(material);
                const auto size=payload_bytes(*material);
                std::lock_guard<std::mutex> guard(mutex_);
                auto entry=entries_.find(reference);
                if(entry!=entries_.end()) {
                    entry->second.loading=false;
                    if(size<=capacity_) {
                        entry->second.bytes=size;
                        retained_bytes_+=size;
                        evict();
                    } else {
                        // Oversized single materials are shared among concurrent
                        // waiters but never pinned indefinitely.
                        entries_.erase(entry);
                    }
                }
            } catch(...) {
                writer->set_exception(std::current_exception());
                std::lock_guard<std::mutex> guard(mutex_);
                entries_.erase(reference);
            }
        }
        // A material is still copied into each distinct native bundle;
        // its expensive YTD/BCn/RED4 decode and GPU-layer preparation
        // happens only once per cache generation.
        return *shared.get();
    }
private:
    struct Entry {
        std::shared_future<std::shared_ptr<MaterialDefinition>> future;
        std::size_t bytes=0;
        std::uint64_t last_used=0;
        bool loading=true;
    };
    static std::size_t payload_bytes(MaterialDefinition const& value) {
        std::size_t total=sizeof(value);
        for(auto const& image:value.textures)
            total+=image.rgba8.size();
        for(auto const& image:value.gpu_layers.textures)
            total+=image.rgba8.size();
        for(auto const& layer:value.layers) {
            total+=sizeof(layer);
            for(auto const& image:layer.textures)
                total+=image.rgba8.size();
            total+=layer.mask.rgba8.size();
        }
        return total;
    }
    void evict() {
        while(retained_bytes_>capacity_) {
            auto oldest=entries_.end();
            for(auto it=entries_.begin();it!=entries_.end();++it) {
                if(it->second.loading || !it->second.bytes)continue;
                if(oldest==entries_.end() ||
                   it->second.last_used<oldest->second.last_used)
                    oldest=it;
            }
            if(oldest==entries_.end())break;
            retained_bytes_-=oldest->second.bytes;
            entries_.erase(oldest);
        }
    }
    mutable std::mutex mutex_;
    std::unordered_map<std::string,Entry> entries_;
    std::size_t capacity_=max_retained_bytes;
    std::size_t retained_bytes_=0;
    std::uint64_t epoch_=0,hits_=0,misses_=0,waits_=0;
};
} // namespace northstarcpp
