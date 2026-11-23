// Cooperative least-privilege facade for a host-authorized in-process
// native provider. This does NOT sandbox arbitrary machine code in a DLL.
// Never give a plugin EngineApiRegistry itself; construct this facade in the
// trusted host from a verified manifest and a loader-owned residency token.
#pragma once
#include <northstarcpp/engine_api_registry.hpp>
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <unordered_set>
#include <vector>

namespace northstarcpp::api {

struct NativeProviderPermissions {
    std::string provider;
    ApiContext context=ApiContext::runtime;
    std::unordered_set<std::string> readable;
    std::unordered_set<std::string> publishable;
    bool allow_override=false;
};

class NativeProviderScope final {
public:
    NativeProviderScope(std::shared_ptr<EngineApiRegistry> registry,
        NativeProviderPermissions permissions,std::shared_ptr<void> residency)
        : registry_(std::move(registry)),permissions_(std::move(permissions)),
          residency_(std::move(residency)) {
        if(!registry_ || !residency_ || permissions_.provider.empty())
            throw std::invalid_argument("Native scope requires registry, provider and loaded module pin");
    }
    NativeProviderScope(NativeProviderScope const&)=delete;
    NativeProviderScope& operator=(NativeProviderScope const&)=delete;
    ~NativeProviderScope(){revoke();}
    template<class T>
    std::shared_ptr<const T> resolve(std::string const& name,
        std::uint32_t major=1,std::uint32_t minimum_minor=0) const {
        std::lock_guard<std::mutex> guard(mutex_);
        if(revoked_ || !permissions_.readable.count(name))return {};
        return registry_->resolve<T>(name,permissions_.context,
                                     major,minimum_minor);
    }
    template<class T>
    bool publish(ApiDescriptor descriptor,std::shared_ptr<T> service) {
        std::shared_ptr<EngineApiRegistry> registry;
        std::shared_ptr<void> residency;
        bool allowOverride=false;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            if(revoked_ || descriptor.provider!=permissions_.provider ||
               descriptor.context!=permissions_.context ||
               !permissions_.publishable.count(descriptor.name) || !residency_)
                return false;
            registry=registry_;
            residency=residency_;
            allowOverride=permissions_.allow_override;
        }
        // Registry publication delivers observers outside its own lock.
        // Never hold the facade mutex while calling it: an observer may
        // legitimately reenter permissioned metadata methods.
        auto lease=registry->publishOwned<T>(
            std::move(descriptor),std::move(service),
            allowOverride,std::move(residency));
        if(!lease)return false;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            if(!revoked_) {
                leases_.push_back(std::move(lease));
                return true;
            }
        }
        // Revocation won the race: remove this generation immediately,
        // again outside the facade lock.
        lease.reset();
        return false;
    }
    void revoke() noexcept {
        std::vector<EngineApiRegistry::Lease> retired;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            if(revoked_)return;
            revoked_=true;
            retired.swap(leases_);
        }
        // Destroy outside the gate lock, allowing service destructor callbacks.
        retired.clear();
    }
    bool revoked() const noexcept {
        std::lock_guard<std::mutex> guard(mutex_);
        return revoked_;
    }
private:
    std::shared_ptr<EngineApiRegistry> registry_;
    NativeProviderPermissions permissions_;
    std::shared_ptr<void> residency_;
    mutable std::mutex mutex_;
    bool revoked_=false;
    std::vector<EngineApiRegistry::Lease> leases_;
};
} // namespace northstarcpp::api
