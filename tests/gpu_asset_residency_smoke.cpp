// GPU Asset Residency P0: real asynchronous AssetStore requests, fake
// GPU queue/fences so lifecycle, backpressure and retirement are deterministic.
#include <northstarcpp/gpu_asset_residency.hpp>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace northstarcpp;
using namespace northstarcpp::gpu_streaming;
namespace fs=std::filesystem;
using namespace std::chrono_literals;
static void require(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}
static void write(fs::path p,std::size_t bytes,char content) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p,std::ios::binary);
    std::string src(bytes,content);
    if(!f||!f.write(src.data(),static_cast<std::streamsize>(src.size())))
        throw std::runtime_error("Cannot create GPU input fixture");
}
template<class Check> static void eventually(
    GpuAssetResidencyManager& manager,Check check) {
    for(int i=0;i<2000;++i) {
        manager.tick();
        if(check())return;
        std::this_thread::sleep_for(1ms);
    }
    throw std::runtime_error("GPU residency state transition timed out");
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    auto root=fs::absolute(argv[1]);
    try {
        std::error_code ec;
        fs::remove_all(root,ec);
        auto base=root/"original",patch=root/"patch";
        write(base/"a.bin",800,'A');
        write(base/"b.bin",500,'B');
        write(base/"c.bin",600,'C');
        write(patch/"b.bin",500,'X');
        AssetStore assets;
        assets.mount_directory("",base);
        std::uint64_t submitted=0,copy_fence=0,draw_fence=0;
        std::vector<std::uint64_t> destroyed;
        Adapter adapter;
        adapter.estimate=[](Key const&,Decoded const& data) {
            auto const* bytes=std::get_if<std::shared_ptr<Bytes const>>(&data);
            require(bytes && *bytes,"Animation source is not decoded bytes");
            return static_cast<std::uint64_t>((*bytes)->size());
        };
        adapter.submit=[&](Key const& key,Decoded const& data) {
            auto const& bytes=std::get<std::shared_ptr<Bytes const>>(data);
            require(bytes && !bytes->empty(),"Invalid GPU upload bytes");
            require(bytes->at(0)==(key.path=="a.bin"?'A':
                                  key.path=="b.bin"?'B':'C'),
                "GPU submission did not use the expected VFS mount");
            ++submitted;
            return UploadTicket{submitted,bytes->size(),submitted};
        };
        adapter.completed_transfer=[&]{return copy_fence;};
        adapter.completed_render=[&]{return draw_fence;};
        adapter.destroy=[&](Key const&,std::uint64_t handle){
            destroyed.push_back(handle);
        };
        Budget budget;
        budget.gpu_bytes=1300;
        budget.decode_bytes=2000;
        budget.upload_bytes_per_frame=1300;
        budget.uploads_per_frame=2;
        GpuAssetResidencyManager manager(assets,adapter,budget);
        Key a{Kind::animation,"a.bin"},b{Kind::animation,"b.bin"},
            c{Kind::animation,"c.bin"};
        core::ResourceLifecycleRegistry lifecycle;
        auto a_handle=lifecycle.create(core::ResourceKind::animation,101);
        require(lifecycle.acquire(a_handle)&&lifecycle.acquire(a_handle),
                "Shared GPU asset must have two resource owners");
        manager.acquire(a,AssetPriority::normal);
        manager.acquire(a,AssetPriority::critical);
        manager.acquire(b,AssetPriority::normal);
        manager.acquire(c,AssetPriority::background);
        require(manager.status(a).owners==2 &&
                manager.stats().deduplicated==1,
            "GPU residency asset requests were not deduplicated");
        eventually(manager,[&] {
            return manager.status(a).phase==Phase::uploading &&
                   manager.status(b).phase==Phase::uploading;
        });
        require(manager.reconcile_lifecycle(a,a_handle,lifecycle) &&
                !lifecycle.ready(a_handle,false,false,true),
                "Upload-in-flight must not publish GPU ready");
        require(manager.status(a).handle==0 &&
                manager.status(b).handle==0,
            "GPU handle exposed before copy fence");
        for(int i=0;i<5;++i)manager.tick();
        require(manager.status(c).phase==Phase::decoded &&
                manager.stats().gpu_bytes==1300,
            "GPU budget admitted an over-budget third resource");
        // Both upload fences must retire before material/animation is usable.
        copy_fence=2;
        manager.tick();
        require(manager.status(a).phase==Phase::resident &&
                manager.status(b).phase==Phase::resident &&
                manager.status(a).handle!=0,
            "GPU uploaded buffers became resident before/after wrong fence");
        require(manager.reconcile_lifecycle(a,a_handle,lifecycle) &&
                lifecycle.ready(a_handle,false,false,true),
                "Real completed upload must set shared GPU ready");
        manager.mark_used(a,7);
        require(manager.reconcile_lifecycle(a,a_handle,lifecycle) &&
                lifecycle.get(a_handle)->retire_after_fence==7,
                "Last render fence not propagated to resource registry");
        manager.release(a);
        require(lifecycle.release(a_handle),"Shared owner release missing");
        require(manager.status(a).owners==1 &&
                manager.status(a).phase==Phase::resident,
            "One owner released a shared GPU asset");
        manager.release(a);
        require(lifecycle.release(a_handle) &&
                manager.reconcile_lifecycle(a,a_handle,lifecycle) &&
                !lifecycle.ready(a_handle,false,false,true),
                "Evicting resource must become unrenderable in shared registry");
        require(manager.status(a).phase==Phase::evicting,
            "Last owner did not retire GPU allocation");
        manager.tick();
        require(destroyed.empty() && manager.status(c).phase==Phase::decoded,
            "Pending render-fence allocation was freed or budget reused");
        draw_fence=6;
        manager.tick();
        require(manager.reconcile_lifecycle(a,a_handle,lifecycle) &&
                lifecycle.owns(a_handle),
                "In-flight draw fence must keep resource handle alive");
        require(destroyed.empty(),"Released GPU resource while draw was active");
        draw_fence=7;
        eventually(manager,[&] {
            return manager.status(a).phase==Phase::evicted &&
                   manager.status(c).phase==Phase::uploading;
        });
        require(manager.reconcile_lifecycle(a,a_handle,lifecycle) &&
                !lifecycle.owns(a_handle),
                "Shared GPU resource must retire only after actual render fence");
        auto reused=lifecycle.create(core::ResourceKind::animation,101);
        require(reused.generation>a_handle.generation &&
                !lifecycle.mark_ready(a_handle,core::ResourceDomain::gpu),
                "Old GPU generation may not make recycled handle ready");
        require(destroyed.size()==1 && destroyed[0]==1,
            "Resource retirement did not honor last draw fence");
        copy_fence=3;
        manager.tick();
        require(manager.status(c).phase==Phase::resident,
            "Deferred GPU upload did not complete after budget reclaimed");
        bool invalid_use=false;
        try {manager.mark_used(a,8);}
        catch(std::invalid_argument const&){invalid_use=true;}
        require(invalid_use,"Evicted GPU handle was still usable");
        // A still-sampling frame may not be torn down even at shutdown.
        manager.mark_used(c,10);
        bool blocked=false;
        try {manager.shutdown();}
        catch(std::runtime_error const&){blocked=true;}
        require(blocked,"Shutdown freed GPU allocations still in use");
        manager.release(c);
        // New mount invalidates even a previously resident GPU resource.
        assets.mount_directory("",patch,10);
        manager.tick();
        require(manager.status(b).phase==Phase::evicted,
            "Stale mount generation leaked GPU residency");
        require(destroyed.size()==2,"Stale GPU allocation was not released");
        Key missing{Kind::animation,"missing.bin"};
        manager.acquire(missing);
        eventually(manager,[&] {
            return manager.status(missing).phase==Phase::failed;
        });
        require(manager.stats().cpu_failed>0,
            "Asynchronous CPU load errors did not reach GPU status");
        Key unused{Kind::animation,"unused.bin"};
        manager.acquire(unused);
        manager.release(unused);
        manager.tick();
        require(manager.status(unused).phase==Phase::evicted,
            "Abandoned CPU request leaked GPU state");
        auto before=manager.stats();
        require(before.upload_bytes==1900 && before.submitted==3 &&
                before.gpu_bytes==600 && before.evicted>=2,
            "GPU transfer totals or residency bytes are wrong");
        draw_fence=10;
        manager.shutdown();
        require(destroyed.size()==3 && destroyed.back()==3,
            "Shutdown did not safely retire all allocations");
        // RAII teardown can reclaim an already completed native transfer
        // even if the render owner omitted explicit shutdown().
        {
            GpuAssetResidencyManager scoped(assets,adapter,budget);
            scoped.acquire(a);
            eventually(scoped,[&]{
                return scoped.status(a).phase==Phase::uploading;
            });
            copy_fence=submitted;
            scoped.tick();
            require(scoped.status(a).phase==Phase::resident,
                "RAII fixture never became resident");
        }
        require(destroyed.size()==4,
            "GPU residency destructor leaked a completed allocation");
        fs::remove_all(root,ec);
        std::cout<<"PASS GPU residency: CPU async, 3 uploads, 2-tier GPU fences, "
                    "dedup, VRAM budget, remount, failure, cancellation\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"FAIL GPU residency: "<<error.what()<<'\n';
        return 1;
    }
}
