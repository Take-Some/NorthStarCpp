// End-to-end async resource streaming via the REAL Directory VFS module.
#include <northstarcpp/assets.hpp>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
using namespace northstarcpp;
namespace fs=std::filesystem;
using namespace std::chrono_literals;
static void check(bool value,char const* message) {
    if(!value)throw std::runtime_error(message);
}
static void write(fs::path path,std::string const& value) {
    fs::create_directories(path.parent_path());
    std::ofstream f(path,std::ios::binary);
    if(!f || !f.write(value.data(),static_cast<std::streamsize>(value.size())))
        throw std::runtime_error("Could not prepare streaming fixture");
}
template<typename T> static void ready(AssetRequest<T> const& item) {
    auto const deadline=std::chrono::steady_clock::now()+6s;
    while(!item.ready() && std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(1ms); // QA only; never frame code
    check(item.ready(),"Async VFS request never became ready");
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    auto root=fs::absolute(argv[1]);
    try {
        std::error_code ec;
        fs::remove_all(root,ec);
        auto base=root/"base",updated=root/"updated";
        write(base/"textures"/"zone_a.bin",std::string(300000,'A'));
        write(base/"textures"/"zone_b.bin",std::string(450000,'B'));
        write(base/"textures"/"zone_c.bin",std::string(550000,'C'));
        write(updated/"textures"/"zone_a.bin",std::string(120000,'X'));
        for (int i=0;i<20;++i)
            write(base/"textures"/("bulk_"+std::to_string(i)+".bin"),
                  std::string(1000,static_cast<char>('a'+i)));
        {
            AssetStore assets;
            assets.mount_directory("",base);
            assets.set_streaming_budget(512u*1024u);
            auto a=assets.request_bytes("textures/zone_a.bin",AssetPriority::background);
            auto b=assets.request_bytes("textures/zone_b.bin",AssetPriority::normal);
            auto c=assets.request_bytes("textures/zone_c.bin",AssetPriority::critical);
            auto a_duplicate=assets.request_bytes("textures/zone_a.bin",AssetPriority::critical);
            check(bool(a)&&bool(b)&&bool(c)&&bool(a_duplicate),
                  "Real VFS request rejected");
            // Both polling and try_get are safe for the main/render thread.
            auto premature=b.try_get();
            ready(a);ready(b);ready(c);
            auto aa=a.try_get(),bb=b.try_get(),cc=c.try_get();
            check(aa && bb && cc && a_duplicate.try_get(),
                  "AssetRequest::try_get failed after asynchronous completion");
            check(aa->size()==300000 && aa->at(0)=='A' &&
                  bb->size()==450000 && bb->at(0)=='B' &&
                  cc->size()==550000 && cc->at(0)=='C',
                  "Async Directory VFS returned incorrect bytes");
            auto stats=assets.streaming_stats();
            check(stats.submitted==3 && stats.deduplicated>=1 &&
                  stats.promoted>=1 && stats.completed==3 &&
                  stats.failed==0 && stats.peak_loading>=1,
                  "Real VFS streaming telemetry missing submissions or promotions");
            auto zones=parse_asset_zones(R"({
                "version":2,"zones":[{
                    "min":[-10,-10,-10],"max":[10,10,10],
                    "assets":[
                        {"type":"bytes","path":"textures/zone_a.bin"},
                        {"type":"bytes","path":"textures/zone_b.bin"}
                    ]
                }]
            })");
            AssetZones lookahead(assets,std::move(zones),20.f);
            lookahead.update({80.f,0.f,0.f},{0.f,0.f,0.f});
            check(lookahead.requested(AssetZoneKind::bytes,"textures/zone_a.bin"),
                  "Spatial prefetch missed predicted near zone");
            lookahead.wait();
            lookahead.update({200.f,0.f,0.f});
            check(!lookahead.requested(AssetZoneKind::bytes,"textures/zone_a.bin"),
                  "Streaming zone failed to release out-of-range request");
            // A teleport into a crowded district must submit a bounded
            // number of cold resources per frame, not all 20 at once.
            AssetZone dense;
            dense.min={-1.f,-1.f,-1.f};
            dense.max={1.f,1.f,1.f};
            for(int i=0;i<20;++i)
                dense.assets.push_back({AssetZoneKind::bytes,
                    "textures/bulk_"+std::to_string(i)+".bin"});
            AssetZones district(assets,{dense},20.f);
            auto const admitted=[&] {
                std::size_t count=0;
                for(int i=0;i<20;++i)
                    if(district.requested(AssetZoneKind::bytes,
                        "textures/bulk_"+std::to_string(i)+".bin"))
                        ++count;
                return count;
            };
            district.update({0.f,0.f,0.f});
            check(admitted()==8,"Spatial zone exceeded per-frame admission");
            district.update({0.f,0.f,0.f});
            check(admitted()==16,"Spatial zone failed to drain next batch");
            district.update({0.f,0.f,0.f});
            check(admitted()==20,"Spatial zone failed to complete admission");
            district.wait();
            // Nine equally urgent zones compete for eight starts. Give the
            // nearest asset a name that sorts after all eight distant ones.
            std::vector<AssetZone> nearby;
            for(int i=0;i<9;++i) {
                AssetZone zone;
                float const x=float(9-i);
                zone.min={x,0.f,0.f};
                zone.max={x,1.f,1.f};
                auto const name="textures/distance_"+std::to_string(i)+".bin";
                write(base/name,"distance fixture");
                zone.assets.push_back({AssetZoneKind::bytes,name});
                nearby.push_back(std::move(zone));
            }
            AssetZones approach(assets,std::move(nearby),20.f);
            approach.update({0.f,0.f,0.f});
            check(approach.requested(AssetZoneKind::bytes,"textures/distance_8.bin") &&
                  !approach.requested(AssetZoneKind::bytes,"textures/distance_0.bin"),
                  "Farther zone displaced a nearer asset in the admission batch");
            approach.wait();
            assets.mount_directory("",updated,10);
            check(admitted()==0,"Remounted districts reported stale handles as current");
            district.update({0.f,0.f,0.f});
            check(admitted()==8,"Remount did not re-admit the district within its frame budget");
            district.wait();
            check(a.stale() && !a.try_get() && b.stale(),
                  "VFS remount retained previous-generation handles");
            auto after=assets.request_bytes("textures/zone_a.bin",AssetPriority::critical);
            ready(after);
            auto updated_value=after.try_get();
            check(updated_value && updated_value->size()==120000 &&
                  updated_value->at(0)=='X',
                  "Mount priority/invalidation returned stale asset contents");
        }
        std::error_code ec2;
        fs::remove_all(root,ec2);
        std::cout<<"PASS Async Directory VFS: 3 requests, priority, lookahead,"
                    " no-wait polling, remount epoch, telemetry\n";
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"FAIL Async Directory VFS: "<<error.what()<<'\n';
        return 1;
    }
}
