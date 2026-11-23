// WorldPartition large-world smoke: aggregate data exceeds single NEF8 limit.
#include <northstarcpp/scene_sectors.hpp>
#include <northstarcpp/scene_chunk_index.hpp>
#include <northstarcpp/scene_world.hpp>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace northstarcpp;
namespace fs=std::filesystem;

void require(bool passed,char const* text) {
    if(!passed)throw std::runtime_error(text);
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    auto const base=fs::u8path(argv[1]);
    try {
        fs::create_directories(base);
        Scene scene;
        scene.version=3;
        scene.name="Multi file scene volume stress";
        scene.streaming={20.f,48.f,0.f,4,4};
        constexpr unsigned sector_count=100;
        constexpr std::size_t blob_size=196608;
        std::uint64_t random=0x9e3779b97f4a7c15ull;
        for(unsigned i=0;i<sector_count;++i) {
            auto const cell="part_"+std::to_string(i);
            float const x=static_cast<float>(i*120);
            scene.cells.push_back({cell,{x,-25,-30},{x+40,40,30},false});
            SceneObject entity;
            entity.name=cell;
            entity.node.cell=cell;
            entity.node.id=i+1;
            entity.position={x+10,0,0};
            scene.objects.push_back(entity);
            std::string blob(blob_size,'\0');
            for(char& byte:blob) {
                // High-entropy deterministic payload prevents DEFLATE from
                // hiding the aggregate >16 MiB size in an unrealistically
                // repetitive test.
                random^=random<<13;
                random^=random>>7;
                random^=random<<17;
                byte=static_cast<char>(random>>48);
            }
            scene.components.push_back({entity.node.id,"org.northstar.sector.stress",
                                        1,std::move(blob)});
        }
        validate_scene(scene);
        auto const path=base/"large_world.nworld";
        auto const manifest=save_partitioned_scene(scene,path);
        require(manifest.entries.size()==sector_count+1,"World shard count mismatch");
        std::uint64_t combined=0;
        for(auto const& entry:manifest.entries)
            combined+=fs::file_size(base/fs::u8path(entry.source));
        require(combined>16ull*1024ull*1024ull,
                "Stress fixture did not exceed the monolithic 16 MiB limit");

        SceneChunkReader reader(path);
        require(reader.chunks().size()==sector_count+1,
                "Large world index did not enumerate all sectors");
        for(unsigned id:{0u,37u,64u,99u}) {
            auto const name="part_"+std::to_string(id);
            auto records=reader.load(name);
            require(records.size()==2 &&
                    records[0].entity_id==id+1 &&
                    records[1].entity_id==id+1,
                    "Large-world sparse ranged read failed");
            require(records[1].bytes.size()>blob_size,
                    "Large-world ECS blob unexpectedly truncated");
        }
        SceneSectorSpatialIndex index(manifest);
        require(index.query_sphere({1500,0,0},30).size()<=2,
                "Large-world BVH returned unrelated distant sectors");
        SceneWorld world(std::move(scene));
        world.update({10,0,0});
        require(world.cell_loaded("part_0") &&
                !world.cell_loaded("part_90") &&
                world.streaming_diagnostics().cell_bounds_candidates<8,
                "Large world streaming still scans all authored cells");
        world.update({90*120.f+10.f,0,0});
        require(!world.cell_loaded("part_0") &&
                world.cell_loaded("part_90") &&
                world.streaming_diagnostics().cell_bounds_candidates<8,
                "Large world streaming did not evict/load distant sectors");
        std::cout<<"PASS: "<<sector_count<<" independent NEF8 shards, total "
                 <<combined<<" bytes (>16 MiB), selective reads & sparse BVH\n";
        std::error_code ignored;
        fs::remove_all(base,ignored);
        return 0;
    }catch(std::exception const& error) {
        std::cerr<<"Sector stress failure: "<<error.what()<<"\n";
        return 1;
    }
}
