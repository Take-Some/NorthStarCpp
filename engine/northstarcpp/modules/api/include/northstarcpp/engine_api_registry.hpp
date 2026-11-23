// NorthStar Unified Engine API: scoped, versioned in-process services.
// C++ RTTI/services are not an external DLL ABI or a script permission boundary.
#pragma once
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace northstarcpp::api {
enum class ApiContext : std::uint8_t { runtime, editor };

struct ApiDescriptor {
    std::string name;
    std::string provider;
    std::uint32_t major=1;
    std::uint32_t minor=0;
    ApiContext context=ApiContext::runtime;
};

// Metadata only: never include pointer addresses or provider-owned payloads.
struct RegistryEvent {
    std::string action; // PUBLISH, UNPUBLISH, RESTORE
    ApiDescriptor descriptor;
    std::string active_provider;
    std::size_t stack_depth=0;
    std::uint64_t generation=0;
};

class EngineApiRegistry final {
    struct State;
public:
    // Move-only registration token. Destruction removes *its own* generation
    // even if a newer/overriding provider is active. The previous provider
    // then becomes visible again, if it still has a live registration.
    class Lease final {
    public:
        Lease()=default;
        Lease(Lease&& other) noexcept {swap(other);}
        Lease& operator=(Lease&& other) noexcept {
            if(this!=&other){reset();swap(other);}
            return *this;
        }
        Lease(Lease const&)=delete;
        Lease& operator=(Lease const&)=delete;
        ~Lease(){reset();}
        explicit operator bool() const noexcept {return generation_!=0;}
        void reset() noexcept;
    private:
        friend class EngineApiRegistry;
        Lease(std::shared_ptr<State> const& state,std::string name,
              std::uint64_t generation):
            state_(state),name_(std::move(name)),generation_(generation) {}
        void swap(Lease& other) noexcept {
            state_.swap(other.state_);
            name_.swap(other.name_);
            std::swap(generation_,other.generation_);
        }
        std::weak_ptr<State> state_;
        std::string name_;
        std::uint64_t generation_=0;
    };

    EngineApiRegistry():state_(std::make_shared<State>()) {}
    using EventSink=std::function<void(RegistryEvent const&)>;
    // Callback runs outside the registry lock. Exceptions are isolated.
    void set_event_sink(EventSink sink) {
        auto state=state_;
        std::unique_lock<std::shared_mutex> lock(state->mutex);
        state->event_sink=std::move(sink);
    }
    EngineApiRegistry(EngineApiRegistry const&)=delete;
    EngineApiRegistry& operator=(EngineApiRegistry const&)=delete;

    // Backward-compatible explicit publication. Prefer publishOwned for
    // providers whose lifetime is managed by Editor Host.
    template<class T>
    bool publish(ApiDescriptor descriptor,std::shared_ptr<T> service,
                 bool allow_provider_override=false) {
        return publishImpl<T>(std::move(descriptor),std::move(service),
                              allow_provider_override,{})!=0;
    }

    // The optional residency token must pin the native module (e.g. an owning
    // loader handle). An aliased resolved shared_ptr keeps the module pinned
    // until all existing method calls and service destructors have completed.
    // The caller must acquire this token from the module loader *before*
    // registering any virtual interface from the DLL.
    template<class T>
    Lease publishOwned(ApiDescriptor descriptor,std::shared_ptr<T> service,
                       bool allow_provider_override=false,
                       std::shared_ptr<void> module_residency={}) {
        auto name=descriptor.name;
        auto generation=publishImpl<T>(std::move(descriptor),std::move(service),
                            allow_provider_override,std::move(module_residency));
        return generation?Lease(state_,std::move(name),generation):Lease{};
    }

    template<class T>
    std::shared_ptr<const T> resolve(std::string const& name,ApiContext context,
                                     std::uint32_t required_major=1,
                                     std::uint32_t minimum_minor=0) const {
        auto const state=state_;
        std::shared_lock<std::shared_mutex> lock(state->mutex);
        auto it=state->entries.find(name);
        if(it==state->entries.end() || it->second.empty())return {};
        auto const& active=it->second.back();
        if(active.type!=std::type_index(typeid(T)) ||
           active.descriptor.major!=required_major ||
           active.descriptor.minor<minimum_minor ||
           (active.descriptor.context==ApiContext::editor &&
            context!=ApiContext::editor))
            return {};
        return std::static_pointer_cast<const T>(active.service);
    }

    std::vector<ApiDescriptor> describe(ApiContext context) const {
        auto const state=state_;
        std::shared_lock<std::shared_mutex> lock(state->mutex);
        std::vector<ApiDescriptor> result;
        result.reserve(state->entries.size());
        for(auto const& pair:state->entries) {
            if(pair.second.empty())continue;
            auto const& active=pair.second.back().descriptor;
            if(active.context!=ApiContext::editor || context==ApiContext::editor)
                result.push_back(active);
        }
        std::sort(result.begin(),result.end(),[](auto const& a,auto const& b) {
            return a.name<b.name;
        });
        return result;
    }

    // Legacy API removes every publication by this provider for the name.
    // Lease-based providers should reset their own token instead.
    bool unpublish(std::string const& name,std::string const& provider) {
        auto const state=state_;
        std::vector<Entry> retired;
        EventSink sink;
        RegistryEvent event;
        {
            std::unique_lock<std::shared_mutex> lock(state->mutex);
            auto it=state->entries.find(name);
            if(it==state->entries.end())return false;
            auto& stack=it->second;
            retired.reserve(stack.size());
            auto const previous=stack.back().descriptor.provider;
            for(auto position=stack.begin();position!=stack.end();) {
                if(position->descriptor.provider==provider) {
                    retired.push_back(std::move(*position));
                    position=stack.erase(position);
                }else ++position;
            }
            if(retired.empty())return false;
            auto const active=stack.empty()?std::string{}:
                               stack.back().descriptor.provider;
            event={"UNPUBLISH",retired.back().descriptor,active,stack.size(),
                   retired.back().generation};
            if(previous!=active && !active.empty())event.action="RESTORE";
            sink=state->event_sink;
            if(stack.empty())state->entries.erase(it);
        }
        notify(sink,event);
        // Release callbacks and DLL residency outside the registry mutex.
        return true;
    }

private:
    struct Entry {
        ApiDescriptor descriptor;
        std::type_index type{typeid(void)};
        // Type-erased aliased shared ownership also protects module residency.
        std::shared_ptr<const void> service;
        std::uint64_t generation=0;
    };
    struct State {
        mutable std::shared_mutex mutex;
        std::unordered_map<std::string,std::vector<Entry>> entries;
        std::uint64_t next_generation=1;
        EventSink event_sink;
    };
    static void notify(EventSink const& sink,RegistryEvent const& event) noexcept {
        if(!sink)return;
        try {sink(event);}catch(...) {} // diagnostic failure cannot break engine
    }
    template<class T>
    std::uint64_t publishImpl(ApiDescriptor descriptor,std::shared_ptr<T> service,
                              bool override_provider,std::shared_ptr<void> residency) {
        if(descriptor.name.empty() || descriptor.provider.empty() ||
           descriptor.major==0 || !service)return 0;
        auto state=state_;
        std::unique_lock<std::shared_mutex> lock(state->mutex);
        auto& stack=state->entries[descriptor.name];
        auto insert_at=stack.size();
        if(!stack.empty()) {
            auto const& current=stack.back();
            if(current.type!=std::type_index(typeid(T)) ||
               current.descriptor.major!=descriptor.major ||
               current.descriptor.context!=descriptor.context)
                return 0;
            if(current.descriptor.provider!=descriptor.provider &&
               !override_provider) {
                // A shadowed builtin may refresh without stealing focus from
                // an overriding plugin. Its old Lease is revoked afterward.
                auto previous=std::find_if(stack.rbegin(),stack.rend(),
                    [&](Entry const& entry) {
                        return entry.descriptor.provider==descriptor.provider;
                    });
                if(previous==stack.rend())return 0;
                insert_at=stack.size()-
                    static_cast<std::size_t>(std::distance(stack.rbegin(),previous));
            }
        }
        // Service must die before residency is released. Declaring residency
        // first ensures it is destroyed last (reverse member destruction).
        struct Hold {
            std::shared_ptr<void> residency;
            std::shared_ptr<const T> service;
        };
        auto hold=std::make_shared<Hold>(Hold{std::move(residency),std::move(service)});
        auto alias=std::shared_ptr<const T>(hold,hold->service.get());
        auto erased=std::static_pointer_cast<const void>(alias);
        auto const generation=state->next_generation++;
        Entry registration{std::move(descriptor),std::type_index(typeid(T)),
                           std::move(erased),generation};
        stack.insert(stack.begin()+static_cast<std::ptrdiff_t>(insert_at),
                     std::move(registration));
        auto sink=state->event_sink;
        RegistryEvent event{"PUBLISH",stack[insert_at].descriptor,
                            stack.back().descriptor.provider,
                            stack.size(),generation};
        lock.unlock();
        notify(sink,event);
        return generation;
    }
    std::shared_ptr<State> state_;
};

inline void EngineApiRegistry::Lease::reset() noexcept {
    Entry retired;
    EventSink sink;
    RegistryEvent event;
    bool removed=false;
    if(auto state=state_.lock()) {
        {
            std::unique_lock<std::shared_mutex> lock(state->mutex);
            auto it=state->entries.find(name_);
            if(it!=state->entries.end()) {
                auto& stack=it->second;
                auto const previous=stack.back().descriptor.provider;
                auto position=std::find_if(stack.begin(),stack.end(),
                    [this](Entry const& e){return e.generation==generation_;});
                if(position!=stack.end()) {
                    retired=std::move(*position);
                    stack.erase(position);
                    auto const active=stack.empty()?std::string{}:
                                       stack.back().descriptor.provider;
                    event={"UNPUBLISH",retired.descriptor,active,stack.size(),
                           retired.generation};
                    if(previous!=active && !active.empty())
                        event.action="RESTORE";
                    sink=state->event_sink;
                    removed=true;
                }
                if(stack.empty())state->entries.erase(it);
            }
        }
    }
    state_.reset();
    generation_=0;
    if(removed)EngineApiRegistry::notify(sink,event);
    // Module unload and service destructors happen outside registry locks.
}

} // namespace northstarcpp::api
