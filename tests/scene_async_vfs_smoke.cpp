// NEF8 index-cache/VFS/async SceneWorld residency smoke.
// Copyright (C) 2026 Kayla's Systems - Kayla Verner.
#include <northstarcpp/assets.hpp>
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/scene_world.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace northstarcpp;
namespace fs=std::filesystem;

static Scene demo() {
    Scene world;
    world.version=3;
    world.name="Async partitioned world";
    world.streaming={35.f,60.f,0.f,2,2};
    world.cells.push_back({"Alpha",{-40.f,-5.f,-40.f},{0.f,30.f,0.f},false});
    world.cells.push_back({"Beta",{350.f,-5.f,350.f},{430.f,30.f,430.f},false});
    SceneObject persistent;
    persistent.name="World Base";
    persistent.node.id=10;
    world.objects.push_back(persistent);
    SceneObject a;
    a.name="Alpha Resident";
    a.node.id=20;
    a.node.cell="Alpha";
    a.position={-20.f,0.f,-20.f};
    world.objects.push_back(a);
    SceneObject b;
    b.name="Beta Resident";
    b.node.id=30;
    b.node.cell="Beta";
    b.position={390.f,0.f,390.f};
    world.objects.push_back(b);
    validate_scene(world);
    return world;
}
static bool poll(SceneCellAsyncResidency& file,SceneCellAsyncResidency& vfs,
                 SceneWorld& world,Vector3 camera,std::string const& cell,
                 std::string const& absent) {
    const auto selection_passes=world.streaming_diagnostics().cell_selection_passes;
    for(int i=0;i<300;++i) {
        world.update(camera);
        if(world.streaming_diagnostics().cell_selection_passes!=selection_passes ||
           !world.cell_transitions().empty())
            return false;
        file.apply(world);
        vfs.apply(world);
        if(file.loaded("") && vfs.loaded("") &&
           file.loaded(cell) && vfs.loaded(cell) &&
           !file.loaded(absent) && !vfs.loaded(absent) &&
           file.pending_cell_count()==0 && vfs.pending_cell_count()==0)
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
int main(int argc,char** argv) {
    if(argc!=2)return 99;
    try {
        fs::path folder=fs::u8path(argv[1]);
        fs::create_directories(folder);
        auto const path=folder/"async.nscn";
        auto authored=demo();
        save_scene(authored,path);
        // PCM mono, 48 kHz, one 16-bit sample.
        const unsigned char wave[]{
            'R','I','F','F',38,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
            1,0,1,0,128,187,0,0,0,119,1,0,2,0,16,0,'d','a','t','a',2,0,0,0,0,0
        };
        auto const wav_path=folder/"prewarm.wav";
        {
            std::ofstream out(wav_path,std::ios::binary);
            out.write(reinterpret_cast<char const*>(wave),sizeof(wave));
        }
        AssetStore assets;
        assets.mount_directory("game",folder);
        bool traversal_rejected=false;
        try {
            (void)parse_asset_zones(R"({"version":2,"zones":[
              {"min":[0,0,0],"max":[1,1,1],"assets":[
                {"type":"bytes","path":"game/../outside.bin"}]}]})");
        } catch (std::runtime_error const&) {
            traversal_rejected=true;
        }
        if(!traversal_rejected)return 13;
        const std::string zone_json=R"({
            "version":2,"zones":[
                {"min":[350,-5,350],"max":[430,30,430],"assets":[
                    {"type":"bytes","path":"game/async.nscn"},
                    {"type":"audio","path":"game/prewarm.wav"}]}]})";
        // Asset decoders and script callbacks can parse JSON in parallel.
        std::vector<std::future<void>> readers;
        for(int worker=0;worker<8;++worker)
            readers.push_back(std::async(std::launch::async,[&] {
                for(int i=0;i<512;++i) {
                    auto const parsed=parse_asset_zones(zone_json);
                    if(parsed.size()!=1 || parsed.front().assets.size()!=2)
                        throw std::runtime_error("Concurrent zone JSON was corrupted");
                }
            }));
        for(auto& reader:readers)reader.get();
        AssetZones zone_streamer(assets,parse_asset_zones(zone_json),10.f);
        zone_streamer.update({0,0,0},{390,0,390});
        zone_streamer.wait();
        if(!zone_streamer.requested(AssetZoneKind::audio,"game/prewarm.wav") ||
           !zone_streamer.requested(AssetZoneKind::bytes,"game/async.nscn"))
            return 6;
        zone_streamer.update({0,0,0});
        if(zone_streamer.requested(AssetZoneKind::audio,"game/prewarm.wav"))
            return 7;
        if(!assets.native_range_reads())
            throw std::runtime_error("Directory VFS did not provide native range ABI");
        SceneChunkReader file(path);
        SceneChunkReader vfs(assets,"game/async.nscn");
        auto index=file.chunks();
        if(index.size()!=3 || vfs.chunks().size()!=3 ||
           index[1].cell!="Alpha" || index[2].cell!="Beta" ||
           !vfs.native_range_reads() || vfs.load("Alpha").size()!=1)
            return 1;
        SceneWorld world(authored);
        SceneCellAsyncResidency disk_resident(path,2);
        SceneCellAsyncResidency vfs_resident(assets,"game/async.nscn",2);
        world.update({-20.f,0.f,-20.f});
        // A QoS-constrained update must still schedule the root payload and
        // report deferred desired cells. A later update completes progress.
        disk_resident.apply(world,1);
        vfs_resident.apply(world,1);
        if(disk_resident.last_issued()!=1 || disk_resident.last_deferred()==0 ||
           vfs_resident.last_issued()!=1 || vfs_resident.last_deferred()==0 ||
           disk_resident.pending_cell_count()!=1 ||
           vfs_resident.pending_cell_count()!=1)
            return 14;
        disk_resident.apply(world,1);
        vfs_resident.apply(world,1);
        if(disk_resident.pending_cell_count()!=2 || disk_resident.pending_bytes()==0 ||
           vfs_resident.pending_cell_count()!=2)
            return 8;
        // An old completion can already be ready while the owner crosses the
        // boundary. That completion must be dropped at the next poll.
        world.update({390.f,0.f,390.f});
        disk_resident.apply(world);
        vfs_resident.apply(world);
        if(disk_resident.loaded("Alpha") || vfs_resident.loaded("Alpha"))
            return 9;
        world.update({-20.f,0.f,-20.f});
        if(!poll(disk_resident,vfs_resident,world,{-20.f,0.f,-20.f},"Alpha","Beta"))
            return 2;
        world.update({390.f,0.f,390.f});
        disk_resident.apply(world);
        const auto& changes=disk_resident.changes();
        if(std::find(changes.begin(),changes.end(),"Alpha")==changes.end())
            return 11;
        vfs_resident.apply(world);
        if(!poll(disk_resident,vfs_resident,world,{390.f,0.f,390.f},"Beta","Alpha"))
            return 3;
        if(disk_resident.records("Beta")->front().entity_id!=30 ||
           vfs_resident.records("Beta")->front().entity_id!=30)
            return 4;
        if(!vfs_resident.error("Alpha").empty() ||
           !disk_resident.error("Beta").empty())
            return 5;
        if(disk_resident.pending_bytes()!=0 || vfs_resident.pending_bytes()!=0 ||
           disk_resident.failed_cell_count()!=0 || vfs_resident.failed_cell_count()!=0)
            return 12;
        // A higher-priority mount can replace the scene while a read/decode
        // graph is in flight. The old index and records must be retired.
        const auto overlay=folder/"overlay";
        fs::create_directories(overlay);
        auto replacement=authored;
        replacement.objects[1].node.id=40;
        save_scene(replacement,overlay/"async.nscn");
        world.update({-20.f,0.f,-20.f});
        vfs_resident.apply(world);
        if(vfs_resident.pending_cell_count()!=1)return 15;
        assets.mount_directory("game",overlay,100);
        vfs_resident.apply(world);
        if(vfs_resident.loaded("") || vfs_resident.loaded("Alpha"))return 16;
        if(!poll(disk_resident,vfs_resident,world,{-20.f,0.f,-20.f},"Alpha","Beta"))
            return 17;
        if(vfs_resident.records("Alpha")->front().entity_id!=40 ||
           disk_resident.records("Alpha")->front().entity_id!=20)return 18;
        assets.unmount_directory("game",overlay);
        vfs_resident.apply(world);
        if(!poll(disk_resident,vfs_resident,world,{-20.f,0.f,-20.f},"Alpha","Beta") ||
           vfs_resident.records("Alpha")->front().entity_id!=20)return 19;
        world.enable_payload_gate(true);
        world.set_cell_payload_ready("Alpha",false);
        world.update({-20.f,0.f,-20.f});
        if(world.object_resident(1))return 20;
        world.update({-20.f,0.f,-20.f},{},{},nullptr,[](SceneWorld& selected) {
            if(selected.cell_loaded("Alpha"))
                selected.set_cell_payload_ready("Alpha",true);
        });
        if(!world.object_resident(1) || !world.object_visible(1))return 21;
        fs::remove(overlay/"async.nscn");
        fs::remove(overlay);
        fs::remove(path);
        fs::remove(wav_path);
        return 0;
    }catch(std::exception const& error){
        std::cerr<<error.what()<<'\n';
        return 10;
    }
}
