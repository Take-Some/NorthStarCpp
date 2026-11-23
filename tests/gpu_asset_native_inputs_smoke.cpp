// End-to-end AssetStore decode for real native NEF8 model + texture inputs,
// followed by fence-gated GPU adapter submissions (the GPU adapter is a test
// double; actual D3D12/Vulkan copies are validated in provider GPU tests).
#include <northstarcpp/gpu_asset_residency.hpp>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <thread>
using namespace northstarcpp;
using namespace northstarcpp::gpu_streaming;
namespace fs=std::filesystem;
using namespace std::chrono_literals;

int main(int argc,char** argv) {
    if(argc!=2)return 2;
    try {
        AssetStore assets;
        assets.mount_directory("",fs::absolute(argv[1]));
        const auto textures=shared_assets::load_textures(assets,"textures/skydome.ytd");
        const auto drawables=shared_assets::load_drawables(assets,"models/skydome.ydd");
        if(textures.empty()||drawables.empty())
            throw std::runtime_error("Native sky dictionaries are empty");
        Key tex{Kind::texture,"textures/skydome.ytd@"+textures[0].name};
        Key mesh{Kind::mesh,"models/skydome.ydd@"+drawables[0].name};
        std::uint64_t transfer=0,draw=0,next=0;
        bool submitted_texture=false,submitted_mesh=false;
        std::size_t freed=0;
        Adapter backend;
        backend.estimate=[](Key const& key,Decoded const& source)->std::uint64_t {
            if(key.kind==Kind::texture) {
                auto data=std::get<std::shared_ptr<shared_assets::Texture const>>(source);
                return data->data.size();
            }
            auto data=std::get<std::shared_ptr<shared_assets::DrawableResources const>>(source);
            std::uint64_t bytes=0;
            for(auto const& part:data->drawable.meshes)
                bytes+=part.vertices.size()*sizeof(part.vertices[0])+
                       part.indices.size()*sizeof(part.indices[0]);
            return std::max<std::uint64_t>(1,bytes);
        };
        backend.submit=[&](Key const& key,Decoded const& source)->UploadTicket {
            auto const charge=backend.estimate(key,source);
            if(key.kind==Kind::texture)submitted_texture=true;
            if(key.kind==Kind::mesh)submitted_mesh=true;
            return {++next,charge,next};
        };
        backend.completed_transfer=[&]{return transfer;};
        backend.completed_render=[&]{return draw;};
        backend.destroy=[&](Key const&,std::uint64_t){++freed;};
        Budget budget;
        budget.gpu_bytes=128ull*1024*1024;
        budget.decode_bytes=128ull*1024*1024;
        budget.upload_bytes_per_frame=128ull*1024*1024;
        GpuAssetResidencyManager manager(assets,backend,budget);
        manager.acquire(tex);
        manager.acquire(mesh,AssetPriority::critical);
        for(int i=0;i<2000;++i) {
            manager.tick();
            if(submitted_texture&&submitted_mesh)break;
            std::this_thread::sleep_for(1ms);
        }
        if(!submitted_texture||!submitted_mesh)
            throw std::runtime_error("Native GPU source did not decode asynchronously");
        if(manager.status(tex).handle||manager.status(mesh).handle)
            throw std::runtime_error("Unfinished GPU upload published its handle");
        transfer=next;
        manager.tick();
        if(manager.status(tex).phase!=Phase::resident||
           manager.status(mesh).phase!=Phase::resident)
            throw std::runtime_error("NEF8 GPU sources not resident after fence");
        manager.mark_used(tex,9);
        manager.release(tex);
        manager.release(mesh);
        manager.tick();
        if(freed!=1)throw std::runtime_error("Retired texture before render fence");
        draw=9;
        manager.tick();
        if(freed!=2||manager.stats().gpu_bytes!=0)
            throw std::runtime_error("GPU resources leaked after render fence");
        manager.shutdown();
        std::cout<<"PASS Native NEF8 streaming: YTD texture + YDD geometry,"
                    " async CPU decode, fence-gated residency\n";
        return 0;
    }catch(std::exception const& e) {
        std::cerr<<"FAIL Native GPU source streaming: "<<e.what()<<'\n';
        return 1;
    }
}
