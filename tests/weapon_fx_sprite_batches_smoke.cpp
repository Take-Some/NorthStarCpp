// NorthStarCpp: provider-neutral material V2 VFX batch acceptance.
// Does not require a GPU window; inspects the same transient vertices handed
// to D3D12, Vulkan and D3D11 providers.
#include "viewport_weapon_fx_sprites.hpp"
#include "viewport_weapon_fx_projected.hpp"
#include <northstarcpp/fps_weapon_effects.hpp>
#include <northstarcpp/camera.hpp>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace northstarcpp;
int main() {
    try {
        FpsWeaponEffects fx;
        fx.world_vfx().precipitation(vfx::WeatherSystem::Type::snow,1.f);
        fx.set_vfx_listener({0.f,1.6f,-2.f});
        fx.advance(.1f);
        if(!fx.emit_at({0.f,1.5f,0.f},{0.f,0.f,1.f}) ||
           !fx.emit_impact({0.f,1.5f,3.f},{0.f,0.f,-1.f},
               {0.f,0.f,1.f},WeaponImpactSurface::metal) ||
           !fx.emit_impact({2.f,1.f,3.f},{0.f,1.f,0.f},
               {0.f,-1.f,0.f},WeaponImpactSurface::soil) ||
           !fx.emit_tracer({0.f,1.5f,0.f},{0.f,1.5f,30.f}))
            throw std::runtime_error("Cannot enqueue representative VFX");
        // Dust has an intentional alpha fade-in; sample a real subframe,
        // while the 55 ms optical tracer is still visible.
        fx.world_vfx().explode({0.f,1.f,0.f},1.f);
        fx.world_vfx().precipitation(vfx::WeatherSystem::Type::snow,1.f);
        fx.set_vfx_listener({0.f,1.6f,-2.f});
        fx.advance(.025f);
        AssetStore weather_assets;
        weather_assets.mount_shared_assets(
            std::filesystem::path(__FILE__).parent_path().parent_path()/
            "engine/northstarcpp/resources/sharedAssets");
        viewport_detail::ViewportFrameScratch scratch;
        std::vector<NorthStarMaterialBatch> materials;
        std::vector<NorthStarMaterialBatchV2> variants;
        std::vector<char const*> keys;
        CameraPose camera{};
        camera.position={0.f,1.6f,-2.f};
        const auto count=viewport_detail::append_weapon_sprites(
            fx,camera,scratch,materials,variants,keys,&weather_assets);
        if(count!=14 || materials.size()!=14 || variants.size()!=14 ||
           keys.size()!=14)
            throw std::runtime_error("VFX batches are not stable by kind");
        for(auto const& [kind,filename]:std::vector<std::pair<int,char const*>>{
            {7,"rain_streak"},{8,"snow_crystal"},
            {9,"rain_splash"},{10,"puddle_ripple"},{11,"fog_wisp"},
            {12,"wet_surface"},{13,"snow_ground"}}) {
            auto const bytes=weather_assets.read(
                std::string("textures/vfx/weather/")+filename+".rgba8");
            if(bytes.size()!=576u*96u*4u ||
               std::memcmp(bytes.data(),materials[kind].textures[0].rgba8,
                           bytes.size())!=0)
                throw std::runtime_error("Weather VFS atlas not used by renderer");
        }
        std::size_t submitted=0;
        for(std::size_t i=0;i<14;++i) {
            auto const& mesh=scratch.weapon_fx_vertices[i];
            if(mesh.empty() || mesh.size()%3!=0 || materials[i].vertex_count!=mesh.size() ||
               variants[i].blend_mode!=2)
                throw std::runtime_error("Invalid alpha VFX submission");
            if(materials[i].textures[0].rgba8==nullptr &&
               materials[i].textures[0].data_bytes==0)
                throw std::runtime_error("Missing procedural RGBA atlas");
            submitted+=mesh.size();
        }
        if(scratch.weapon_fx_vertices[6].size()<=3 ||
           scratch.weapon_fx_vertices[8].size()<=3)
            throw std::runtime_error("Flames or snow were not submitted");
        // The sixth effect is a geometry-aligned stain; its normal must
        // come from the collision data instead of camera.billboard normal.
        auto const& mark=scratch.weapon_fx_vertices[5];
        bool collisionNormal=false;
        for(auto const& vertex:mark)
            collisionNormal|=std::abs(vertex.nz+1.f)<.02f;
        if(!collisionNormal)
            throw std::runtime_error("Surface mark ignored hit normal");
        if(scratch.weapon_fx_vertices[4].size()<=3 ||
           scratch.weapon_fx_vertices[3].size()<=3)
            throw std::runtime_error("Tracer or dust was not submitted");
        // Project the impact onto a real, large world material triangle.
        viewport_detail::ViewportFrameScratch projectedScratch;
        NorthStarMaterialVertex const wall[3]={
            {-2.f,-1.f,3.f,0.f,0.f,-1.f,0.f,0.f},
            {2.f,-1.f,3.f,0.f,0.f,-1.f,1.f,0.f},
            {0.f,4.f,3.f,0.f,0.f,-1.f,.5f,1.f}};
        NorthStarMaterialBatch surface{};
        surface.vertices=wall;surface.vertex_count=3;
        std::vector<NorthStarMaterialBatch> world{surface};
        NorthStarMaterialBatchV2 surfaceVariant{};
        surfaceVariant.material=surface;
        std::vector<NorthStarMaterialBatchV2> worldV2{surfaceVariant};
        std::vector<char const*> names{"fixture/wall"};
        auto const projected=viewport_detail::append_projected_impact_decals(
            fx,projectedScratch,world,worldV2,names);
        if(projected==0 || world.size()!=2 || worldV2.back().blend_mode!=2 ||
           projectedScratch.projected_decal_vertices.size()!=projected*3u ||
           projectedScratch.projected_decal_origins.size()!=1u)
            throw std::runtime_error("No clipped surface-projected decal");
        std::cout<<"PASS VFX batches=14 weather_atlases=7 projectedTriangles="<<projected
                 <<" vertices="<<submitted<<"\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"FAIL VFX sprite batches "<<e.what()<<"\n";
        return 1;
    }
}
