// Multi-file NEF8 WorldPartition: routing, async VFS and BVH smoke.
#include <northstarcpp/scene_sectors.hpp>
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/scene_world.hpp>
#include <northstarcpp/assets.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs=std::filesystem;
using namespace northstarcpp;
namespace {
void check(bool value,char const* message) {
    if(!value)throw std::runtime_error(message);
}
template<class F> bool fails(F fn) {
    try{fn();}catch(std::exception const&){return true;}return false;
}
Scene demo(unsigned cells=48) {
    Scene scene;
    scene.version=3;
    scene.name="Sector API baseline";
    scene.streaming={15.f,45.f,0.f,3,3};
    SceneObject base;
    base.node.id=1;
    base.name="Persistent root";
    base.node.asset="models/persistent.ydd";
    scene.objects.push_back(base);
    scene.components.push_back({0,"com.example.global",1,"world"});
    for(unsigned i=0;i<cells;++i) {
        float const x=i*100.f;
        auto const name="sector_"+std::to_string(i);
        scene.cells.push_back({name,{x,-15,-20},{x+40,30,20},false});
        for(unsigned j=0;j<3;++j) {
            SceneObject obj;
            obj.node.id=2+i*3+j;
            obj.node.cell=name;
            obj.position={x+10.f+j*2.f,0.f,0.f};
            obj.name=name+"_model_"+std::to_string(j);
            obj.node.asset="models/fixture.ydd";
            scene.objects.push_back(obj);
            scene.components.push_back({obj.node.id,"com.example.payload",2,
                std::string(90,'A')});
        }
    }
    validate_scene(scene);
    return scene;
}
bool await(SceneCellAsyncResidency& disk,SceneCellAsyncResidency& vfs,
           SceneWorld& world,std::string const& wanted) {
    for(unsigned i=0;i<350;++i) {
        disk.apply(world);
        vfs.apply(world);
        if(disk.loaded("") && vfs.loaded("") &&
           disk.loaded(wanted) && vfs.loaded(wanted) &&
           disk.pending_cell_count()==0 && vfs.pending_cell_count()==0)
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    auto const directory=fs::u8path(argv[1]);
    try {
        fs::create_directories(directory);
        auto const file=directory/"example.nworld";
        auto scene=demo();
        auto manifest=save_partitioned_scene(scene,file);
        check(manifest.entries.size()==49,"Wrong world sector count");
        check(fs::exists(file),"World index was not published");
        auto const encoded=serialize_scene_sector_manifest(manifest);
        auto decoded=parse_scene_sector_manifest(encoded);
        check(serialize_scene_sector_manifest(decoded)==encoded,
              "World index is not byte-deterministic");
        auto from_file=load_scene_sector_manifest(file);
        check(from_file.entries.size()==49,"World manifest read mismatch");
        auto const& first=from_file.entries[1];
        check(first.cell=="sector_0" && first.file_offset>=128 &&
              first.record_count==6 && first.compressed_bytes>0,
              "World sector metadata invalid");
        SceneSectorSpatialIndex spatial(from_file);
        check(spatial.sector_count()==48,"BVH missed sectors");
        auto near=spatial.query_sphere({15,0,0},5);
        check(near.size()==1 && near[0]==1,
              "BVH nearby lookup missed the first sector");
        auto far=spatial.query_sphere({90000,0,0},10);
        check(far.empty(),"BVH returns false distant sectors");
        auto all=spatial.query_sphere({2400,0,0},5000);
        check(all.size()==48 && all.front()==1 && all.back()==48,
              "BVH world range is incomplete or unordered");

        auto compact_root=load_scene(directory/
            fs::u8path(from_file.entries.front().source));
        check(compact_root.cells.empty(),
              "Persistent NEF8 still duplicates world sector directory");
        auto root_scene=load_scene(file);
        check(root_scene.cells.size()==48 && root_scene.objects.size()==1,
              "World-root loader eagerly materialized sector entities");
        check(fails([&]{save_scene(root_scene,file);}),
              "Generic Scene save overwrote a .nworld index");
        SceneChunkReader reader(file);
        auto infos=reader.chunks();
        check(infos.size()==49 && reader.load("sector_missing").empty(),
              "World reader did not expose the manifest's logical chunks");
        auto permanent=reader.load("");
        check(!permanent.empty(),"Persistent world chunk is missing");
        auto zero=reader.load("sector_0");
        auto twenty=reader.load("sector_20");
        check(zero.size()==6 && twenty.size()==6 &&
              zero.front().entity_id==2 && twenty.front().entity_id==62,
              "Sector routing returned wrong NEF8 entity/components");

        AssetStore store;
        store.mount_directory("project",directory);
        auto root_vfs=load_partitioned_scene_root(store,"project/example.nworld");
        check(root_vfs.objects.size()==1 && root_vfs.cells.size()==48,
              "VFS world root unexpectedly inflated sector entities");
        SceneChunkReader vfs(store,"project/example.nworld");
        check(vfs.chunks().size()==49 && vfs.load("sector_20").size()==6,
              "VFS sector index or ranged NEF8 reads failed");
        check(vfs.native_range_reads(),"Native VFS ranged reads not supported");

        SceneWorld world(scene);
        world.update({12,0,0});
        check(world.streaming_diagnostics().cell_bounds_candidates<8,
              "SceneWorld still scans all authored cells");
        SceneCellAsyncResidency disk_async(file,2);
        SceneCellAsyncResidency vfs_async(store,"project/example.nworld",2);
        check(await(disk_async,vfs_async,world,"sector_0"),
              "Async sector residency failed to fetch global and nearby shard");
        check(!disk_async.loaded("sector_20") &&
              !vfs_async.loaded("sector_20"),
              "Async sector system materialized unrelated distant shard");

        auto bad=decoded;
        bad.entries[2].source="../escape.nscn";
        check(fails([&]{serialize_scene_sector_manifest(bad);}),
              "World sector manifest allowed traversal");
        bad=decoded;
        bad.entries[2].cell=bad.entries[1].cell;
        check(fails([&]{serialize_scene_sector_manifest(bad);}),
              "World sector manifest allowed duplicate cell names");
        auto crc_bad=encoded;
        crc_bad.back()^=0x7e;
        check(fails([&]{parse_scene_sector_manifest(crc_bad);}),
              "World sector manifest accepted a damaged CRC");

        // A syntactically valid, CRC-correct index cannot trick the reader
        // into interpreting a different payload from the claimed sector.
        auto stale=decoded;
        stale.entries[1].compressed_bytes+=1;
        save_scene_sector_manifest(stale,file);
        check(fails([&]{SceneChunkReader stale_reader(file);
                         stale_reader.load("sector_0");}),
              "Sector reader accepted stale NEF8 size metadata");
        save_scene_sector_manifest(decoded,file);

        auto invalid_scene=scene;
        invalid_scene.objects[2].node.parent=invalid_scene.objects[5].node.id;
        check(fails([&]{save_partitioned_scene(invalid_scene,
                          directory/"bad.nworld");}),
              "Writer silently severed a cross-sector hierarchy");

        std::cout<<"PASS: 48 on-disk NEF8 sector files, indexed manifest,"
                 <<" BVH spatial lookup, VFS & async range reads,"
                 <<" checksum/ownership safety, stable IDs\n";
        std::error_code ignored;
        fs::remove_all(directory,ignored);
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"World sector smoke: "<<error.what()<<"\n";
        return 1;
    }
}
