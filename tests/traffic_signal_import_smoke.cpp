// Runtime acceptance: original GTA V fragment geometry + Rockstar textures
// resolve through the very same NorthStar asset API as Player and Qt Editor.
// Validates actual mesh payloads, UVs, materials, VFS and colour textures.
// No assumptions about user's installed GTA paths at execution time.
#include <northstarcpp/assets.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
using namespace northstarcpp;
int main(int argc,char** argv) {
    if(argc!=3) {
        std::fprintf(stderr,"Usage: traffic_signal_import_smoke PROJECT_ROOT SHARED_ROOT\n");
        return 2;
    }
    try {
        // Rockstar binaries are deliberately not committed. Public CI
        // without the user's licensed GTA V sources skips this local test.
        if(!std::filesystem::exists(std::filesystem::path(argv[1])/
             "assets/models/vehicle_lab/prop_traffic_01a_00_spec.ydr")) {
            std::puts("SKIP: original Rockstar model not installed locally");
            return 77;
        }
        AssetStore assets;
        assets.mount_project_assets(argv[1],argv[2]);
        auto const paths=std::array{
            "models/vehicle_lab/prop_traffic_01a_00_spec.ydr",
            "models/vehicle_lab/prop_traffic_01a_01_default_spec.ydr",
            "models/vehicle_lab/prop_traffic_01a_02_emissivenight_geomnightonly.ydr",
            "models/vehicle_lab/prop_traffic_01a_03_spec.ydr",
            "models/vehicle_lab/prop_traffic_02a_00_default.ydr"
        };
        std::size_t vertices=0,triangles=0,textured=0;
        for(auto path:paths) {
            auto const filename=std::filesystem::path(path).stem().string();
            auto resources=assets.load_drawable_resources(
                std::string(path)+"@"+filename);
            if(resources.drawable.meshes.empty() || resources.materials.empty() ||
               resources.textures.empty())
                throw std::runtime_error(std::string(path)+
                    ": missing original mesh/materials/textures");
            for(auto const& mesh:resources.drawable.meshes) {
                if(mesh.vertices.size()<3u||mesh.indices.size()<3u||
                   mesh.indices.size()%3u)
                    throw std::runtime_error("Invalid original mesh index buffers");
                for(auto const& vertex:mesh.vertices) {
                    for(auto v:vertex.position)
                        if(!std::isfinite(v))throw std::runtime_error("Nonfinite source position");
                    for(auto v:vertex.uv)
                        if(!std::isfinite(v))throw std::runtime_error("Nonfinite source UV");
                }
                vertices+=mesh.vertices.size();
                triangles+=mesh.indices.size()/3;
            }
            for(auto const& material:resources.materials)
                for(auto const& binding:material.asset.textures)
                    if(binding.slot=="base_color")++textured;
            std::printf("ORIGINAL SIGNAL OK %s meshes=%zu vertices=%zu materials=%zu textures=%zu\n",
                path,resources.drawable.meshes.size(),
                resources.drawable.meshes.front().vertices.size(),
                resources.materials.size(),resources.textures.size());
        }
        if(triangles!=4876u||textured!=paths.size()||vertices<4700u)
            throw std::runtime_error("Original GTA geometry/texture coverage changed");
        std::printf("PASS: GTA traffic 01a + 02a: %zu native triangles, "
                    "%zu vertices, %zu textured material groups\n",
                    triangles,vertices,textured);
        return 0;
    }catch(std::exception const& error) {
        std::fprintf(stderr,"FAIL original GTA traffic: %s\n",error.what());
        return 1;
    }
}
