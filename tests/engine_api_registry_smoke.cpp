#include <northstarcpp/engine_api_registry.hpp>
#include <northstarcpp/native_provider_scope.hpp>
#include <northstarcpp/editor_asset_catalog_api.hpp>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using northstarcpp::api::ApiContext;
using northstarcpp::api::EngineApiRegistry;
using northstarcpp::editor::AssetCatalogSnapshot;
using northstarcpp::editor::AssetRecord;
using northstarcpp::editor::IAssetCatalogReader;

static void check(bool okay,char const* reason) {
    if(!okay)throw std::runtime_error(reason);
}

int main() {
    try {
        AssetRecord mesh; mesh.virtual_path="vehicles/bus.ydd";
        mesh.filename="bus.ydd";
        AssetRecord wheel; wheel.virtual_path="vehicles/bus.ydd/wheel";
        wheel.filename="wheel";
        wheel.container_path="vehicles/bus.ydd";
        wheel.entry_name="wheel";
        AssetRecord other; other.virtual_path="vehicles_extra/other.ymat";
        other.filename="other.ymat";
        auto reader=std::make_shared<AssetCatalogSnapshot>(
            std::vector<AssetRecord>{mesh,wheel,other});
        std::shared_ptr<IAssetCatalogReader> service=reader;
        EngineApiRegistry registry;
        check(!registry.publish<IAssetCatalogReader>(
            {"","editor",1,0,ApiContext::editor},service),
            "empty API name must be rejected");
        check(registry.publish<IAssetCatalogReader>(
            {"engine.editor.assets.project","northstar.editor",1,0,ApiContext::editor},
            service), "publish failed");
        auto current=registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor);
        check(current && current->count()==3,"editor resolve failed");
        check(!registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::runtime),
            "runtime must not resolve editor API");
        check(!registry.resolve<AssetCatalogSnapshot>(
            "engine.editor.assets.project",ApiContext::editor),
            "wrong C++ service type must not resolve");
        check(!registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor,2),
            "incompatible major version resolved");
        check(!registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor,1,1),
            "unavailable minor version resolved");

        AssetRecord result;
        check(current->get("vehicles/bus.ydd/wheel",result) &&
              result.asset_reference()=="vehicles/bus.ydd@wheel",
              "NEF8 reference lost");
        check(!current->get("not-found",result),"unexpected record");
        check(current->list("vehicles").size()==2,"descendant query incorrect");
        check(current->list("vehicles/").size()==2,"trailing slash mismatch");
        check(current->list("vehicles_extra").size()==1,
              "prefix boundaries corrupted");

        check(!registry.publish<IAssetCatalogReader>(
            {"engine.editor.assets.project","foreign.plugin",1,0,ApiContext::editor},
            service), "provider silently replaced");
        check(!registry.publish<AssetCatalogSnapshot>(
            {"engine.editor.assets.project","northstar.editor",1,0,ApiContext::editor},
            reader), "type incompatible replacement accepted");
        auto next=std::make_shared<AssetCatalogSnapshot>(
            std::vector<AssetRecord>{mesh});
        std::shared_ptr<IAssetCatalogReader> next_service=next;
        check(registry.publish<IAssetCatalogReader>(
            {"engine.editor.assets.project","northstar.editor",1,1,ApiContext::editor},
            next_service), "same owner update failed");
        check(current->count()==3,"old snapshot lifetime corrupted");
        check(registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor,1,1)->count()==1,
            "new snapshot not published");
        check(registry.describe(ApiContext::runtime).empty(),
              "editor API leaked into runtime reflection");
        check(registry.describe(ApiContext::editor).size()==1,
              "editor reflection failed");

        // Concurrent read access is part of the snapshot contract.
        std::vector<std::thread> workers;
        for(int i=0;i<4;++i)workers.emplace_back([&registry] {
            for(int j=0;j<1000;++j) {
                auto value=registry.resolve<IAssetCatalogReader>(
                    "engine.editor.assets.project",ApiContext::editor);
                if(!value || value->count()!=1)
                    throw std::runtime_error("concurrent resolve failed");
            }
        });
        for(auto& worker:workers)worker.join();
        check(!registry.unpublish("engine.editor.assets.project","foreign.plugin"),
              "foreign provider removed service");
        check(registry.unpublish("engine.editor.assets.project","northstar.editor"),
              "owner unpublish failed");
        check(!registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor),
            "unpublished service resolved");
        check(current->count()==3,"unpublish invalidated retained snapshot");
        check(reader->records().size()==3 && reader->find("vehicles/bus.ydd/wheel"),
              "native zero-copy catalog API failed");

        // Diagnostic observers run without the registry lock and receive
        // metadata only, including the restored provider after an override.
        std::vector<northstarcpp::api::RegistryEvent> events;
        registry.set_event_sink([&](auto const& event) {
            (void)registry.describe(ApiContext::editor); // reentrant read
            events.push_back(event);
        });
        // A token may not remove the new snapshot after a hot replacement.
        auto stale=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","builtin",1,0,ApiContext::editor},
            service);
        check(bool(stale),"lease registration failed");
        auto owned=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","builtin",1,1,ApiContext::editor},
            next_service);
        check(bool(owned),"same-provider lease renewal failed");
        stale.reset();
        check(registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor)->count()==1,
            "stale lease erased current publication");
        auto plug=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","extension",1,2,ApiContext::editor},
            service,true);
        check(bool(plug),"explicit provider override failed");
        owned.reset();
        check(registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor)->count()==3,
            "old provider token removed overriding provider");
        check(!registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","rejected",2,0,ApiContext::editor},
            service,true),"major mismatch bypassed by override");
        auto retained=registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor);
        plug.reset();
        check(!registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor),
            "lease teardown did not unpublish");
        check(retained->count()==3,"teardown invalidated outstanding reader");

        // Unloading an override restores a still-registered builtin.
        auto builtin=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","engine.builtin",1,0,ApiContext::editor},
            next_service);
        check(!registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","untrusted",1,0,ApiContext::runtime},
            service,true), "editor API context downgrade was accepted");
        auto extension=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","third.party",1,2,ApiContext::editor},
            service,true);
        check(bool(builtin) && bool(extension),
              "builtin/extension overlay creation failed");
        check(registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor)->count()==3,
            "override not active");
        check(registry.describe(ApiContext::editor).front().provider=="third.party",
              "service descriptor does not reflect current provider");
        auto two=std::make_shared<AssetCatalogSnapshot>(
            std::vector<AssetRecord>{mesh,wheel});
        auto refreshed_builtin=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","engine.builtin",1,3,ApiContext::editor},
            std::shared_ptr<IAssetCatalogReader>(two));
        check(bool(refreshed_builtin),"shadowed builtin refresh was rejected");
        check(registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor)->count()==3,
            "shadowed builtin update displaced active extension");
        builtin.reset();
        extension.reset();
        check(registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor)->count()==2,
            "refreshed builtin fallback did not activate");
        check(registry.describe(ApiContext::editor).front().provider=="engine.builtin",
              "fallback descriptor not restored");
        refreshed_builtin.reset();
        check(!events.empty(),"no registry diagnostics were delivered");
        bool saw_restore=false;
        for(auto const& event:events)
            if(event.action=="RESTORE" &&
               event.active_provider=="engine.builtin" &&
               event.stack_depth>=1)
                saw_restore=true;
        check(saw_restore,"fallback diagnostic missing active builtin");

        // Host-issued cooperative native provider facade: exact scopes,
        // own publication only, revoke removes registration, existing reader
        // pins module until its final reference has been released.
        {
            auto sharedRegistry=std::make_shared<EngineApiRegistry>();
            auto internal=sharedRegistry->publishOwned<IAssetCatalogReader>(
                {"engine.editor.assets.project","engine.builtin",1,0,
                 ApiContext::editor},next_service);
            bool destroyed=false;
            auto pin=std::shared_ptr<void>(new int(10),
                [&destroyed](void* p){destroyed=true;delete static_cast<int*>(p);});
            northstarcpp::api::NativeProviderPermissions grants;
            grants.provider="signed.vehicle.plugin";
            grants.context=ApiContext::editor;
            grants.readable.insert("engine.editor.assets.project");
            grants.publishable.insert("engine.editor.test.pluginState");
            northstarcpp::api::NativeProviderScope scope(
                sharedRegistry,std::move(grants),pin);
            check(scope.resolve<IAssetCatalogReader>(
                "engine.editor.assets.project")->count()==1,
                "native gate denied explicitly allowed read");
            bool observerReentered=false;
            sharedRegistry->set_event_sink([&](auto const&) {
                observerReentered=bool(scope.resolve<IAssetCatalogReader>(
                    "engine.editor.assets.project"));
            });
            check(!scope.resolve<IAssetCatalogReader>(
                "engine.editor.assets.shared"),"native gate leaked read");
            auto nativeValue=std::make_shared<int>(7);
            check(!scope.publish<int>(
                {"engine.editor.commands","signed.vehicle.plugin",1,0,
                 ApiContext::editor},nativeValue),
                "native gate allowed unauthorized command provider");
            check(!scope.publish<int>(
                {"engine.editor.test.pluginState","other.plugin",1,0,
                 ApiContext::editor},nativeValue),
                "native gate allowed impersonation");
            check(scope.publish<int>(
                {"engine.editor.test.pluginState","signed.vehicle.plugin",1,0,
                 ApiContext::editor},nativeValue),
                "native gate rejected allowed service");
            check(observerReentered,
                  "Native provider publication observer deadlocked or missed scope");
            auto retainedPlugin=sharedRegistry->resolve<int>(
                "engine.editor.test.pluginState",ApiContext::editor);
            check(retainedPlugin && *retainedPlugin==7,
                "native plugin publication not accessible");
            pin.reset();
            scope.revoke();
            check(!scope.resolve<IAssetCatalogReader>(
                "engine.editor.assets.project"),
                "revoked scope still resolves");
            check(!sharedRegistry->resolve<int>(
                "engine.editor.test.pluginState",ApiContext::editor),
                "revoked scope still published");
            check(!destroyed,"native module pin released during active method reference");
            retainedPlugin.reset();
            // Scope itself owns its trusted loader token until destruction.
            check(!destroyed,"module released before scope destructor");
            internal.reset();
        }

        // A native provider pin must outlive both the lease and any resolved
        // interface, and destroy the interface before the loader guard.
        bool module_released=false;
        auto residency=std::shared_ptr<void>(
            new int(1),[&module_released](void* p) {
                module_released=true;
                delete static_cast<int*>(p);
            });
        auto module_lease=registry.publishOwned<IAssetCatalogReader>(
            {"engine.editor.assets.project","module",1,0,ApiContext::editor},
            service,false,residency);
        auto in_flight=registry.resolve<IAssetCatalogReader>(
            "engine.editor.assets.project",ApiContext::editor);
        residency.reset();
        module_lease.reset();
        check(!module_released,"module unloaded with active reader");
        in_flight.reset();
        check(module_released,"module token leaked after final reader");
        // Destructors may query the registry. Never call them while the
        // registry mutex is held (covers RAII reset and manual unpublish).
        bool reentered_lease=false;
        auto reentrant=std::shared_ptr<std::string>(
            new std::string("owned"),[&](std::string* value) {
                (void)registry.describe(ApiContext::runtime);
                reentered_lease=true;
                delete value;
            });
        auto reentrant_lease=registry.publishOwned<std::string>(
            {"engine.test.reentrant","test",1,0,ApiContext::runtime},
            reentrant);
        reentrant.reset();
        reentrant_lease.reset();
        check(reentered_lease,"owned provider destructor was not invoked");

        bool reentered_unpublish=false;
        auto legacy=std::shared_ptr<std::string>(
            new std::string("legacy"),[&](std::string* value) {
                (void)registry.describe(ApiContext::runtime);
                reentered_unpublish=true;
                delete value;
            });
        check(registry.publish<std::string>(
            {"engine.test.reentrant","test",1,0,ApiContext::runtime},
            legacy),"legacy publication failed");
        legacy.reset();
        check(registry.unpublish("engine.test.reentrant","test"),
              "legacy unpublish failed");
        check(reentered_unpublish,"legacy service destructor did not run");

        // A token can safely outlive a destroyed editor host.
        EngineApiRegistry::Lease orphan;
        {
            EngineApiRegistry temporary;
            orphan=temporary.publishOwned<IAssetCatalogReader>(
                {"engine.editor.assets.project","temporary",1,0,ApiContext::editor},
                service);
        }
        orphan.reset();
        std::cout<<"engine_api_registry_smoke: PASS\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"engine_api_registry_smoke: FAIL: "<<e.what()<<"\n";
        return 1;
    }
}
