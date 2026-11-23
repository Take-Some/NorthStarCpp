// GPU particle ABI, emission accounting, shader model regression.
// No graphics device is created here; GPU execution is a separate QA gate.
#include <d3dcompiler.h>
#include <windows.h>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <northstarcpp/render_plugin.h>
#include "../engine/northstarcpp/modules/render/shared/vfx/gpu_particles.hpp"
using namespace northstarcpp::render::particles;

static void require(bool ok,char const* why){
    if(!ok)throw std::runtime_error(why);
}
static GpuEmitter emitter(std::uint32_t id,float rate) {
    GpuEmitter e{};
    e.position_rate={0.f,1.f,0.f,rate};
    e.velocity_spread={0.f,2.f,0.f,.3f};
    e.lifetime_size={.5f,1.5f,.2f,.15f};
    e.metadata={2u,id*31u,id,0u};
    return e;
}
int main(int argc,char** argv) {
    try {
        DispatchPlanner planner(4096);
        auto a=emitter(44u,29.5f),b=emitter(51u,120.f);
        GpuEmitter sources[]={a,b};
        std::uint32_t admitted_a=0,admitted_b=0;
        for(unsigned frame=0;frame<120;++frame){
            if(frame%2)std::swap(sources[0],sources[1]);
            const auto plan=planner.plan(1.f/60.f,0u,sources,2u);
            require(plan.emitter_count==2 && plan.reset_counters,
                    "GPU emitter plan lost workload");
            for(auto const& e:plan.emitters){
                if(e.metadata[2]==44u)admitted_a+=e.metadata[3];
                if(e.metadata[2]==51u)admitted_b+=e.metadata[3];
            }
            require(plan.spawn_count<=max_emitted_per_frame,
                    "GPU emission dispatch unbounded");
            require(plan.emit_groups_y==2 && plan.finalize_groups==1,
                    "GPU dispatch group dimensions wrong");
        }
        require(admitted_a>=58 && admitted_a<=60,
                "Fractional emission drift or reorder instability");
        require(admitted_b>=238 && admitted_b<=241,
                "Emitter rate lost across frames");
        DispatchPlanner small(64u);
        auto noisy=emitter(9u,1000.f);
        auto plan=small.plan(.25f,63u,&noisy,1u);
        require(plan.spawn_count==1 && plan.dropped==249,
                "GPU hard budget / overflow accounting incorrect");
        bool invalid=false;
        try{noisy.lifetime_size[0]=-1.f;small.plan(.016f,0u,&noisy,1u);}
        catch(std::invalid_argument const&){invalid=true;}
        require(invalid,"Invalid GPU emitter accepted");
        require(sizeof(GpuParticle)==64 && sizeof(GpuEmitter)==64 &&
                sizeof(GpuFrame)==128 && sizeof(DrawInstancedIndirect)==16,
                "GPU particle buffer ABI changed");

        const auto shader=argc>1?std::string(argv[1]):
            std::string("engine/northstarcpp/resources/sharedAssets/"
                        "shaders/vfx/particle_simulate.hlsl");
        std::ifstream file(shader,std::ios::binary);
        require(bool(file),"HLSL shader file missing");
        std::stringstream source;source<<file.rdbuf();
        const auto code=source.str();
        for(const char* entry:{"cs_simulate","cs_emit","cs_finalize"}){
            ID3DBlob *compiled=nullptr,*errors=nullptr;
            const HRESULT hr=D3DCompile(code.data(),code.size(),shader.c_str(),
                nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,
                0,&compiled,&errors);
            if(FAILED(hr)&&errors)
                std::fprintf(stderr,"%s: %.*s\n",entry,
                    int(errors->GetBufferSize()),
                    static_cast<char const*>(errors->GetBufferPointer()));
            if(errors)errors->Release();
            require(SUCCEEDED(hr)&&compiled,"HLSL compute stage failed");
            compiled->Release();
        }
        if(argc>2) {
            std::ifstream pixel_source(argv[2],std::ios::binary);
            require(bool(pixel_source),"Soft particle HLSL missing");
            std::stringstream shader_data;shader_data<<pixel_source.rdbuf();
            const std::string soft=shader_data.str();
            const char* entries[]={"vs_main","ps_main"};
            const char* targets[]={"vs_5_0","ps_5_0"};
            for(unsigned i=0;i<2;++i) {
                ID3DBlob *compiled=nullptr,*errors=nullptr;
                const HRESULT hr=D3DCompile(soft.data(),soft.size(),
                    argv[2],nullptr,nullptr,entries[i],targets[i],
                    D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&compiled,&errors);
                if(FAILED(hr)&&errors)
                    std::fprintf(stderr,"%s: %.*s\n",entries[i],
                        int(errors->GetBufferSize()),
                        static_cast<char const*>(errors->GetBufferPointer()));
                if(errors)errors->Release();
                require(SUCCEEDED(hr)&&compiled,"Soft particle shader failed");
                compiled->Release();
            }
        }
        std::puts("PASS GPU Particle Contract: std430 ABI, rates, HLSL compute x3, VS/PS x2");
        return 0;
    } catch(const std::exception& error){
        std::fprintf(stderr,"FAIL GPU Particle Contract: %s\n",error.what());
        return 1;
    }
}
