// Real D3D12 WARP smoke: native GPU multilayer arrays, per-instance
// parameters and one immutable indexed mesh (no CPU baking).
#include <northstarcpp/module.h>
#include <northstarcpp/render_plugin.h>
#include <northstarcpp/render_material_layers_api.h>
#include <northstarcpp/render_layer_prewarm_api.h>
#include <northstarcpp/render_features_api.h>
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <cstring>
#include <vector>
#include <thread>
#include <chrono>
static void require(bool yes,const char* why) {
    if(!yes)throw std::runtime_error(why);
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    HMODULE dll=LoadLibraryA(argv[1]);
    HWND window=nullptr;
    void* context=nullptr;
    NorthStarRenderApi const* render=nullptr;
    try {
        require(dll!=nullptr,"D3D12 DLL not found");
        auto query=reinterpret_cast<NorthStarModuleQuery>(
            GetProcAddress(dll,"northstar_module_query"));
        require(query!=nullptr,"D3D12 module query missing");
        auto base=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_ABI);
        auto legacy=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_RIGID_INSTANCES_MODULE_ABI);
        auto layers=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_RIGID_LAYERS_MODULE_ABI);
        require(base&&legacy&&layers&&base->api&&legacy->api&&layers->api,
                "Native GPU multilayer module ABI missing");
        auto warm_module=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,
            NORTHSTARCPP_RENDER_LAYER_PREWARM_MODULE_ABI);
        require(warm_module && warm_module->api,
                "D3D12 predictive GPU layer upload API missing");
        auto prewarm=static_cast<NorthStarRenderLayerPrewarmApi const*>(
            warm_module->api);
        require(prewarm->abi_version==NORTHSTARCPP_RENDER_LAYER_PREWARM_ABI &&
                prewarm->struct_size>=sizeof(NorthStarRenderLayerPrewarmApi) &&
                prewarm->submit,"Invalid layer prewarm extension");
        auto features=query(NORTHSTARCPP_MODULE_ABI,
            NORTHSTARCPP_CAPABILITY_RENDER,NORTHSTARCPP_RENDER_FEATURES_MODULE_ABI);
        require(features&&features->api,"GPU multilayer feature metadata missing");
        auto caps=static_cast<NorthStarRenderFeaturesApi const*>(features->api);
        require((caps->implemented_features&
                 NS_RENDER_FEATURE_GPU_MULTILAYER_MATERIALS)!=0,
                "D3D12 did not declare native GPU multilayer support");
        render=static_cast<NorthStarRenderApi const*>(base->api);
        auto rigid=static_cast<NorthStarRenderRigidInstancesApi const*>(legacy->api);
        auto v2=static_cast<NorthStarRenderRigidLayersApi const*>(layers->api);
        require(v2->abi_version==NORTHSTARCPP_RENDER_RIGID_LAYERS_ABI &&
                v2->struct_size>=sizeof(NorthStarRenderRigidLayersApi) &&
                v2->set_instances_v2!=nullptr,"Invalid multilayer module ABI");
        WNDCLASSA cls{};
        cls.lpfnWndProc=DefWindowProcA;
        cls.hInstance=GetModuleHandleA(nullptr);
        cls.lpszClassName="NorthStarNativeLayerWarp";
        require(RegisterClassA(&cls)!=0,"Cannot register GPU test window");
        window=CreateWindowExA(0,cls.lpszClassName,"Layered WARP",
            WS_OVERLAPPEDWINDOW,0,0,320,240,
            nullptr,nullptr,cls.hInstance,nullptr);
        require(window!=nullptr,"Cannot create D3D12 WARP window");
        context=render->create(window,1);
        if(!context && base->last_error)
            std::fprintf(stderr,"D3D12 renderer: %s\n",base->last_error());
        require(context!=nullptr,"Cannot initialize D3D12 WARP");
        NorthStarMaterialVertex vertices[]={
            {-1,-1,0,0,0,-1,0,0},{1,-1,0,0,0,-1,1,0},
            {1,1,0,0,0,-1,1,1},{-1,1,0,0,0,-1,0,1}
        };
        std::uint32_t indices[]{0,1,2,0,2,3};
        NorthStarRigidMesh mesh{8123,vertices,4,indices,6};
        require(rigid->upload_mesh(context,&mesh)!=0,
                "Cannot upload immutable native layered mesh");
        NorthStarMaterialLayerParams parameters[2]{};
        parameters[0].base_color[0]=1;
        parameters[0].base_color[1]=1;
        parameters[0].base_color[2]=1;
        parameters[0].base_color[3]=1;
        parameters[0].factors[0]=.7f;
        parameters[0].factors[2]=1;
        parameters[0].uv[0]=parameters[0].uv[1]=1;
        parameters[1]=parameters[0];
        parameters[1].factors[0]=.2f;
        parameters[1].factors[1]=.9f;
        parameters[1].factors[2]=.7f;
        // Two distinct slices in every one of the six texture arrays.
        std::array<std::array<std::uint8_t,8>,6> source{{
            {{0,0,255,255,255,0,0,255}},   // blue base, red coating
            {{128,128,255,255,128,128,255,255}},
            {{255,255,255,255,255,255,255,255}},
            {{255,255,255,255,255,255,255,255}},
            {{0,0,0,255,0,0,0,255}},
            {{255,255,255,255,255,255,255,255}}
        }};
        NorthStarMaterialLayerStack stack{};
        stack.params=parameters;
        stack.layer_count=2;
        for(unsigned i=0;i<source.size();++i) {
            auto& image=stack.textures[i];
            image.rgba8=source[i].data();
            image.width=image.height=1;
            image.slices=2;
            image.data_bytes=8;
        }
        NorthStarRigidLayerInstance two[2]{};
        for(unsigned i=0;i<2;++i) {
            two[i].rigid.mesh_key=8123;
            two[i].rigid.entity_id=51+i;
            two[i].rigid.index_count=6;
            two[i].rigid.world[0]=two[i].rigid.world[5]=
                two[i].rigid.world[10]=two[i].rigid.world[15]=1;
            two[i].rigid.world[12]=i?.8f:-.8f;
            two[i].rigid.world[14]=5;
            two[i].stack=&stack;
        }
        NorthStarMaterialLayerParams override_params[2]{parameters[0],parameters[1]};
        override_params[1].base_color[1]=.4f;
        override_params[1].factors[2]=.25f;
        two[1].overrides=override_params;
        two[1].override_count=2;
        require(v2->set_instances_v2(context,two,2)!=0,
                "D3D12 failed to upload native layered GPU instances");
        NorthStarRenderFrame frame{};
        frame.first_person=1;
        int const first_draw=render->draw(context,&frame);
        if(!first_draw && base->last_error)
            std::fprintf(stderr,"D3D12 draw: %s\n",base->last_error());
        require(first_draw!=0,"D3D12 WARP native multilayer GBuffer draw failed");
        override_params[1].factors[2]=.5f;
        require(v2->set_instances_v2(context,two,2)!=0,
                "Per-instance mask factor update failed");
        require(render->draw(context,&frame)!=0,
                "Native per-instance GPU update draw failed");
        // Regression for the original scene-upload failure: six independent
        // arrays total >64 MiB. They must be uploaded in multiple
        // fence-retired batches; the old aggregate 256 MiB scene cap must
        // not be reintroduced by replacing it with another aggregate cap.
        constexpr std::uint32_t side=2048;
        const std::size_t large_bytes=std::size_t(side)*side*4u;
        std::array<std::vector<std::uint8_t>,5> large_source;
        NorthStarMaterialLayerStack large_stack{};
        large_stack.params=parameters;
        large_stack.layer_count=1;
        for(unsigned slot=0;slot<5;++slot) {
            large_source[slot].assign(large_bytes,
                static_cast<std::uint8_t>(slot*29u+13u));
            large_stack.textures[slot]={
                large_source[slot].data(),side,side,1,
                static_cast<std::uint64_t>(large_bytes)
            };
        }
        std::array<std::uint8_t,4> white_mask{255,255,255,255};
        large_stack.textures[5]={
            white_mask.data(),1,1,1,white_mask.size()
        };
        auto large=two[0];
        large.stack=&large_stack;
        large.overrides=nullptr;
        large.override_count=0;
        require(v2->set_instances_v2(context,&large,1)!=0,
                "GPU multilayer upload batching rejected >64 MiB resources");
        require(render->draw(context,&frame)!=0,
                "GPU multilayer GBuffer failed after split upload batches");
        // The same source should be cache-resident on the next frame,
        // without repeating the upload.
        require(v2->set_instances_v2(context,&large,1)!=0 &&
                render->draw(context,&frame)!=0,
                "GPU multilayer cached textures failed on repeat frame");
        // Strict GPU prewarm: a 1 MiB full-resolution texture, but a
        // maximum 64 KiB of row-padded staging uploaded per invocation.
        _putenv_s("NORTHSTARCPP_RIGID_STATIC_TEXTURES","1");
        std::vector<std::uint8_t> warm_bytes(512u*512u*4u,73);
        NorthStarLayerPrewarmTexture warm_image{};
        warm_image.image={warm_bytes.data(),512,512,1,
                          warm_bytes.size()};
        warm_image.slot=0;
        NorthStarLayerPrewarmStats status{};
        status.struct_size=sizeof(status);
        auto first_warm=prewarm->submit(context,&warm_image,1,65536,&status);
        if(!first_warm && warm_module->last_error)
            std::fprintf(stderr,"WARP layer prewarm: %s\n",
                         warm_module->last_error());
        require(first_warm!=0 && status.submitted_bytes>0 &&
                status.submitted_bytes<=65536 &&
                status.ready==0 && status.pending==1,
                "Predictive WARP row staging exceeded frame budget");
        bool complete=false;
        for(unsigned attempt=0;attempt<240;++attempt) {
            status={};status.struct_size=sizeof(status);
            require(prewarm->submit(context,&warm_image,1,65536,&status)!=0 &&
                    status.submitted_bytes<=65536,
                    "Predictive WARP violated the strict upload budget");
            if(status.ready==1 && status.pending==0) {
                complete=true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        require(complete,"Predictive WARP upload failed to retire GPU fence");
        // The exact original image, with the same pointer and format, must
        // now be reusable by a real indexed GBuffer draw. No separate full
        // synchronous upload or neutral PBR fallback is permitted.
        auto warm_stack=large_stack;
        warm_stack.textures[0]=warm_image.image;
        auto warm_draw=large;
        warm_draw.stack=&warm_stack;
        require(v2->set_instances_v2(context,&warm_draw,1)!=0 &&
                render->draw(context,&frame)!=0,
                "GPU-prewarmed original array cannot be used for live draw");
        auto malformed=warm_image;
        malformed.image.data_bytes-=4;
        NorthStarLayerPrewarmTexture invalid_batch[]{warm_image,malformed};
        require(prewarm->submit(context,invalid_batch,2,65536,&status)==0,
                "Invalid predictive source accepted");
        // A late invalid asset must not leave an unsent COPY command list
        // or an incompletely uploaded texture in the persistent cache.
        // Only the first slot is new; a malformed mask is rejected later.
        auto modified_first=source[0];
        modified_first[0]^=0x57u;
        auto incomplete=stack;
        incomplete.textures[0].rgba8=modified_first.data();
        incomplete.textures[5].data_bytes=7; // fails after first new SRV
        auto invalid_asset=two[0];
        invalid_asset.stack=&incomplete;
        require(v2->set_instances_v2(context,&invalid_asset,1)==0,
                "Malformed mid-upload material unexpectedly accepted");
        incomplete.textures[5].data_bytes=8;
        require(v2->set_instances_v2(context,&invalid_asset,1)!=0 &&
                render->draw(context,&frame)!=0,
                "Failed multilayer upload poisoned the subsequent valid frame");
        // Invalid instance overrides must return an API error, not crash.
        two[1].override_count=1;
        require(v2->set_instances_v2(context,two,2)==0,
                "Malformed per-instance GPU layer count accepted");
        require(v2->set_instances_v2(context,nullptr,0)!=0,
                "Native layered instance clear failed");
        require(rigid->clear_meshes(context)!=0,
                "Native GPU layer mesh residency clear failed");
        std::puts("D3D12 WARP GPU native multi-layer arrays + instances PASS");
        render->destroy(context);context=nullptr;
        DestroyWindow(window);window=nullptr;
        FreeLibrary(dll);
        return 0;
    }catch(std::exception const& e){
        std::fprintf(stderr,"NATIVE LAYER WARP: %s\n",e.what());
        if(context&&render)render->destroy(context);
        if(window)DestroyWindow(window);
        if(dll)FreeLibrary(dll);
        return 1;
    }
}
